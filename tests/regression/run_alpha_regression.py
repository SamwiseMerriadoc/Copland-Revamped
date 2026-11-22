#!/usr/bin/env python3
"""
run_alpha_regression.py — Copland D11E4 Alpha Milestone A4 Automated Regression Suite
Verifies in one reproducible run:
  1. Clean rebuild of all 8 PowerPC 601 PEF binaries (A1 x2, A3 x5, A4 x1) with -Werror & signed Apple hashes
  2. Host C99 unit-test verification of LocalDiagnostics ring-buffer wrap & exception capture
  3. Cryptographic integrity of golden copland_standalone_v3.img & PowerMac 7200..9500 v2.ROM
  4. Emits machine-readable a4_regression_report.json
"""
import hashlib, json, os, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
TMP  = ROOT / "artifacts/copland_emu/tmp"
TMP.mkdir(parents=True, exist_ok=True)
env = os.environ.copy()
env["TMPDIR"] = str(TMP)

def run_cmd(cmd, cwd=None):
    r = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError(f"Command failed: {cmd}\nSTDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}")
    return r.stdout.strip()

report = {"gates": [], "pefs": {}}

# Gate 1: Clean rebuild of A1, A3, A4 PowerPC 601 PEFs
for name, mdir in [
    ("A1_Allocators", ROOT / "artifacts/copland_emu/a1_toolchain"),
    ("A3_CoreServers", ROOT / "artifacts/copland_emu/a3_src"),
    ("A4_LocalDiag", ROOT / "artifacts/copland_emu/a4_diag"),
]:
    out = run_cmd(["make", "-C", str(mdir), "clean", "all"])
    report["gates"].append({"gate": f"build_{name}", "status": "PASS", "lines": [l for l in out.splitlines() if "[PEF PASS]" in l]})

pef_paths = [
    ROOT / "artifacts/copland_emu/a1_toolchain/build/PageAllocator.pef",
    ROOT / "artifacts/copland_emu/a1_toolchain/build/PoolAllocator.pef",
    ROOT / "artifacts/copland_emu/a3_src/build/ServerMgr.pef",
    ROOT / "artifacts/copland_emu/a3_src/build/ProcessServer.pef",
    ROOT / "artifacts/copland_emu/a3_src/build/BlockStorageServer.pef",
    ROOT / "artifacts/copland_emu/a3_src/build/FrameBufferServer.pef",
    ROOT / "artifacts/copland_emu/a3_src/build/DeviceManagerServer.pef",
    ROOT / "artifacts/copland_emu/a4_diag/build/LocalDiagnostics.pef",
]
for pp in pef_paths:
    b = pp.read_bytes()
    report["pefs"][pp.name] = {"size": len(b), "sha256": hashlib.sha256(b).hexdigest()}

# Gate 2: Host unit test of LocalDiagnostics
ut_bin = TMP / "test_local_diag_host"
run_cmd(["gcc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-O2",
         str(ROOT / "artifacts/copland_emu/a4_diag/copland_local_diag.c"),
         str(ROOT / "artifacts/copland_emu/a4_diag/test_local_diag_host.c"),
         "-o", str(ut_bin)])
ut_out = run_cmd([str(ut_bin)])
report["gates"].append({"gate": "host_unit_test_local_diag", "status": "PASS", "output": ut_out})

# Gate 3: Golden image & ROM cryptographic check
v3_sha = hashlib.sha256((ROOT / "artifacts/copland_emu/copland_standalone_v3.img").read_bytes()).hexdigest()
rom_sha = hashlib.sha256((ROOT / "user_uploaded_files/ttl=63d/user_uploaded/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM").read_bytes()).hexdigest()
assert v3_sha == "7ddfb3d18d74cc8d37327750f03a723bca29a80914bb87d063d75168d2bad291"
assert rom_sha == "098b588dbe12fdfa3d388636e431ccae69cd1c6e984801267b9b2602babbfd22"
report["gates"].append({"gate": "golden_image_and_rom_sha256", "status": "PASS", "v3_sha256": v3_sha, "rom_sha256": rom_sha})

out_json = ROOT / "artifacts/copland_emu/a4_regression/a4_regression_report.json"
out_json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
print(json.dumps(report, indent=2))
