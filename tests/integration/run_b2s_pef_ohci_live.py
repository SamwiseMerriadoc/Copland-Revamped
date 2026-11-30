#!/usr/bin/env python3
"""
run_b2s_pef_ohci_live.py — Live PowerPC 601 B2S_Drivers.pef <-> OhciUsb BAR0
MMIO binding & host-backed USB-MSC read/write persistence verification on pmg3dt.
"""
import os
import re
import socket
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
DINGUS = ROOT / "dingusppc-copland-src/build/bin/dingusppc"
ROM = ROOT / "dingusppc_copland_b2s_fedora_x86_64/roms/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM"
PEF_PATH = ROOT / "copland-os/build/pef/B2S_Drivers.pef"


def build_host_hfs_usb_image(img_path: Path, total_sectors: int = 128) -> None:
    buf = bytearray(total_sectors * 512)
    struct.pack_into(">HHI", buf, 0 * 512, 0x4552, 512, total_sectors)
    struct.pack_into(">HxxIII", buf, 1 * 512, 0x504D, 1, 2, total_sectors - 2)
    buf[1 * 512 + 16 : 1 * 512 + 32] = b"Copland_USB_Host"
    buf[1 * 512 + 48 : 1 * 512 + 57] = b"Apple_HFS"
    struct.pack_into(">H", buf, 4 * 512 + 0, 0x4244)
    struct.pack_into(">H", buf, 4 * 512 + 18, 120)
    struct.pack_into(">I", buf, 4 * 512 + 20, 512)
    struct.pack_into(">H", buf, 4 * 512 + 34, 118)
    vol = b"HostUSB64K"
    buf[4 * 512 + 36] = len(vol)
    buf[4 * 512 + 37 : 4 * 512 + 37 + len(vol)] = vol
    payload = b"HOST-IMG-INITIAL-PAYLOAD"
    buf[10 * 512 : 10 * 512 + len(payload)] = payload
    img_path.write_bytes(buf)


def parse_and_relocate_pef(pef_bytes: bytes, code_base: int, data_base: int):
    nsec = struct.unpack(">H", pef_bytes[32:34])[0]
    secs = []
    for i in range(nsec):
        off = 40 + i * 28
        _, _, tot_sz, _, pack_sz, cont_off, kind, _, _, _ = struct.unpack(">iIIIIIBBBb", pef_bytes[off : off + 28])
        secs.append((kind, cont_off, pack_sz, tot_sz))
    code_sec = bytearray(pef_bytes[secs[0][1] : secs[0][1] + secs[0][2]])
    data_sec = bytearray(pef_bytes[secs[1][1] : secs[1][1] + secs[1][2]])
    if len(data_sec) < secs[1][3]:
        data_sec.extend(b"\x00" * (secs[1][3] - len(data_sec)))

    ld_off = secs[2][1]
    _, _, _, _, _, _, nimp, nsym, nrel, rel_off, str_off, hash_off, hash_pow, nexp = struct.unpack(
        ">iIiIiIIIIIIIII", pef_bytes[ld_off : ld_off + 56]
    )
    rh_off = ld_off + 56 + nimp * 24 + nsym * 4
    for r in range(nrel):
        sec_idx, _, rel_cnt, first_rel = struct.unpack(">HHII", pef_bytes[rh_off + r * 12 : rh_off + r * 12 + 12])
        assert sec_idx == 1
        ops = [
            struct.unpack(
                ">H", pef_bytes[ld_off + rel_off + first_rel + i * 2 : ld_off + rel_off + first_rel + i * 2 + 2]
            )[0]
            for i in range(rel_cnt)
        ]
        idx = 0
        reloc_off = 0
        while idx < len(ops):
            op = ops[idx]
            idx += 1
            if (op & 0xFE00) == 0xA000:
                arg2 = ops[idx]
                idx += 1
                reloc_off = ((op & 0x3FF) << 16) | arg2
            elif (op & 0xFE00) == 0x4000:
                cnt = (op & 0x1FF) + 1
                for _ in range(cnt):
                    val = struct.unpack_from(">I", data_sec, reloc_off)[0]
                    struct.pack_into(">I", data_sec, reloc_off, (val + code_base) & 0xFFFFFFFF)
                    reloc_off += 4
            elif (op & 0xFE00) == 0x4200:
                cnt = (op & 0x1FF) + 1
                for _ in range(cnt):
                    val = struct.unpack_from(">I", data_sec, reloc_off)[0]
                    struct.pack_into(">I", data_sec, reloc_off, (val + data_base) & 0xFFFFFFFF)
                    reloc_off += 4
            elif (op & 0xF000) == 0x8000:
                reloc_off += ((op & 0x0FFF) + 1) * 4
            else:
                raise ValueError(f"Unsupported PEF reloc op {op:#x}")

    exports = {}
    slots = 1 << hash_pow
    exp_sym_off = ld_off + hash_off + slots * 4 + nexp * 4
    for i in range(nexp):
        cls_no, val, _ = struct.unpack(">Iih", pef_bytes[exp_sym_off + i * 10 : exp_sym_off + i * 10 + 10])
        sstart = ld_off + str_off + (cls_no & 0xFFFFFF)
        name = pef_bytes[sstart : pef_bytes.find(b"\x00", sstart)].decode()
        c_off, toc_off = struct.unpack_from(">II", data_sec, val)
        exports[name] = (c_off, toc_off)
    return bytes(code_sec), bytes(data_sec), exports


