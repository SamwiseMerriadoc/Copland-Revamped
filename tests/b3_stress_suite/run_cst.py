#!/usr/bin/env python3
"""
run_cst.py — host driver for the Copland Stress Suite (CST, Beta B3 "Piedmont").

One reproducible run =
  1. build the in-guest runner (C99/PPC -> PEF -> CFM app; tests/b3_stress_suite/build_guest.sh),
  2. copy the golden image to a scratch image in the run directory (Rule 15: never in place) and
     install "CST Runner" (+ an optional "CST Plan") into ":Mac OS Folder:Startup Items:",
  3. boot DingusPPC; at the Open Firmware "0 >" prompt run the firmware layer (CST-01, CST-02,
     IEEE 1275 Forth from firmware/cst_firmware.fs), then boot Copland D11E4 (pm7100: no Open
     Firmware in ROM, so the image boots unattended and CST-01/02 are reported not applicable),
  4. stream every "[CST]" line from the guest (LLDebugStr -> TLLNub 0x0451) until "SUITE END",
  5. classify Low-Level Nub traffic (Rule 14): CST telemetry, expected task halts inside the
     guest's EXPECT windows, and anything else (unexpected exceptions),
  6. read the guest-written "CST Results" file back from the scratch image as a cross-check,
  7. write cst_report.json and print a verdict. Run retention: cst_source.img is deleted (--keep-source-image),
     and the post-run disk is deleted on PASS and kept compressed as scratch.img.zst otherwise (--keep-disk).

The microkernel reports every first-chance task exception to the LL nub (0x044d TaskHalted); the
harness hands it to the test's own exception handler (decline_task_exceptions). Since the F-23
harness work (2026-11-30) it does this the way Power Mac Debugger does, ACK + op 105 Continue with
W=1 ("Propagate Exception"); --task-exception-reply decline selects the legacy type-0 reply.
See documentation/testing/CST_Suite_Specification.md.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path.insert(0, str(REPO / "tests/b2s_stress_env"))
sys.path.insert(0, str(REPO / "tools/packaging"))
import copland_stress_env as E  # noqa: E402
from copland_stress_env import CoplandStressSession, StressEnvConfig  # noqa: E402
import make_cfm_app  # noqa: E402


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
    # Local 7100 variant of the pm7500 golden (7100 image builder; see CST_Suite_Specification.md, "Machines").
    "pm7100": REPO / "assets/disk-images/copland_b3_piedmont_256mb_pm7100.img",
    # Machine-model work (2026-12-07): the other PDM boards boot the 7100 image, the other
    # Open Firmware 1.0.5 machines the pm7500 image.
    "pm6100": REPO / "assets/disk-images/copland_b3_piedmont_256mb_pm7100.img",
    "pm8100": REPO / "assets/disk-images/copland_b3_piedmont_256mb_pm7100.img",
    "pm7200": REPO / "assets/disk-images/copland_b3_piedmont_256mb_pm7500.img",
    "pm8500": REPO / "assets/disk-images/copland_b3_piedmont_256mb_pm7500.img",
    "pm9500": REPO / "assets/disk-images/copland_b3_piedmont_256mb_pm7500.img",
}
# CST-01/02 run in Open Firmware at the "0 >" prompt. The 7100's PDM ROM has no Open Firmware (the
# Mac OS Loader's embedded OF 2.0 runs later, with its own console on serial port B), so on these
# machines both are reported as not applicable and are not expected.
FIRMWARE_NOT_APPLICABLE = {
    "pm7100": "no Open Firmware in the PDM ROM; the ROM boots the disk directly",
    "pm6100": "no Open Firmware in the PDM ROM; the ROM boots the disk directly",
    "pm8100": "no Open Firmware in the PDM ROM; the ROM boots the disk directly",
}
STARTUP_ITEMS = ":Mac OS Folder:Startup Items:"
RESULT_RE = re.compile(r"^\[CST\] (CST-\d\d) RESULT (PASS|FAIL|SKIP)\b(.*)$")
ANSI_INSERT = re.compile(rb"\x1b\[\d*@(.)", re.S)
ANSI_OTHER = re.compile(rb"\x1b\[[0-9;]*[A-Za-z]")


def log(msg: str) -> None:
    print(f"[{time.strftime('%H:%M:%S')}] {msg}", flush=True)


def clean_of_text(raw: bytes) -> str:
    raw = ANSI_INSERT.sub(rb"\1", raw)
    return ANSI_OTHER.sub(b"", raw).decode("latin1").replace("\r", "")


def forth_lines(ram_bytes: int) -> list[str]:
    src = (HERE / "firmware/cst_firmware.fs").read_text(encoding="ascii")
    lines = [f"decimal {ram_bytes} value cst-ram"]
    for ln in src.splitlines():
        s = ln.strip()
        if not s or s.startswith("\\"):
            continue
        lines.append(re.sub(r"\s\\\s.*$", "", ln).rstrip())
    return lines


class FirmwarePhase:
    """pre_boot_hook: defines the Forth suite, runs cst01/cst02, records the transcript."""

    def __init__(self, ram_mb: int, enabled: bool):
        self.ram_mb, self.enabled = ram_mb, enabled
        self.transcript = ""
        self.lines: list[str] = []

    def __call__(self, s: CoplandStressSession) -> None:
        if not self.enabled:
            return
        raw = bytearray()
        for ln in forth_lines(self.ram_mb * 1024 * 1024):
            s.send_bytes((ln + "\r").encode("ascii"), 0.003)
            raw += s.drain(0.5, stop_pat=b"> ", handle_llnub=False)
        for word in ("cst01", "cst02"):
            s.send_bytes((word + "\r").encode("ascii"), 0.003)
            chunk = s.drain(180.0, stop_pat=b"RESULT", handle_llnub=False)
            chunk += s.drain(2.0, stop_pat=b"0 > ", handle_llnub=False)
            raw += chunk
            for line in clean_of_text(chunk).splitlines():
                if line.startswith("[CST]"):
                    log(f"OF  {line}")
        # Restore Open Firmware's default number base: the Gossamer shim (and any boot words sent
        # after this hook) are written in hex, and the CST Forth runs in decimal. Leaving decimal
        # here produced a garbage device tree and a white-screen boot on pmg3dt (run 20261130_132222).
        s.send_bytes(b"hex\r", 0.003)
        raw += s.drain(0.5, stop_pat=b"0 > ", handle_llnub=False)
        self.transcript = clean_of_text(bytes(raw))
        self.lines = [ln.rstrip() for ln in self.transcript.splitlines() if ln.startswith("[CST]")]
        if "CATCH" in self.transcript:
            log("OF  firmware reported a CATCH (see report transcript)")
        s.drain(0.5, handle_llnub=False)


def build_guest() -> None:
    log("building guest runner (tests/b3_stress_suite/build_guest.sh)")
    subprocess.run(["bash", str(HERE / "build_guest.sh")], check=True)


HELPER_BIN = REPO / "build/cst68k/CSTFaultHelper.bin"
ALERT_REFS = {"stop_icon": HERE / "reference/cst15_alert_stop_icon.png",
              "type1_line": HERE / "reference/cst15_alert_type1_line.png"}
ALERT_MARKER = "[CST] CST-15 ALERT-CHECK"
OK_FROM_ICON = (311, 69)   # centre of the alert's OK button relative to the stop icon crop's top-left
ALERT_DISMISS_TRIES = 3


def build_helper() -> None:
    """CST-15 (ii) helper app (68K). Needs the m68k-binutils podman image; skipped when already built."""
    src = HERE / "guest68k"
    newest = max(f.stat().st_mtime for f in src.iterdir())
    if not HELPER_BIN.exists() or HELPER_BIN.stat().st_mtime < newest:
        log("building CST-15 68K helper (tests/b3_stress_suite/guest68k/build.sh)")
        subprocess.run(["bash", str(src / "build.sh")], check=True)


DEFAULT_RUNNER = REPO / "build/cst/CSTRunner.bin"


def prepare_image(golden: Path, out: Path, plan: list[int] | None, runner: Path | None = None) -> None:
    """Copy the golden to OUT and install the in-guest runner (MacBinary; hfsutils takes the name on the
    disk from its header, "CST Runner", not from the host file name), the plan and the helper."""
    out.parent.mkdir(parents=True, exist_ok=True)
    files = [runner or DEFAULT_RUNNER]
    if plan:
        text = (" ".join(str(n) for n in plan) + "\r").encode("ascii")
        plan_bin = out.parent / "CST_Plan.bin"
        plan_bin.write_bytes(make_cfm_app.macbinary2("CST Plan", b"TEXT", b"CSTS", text, b""))
        files.append(plan_bin)
    if not plan or 15 in plan:   # CST-15 (ii): the Finder launches the helper as a startup item
        files.append(HELPER_BIN)
    hfs_install(golden, out, STARTUP_ITEMS, files)


def _find_template(frame, tmpl) -> tuple[int, int] | None:
    """Exact match of a binarized (dark < 128) template anywhere in a binarized frame (screen depth-agnostic).
    Candidates are filtered pixel by pixel, so the search stays fast."""
    import numpy as np

    f = np.asarray(frame.convert("L")) < 128
    t = np.asarray(tmpl.convert("L")) < 128
    th, tw = t.shape
    oy, ox = np.mgrid[0 : f.shape[0] - th + 1, 0 : f.shape[1] - tw + 1]
    oy, ox = oy.ravel(), ox.ravel()
    for ty, tx in sorted(np.ndindex(th, tw), key=lambda p: not t[p]):   # dark template pixels first
        keep = f[oy + ty, ox + tx] == t[ty, tx]
        oy, ox = oy[keep], ox[keep]
        if not len(oy):
            return None
    return int(ox[0]), int(oy[0])


def check_cst15_alert(s: CoplandStressSession) -> dict:
    """CST-15 (ii) host check: the Finder's "unexpectedly quit ... error of type 1" alert is on screen;
    then dismiss it with its OK button and confirm it is gone (the Finder still responds)."""
    from PIL import Image

    refs = {k: Image.open(p) for k, p in ALERT_REFS.items()}
    out: dict = {"refs": {k: str(p.relative_to(REPO)) for k, p in ALERT_REFS.items()}}
    found: dict = {}
    for i in range(6):
        shot = s.snapshot(f"cst15_alert_{i}")
        frame = Image.open(shot).convert("RGB")
        found = {k: _find_template(frame, r) for k, r in refs.items()}
        out["snapshot"] = shot.name
        if all(found.values()):
            break
        time.sleep(2.0)
    out["found"] = found
    out["alert_shown"] = all(found.values())
    out["dismissed"] = False
    out["dismiss_tries"] = 0
    if found.get("stop_icon"):
        ix, iy = found["stop_icon"]
        for attempt in range(1, ALERT_DISMISS_TRIES + 1):   # a busy host can make one click miss
            s.seek_click(ix + OK_FROM_ICON[0], iy + OK_FROM_ICON[1], wait=2.0)
            after = s.snapshot("cst15_alert_dismissed" + (f"_{attempt}" if attempt > 1 else ""))
            out["dismiss_tries"] = attempt
            out["snapshot_after"] = after.name
            out["dismissed"] = _find_template(Image.open(after).convert("RGB"), refs["stop_icon"]) is None
            if out["dismissed"]:
                break
    out["verdict"] = "PASS" if out["alert_shown"] and out["dismissed"] else "FAIL"
    log(f"CST-15 alert check: shown={out['alert_shown']} {found} dismissed={out['dismissed']} "
        f"tries={out['dismiss_tries']} -> {out['verdict']}")
    return out


def read_results_file(image: Path) -> str | None:
    with tempfile.TemporaryDirectory() as home:
        env = dict(os.environ, HOME=home)
        try:
            subprocess.run(["hmount", str(image), "1"], env=env, check=True, capture_output=True)
            out = subprocess.run(["hcopy", "-t", STARTUP_ITEMS + "CST Results", "-"], env=env,
                                 capture_output=True, check=True).stdout
            return out.decode("mac_roman")
        except subprocess.CalledProcessError:
            return None
        finally:
            subprocess.run(["humount"], env=env, capture_output=True)


SESSION_CLASSIFIER_NOTE = (
    "B2-S session fault classifier (copland_stress_env). It does not know the CST's EXPECT windows, so "
    "the suite's deliberate exceptions count as faults here. The CST verdict (cst_report.json) is the "
    "verdict of this run.")


def reconcile_session_report(run_dir: Path, cst_verdict: str) -> bool:
    """Make the session's result.json carry the CST verdict, so a CST run directory never holds two
    different verdicts (review 2026-12-10: PASS in cst_report.json, FATAL_EXCEPTION in result.json).
    The B2-S classifier's own result is kept as session_classifier_verdict."""
    path = run_dir / "result.json"
    if not path.exists():
        return False
    data = json.loads(path.read_text(encoding="utf-8"))
    if data.get("verdict_source") != "cst_report.json":
        data["session_classifier_verdict"] = data.get("verdict")
        data["session_classifier_note"] = SESSION_CLASSIFIER_NOTE
    data["verdict"] = cst_verdict
    data["verdict_source"] = "cst_report.json"
    with path.open("w", encoding="utf-8") as fh:
        json.dump(data, fh, indent=2)   # streamed: a run with many faults makes a large file
    return True


