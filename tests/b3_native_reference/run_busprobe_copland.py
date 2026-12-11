#!/usr/bin/env python3
"""run_busprobe_copland.py -- run the BusErrProbe 68K application (tests/b3_native_reference/busprobe) on
Copland D11E4 Beta B3, as the Copland leg of the native-7.5.5 A/B comparison for F-24.

1. copy the B3 golden image to a scratch image in the run directory (Rule 15: never in place) and install
   BusErrProbe into ":Mac OS Folder:Startup Items:" (tools/image-analysis/hfs_install_app.sh);
2. boot with the B2-S/B3 stress environment (DingusPPC + TLLNub host), passing first-chance task exceptions
   on with op 105 W=1 exactly as run_cst.py does;
3. record LLNub messages for --seconds after the desktop, with screenshots every --shot-every seconds;
4. read "BusErrProbe Log" back from the scratch image and write busprobe_report.json.

Usage: python3 tests/b3_native_reference/run_busprobe_copland.py --machine pm7500 [--seconds 240]
Requires build/busprobe/BusErrProbe.bin (tests/b3_native_reference/busprobe/build.sh).
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path.insert(0, str(REPO / "tests/b2s_stress_env"))
import copland_stress_env as E  # noqa: E402
from copland_stress_env import CoplandStressSession, StressEnvConfig  # noqa: E402


HFS_INSTALL = REPO / "tools/image-analysis/hfs_install_app.sh"   # ADR-0009 Phase 1: sh port of hfs_install_app.py


def hfs_install(src: Path, out: Path, folder: str, files: list[Path]) -> str:
    """Copy src to out (Rule 15) and install the MacBinary files into folder; return the folder listing."""
    r = subprocess.run(["sh", str(HFS_INSTALL), "--src", str(src), "--out", str(out), "--folder", folder,
                        *(str(f) for f in files)], capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(f"hfs_install_app.sh failed ({r.returncode}): {r.stderr.strip()}")
    return r.stdout


DEFAULT_IMAGES = {
    "pm7500": REPO / "assets/disk-images/copland_b3_piedmont_256mb_pm7500.img",
    "pmg3dt": REPO / "assets/disk-images/copland_b3_piedmont_256mb_gossamer.img",
}
STARTUP_ITEMS = ":Mac OS Folder:Startup Items:"
PROBE = REPO / "build/busprobe/BusErrProbe.bin"
LOG_CANDIDATES = (":Mac OS Folder:Startup Items:BusErrProbe Log", ":BusErrProbe Log",
                  ":Mac OS Folder:BusErrProbe Log")


def log(msg: str) -> None:
    print(f"[{time.strftime('%H:%M:%S')}] {msg}", flush=True)


def read_probe_log(image: Path) -> tuple[str | None, str | None]:
    with tempfile.TemporaryDirectory() as home:
        env = dict(os.environ, HOME=home)
        subprocess.run(["hmount", str(image), "1"], env=env, check=True, capture_output=True)
        try:
            for path in LOG_CANDIDATES:
                r = subprocess.run(["hcopy", "-r", path, "-"], env=env, capture_output=True)
                if r.returncode == 0:
                    return path, r.stdout.decode("mac_roman").replace("\r", "\n")
            return None, None
        finally:
            subprocess.run(["humount"], env=env, capture_output=True)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Run BusErrProbe on Copland D11E4 Beta B3 (F-24 A/B leg)")
    ap.add_argument("--machine", choices=sorted(DEFAULT_IMAGES), default="pm7500")
    ap.add_argument("--image", type=Path)
    ap.add_argument("--ram-mb", type=int, default=128)
    ap.add_argument("--seconds", type=float, default=240.0, help="observation time after the desktop")
    ap.add_argument("--shot-every", type=float, default=20.0)
    ap.add_argument("--capture-assert-context", metavar="REGEX", default=None,
                    help="capture registers/back chain/symbols of PrintfMsg halts matching REGEX (llnub_inspect)")
    ap.add_argument("--capture-reads", default="", metavar="ADDR:LEN,...",
                    help="extra memory reads (hex) added to each assert capture, e.g. 0xa50:0x10")
    ap.add_argument("--capture-resource-chain", action="store_true",
                    help="with --capture-assert-context: walk the halted context's resource map chain")
    ap.add_argument("--post-action", choices=["none", "getinfo", "about"], default="none",
                    help="after the observation window: 'getinfo' = select Copland HD and press Command-I")
    ap.add_argument("--probe", type=Path, default=PROBE, help="MacBinary 68K application to install (default BusErrProbe)")
    ap.add_argument("--keep-source-image", action="store_true",
                    help="keep the run's busprobe_source.img (golden + probe, 256 MB); by default it is deleted at the end "
                         "(its SHA-256 goes into busprobe_report.json; it is rebuilt from the golden on every run)")
    args = ap.parse_args(argv)
    golden = (args.image or DEFAULT_IMAGES[args.machine]).resolve()
    if not golden.exists() or not args.probe.exists():
        ap.error(f"missing {golden if not golden.exists() else args.probe}")
    E.RUNTIME_OVERRIDES.clear()
    E.RUNTIME_OVERRIDES.update({"machine": args.machine, "auto_continue_llnub": True,
                                "decline_task_exceptions": True, "task_exception_reply": "propagate",
                                "keep_scratch": True, "capture_assert_context": args.capture_assert_context,
                                "capture_resource_chain": args.capture_resource_chain,
                                "capture_reads": tuple((int(a, 16), int(n, 16)) for a, n in
                                                       (x.split(":") for x in args.capture_reads.split(",") if x))})
    s = CoplandStressSession(StressEnvConfig(run_name=f"{args.probe.stem.lower()}_{args.machine}", ram_mb=args.ram_mb))
    prepared = s.run_dir / "busprobe_source.img"
    prepared.parent.mkdir(parents=True, exist_ok=True)
    hfs_install(golden, prepared, STARTUP_ITEMS, [args.probe])
    s.cfg.golden_img = prepared
    log(f"run dir {s.run_dir}; machine {args.machine}; source {golden.name}")
    messages: list[str] = []
    try:
        log(f"boot sequence sent: {s.start_and_boot_desktop()}")
        seen, t0, nshot = 0, time.time(), 0
        while time.time() - t0 < args.seconds:
            s.drain(2.0, handle_llnub=True)
            for e in s.events[seen:]:
                if e.get("type_hex") in ("0x0451", "0x044d") and not e.get("duplicate"):
                    m = e.get("msg") or e.get("type_hex")
                    messages.append(m)
                    log(f"OS  {m}")
            seen = len(s.events)
            if time.time() - t0 >= nshot * args.shot_every:
                s.snapshot(f"busprobe_t{int(time.time() - t0):03d}")
                nshot += 1
        if args.post_action in ("getinfo", "about"):   # does the Finder still load its own resources?
            if args.post_action == "getinfo":
                s.seek_click(598, 105, wait=1.0)
                s.cmd_key("i")
            else:                                       # Apple menu > About This Computer (txt# 4000 items)
                s.menu_select(20, 30)
            s.drain(10.0, handle_llnub=True)
            for e in s.events[seen:]:
                if e.get("type_hex") == "0x0451" and not e.get("duplicate"):
                    messages.append(e.get("msg") or "")
                    log(f"OS  {e.get('msg')}")
            s.snapshot("busprobe_post_getinfo")
        s.snapshot("busprobe_final")
    finally:
        s.save_report({"probe": "busprobe"})
        s.close()
    where, text = read_probe_log(s.scratch_img)
    report = {"probe": "BusErrProbe", "machine": args.machine, "golden_image": str(golden),
              "run_dir": str(s.run_dir), "nub_messages": messages, "log_path": where, "log": text}
    # run retention (2026-12-11): the probe log has been read back, so the post-run disk goes; the prepared
    # source image is rebuildable and goes too unless --keep-source-image
    report["post_run_disk"] = E.retain_disk(s.scratch_img, False)
    if prepared.exists():
        report["source_image"] = {"path": str(prepared), "sha256": E.sha256_file(prepared),
                                  "deleted": not args.keep_source_image}
        if not args.keep_source_image:
            prepared.unlink()
    (s.run_dir / "busprobe_report.json").write_text(json.dumps(report, indent=2) + "\n")
    log(f"BusErrProbe Log ({where}):\n{text}")
    log(f"report: {s.run_dir / 'busprobe_report.json'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