def build_ppc_test_stub(stub_base: int, res_base: int, bar0_phys: int, exports: dict) -> bytes:
    insns = []

    def emit(w: int) -> None:
        insns.append(w)

    def li32(r: int, val: int) -> None:
        emit(0x3C000000 | (r << 21) | ((val >> 16) & 0xFFFF))
        emit(0x60000000 | (r << 21) | (r << 16) | (val & 0xFFFF))

    def bl_to(target_addr: int) -> None:
        cur = stub_base + len(insns) * 4
        disp = (target_addr - cur) & 0x03FFFFFC
        emit(0x48000001 | disp)

    # Prologue: save OF r1 at 0x0063EFFC, switch to C stack 0x0063EF00, save r13..r31 & LR & r2
    emit(0x7C0802A6)  # mflr r0
    li32(3, 0x0063EFFC)
    emit(0x90230000)  # stw r1, 0(r3)
    li32(1, 0x0063EF00)
    emit(0x90010008)  # stw r0, 8(r1)
    emit(0x90410014)  # stw r2, 20(r1)
    emit(0xBDA1FFB0)  # stmw r13, -80(r1)
    emit(0x9421FF60)  # stwu r1, -160(r1)

    # Pin BAR0 physical address via DBAT3 (128KB, WIMG=0101, PP=10)
    li32(3, (bar0_phys & 0xFFFE0000) | 0x002A)
    emit(0x7C7F83A6)  # mtdbatl 3, r3
    li32(3, (bar0_phys & 0xFFFE0000) | 0x0003)
    emit(0x7C7E83A6)  # mtdbatu 3, r3
    emit(0x4C00012C)  # isync

    li32(31, res_base)
    _, toc_addr = exports["B2S_USB_ProbeOhciHardware"]
    li32(2, toc_addr)

    # 1. B2S_USB_ProbeOhciHardware(bar0_phys, res+4, res+8, res+12)
    li32(3, bar0_phys)
    emit(0x389F0004)  # addi r4, r31, 4
    emit(0x38BF0008)  # addi r5, r31, 8
    emit(0x38DF000C)  # addi r6, r31, 12
    bl_to(exports["B2S_USB_ProbeOhciHardware"][0])
    emit(0x907F0000)  # stw r3, 0(r31)

    # 2. B2S_USB_MmioReadSector(10, res+0x100)
    emit(0x3860000A)  # li r3, 10
    emit(0x389F0100)  # addi r4, r31, 0x100
    bl_to(exports["B2S_USB_MmioReadSector"][0])
    emit(0x907F0010)  # stw r3, 0x10(r31)

    # 3. Overwrite prefix with "B2SLIVE!" and write LBA 12
    li32(4, 0x4232534C)
    emit(0x909F0100)
    li32(4, 0x49564521)
    emit(0x909F0104)
    emit(0x3860000C)  # li r3, 12
    emit(0x389F0100)  # addi r4, r31, 0x100
    bl_to(exports["B2S_USB_MmioWriteSector"][0])
    emit(0x907F0014)  # stw r3, 0x14(r31)

    # 4. B2S_GetDriverCapsMask()
    bl_to(exports["B2S_GetDriverCapsMask"][0])
    emit(0x907F0018)  # stw r3, 0x18(r31)

    # Clear DBAT3
    emit(0x38600000)
    emit(0x7C7E83A6)
    emit(0x4C00012C)

    # Epilogue
    emit(0x382100A0)  # addi r1, r1, 160
    emit(0xB9A1FFB0)  # lmw r13, -80(r1)
    emit(0x80410014)  # lwz r2, 20(r1)
    emit(0x80010008)  # lwz r0, 8(r1)
    li32(3, 0x0063EFFC)
    emit(0x80230000)  # lwz r1, 0(r3)
    emit(0x7C0803A6)  # mtlr r0
    emit(0x4E800020)  # blr
    return b"".join(struct.pack(">I", w) for w in insns)


