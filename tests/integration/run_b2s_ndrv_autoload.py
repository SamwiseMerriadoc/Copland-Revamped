#!/usr/bin/env python3
"""
run_b2s_ndrv_autoload.py — Live Copland D11E4 boot on pmg3dt (256 MB RAM) with
B2S_Drivers.pef (TheDriverDescription + DoDriverIO + B2S_NdrvInit) attached as
'driver,AAPL,MacOS,PowerPC' on /pci/pci1045,c861 (OhciUsb).
"""
import os
import re
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "copland-os/tools/boot"))
sys.path.insert(0, str(ROOT / "copland-os/tests/integration"))
from gossamer_f11_f12_llnub_probe import apply_patches_non_destructive  # noqa: E402
from copland_a2_harness import llnub_frame, parse_llnub_frames  # noqa: E402

DINGUS = ROOT / "dingusppc-copland-src/build/bin/dingusppc"
ROM = ROOT / "dingusppc_copland_b2s_fedora_x86_64/roms/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM"
SHIM = ROOT / "copland-os/tools/boot/gossamer_of20f1_powersurge_shim.fs"
GOLDEN_IMG = ROOT / "dingusppc_copland_b2s_fedora_x86_64/copland_b2_1gb_tester.img"
PEF_PATH = ROOT / "copland-os/build/pef/B2S_Drivers.pef"
# op 105 Continue body L{LLD}W, final W=0 = run (as tests/b2s_stress_env/copland_stress_env.py).
LLNUB_CONTINUE_RUN = struct.pack(">IIIQH", 0, 0, 0, 0, 0)
LLNUB_CONTINUE_PROPAGATE = struct.pack(">IIIQH", 0, 0, 0, 0, 1)
exc_payloads: list = []
PROMPT_RE = re.compile(rb"(?:^|[\r\n])\d+ [>\]] ")


def send_str(sock: socket.socket, text: str) -> None:
    raw = text.encode("ascii")
    for j in range(0, len(raw), 4):
        sock.sendall(raw[j : j + 4])
        time.sleep(0.001)


def drain(sock: socket.socket, timeout: float, wait_prompt: bool = True, handle_llnub: bool = False):
    buf = bytearray()
    llbuf = bytearray()
    events = []
    replies = []
    deadline = time.time() + timeout
    while time.time() < deadline:
        r, _, _ = select.select([sock], [], [], 0.05)
        if r:
            chunk = sock.recv(4096)
            if not chunk:
                break
            buf.extend(chunk)
            if handle_llnub:
                llbuf.extend(chunk)
                for _, _, _, pay in parse_llnub_frames(llbuf):
                    seq, ptype = struct.unpack(">HH", pay[:4])
                    # The nub retransmits until ACKed; ACK (and continue) each guest seq exactly once,
                    # a duplicate ACK poisons the next transaction (TLLNub rule, VERIFIED 2026-11-30).
                    if events and events[-1][0] == seq and events[-1][1] == ptype:
                        continue
                    if seq % 2 == 0:
                        # Even seq: the nub's reply to a host command (our op 105), not a guest
                        # notification. Recorded, never ACKed.
                        replies.append((seq, ptype))
                        continue
                    events.append((seq, ptype, llnub_msg(ptype, pay)))
                    sock.setblocking(True)
                    sock.sendall(llnub_frame(seq, 0x0002))
                    if ptype == 0x0451:
                        # A PrintfMsg/DebugStr halts its task until the host continues it (op 105,
                        # W=0 = run). Without this the first LLDebugStr parks the caller for good.
                        time.sleep(0.02)
                        sock.sendall(llnub_frame(seq + 1, 105, LLNUB_CONTINUE_RUN))
                    elif ptype == 0x044d:
                        # TaskHalted: hand the exception to the task's own handler (op 105, W=1),
                        # the stress environment's default ("propagate"). Payload kept for triage.
                        exc_payloads.append((seq, pay[:96].hex()))
                        time.sleep(0.02)
                        sock.sendall(llnub_frame(seq + 1, 105, LLNUB_CONTINUE_PROPAGATE))
                    sock.setblocking(False)
            if wait_prompt and PROMPT_RE.search(buf):
                return bytes(buf), events
    return bytes(buf), events


def llnub_msg(ptype: int, pay: bytes) -> str:
    """Text of a 0x0451 PrintfMsg/DebugStr frame (Pascal string at payload +26), else ''."""
    if ptype == 0x0451 and len(pay) > 27:
        plen = pay[26]
        text = pay[27 : 27 + plen].decode("latin1", errors="replace").strip()
        if text.isprintable() and text:
            return text
        return "hex:" + pay[:64].hex()
    return ""


