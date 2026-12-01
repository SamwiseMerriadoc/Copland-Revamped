#!/usr/bin/env python3
"""import_programs.py — copy the owner's "68K Test Programs" onto the 7.5.5 reference disk
(build/s755_reference/s755_reference.img, HFS partition 1) under ":Test Programs:", preserving
Macintosh data/resource forks and Finder type/creator. Host side only (hfsutils); the emulator must
not be running on this image.

Source formats handled:
  * AppleDouble pairs   NAME + NAME.rsrc (magic 0x00051607): data fork + resource fork/Finder info
  * plain files          data fork only (".txt" -> TEXT/ttxt)
  * MacBinary (.bin)     passed through
  * Disk Copy 4.2 images (dImg/dCpy): copied as image files AND their contents extracted
  * raw HFS disks (.dsk): contents extracted
Installer-based packages are only staged as files (installed later inside the Mac).
"""
from __future__ import annotations

import os
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

SRC = Path(os.environ.get("S755_TEST_PROGRAMS", Path(__file__).resolve().parents[4] / "68K Test Programs"))
HERE = Path(__file__).resolve().parent
TARGET_IMG = Path(os.environ.get("TARGET_IMG", Path(os.environ.get("S755_PPC_WORK", Path(__file__).resolve().parents[3] / "build/s755_reference")) / "s755_reference.img")).resolve()   # TARGET_IMG= selects another disk (e.g. the 68K reference)
WORK = Path(tempfile.mkdtemp(prefix="s755imp_"))
ENV = dict(os.environ, HOME=str(WORK))
LOG: list[str] = []


def hfs(*args: str | bytes, check: bool = True) -> bytes:
    r = subprocess.run([a if isinstance(a, bytes) else a.encode() for a in args], env=ENV,
                       capture_output=True)
    if check and r.returncode:
        raise RuntimeError(f"{args}: {r.stderr.decode(errors='replace')}")
    return r.stdout


def crc16_xmodem(data: bytes) -> int:
    crc = 0
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def macbinary(name: bytes, ftype: bytes, creator: bytes, flags: int, data: bytes, rsrc: bytes) -> bytes:
    name = name[:63]
    h = bytearray(128)
    h[1] = len(name); h[2:2 + len(name)] = name
    h[65:69] = ftype[:4].ljust(4, b" "); h[69:73] = creator[:4].ljust(4, b" ")
    h[73] = (flags >> 8) & 0xFF
    struct.pack_into(">II", h, 83, len(data), len(rsrc))
    h[101] = flags & 0xFF
    h[122] = 129; h[123] = 129
    struct.pack_into(">H", h, 124, crc16_xmodem(bytes(h[:124])))
    pad = lambda b: b + b"\0" * ((128 - len(b) % 128) % 128)
    return bytes(h) + pad(data) + pad(rsrc)


def parse_appledouble(raw: bytes) -> tuple[bytes, bytes, bytes, int]:
    """-> (rsrc, type, creator, finder_flags)"""
    if raw[:4] != b"\x00\x05\x16\x07":
        raise ValueError("not AppleDouble")
    n = struct.unpack(">H", raw[24:26])[0]
    rsrc, finfo = b"", b"\0" * 16
    for i in range(n):
        eid, off, ln = struct.unpack(">III", raw[26 + 12 * i:38 + 12 * i])
        if eid == 2:
            rsrc = raw[off:off + ln]
        elif eid == 9:
            finfo = raw[off:off + ln]
    return rsrc, finfo[0:4], finfo[4:8], struct.unpack(">H", finfo[8:10])[0]


def mac_name(host: str) -> bytes:
    if host == "Icon ":            # custom folder icon file "Icon\r" as stored by the source tool
        return b"Icon\r"
    return host.encode("mac_roman", errors="replace")


def put(mb: bytes, dest_dir: bytes) -> None:
    p = WORK / "x.bin"
    p.write_bytes(mb)
    hfs("hcopy", "-m", str(p), dest_dir)


def ensure_dir(path: bytes) -> None:
    hfs("hmkdir", path, check=False)


def import_host_tree(src: Path, dest: bytes) -> None:
    """Copy a host directory of AppleDouble pairs / plain files into HFS folder `dest`."""
    ensure_dir(dest)
    entries = sorted(os.listdir(src))
    names = set(entries)
    for e in entries:
        p = src / e
        if p.is_dir():
            import_host_tree(p, dest + mac_name(e) + b":")
            continue
        if e.endswith(".rsrc"):
            base = e[:-5]
            raw = p.read_bytes()
            try:
                rsrc, t, c, fl = parse_appledouble(raw)
            except ValueError:
                continue
            data = (src / base).read_bytes() if base in names else b""
            put(macbinary(mac_name(base), t, c, fl, data, rsrc), dest)
            LOG.append(f"file {dest.decode('mac_roman')}{base} ({t.decode('latin1')}/{c.decode('latin1')})")
        elif e + ".rsrc" in names:
            continue                       # handled with its sidecar
        elif e.lower().endswith((".dsk", ".iso")):
            continue                       # whole disks are imported by copy_hfs_volume / attached as CDs
        else:
            data = p.read_bytes()
            if data[:1] == b"\0" and len(data) > 128 and data[65:69].isascii() and e.endswith(".bin"):
                hfs("hcopy", "-m", str(p), dest)
                LOG.append(f"macbinary {dest.decode('mac_roman')}{e}")
                continue
            t, c = (b"TEXT", b"ttxt") if e.lower().endswith((".txt", ".md5")) else (b"????", b"????")
            put(macbinary(mac_name(e), t, c, 0, data, b""), dest)
            LOG.append(f"file {dest.decode('mac_roman')}{e}")