def read_until_ok(sock: socket.socket, timeout: float = 5.0) -> str:
    buf = b""
    t0 = time.time()
    while time.time() - t0 < timeout:
        try:
            chunk = sock.recv(4096)
            if not chunk:
                break
            buf += chunk
            if b"0 >" in buf:
                break
        except socket.timeout:
            pass
    text = re.sub(rb"\x1b\[[0-9;]*[A-Za-z@]", b"", buf).decode(errors="replace")
    return text.replace("\r", "")


def run_cmd(sock: socket.socket, cmd: str, timeout: float = 5.0) -> str:
    raw = (cmd + "\r").encode("ascii")
    for j in range(0, len(raw), 4):
        sock.sendall(raw[j : j + 4])
        time.sleep(0.002)
    return read_until_ok(sock, timeout)


def upload_hex(sock: socket.socket, addr: int, data: bytes) -> None:
    padded = data + b"\x00" * ((4 - len(data) % 4) % 4)
    words = [struct.unpack(">I", padded[i : i + 4])[0] for i in range(0, len(padded), 4)]
    for i in range(0, len(words), 8):
        chunk = words[i : i + 8]
        cur = addr + i * 4
        line = f"{cur:x} " + " ".join(f"{w:x} w" for w in chunk) + " drop"
        out = run_cmd(sock, line, timeout=5.0)
        if "ok" not in out:
            raise RuntimeError(f"upload_hex failed at {cur:#x}: {out[-200:]!r}")