def classify(events: list[dict]) -> dict:
    """Rule 14: separate CST telemetry, expected halts and unexpected nub traffic."""
    telemetry, expected, unexpected, other = [], [], [], []
    in_expect = None
    halts = declined = 0
    for e in events:
        t = e.get("type_hex")
        if t == "0x044d":
            if not e.get("duplicate"):
                halts += 1
                declined += bool(e.get("declined_to_task_handler"))
            continue
        if t != "0x0451" or e.get("duplicate"):
            continue
        msg = e.get("msg") or ""
        if msg.startswith("[CST]"):
            telemetry.append(msg)
            m = re.match(r"\[CST\] EXPECT (\S+) task='(\w{4})'", msg)
            if m:
                in_expect = m.group(2)
            elif msg.startswith("[CST] EXPECT-END"):
                in_expect = None
        elif msg.startswith(("Unhandled task exception", "Unhandled non-task exception")):
            if in_expect and f"task '{in_expect}'" in msg:
                expected.append(msg)
            else:
                unexpected.append(msg)
        else:
            other.append(msg)
    return {"telemetry": telemetry, "expected_unhandled": expected, "unexpected": unexpected,
            "other_nub_messages": other, "task_halts_reported": halts, "task_halts_declined": declined}


def follow_suite(s: CoplandStressSession, timeout: float) -> tuple[bool, dict | None]:
    """Log the guest's lines until SUITE END or the timeout; return (suite_end, CST-15 alert check or None).

    The alert check drains the line and so appends to s.events while they are being walked. The walk goes by
    index, so every event is looked at exactly once, also those that arrive during the check."""
    suite_end = False
    alert_check: dict | None = None
    seen = 0
    t0 = time.time()
    while not suite_end and time.time() - t0 < timeout:
        s.drain(2.0, handle_llnub=True)
        while seen < len(s.events):
            e = s.events[seen]
            seen += 1
            if e.get("type_hex") == "0x0451" and not e.get("duplicate"):
                log(f"OS  {e.get('msg')}")
                if (e.get("msg") or "").startswith(ALERT_MARKER) and alert_check is None:
                    alert_check = check_cst15_alert(s)
                if (e.get("msg") or "").startswith("[CST] SUITE END"):
                    suite_end = True
    if suite_end:
        s.drain(3.0, handle_llnub=True)
    return suite_end, alert_check


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Run the Copland Stress Suite (CST-01..CST-15)")
    ap.add_argument("--machine", choices=sorted(DEFAULT_IMAGES), default="pm7500")
    ap.add_argument("--model", choices=sorted(E.MODEL_PROFILES), default=None,
                    help="named Power Macintosh model: sets --machine, --cpu and --cpu-mhz from MODEL_PROFILES")
    ap.add_argument("--image", type=Path, help="golden source image (default: B3 Piedmont image for the machine)")
    ap.add_argument("--ram-mb", type=int, default=128)
    ap.add_argument("--cpu-mhz", type=float, default=None,
                    help="emulated CPU clock (DingusPPC --cpu-mhz; default: DingusPPC's own timing)")
    ap.add_argument("--cpu", default=None, help="DingusPPC --cpu for Open Firmware machines (601/604/604e/750)")
    ap.add_argument("--rom", type=Path, default=None, help="BootROM file (default: the machine's usual ROM)")
    ap.add_argument("--only", type=int, nargs="*", help="in-guest test numbers to run (3..15); writes a CST Plan")
    ap.add_argument("--no-firmware", action="store_true", help="skip CST-01/02 (Open Firmware layer)")
    ap.add_argument("--no-build", action="store_true", help="use the existing build/cst/CSTRunner.bin")
    ap.add_argument("--runner", type=Path, default=None, metavar="PATH",
                    help="in-guest runner (MacBinary from mkcfmapp) to install on the test disk instead of "
                         "build/cst/CSTRunner.bin (WS-R uses this); implies --no-build; its SHA-256 goes in the report")
    ap.add_argument("--keep-source-image", action="store_true",
                    help="keep the run's cst_source.img (golden + CST runner, 256 MB); by default it is deleted at the "
                         "end, its SHA-256 being in the provenance block (image_sha256) and it being rebuildable")
    ap.add_argument("--keep-disk", choices=("failed", "all", "none"), default="failed",
                    help="keep the post-run disk (scratch.img, compressed to scratch.img.zst): 'failed' (default) only "
                         "when the verdict is not PASS; the report's post_run_disk records what was done")
    ap.add_argument("--timeout", type=float, default=1200.0, help="seconds to wait for SUITE END after boot")
    ap.add_argument("--capture-halts-after", metavar="REGEX", default=None,
                    help="after a guest message matching REGEX, capture registers/back chain/symbols of the "
                         "next 6 TaskHalted (0x044d) halts before propagating them (F-24 dissection)")
    ap.add_argument("--capture-reads", default="", metavar="ADDR:LEN,...",
                    help="extra memory reads (hex) added to each capture, e.g. 0x0:0x40,0xa0000:0x20")
    ap.add_argument("--task-exception-reply", choices=["propagate", "decline"], default="propagate",
                    help="how first-chance task exceptions are passed to the test's handler (see module doc)")
    args = ap.parse_args(argv)
    if args.model:
        args.machine, model_cpu, model_mhz, _, _ = E.MODEL_PROFILES[args.model]
        args.cpu = args.cpu or model_cpu
        args.cpu_mhz = args.cpu_mhz or model_mhz

    golden = (args.image or DEFAULT_IMAGES[args.machine]).resolve()
    if not golden.exists():
        ap.error(f"golden image not found: {golden}")
    runner = None
    if args.runner is not None:
        runner = args.runner.resolve()
        if not runner.is_file():
            ap.error(f"--runner file not found: {runner}")
        args.no_build = True
    if not args.no_build:
        build_guest()
    if not args.only or 15 in args.only:
        build_helper()
    no_fw_reason = FIRMWARE_NOT_APPLICABLE.get(args.machine)
    skip_firmware = args.no_firmware or no_fw_reason is not None
    fw = FirmwarePhase(args.ram_mb, not skip_firmware)
    E.RUNTIME_OVERRIDES.clear()
    E.RUNTIME_OVERRIDES.update({"machine": args.machine, "auto_continue_llnub": True,
                                "decline_task_exceptions": True, "task_exception_reply": args.task_exception_reply,
                                "capture_halts_after": args.capture_halts_after,
                                "capture_reads": tuple((int(a, 16), int(n, 16)) for a, n in
                                                       (x.split(":") for x in args.capture_reads.split(",") if x)),
                                "keep_scratch": True, "pre_boot_hook": fw,
                                **({"cpu_mhz": args.cpu_mhz} if args.cpu_mhz else {}),
                                **({"cpu": args.cpu} if args.cpu else {}),
                                **({"rom_path": args.rom.resolve()} if args.rom else {})})
    tag = "all" if not args.only else "only_" + "_".join(str(n) for n in args.only)
    s = CoplandStressSession(StressEnvConfig(run_name=f"cst_{args.machine}_{tag}", ram_mb=args.ram_mb))
    prepared = s.run_dir / "cst_source.img"
    source_sha256 = E.sha256_file(golden)
    log(f"source image sha256 {source_sha256}")
    runner_sha256 = E.sha256_file(runner) if runner else None
    if runner:
        log(f"runner {runner} sha256 {runner_sha256}")
    prepare_image(golden, prepared, args.only, runner)
    s.cfg.golden_img = prepared
    log(f"run dir {s.run_dir}")
    log(f"machine {args.machine}, {args.ram_mb} MiB, source {golden.name} -> {prepared.name}")
    report: dict = {"suite": "CST", "standard": "B3 Piedmont 15-test suite", "machine": args.machine,
                    "model": args.model,
                    "ram_mb": args.ram_mb, "golden_image": str(golden), "plan": args.only, "run_dir": str(s.run_dir),
                    "task_exception_reply": args.task_exception_reply}
    if no_fw_reason:
        report["not_applicable"] = {"CST-01": no_fw_reason, "CST-02": no_fw_reason}
    if args.cpu_mhz:
        report["cpu_mhz"] = args.cpu_mhz
    if args.machine in E.PDM_MACHINES:
        report["ram_note"] = f"{args.ram_mb} MB in SIMMs + 8 MB on the board"
    suite_end = False
    alert_check: dict | None = None
    try:
        booted = s.start_and_boot_desktop()
        log(f"boot sequence sent: {booted}")
        suite_end, alert_check = follow_suite(s, args.timeout)
        s.snapshot("cst_final")
    finally:
        s.save_report({"probe": "cst"})
        s.close()
    # provenance.image is the prepared copy (CST Runner installed); source_image is the image under test.
    report["provenance"] = {**s.provenance, "source_image": str(golden), "source_image_sha256": source_sha256,
                              **({"runner": str(runner), "runner_sha256": runner_sha256} if runner else {})}
    report["firmware_lines"] = fw.lines
    report["firmware_transcript"] = fw.transcript
    cls = classify(s.events)
    report.update(cls)
    report["events_stored_compactly"] = sum(1 for e in s.events if e.get("compact"))   # see result.json
    results = {}
    for line in fw.lines + cls["telemetry"]:
        m = RESULT_RE.match(line)
        if m:
            results[m.group(1)] = {"verdict": m.group(2), "detail": m.group(3).strip()}
    # revised CST-15 (2026-12-01): part (ii) is completed by the host alert check.
    # A CST-15 that was not in the plan (--only) is SKIP and stays SKIP.
    if "CST-15" in results and results["CST-15"]["verdict"] != "SKIP":
        report["cst15_alert_check"] = alert_check
        if not alert_check or alert_check["verdict"] != "PASS":
            results["CST-15"]["verdict"] = "FAIL"
            results["CST-15"]["detail"] += " [host alert check: " + (alert_check["verdict"] if alert_check
                                                                     else "marker not seen") + "]"
    report["results"] = dict(sorted(results.items()))
    report["suite_end_seen"] = suite_end
    report["results_file"] = read_results_file(s.scratch_img)
    expected_ids = ([] if skip_firmware else ["CST-01", "CST-02"]) + [f"CST-{n:02d}" for n in range(3, 16)
                                                                         if not args.only or n in args.only]
    missing = [i for i in expected_ids if i not in results]
    failed = [i for i, r in results.items() if r["verdict"] == "FAIL"]
    ok = suite_end and not missing and not failed and not cls["unexpected"]
    report["verdict"] = "PASS" if ok else "FAIL"
    report["missing"], report["failed"] = missing, failed
    # post-run disk retention (2026-12-11): a failing run keeps its disk, compressed; a passing one deletes it
    keep = args.keep_disk == "all" or (args.keep_disk == "failed" and report["verdict"] != "PASS")
    report["post_run_disk"] = E.retain_disk(s.scratch_img, keep)
    out = s.run_dir / "cst_report.json"
    out.write_text(json.dumps(report, indent=2) + "\n")
    reconcile_session_report(s.run_dir, report["verdict"])
    if not args.keep_source_image and prepared.exists():     # run retention (senior review 2026-12-10)
        prepared.unlink()
        log(f"deleted {prepared.name} (--keep-source-image keeps it)")
    log("------------------------------------------------------------------")
    for i, why in report.get("not_applicable", {}).items():
        log(f"{i} N/A ({why})")
    for i, r in report["results"].items():
        log(f"{i} {r['verdict']} {r['detail']}")
    log(f"task halts reported to LL nub: {cls['task_halts_reported']} (passed to task handler "
        f"[{args.task_exception_reply}] {cls['task_halts_declined']}); "
        f"expected unhandled: {len(cls['expected_unhandled'])}; UNEXPECTED: {len(cls['unexpected'])}")
    for m in cls["unexpected"][:10]:
        log(f"  UNEXPECTED: {m}")
    log(f"missing: {missing or 'none'}; failed: {failed or 'none'}; results file read back: "
        f"{'yes' if report['results_file'] else 'no'}")
    log(f"VERDICT {report['verdict']}  report: {out}")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