def run_cmd(sock: socket.socket, cmd: str, timeout: float = 5.0) -> str:
    send_str(sock, cmd + "\r")
    b, _ = drain(sock, timeout, wait_prompt=True)
    return b.decode(errors="replace")


def main() -> int:
    for p in (DINGUS, ROM, SHIM, GOLDEN_IMG, PEF_PATH):
        if not p.exists():
            print(f"Missing required file: {p}", file=sys.stderr)
            return 1

    pef_bytes = PEF_PATH.read_bytes()
    with tempfile.TemporaryDirectory(prefix="b2s_ndrv_") as tmpdir:
        work = Path(tmpdir)
        # With B2S_NDRV_IMAGE, seed nvram/pram as the stress environment does (its golden dir).
        aux_dir = (ROOT / "copland-os/build/b2s_stress_env/golden" if os.environ.get("B2S_NDRV_IMAGE")
                   else ROOT / "dingusppc_copland_b2s_fedora_x86_64")
        for aux in ("nvram.bin", "pram.bin"):
            src_aux = aux_dir / aux
            if src_aux.exists():
                shutil.copy2(src_aux, work / aux)

        scratch = work / "ndrv_1gb_f22.img"
        # B2S_NDRV_IMAGE: boot a copy of an already patched image (for example the promoted B3
        # pmg3dt golden) instead of patching the B2 tester image. The source is only read.
        ready = os.environ.get("B2S_NDRV_IMAGE")
        if ready:
            shutil.copyfile(ready, scratch)
            print(f"image: {ready}")
        else:
            apply_patches_non_destructive(
                GOLDEN_IMG,
                scratch,
                patch_f11=True,
                patch_f12=True,
                patch_f13a=True,
                patch_f13b=True,
                patch_f15a=True,
                patch_f20=True,
                patch_f21=True,
                patch_f22=True,
                patch_ram256=True,
                target="1gb",
            )
        # B2S_NDRV_USB_IMG: attach this USB-MSC medium instead of a blank 128-sector one (USB storage
        # publication test, 2026-12-08). The file is used in place, so guest writes land in it.
        usb_img = Path(os.environ["B2S_NDRV_USB_IMG"]) if os.environ.get("B2S_NDRV_USB_IMG") else work / "ndrv_usb_64k.img"
        if not os.environ.get("B2S_NDRV_USB_IMG"):
            usb_img.write_bytes(b"\x00" * (128 * 512))
        print(f"usb-msc medium: {usb_img} ({usb_img.stat().st_size // 512} sectors)")

        sock_path = work / "dingussocket"
        bmp_path = Path("/tmp/frame.bmp")
        if bmp_path.exists():
            bmp_path.unlink()
        env = os.environ.copy()
        env["SDL_VIDEODRIVER"] = "offscreen"

        proc = subprocess.Popen(
            [
                str(DINGUS), "-m", "pmg3dt", "-b", str(ROM), "-w", str(work),
                "--hdd_img2", str(scratch),
                *([] if os.environ.get("B2S_NDRV_NO_OHCI") == "1"      # bisect control: no card
                  else ["--pci_A1=OhciUsb", f"--usb_msc_img={usb_img}"]),
                "--serial_backend", "socket",
                # B2S_NDRV_RAM=128: one 128 MB bank (the B3 comparison runs' size); default 256 MB.
                *(["--rambank1_size", "128"] if os.environ.get("B2S_NDRV_RAM") == "128"
                  else ["--rambank1_size", "128", "--rambank2_size", "128"]),
                # the stress environment's monitor for B3 images (B2S_NDRV_IMAGE)
                *(["--mon_id", "HiRes12-14in"] if os.environ.get("B2S_NDRV_IMAGE") else []),
                "--setenv", "auto-boot?=false", "--setenv", "input-device=ttya",
                "--setenv", "output-device=ttya", "-r",
            ],
            cwd=str(work),
            env=env,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        s = None
        try:
            for _ in range(150):
                if sock_path.exists():
                    try:
                        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                        s.connect(str(sock_path))
                        s.setblocking(False)
                        break
                    except OSError:
                        s.close()
                        s = None
                time.sleep(0.05)
            if s is None:
                raise RuntimeError("Failed to connect to dingussocket")

            drain(s, 8.0, wait_prompt=True)
            run_cmd(s, "hex")
            # B2S_NDRV_NO_UPLOAD=1 (bisect control, implies no driver): skip the OF claim/map and upload.
            if os.environ.get("B2S_NDRV_NO_UPLOAD") != "1":
                run_cmd(s, '" /chosen" find-package drop " mmu" rot get-package-property drop decode-int nip nip constant mmu-ih')
                run_cmd(s, '600000 10000 0 " claim" mmu-ih $call-method drop')
                run_cmd(s, '600000 600000 10000 0 " map" mmu-ih $call-method')
                run_cmd(s, ": w ( addr val -- addr+4 ) over l! 4 + ;")

                padded = pef_bytes + b"\x00" * ((4 - len(pef_bytes) % 4) % 4)
                words = [struct.unpack(">I", padded[i : i + 4])[0] for i in range(0, len(padded), 4)]
                for i in range(0, len(words), 8):
                    chunk = words[i : i + 8]
                    out = run_cmd(s, f"{0x600000 + i * 4:x} " + " ".join(f"{w:x} w" for w in chunk) + " drop")
                    if "ok" not in out:
                        raise RuntimeError(f"upload failed at {0x600000 + i * 4:#x}")

            # B2S_NDRV_NO_DRIVER=1: control boot, same machine and image, no driver property.
            if os.environ.get("B2S_NDRV_NO_DRIVER") != "1" and os.environ.get("B2S_NDRV_NO_UPLOAD") != "1":
                run_cmd(s, "dev /pci/pci1045,c861")
                out_prop = run_cmd(s, f'600000 {len(pef_bytes):x} encode-bytes " driver,AAPL,MacOS,PowerPC" property')
                run_cmd(s, "device-end")
                if "ok" not in out_prop:
                    raise RuntimeError("Failed to attach driver,AAPL,MacOS,PowerPC property")
            else:
                print("control: no driver property attached")

            # B2S_NDRV_NATIVE_ROOT=1: keep the native G3 root "compatible" (images whose PSMotherboard accepts
            # AAPL,Gossamer, G3 identity option B) by leaving out the shim's LEGACY-ROOT-7200 block.
            raw_lines = SHIM.read_text().splitlines()
            if os.environ.get("B2S_NDRV_NATIVE_ROOT") == "1":
                kept, skipping = [], False
                for ln in raw_lines:
                    if "BEGIN LEGACY-ROOT-7200" in ln:
                        skipping = True
                    elif "END LEGACY-ROOT-7200" in ln:
                        skipping = False
                    elif not skipping:
                        kept.append(ln)
                raw_lines = kept
            shim_lines = [ln.strip() for ln in raw_lines if ln.strip() and not ln.strip().startswith("\\")]
            for ln in shim_lines[:-1]:
                send_str(s, ln + "\r")
                drain(s, 3.0 if ln.startswith("load ") else 0.4, wait_prompt=True)
            send_str(s, shim_lines[-1] + "\r")

            # B2S_NDRV_WAIT: seconds to watch after boot (default 25). D11E4's DFM may start 'ndrv'
            # plug-ins only after the file system is up (queueDriverForPostFileSystem).
            wait_s = float(os.environ.get("B2S_NDRV_WAIT", "25"))
            _, events = drain(s, wait_s, wait_prompt=False, handle_llnub=True)
            frame_ok = bmp_path.exists() and bmp_path.stat().st_size > 100000
            if frame_ok and os.environ.get("B2S_NDRV_FRAME_OUT"):
                shutil.copyfile(bmp_path, os.environ["B2S_NDRV_FRAME_OUT"])
            msc_node = any(e[2].startswith("B2S_Drivers USB-MSC node published") for e in events)
            for seq, ptype, msg in events:
                print(f"  llnub seq={seq} type=0x{ptype:04x}" + (f" msg={msg!r}" if msg else ""))
            for seq, hx in exc_payloads:
                print(f"  0x044d seq={seq} payload={hx}")
            # Informational: the driver's own LLDebugStr trace (0x0451, "B2S_Drivers ...") and the nub's
            # 0x03e8 frame that opens every Copland boot (also present in SURVIVED stress runs).
            faults = [e for e in events
                      if e[1] != 0x03e8 and not (e[1] == 0x0451 and e[2].startswith("B2S_Drivers"))]
            bound = any(e[2].startswith("B2S_Drivers init refNum=") for e in events)
            ohci = any(e[2].startswith("B2S_Drivers OHCI rev=") for e in events)
            ok = len(faults) == 0 and frame_ok
            print(f"[B2S_Drivers NDRV AUTO-LOAD] pmg3dt {os.environ.get('B2S_NDRV_RAM', '256')}MB: {'PASS' if ok else 'FAIL'} "
                  f"(llnub={len(events)}, faults={len(faults)}, bound={bound}, ohci_probe={ohci}, msc_node={msc_node}, "
                  f"frame_ok={frame_ok})")
            return 0 if ok else 1
        finally:
            if s is not None:
                s.close()
            proc.kill()
            proc.wait(timeout=5)


if __name__ == "__main__":
    raise SystemExit(main())