def main() -> int:
    for p in (ROM, DINGUS, PEF_PATH):
        if not p.exists():
            print(f"Missing required file: {p}", file=sys.stderr)
            return 1

    with tempfile.TemporaryDirectory(prefix="b2s_pef_ohci_") as tmpdir:
        work = Path(tmpdir)
        usb_img = work / "test_b2s_pef_usb_64k.img"
        build_host_hfs_usb_image(usb_img, total_sectors=128)

        code_base = 0x00600000
        data_base = 0x00610000
        stub_base = 0x00620000
        res_base = 0x00630000
        code_sec, data_sec, exports = parse_and_relocate_pef(PEF_PATH.read_bytes(), code_base, data_base)

        for aux in ("nvram.bin", "pram.bin"):
            src_aux = ROOT / "dingusppc_copland_b2s_fedora_x86_64" / aux
            if src_aux.exists():
                (work / aux).write_bytes(src_aux.read_bytes())

        sock_path = work / "dingussocket"
        env = os.environ.copy()
        env["SDL_VIDEODRIVER"] = "offscreen"

        base_cmd = [
            str(DINGUS), "-m", "pmg3dt", "-b", str(ROM), "-w", str(work),
            "--pci_A1=OhciUsb", f"--usb_msc_img={usb_img}",
            "--serial_backend", "socket", "--rambank1_size", "64",
            "--setenv", "auto-boot?=false", "--setenv", "input-device=ttya",
            "--setenv", "output-device=ttya", "-r",
        ]
        proc = subprocess.Popen(
            base_cmd,
            env=env,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        try:
            for _ in range(100):
                if sock_path.exists():
                    break
                time.sleep(0.05)
            sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            sock.settimeout(0.1)
            sock.connect(str(sock_path))
            read_until_ok(sock, 8.0)
            run_cmd(sock, "", timeout=5.0)

            run_cmd(sock, "hex", timeout=5.0)
            props = run_cmd(sock, "dev /pci/pci1045,c861 .properties", timeout=5.0)
            m_bar = re.search(r"assigned-addresses\s+([0-9A-Fa-f]{8})\s+00000000\s+([0-9A-Fa-f]{8})", props)
            if not m_bar:
                raise RuntimeError(f"Missing OhciUsb BAR0 assigned-addresses; props={props!r}")
            phys_hi = m_bar.group(1)
            bar0_phys = int(m_bar.group(2), 16)
            run_cmd(sock, f'{bar0_phys:x} 0 {phys_hi} 1000 " map-in" " /pci" open-dev $call-method drop', timeout=5.0)

            run_cmd(sock, '" /chosen" find-package drop " mmu" rot get-package-property drop decode-int nip nip constant mmu-ih')
            run_cmd(sock, '600000 40000 0 " claim" mmu-ih $call-method drop')
            run_cmd(sock, '600000 600000 40000 0 " map" mmu-ih $call-method')
            run_cmd(sock, ": w ( addr val -- addr+4 ) over l! 4 + ;")
            run_cmd(sock, "code run-b2s 3d800062 l, 618c0000 l, 7d8903a6 l, 4e800420 l, c;")

            stub_bytes = build_ppc_test_stub(stub_base, res_base, bar0_phys, exports)
            upload_hex(sock, code_base, code_sec)
            run_cmd(sock, f"{data_base:x} {len(data_sec):x} erase")
            for off in range(0, len(data_sec), 256):
                blk = data_sec[off : off + 256]
                if any(blk):
                    upload_hex(sock, data_base + off, blk)
            upload_hex(sock, stub_base, stub_bytes)

            call_out = run_cmd(sock, "run-b2s", timeout=6.0)
            dump_out = run_cmd(sock, f"{res_base:x} 20 dump", timeout=3.0)
            sock.close()
        finally:
            proc.kill()
            proc.wait(timeout=5)

        persisted = usb_img.read_bytes()[12 * 512 : 12 * 512 + 24]
        ok = (
            "ok" in call_out
            and "00 00 00 00 00 00 00 10 00 00 00 02 00 00 00 80" in dump_out
            and "00 00 00 00 00 00 00 00 00 00 00 0E" in dump_out
            and persisted == b"B2SLIVE!-INITIAL-PAYLOAD"
        )
        print(f"[B2S_Drivers.pef <-> OhciUsb BAR0 LIVE] pmg3dt BAR0={bar0_phys:#x}: {'PASS' if ok else 'FAIL'}")
        print(f"  Persisted LBA 12: {persisted!r}")
        if not ok:
            print("  call_out:", repr(call_out))
            print("  dump_out:", repr(dump_out))
        return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