def copy_hfs_volume(img: Path, partno: str | None, dest: bytes) -> None:
    """Copy every file of an HFS volume (raw or partitioned) into the target folder."""
    # export to MacBinary files on the host, then import them (hfsutils mounts one volume at a time)
    stage = WORK / ("vol_" + img.stem)
    if stage.exists():
        shutil.rmtree(stage)
    stage.mkdir()
    hfs("hmount", str(img), *([partno] if partno else []))
    manifest: list[tuple[bytes, bool]] = []

    def walk(d: bytes) -> None:
        for line in hfs("hls", "-a", "-1", "-F", d).split(b"\n"):
            if not line:
                continue
            is_dir = line.endswith(b":")
            nm = line[:-1] if (is_dir or line.endswith(b"*")) else line
            path = d + nm
            if is_dir:
                manifest.append((path + b":", True))
                walk(path + b":")
            else:
                if nm in (b"Desktop DB", b"Desktop DF") and d == b":":
                    continue
                out = stage / f"{len(manifest):05d}.bin"
                hfs("hcopy", "-m", path, str(out))
                manifest.append((path, False))
    walk(b":")
    hfs("humount")
    hfs("hmount", str(TARGET_IMG), "1")
    ensure_dir(dest)
    for i, (path, is_dir) in enumerate(manifest):
        rel = path[1:]
        if is_dir:
            ensure_dir(dest + rel)
        else:
            parent = dest + b":".join(rel.split(b":")[:-1])
            if not parent.endswith(b":"):
                parent += b":"
            hfs("hcopy", "-m", str(stage / f"{i:05d}.bin"), parent)
    LOG.append(f"volume {img.name} -> {dest.decode('mac_roman')} ({sum(1 for _, d in manifest if not d)} files)")


def diskcopy_to_raw(dc_data: bytes, out: Path) -> bool:
    if len(dc_data) < 84 or struct.unpack(">H", dc_data[82:84])[0] != 0x0100:
        return False
    size = struct.unpack(">I", dc_data[64:68])[0]
    out.write_bytes(dc_data[84:84 + size])
    return True


def main() -> int:
    if any(subprocess.run(["pgrep", "-x", n], capture_output=True).returncode == 0 for n in ("dingusppc", "qemu-system-m68")):
        print("note: an emulator is running, but not necessarily on this image; continuing")
    hfs("hmount", str(TARGET_IMG), "1")
    root = b":Test Programs:"
    ensure_dir(root)

    # 1. ready-to-run items (copy as-is)
    import_host_tree(SRC / "MacsBug 6.5.4a1", root + b"MacsBug 6.5.4a1:")
    import_host_tree(SRC / "TattleTech 2.84ƒ", root + b"TattleTech 2.84\xc4:")
    put_dir = WORK / "disinf"; put_dir.mkdir()
    shutil.copy(SRC / "Disinfectant371.bin", put_dir / "Disinfectant371.bin")
    import_host_tree(put_dir, root + b"Disinfectant 3.7.1:")

    # 2. installers: stage only (run inside the Mac later)
    import_host_tree(SRC / "After Dark 3.0d", root + b"After Dark 3.0d (installer):")
    import_host_tree(SRC / "hc-23-addmo-ii" / "HyperCard-2.3", root + b"HyperCard 2.3 (installer):")

    # 3. Disk Copy images: copy the image file and extract the contents
    for img, rs, label in (("ResEdit.img", "ResEdit.img.rsrc", b"ResEdit"),
                           ("SoundMaster 1.8.5.img", "SoundMaster 1.8.5.img.rsrc", b"SoundMaster 1.8.5")):
        stage = WORK / ("dc_" + label.decode()); stage.mkdir()
        shutil.copy(SRC / img, stage / img); shutil.copy(SRC / rs, stage / rs)
        import_host_tree(stage, root + label + b" (disk image):")
        raw = WORK / (label.decode() + ".raw")
        if diskcopy_to_raw((SRC / img).read_bytes(), raw):
            hfs("humount", check=False)
            copy_hfs_volume(raw, None, root + label + b":")
            hfs("hmount", str(TARGET_IMG), "1")
        else:
            LOG.append(f"WARNING {img}: not a Disk Copy 4.2 image; contents not extracted")

    # 4. raw HFS disks
    for dsk, label in ((SRC / "lemmings_1_5_2" / "Lemmings_1_5_2.dsk", b"Lemmings 1.5.2"),
                       (SRC / "Glider Pro.dsk", b"Glider PRO")):
        cp = WORK / dsk.name
        shutil.copy(dsk, cp)
        hfs("humount", check=False)
        copy_hfs_volume(cp, None, root + label + b":")
        hfs("hmount", str(TARGET_IMG), "1")
    import_host_tree(SRC / "lemmings_1_5_2", root + b"Lemmings 1.5.2:")   # about.txt etc. (the .dsk is skipped below)

    hfs("humount", check=False)
    (TARGET_IMG.parent / "import_log.txt").write_text("\n".join(LOG) + "\n")
    print("\n".join(LOG[-40:]))
    print(f"{len(LOG)} log lines; staging dir {WORK}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
