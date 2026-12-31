"""machines.py — one driving interface for the three B3 comparison machines (plan B3-NATIVE-CMP-01 §2).

  Ref68K   QEMU q800 (Quadra 800, MC68040), System 7.5.5      tools/s755-reference/m68k/*
  RefPPC   DingusPPC pm7500, System 7.5.5                     tools/s755-reference/ppc/*
  Copland  DingusPPC pm7500 / pmg3dt / pm7100 and the B4 model boards, Copland D11E4\n                                                             tests/b2s_stress_env/copland_stress_env.py

Every machine offers the same verbs, so a scenario recipe is written once:
  boot(), shutdown(), open_path([...]), key("cmd+q"), text("..."), click(x, y), drag(x1, y1, x2, y2),
  wiggle(), settle(max_s, polls), wait(s), shot(name) -> Path, events() (Copland LLNub telemetry; [] elsewhere).

Paths use placeholders: "<HD>" = boot volume, "<SYS>" = System Folder / Mac OS Folder.
Key names: cmd+<k>, cmd+opt+<k>, ret, esc, tab, period, space, digits and letters.
The reference machines share Xvfb :45 with Copland: run one machine at a time (outside a slot).
Inside an emu_slot.sh slot (AGENTS.md rule 10) Copland machines use the slot's display and may run in parallel;
the 7.5.5 reference machines stay exclusive.
"""
from __future__ import annotations

import hashlib
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "tools/s755-reference"
sys.path.insert(0, str(REPO / "tests/b2s_stress_env"))


def _run(*cmd: str | Path, env: dict | None = None, timeout: float = 600) -> str:
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, env=env, timeout=timeout)
    return r.stdout + r.stderr


def _ensure_display() -> None:
    """The reference machines draw on the shared Xvfb :45, which does not survive a host reboot (the Copland
    harness starts its own and stops it). Start it if it is missing."""
    import copland_stress_env as E
    E.ensure_xvfb(":45")
    # A running but unresponsive Xvfb (seen 2026-12-02 after runners were killed) makes every emulator hang in
    # XOpenDisplay: restart it if it does not answer.
    if subprocess.run(["xdpyinfo", "-display", ":45"], capture_output=True, timeout=10).returncode != 0:
        for pid in E._xvfb_pids(":45"):      # only the :45 server (never another slot's display)
            subprocess.run(["kill", str(pid)], capture_output=True)
        time.sleep(2)
        for f in ("/tmp/.X45-lock", "/tmp/.X11-unix/X45"):
            Path(f).unlink(missing_ok=True)
        E.ensure_xvfb(":45")


def _in_slot() -> bool:
    """True inside an emulator slot (tools/scripts/emu_slot.sh sets COPLAND_EMU_SLOT): the slot tool already
    admitted this emulator (AGENTS.md rule 10), so the Copland machines skip the exclusive check."""
    return bool(os.environ.get("COPLAND_EMU_SLOT", "").strip())


def _emulator_running(wait: float = 30.0) -> bool:
    """True if an emulator is still running after `wait` seconds (a previous session may still be exiting)."""
    deadline = time.time() + wait
    while True:
        if not any(subprocess.run(["pgrep", "-x", p], capture_output=True).returncode == 0
                   for p in ("dingusppc", "qemu-system-m68")):
            return False
        if time.time() >= deadline:
            return True
        time.sleep(1.0)


ASSETS = REPO / "build/compare/assets"


def asset(name: str) -> Path:
    """MacBinary assets installed before a boot: 'busprobe' (BusErrProbe), 'launchprobe' (LaunchProbe), 'gestaltprobe' (GestaltProbe), 'system755' (the PPC reference's
    System 7.5.5 System file, extracted once from s755_reference_programs_v1.img)."""
    if name == "busprobe":
        return REPO / "build/busprobe/BusErrProbe.bin"
    if name == "launchprobe":                       # tests/b3_native_reference/launchprobe/build.sh
        return REPO / "build/launchprobe/LaunchProbe.bin"
    if name == "gestaltprobe":                      # tests/b3_native_reference/gestaltprobe/build.sh
        return REPO / "build/gestaltprobe/GestaltProbe.bin"
    if name == "truncprobe":                        # GestaltProbe with _SetEOF(0) before each log rewrite (scratch build)
        return REPO / "build/truncprobe/TruncProbe.bin"
    if name == "system755":
        out = ASSETS / "System_755.bin"
        if not out.exists():
            ASSETS.mkdir(parents=True, exist_ok=True)
            src = ASSETS / f"_ppcref_copy_{os.getpid()}.img"      # per process: parallel slots (rule 10)
            subprocess.run(["cp", "--reflink=auto", str(RefPPC.WORK / "s755_reference_programs_v1.img"), str(src)],
                           check=True)
            with HFSImage(src) as h:
                h("hcopy", "-m", ":System Folder:System", out.with_name(f"System_755.{os.getpid()}.tmp"))
            os.replace(out.with_name(f"System_755.{os.getpid()}.tmp"), out)   # atomic: no half-written asset seen by another slot
            src.unlink()
        return out
    raise ValueError(name)


def _check_targets(*points: tuple[int, int]) -> None:
    """ValueError for a click or drag target off the screen, before anything reaches a machine."""
    from copland_stress_env import check_pointer_target
    for x, y in points:
        check_pointer_target(x, y)


class HFSImage:
    """hfsutils session on partition 1 of an image (never use it on a golden or reference master)."""

    def __init__(self, img: Path) -> None:
        import tempfile
        self.img = img
        self.env = dict(os.environ, HOME=tempfile.mkdtemp(prefix="cmphfs_"))

    def __call__(self, *args: str | bytes | Path, check: bool = True) -> bytes:
        a = [x if isinstance(x, bytes) else str(x).encode("mac_roman") for x in args]
        r = subprocess.run(a, env=self.env, capture_output=True)
        if check and r.returncode:
            raise RuntimeError(f"{args}: {r.stderr.decode(errors='replace')}")
        return r.stdout

    def __enter__(self) -> "HFSImage":
        self("hmount", self.img, "1")
        return self

    def __exit__(self, *exc) -> None:
        self("humount", check=False)

    def install(self, macbinary: Path, folder: str, new_name: str | None = None) -> None:
        parts = folder.strip(":").split(":")
        for i in range(1, len(parts) + 1):
            self("hmkdir", ":" + ":".join(parts[:i]), check=False)
        before = set(self("hls", "-a", "-1", folder).split(b"\n"))
        self("hcopy", "-m", macbinary, folder)
        if new_name:
            added = [n for n in self("hls", "-a", "-1", folder).split(b"\n") if n and n not in before]
            if added:
                self("hrename", folder.encode("mac_roman") + added[0], folder + new_name)

    def find(self, name: str) -> list[bytes]:
        """All paths whose last component is `name` (recursive listing)."""
        hits: list[bytes] = []
        want = name.encode("mac_roman")

        def walk(d: bytes) -> None:
            for line in self("hls", "-a", "-1", "-F", d, check=False).split(b"\n"):
                if not line:
                    continue
                isdir = line.endswith(b":")
                nm = line[:-1] if (isdir or line.endswith(b"*")) else line
                if isdir:
                    walk(d + nm + b":")
                elif nm == want:
                    hits.append(d + nm)
        walk(b":")
        return hits


def extract_files(img: Path, paths: list[str], dest: Path, markers: tuple[bytes, ...] = ()) -> list[dict]:
    """Read files back from a (copy of a) disk image: MacBinary to dest/, plus type/creator, sizes, data-fork
    SHA-256 and which marker strings appear in either fork. A path ':*:NAME' searches the whole volume."""
    dest.mkdir(parents=True, exist_ok=True)
    copy = dest / "_extract_copy.img"
    subprocess.run(["cp", "--reflink=auto", str(img), str(copy)], check=True)
    out: list[dict] = []
    try:
        with HFSImage(copy) as h:
            for p in paths:
                cands = h.find(p.rsplit(":", 1)[-1]) if p.startswith(":*:") else [p.encode("mac_roman")]
                for c in cands:
                    info = h("hls", "-l", "-d", c, check=False).decode("mac_roman", errors="replace").split()
                    if not info:
                        continue
                    fn = dest / (c.decode("mac_roman").strip(":").replace(":", "__") + ".bin")
                    h("hcopy", "-m", c, fn)
                    mb = fn.read_bytes()
                    dl, rl = int.from_bytes(mb[83:87], "big"), int.from_bytes(mb[87:91], "big")
                    data = mb[128:128 + dl]
                    rs = 128 + ((dl + 127) // 128) * 128
                    rsrc = mb[rs:rs + rl]
                    out.append({"path": c.decode("mac_roman"), "type_creator": info[1] if len(info) > 1 else "?",
                                "data_len": dl, "rsrc_len": rl, "data_sha256": hashlib.sha256(data).hexdigest(),
                                "markers": {m.decode(): (m in data or m in rsrc) for m in markers},
                                "macbinary": str(fn)})
    finally:
        copy.unlink(missing_ok=True)
    return out


class Machine:
    name = "?"
    hd = "Macintosh HD"          # Finder type-select text for the boot volume
    sysfolder = "System Folder"

    def __init__(self, run_dir: Path) -> None:
        self.run_dir = run_dir
        self.shots = run_dir / "screenshots"
        self.shots.mkdir(parents=True, exist_ok=True)
        self.log: list[dict] = []
        self.installs: list[tuple[str, str, str | None]] = []   # (asset name, mac folder, new name) before boot

    def _install_into(self, img: Path) -> None:
        if not self.installs:
            return
        with HFSImage(img) as h:
            for a, folder, new_name in self.installs:
                h.install(asset(a), folder, new_name)
        self.note(step="install", items=[f"{a} -> {f}{n or ''}" for a, f, n in self.installs])

    # helpers shared by the reference machines
    def note(self, **kv) -> None:
        kv["t"] = round(time.time(), 1)
        self.log.append(kv)

    def comp(self, c: str) -> str:
        return {"<HD>": self.hd, "<SYS>": self.sysfolder}.get(c, c)

    def wait(self, s: float) -> None:
        time.sleep(s)

    def events(self) -> list[dict]:
        return []

    def _shutdown_after_failed_boot(self) -> None:
        """For boot()'s except path: stop what this machine started; the boot error stays the one raised."""
        try:
            self.shutdown()
        except Exception as exc:
            print(f"[compare] shutdown after a failed boot also failed: {exc!r}", file=sys.stderr)


# ---------------------------------------------------------------------------------------------- 68K reference
class Ref68K(Machine):
    name = "ref68k"
    WORK = Path(os.environ.get("S755_68K_WORK", REPO / "build/s755_ref68k"))
    KEYS = {"ret": "ret", "esc": "esc", "tab": "tab", "period": "dot", "space": "spc", "cmd": "meta_l", "opt": "alt"}

    def __init__(self, run_dir: Path, image: str = "s755_ref68k_programs_v1.img", pram: str = "pram_programs_v1.img"):
        super().__init__(run_dir)
        self.image, self.pram = image, pram
        self.disk = "cmp_run.img"

    def _sh(self, script: str, *args: str) -> str:
        return _run(TOOLS / "m68k" / script, *args, env=dict(os.environ, S755_68K_WORK=str(self.WORK)))

    def boot(self) -> None:
        # AGENTS.md rule 10: the 7.5.5 reference machines stay exclusive even inside a slot: their scripts use the
        # fixed display :45, the shared WORK files (nvram.bin, pram.bin, cmp_run.img), `pgrep -nx dingusppc` and
        # `pkill -9 -x qemu-system-m68`, which would hit another slot's emulator.
        if _emulator_running():
            raise RuntimeError("an emulator is already running")
        _ensure_display()
        subprocess.run(["cp", "--reflink=auto", "--sparse=always", str(self.WORK / self.image),
                        str(self.WORK / self.disk)], check=True)
        self._install_into(self.WORK / self.disk)
        shutil.copyfile(self.WORK / self.pram, self.WORK / "cmp_pram.img")
        env = dict(os.environ, S755_68K_WORK=str(self.WORK), DISK=self.disk, PRAM="cmp_pram.img", CD="none")
        try:
            subprocess.run([str(TOOLS / "m68k/boot.sh")], env=env, check=True, capture_output=True)
            time.sleep(25)
            self.settle(300, 4)
            self.note(step="boot", image=self.image)
        except BaseException:
            self._shutdown_after_failed_boot()
            raise

    def shutdown(self) -> None:
        self._sh("stop.sh")
        time.sleep(3)

    def key(self, spec: str) -> None:
        parts = spec.split("+")
        k = "-".join(self.KEYS.get(p, p) for p in parts)
        self._sh("k68.sh", k)

    def text(self, s: str) -> None:
        self._sh("type68.py", s)

    def click(self, x: int, y: int, how: str = "click") -> None:
        _check_targets((x, y))
        # mp68.py always seeks the arrow cursor, so Copland's "arrow" mode is its plain click; an "@x,y"
        # waypoint suffix is for the PPC reference's seek only
        how = how.split("@")[0]
        self._sh("mp68.py", str(x), str(y), "click" if how == "arrow" else how)

    def drag(self, x1: int, y1: int, x2: int, y2: int) -> None:
        _check_targets((x1, y1), (x2, y2))
        self._sh("mp68.py", str(x1), str(y1), "down")
        self._sh("mp68.py", str(x2), str(y2), "up")

    def wiggle(self) -> None:
        sys.path.insert(0, str(TOOLS / "m68k"))
        _run(sys.executable, TOOLS / "m68k/qmon.py", "mouse_move 10 10", "mouse_move -10 -10",
             env=dict(os.environ, S755_68K_WORK=str(self.WORK)))

    def settle(self, max_s: float = 90, polls: int = 3) -> None:
        self._sh("settle.sh", str(int(max_s)), str(polls))

    def open_path(self, comps: list[str]) -> None:
        self.key("cmd+opt+w")
        self.settle(15, 1)
        for c in comps:
            self.text(self.comp(c))
            time.sleep(0.5)
            self.key("cmd+o")
            self.settle(30, 1)
        self.settle(240, 4)

    def shot(self, name: str) -> Path:
        self._sh("snap.sh", f"cmp_{name}")
        src = self.WORK / "shots" / f"cmp_{name}.png"
        dst = self.shots / f"{name}.png"
        if not src.exists():
            raise RuntimeError(f"screenshot {name} was not produced (is the display running?)")
        shutil.move(src, dst)
        return dst

    def disk_image(self) -> Path:
        return self.WORK / self.disk


# ---------------------------------------------------------------------------------------------- PPC reference
class RefPPC(Machine):
    name = "refppc"
    WORK = Path(os.environ.get("S755_PPC_WORK", REPO / "build/s755_reference"))
    KEYS = {"ret": "Return", "esc": "Escape", "tab": "Tab", "period": "period", "space": "space"}

    def __init__(self, run_dir: Path, image: str = "s755_reference_programs_v1.img",
                 nvram: str = "nvram_256c_v1.bin", pram: str = "pram_256c_v1.bin"):
        super().__init__(run_dir)
        self.image, self.nvram, self.pram = image, nvram, pram
        self.disk = "cmp_run.img"

    def _env(self) -> dict:
        return dict(os.environ, S755_PPC_WORK=str(self.WORK), DISPLAY=":45")

    def _sh(self, script: str, *args: str) -> str:
        cmd = [sys.executable, str(TOOLS / "ppc" / script)] if script.endswith(".py") else [str(TOOLS / "ppc" / script)]
        return _run(*cmd, *args, env=self._env())

    def boot(self) -> None:
        # AGENTS.md rule 10: the 7.5.5 reference machines stay exclusive even inside a slot: their scripts use the
        # fixed display :45, the shared WORK files (nvram.bin, pram.bin, cmp_run.img), `pgrep -nx dingusppc` and
        # `pkill -9 -x qemu-system-m68`, which would hit another slot's emulator.
        if _emulator_running():
            raise RuntimeError("an emulator is already running")
        _ensure_display()
        subprocess.run(["cp", "--reflink=auto", "--sparse=always", str(self.WORK / self.image),
                        str(self.WORK / self.disk)], check=True)
        self._install_into(self.WORK / self.disk)
        # 256-colour starting state (plan §6.4): DingusPPC keeps the depth in its NVRAM/PRAM files
        shutil.copyfile(self.WORK / self.nvram, self.WORK / "nvram.bin")
        shutil.copyfile(self.WORK / self.pram, self.WORK / "pram.bin")
        try:
            subprocess.run([str(TOOLS / "ppc/boot.sh"), "--hdd_img", self.disk], env=self._env(), check=True,
                           capture_output=True)
            time.sleep(20)
            self.settle(300, 4)
            self.key("ret")          # dismiss the Energy Saver notice shown at every boot (plan §3)
            self.settle(30, 2)
            self.note(step="boot", image=self.image)
        except BaseException:
            self._shutdown_after_failed_boot()
            raise

    def shutdown(self) -> None:
        self._sh("stop.sh")
        time.sleep(2)

    def key(self, spec: str) -> None:
        parts = spec.split("+")
        if parts[0] == "cmd" or parts[0] == "opt":
            mods = [p for p in parts[:-1]]
            k = self.KEYS.get(parts[-1], parts[-1])
            env = self._env()
            down = ["Alt_L" if m == "cmd" else "Super_L" for m in mods]   # --swap-command-option
            for d in down:
                _run("xdotool", "keydown", d, env=env)
                time.sleep(0.1)
            _run("xdotool", "key", k, env=env)
            time.sleep(0.1)
            for d in reversed(down):
                _run("xdotool", "keyup", d, env=env)
            time.sleep(0.35)
        else:
            self._sh("key.sh", self.KEYS.get(spec, spec))

    def text(self, s: str) -> None:
        self._sh("type.sh", s)

    def click(self, x: int, y: int, how: str = "click") -> None:
        _check_targets((x, y))
        # macpoint.py always seeks the arrow cursor, so Copland's "arrow" mode is its plain click.
        # "how@vx,vy": approach the target through waypoint (vx, vy), for targets whose straight path from
        # (0,0) crosses text fields (the I-beam cursor hides the arrow from macpoint's seek)
        how, _, via = how.partition("@")
        args = [str(x), str(y), "click" if how == "arrow" else how] + (via.split(",") if via else [])
        self._sh("macpoint.py", *args)

    def drag(self, x1: int, y1: int, x2: int, y2: int) -> None:
        _check_targets((x1, y1), (x2, y2))
        self._sh("macpoint.py", str(x1), str(y1), "down")
        self._sh("macpoint.py", str(x2), str(y2), "up")

    def wiggle(self) -> None:
        _run("xdotool", "mousemove_relative", "--", "10", "10", env=self._env())

    def settle(self, max_s: float = 90, polls: int = 3) -> None:
        self._sh("settleppc.sh", str(int(max_s)), str(polls))

    def open_path(self, comps: list[str]) -> None:
        for _ in range(6):
            self.key("cmd+w")
        self.settle(15, 1)
        for c in comps:
            self.text(self.comp(c))
            time.sleep(0.5)
            self.key("cmd+o")
            self.settle(40, 1)
        self.settle(240, 3)

    def shot(self, name: str) -> Path:
        self._sh("shot.sh", f"cmp_{name}")
        src = self.WORK / "shots" / f"cmp_{name}.png"
        dst = self.shots / f"{name}.png"
        if not src.exists():
            raise RuntimeError(f"screenshot {name} was not produced (is the display running?)")
        shutil.move(src, dst)
        return dst

    def disk_image(self) -> Path:
        return self.WORK / self.disk


# ---------------------------------------------------------------------------------------------- Copland
class SeekMissed(RuntimeError):
    """The guest cursor was not found at the click target, so no button was pressed and the step is INVALID."""


class Copland(Machine):
    hd = "copland"
    sysfolder = "Mac OS Folder"
    XKEYS = {"ret": "Return", "esc": "Escape", "tab": "Tab", "period": "period", "space": "space"}
    # "strict": never press unless the cursor was found at the target; "warn": press open-loop (2026-12-22)
    seek_policy = os.environ.get("COPLAND_SEEK_POLICY", "strict")

    def __init__(self, run_dir: Path, image: Path, machine: str = "pm7500", colors256: bool = True,
                 ram_mb: int = 128, cpu: str | None = None, cpu_mhz: float | None = None):
        super().__init__(run_dir)
        self.name = f"copland_{machine}"
        self.image, self.machine, self.colors256 = image, machine, colors256
        self.ram_mb, self.cpu, self.cpu_mhz = ram_mb, cpu, cpu_mhz
        self.s = None
        self._seen = 0
        self.extra_overrides: dict = {}
        # the guest target the mouse button was last moved to while click(..., "down") holds it; None = button up
        self._held: tuple[int, int] | None = None

    def boot(self) -> None:
        import copland_stress_env as E
        from copland_stress_env import CoplandStressSession, StressEnvConfig
        # AGENTS.md rule 10: inside a slot (emu_slot.sh) the exclusive check is skipped, the slot tool admitted this
        # emulator; the session starts its own Xvfb on COPLAND_EMU_DISPLAY (:5K), never the shared :45.
        # Outside a slot: exactly as before (exclusive check, shared :45).
        if not _in_slot():
            if _emulator_running():
                raise RuntimeError("an emulator is already running")
            _ensure_display()
        E.RUNTIME_OVERRIDES.clear()
        E.RUNTIME_OVERRIDES.update({"machine": self.machine, "auto_continue_llnub": True,
                                    "decline_task_exceptions": True, "task_exception_reply": "propagate",
                                    "keep_scratch": True,
                                    **({"cpu": self.cpu} if self.cpu else {}),
                                    **({"cpu_mhz": self.cpu_mhz} if self.cpu_mhz else {})})
        E.RUNTIME_OVERRIDES.update(self.extra_overrides)   # dissection: e.g. capture_halts_after / capture_reads
        self.s = CoplandStressSession(StressEnvConfig(run_name=f"cmp_{self.run_dir.name}", ram_mb=self.ram_mb))
        self._seen = 0                      # event cursor is per session
        self._held = None                   # a new emulator: no button is down
        src = self.image
        if self.installs:
            src = self.run_dir / "copland_source.img"
            subprocess.run(["cp", "--reflink=auto", str(self.image), str(src)], check=True)
            self._install_into(src)
        self.s.cfg.golden_img = src
        if self.colors256:
            if not self.has_panel(src):
                raise RuntimeError('the disk has no "Sounds & Monitors": cannot set 256 colours')
        try:
            booted = self.s.start_and_boot_desktop()
            self.s.drain(5.0, handle_llnub=True)
            self.note(step="boot", image=str(self.image), booted=booted, stress_run=str(self.s.run_dir),
                      image_sha256=E.sha256_file(self.image), provenance=self.s.provenance)
            if self.colors256:
                self.set_256_colors()
        except BaseException:
            self._shutdown_after_failed_boot()
            self.s = None               # done: a later shutdown() of the caller does nothing
            raise

    PANEL_PATH = "Mac OS Folder:Control Panels:Sounds & Monitors"

    @staticmethod
    def has_panel(image: Path) -> bool:
        """Whether "Sounds & Monitors" is on the disk, read without writing it. Only the leaf nodes the catalog still
        chains together count: a freed node keeps the records of files deleted since."""
        sys.path.insert(0, str(REPO / "tools/image-analysis"))
        import b2s_golden_patcher as gp  # noqa: E402

        img = Path(image).read_bytes()
        vol = gp.parse_hfs_volume(img)
        ct = bytearray(gp.read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
        used, node = set(), int.from_bytes(ct[24:28], "big")
        while node and node < len(ct) // 512 and node not in used:
            used.add(node)
            node = int.from_bytes(ct[512 * node:512 * node + 4], "big")
        for i in range(1, len(ct) // 512):
            if i not in used:
                ct[512 * i + 8] = 0
        _, files = gp._parse_catalog_raw(ct)
        below = {f.path.split(":", 1)[-1] for f in files}
        return Copland.PANEL_PATH in below

    @staticmethod
    def strip_levels(png: Path) -> tuple[list[int], bool]:
        """Distinct values in the panel's red, green and blue ramps, and whether the first is coloured."""
        from PIL import Image

        im = Image.open(png).convert("RGB")
        levels, red = [], False
        for band in range(3):
            row = [im.getpixel((143 + x, 60 + 162 + 1 + band * 5 + 2)) for x in range(140)]
            levels.append(len(set(row)))
            if band == 0:
                red = any(p[0] > p[1] + 40 for p in row)
        return levels, red

    def set_256_colors(self) -> None:
        """Plan §6.4: Copland at 256 colours for 68K comparison runs (the golden stays untouched), set in the
        "Sounds & Monitors" panel. Positions from source/copland/system/sounds_monitors.c: content at 104,60;
        kDepthList rows of 12 from 85, the first "Black & White"; the 7100 (PDM) also has 4 and 16 colours, so
        256 is its row 3, elsewhere row 1."""
        s = self.s
        row = 3 if self.machine in ("pm6100", "pm7100", "pm8100") else 1
        s.open_by_name("copland", 4.0)
        s.open_by_name("mac os f", 4.0)
        s.open_by_name("control p", 4.0)
        s.open_by_name("sounds", 10.0)
        s.seek_click(104 + 140, 60 + 85 + 1 + row * 12 + 6, wait=3.0)
        levels, red = self.strip_levels(self.shot("00_monitors_256"))
        if not red or not all(10 <= n <= 24 for n in levels):
            raise RuntimeError("the screen is not at 256 colours: the panel's colour strip shows "
                               f"{'/'.join(map(str, levels))} levels{'' if red else ', not in colour'} "
                               "(16 expected; see 00_monitors_256.png)")
        s.cmd_key("w")
        s.drain(2.0, handle_llnub=True)
        for _ in range(4):
            s.cmd_key("w")
            s.drain(0.6, handle_llnub=True)
        self.note(step="set_256_colors", panel="Sounds & Monitors")

    def shutdown(self) -> None:
        self._held = None
        if self.s:
            self.s.save_report({"probe": "compare", "run": self.run_dir.name})
            self.s.close()

    def key(self, spec: str) -> None:
        from copland_stress_env import xdo
        parts = spec.split("+")
        k = self.XKEYS.get(parts[-1], parts[-1])
        mods = ["Alt_L" if p == "cmd" else "Super_L" for p in parts[:-1]]
        for m in mods:
            xdo(self.s.cfg.display, "keydown", m)
            time.sleep(0.08)
        xdo(self.s.cfg.display, "key", k)
        time.sleep(0.08)
        for m in reversed(mods):
            xdo(self.s.cfg.display, "keyup", m)
        self.s.drain(0.35, handle_llnub=True)

    def text(self, s: str) -> None:
        self.s.press_keys(s)
        self.s.drain(0.3, handle_llnub=True)

    def _seek(self, x: int, y: int) -> bool:
        """seek_pointer, re-homing once when the cursor cannot be located. locate_cursor only searches
        +/-100 px around the host pointer, so after an open-loop drag the guest cursor can lie outside that
        window (2026-12-03, MacDraw: ~110 px of vertical drift during the drag); the click then landed far
        from its target. If that fails too, the arrow-shape seek is tried (2026-12-22). Button-down seeks
        (drag ends) never re-home. Refused while the button is held: see _held_move."""
        self._refuse_while_held(f"a pointer seek to ({x},{y})")
        method = "diff"
        ok = self.s.seek_pointer(x, y)
        if not ok:
            print(f"[compare] pointer seek to ({x},{y}) failed; re-homing", flush=True)
            self.s.home_pointer()
            method = "diff+rehome"
            ok = self.s.seek_pointer(x, y)
        if not ok:
            method = "arrow"
            ok = self._arrow_seek(x, y) or self._arrow_seek(x, y, settle=1.0)
            if ok and not self._arrow_confirm(x, y):
                print(f"[compare] arrow at ({x},{y}) did not follow the pointer; not counted", flush=True)
                ok = False
        self.note(step="seek", target=[x, y], ok=bool(ok), method=method if ok else "none")
        return bool(ok)

    def _require_seek(self, x: int, y: int, what: str) -> None:
        """Raise SeekMissed, before any button event, unless the cursor was found at (x,y) (2026-12-22)."""
        if self._seek(x, y):
            return
        if self.seek_policy == "warn":
            print(f"[compare] pointer seek to ({x},{y}) failed; clicking open-loop (COPLAND_SEEK_POLICY=warn)",
                  flush=True)
            return
        print(f"[compare] pointer seek to ({x},{y}) failed; {what} not done, step INVALID", flush=True)
        raise SeekMissed(f"cursor not found at ({x},{y}) before {what}")

    def _refuse_while_held(self, what: str) -> None:
        if self._held is not None:
            raise RuntimeError(f'the mouse button is still held from click{self._held + ("down",)}: {what} is not '
                               'possible before click(..., "up")')

    def _held_move(self, x: int, y: int) -> None:
        """With the button held: move from the last held guest target to (x,y) in small, unaccelerated steps,
        relative to where the host pointer is. No search and no re-homing: home_pointer() would drag the held
        button across the menu bar, which closes the open menu and opens others, so the choice is lost
        (2026-12-25)."""
        hx, hy = self.s.cur_x + x - self._held[0], self.s.cur_y + y - self._held[1]
        if not (0 <= hx <= 639 and 0 <= hy <= 479):
            raise RuntimeError(f"held move to ({x},{y}) would take the host pointer out of the window, to ({hx},{hy})")
        self.s._host_step_to(hx, hy, step=2)
        self._held = (x, y)

    def _arrow_cands(self) -> list:
        """Arrow-cursor tip candidates (tools/s755-reference/ppc/macpoint.py): rows of 1..8 black pixels
        under the tip, each followed by a light pixel, with a light outline above and to the left."""
        import numpy as np
        f = np.asarray(self.s._grab_frame().convert("L"), dtype=np.int16)
        blk, light = f < 70, f > 150
        h, w = f.shape
        ok = np.ones((h - 10, w - 10), bool)
        for r in range(8):
            for c in range(r + 1):
                ok &= blk[r:r + h - 10, c:c + w - 10]
            ok &= light[r:r + h - 10, r + 1:r + 1 + w - 10]
        score = np.zeros(ok.shape, np.int16)
        score[1:, 1:] += light[0:h - 11, 1:w - 10]
        for r in range(8):
            score[1:, 1:] += light[1 + r:h - 10 + r, 0:w - 11]
        ys, xs = np.nonzero(ok & (score >= 6))
        return list(zip(xs.tolist(), ys.tolist()))

    def _arrow_locate(self):
        c1 = self._arrow_cands()
        if len(c1) <= 1:
            return c1[0] if c1 else None
        hx, hy = self.s.cur_x, self.s.cur_y   # several arrow-shaped matches: keep the one that moves
        self.s._host_step_to(min(639, hx + 5), min(479, hy + 5), step=5)
        self.s.drain(0.2, handle_llnub=True)
        c2 = self._arrow_cands()
        self.s._host_step_to(hx, hy, step=5)
        self.s.drain(0.2, handle_llnub=True)
        moved = [p for p in c2 if p not in c1]
        if not moved:
            return c1[0]
        c3 = self._arrow_cands()
        return min(c3, key=lambda p: (p[0] - moved[0][0]) ** 2 + (p[1] - moved[0][1]) ** 2) if c3 else None

    def _arrow_seek(self, x: int, y: int, settle: float = 0.3) -> bool:
        ratio = 1.0
        for _ in range(14):
            pos = self._arrow_locate()
            if pos is None:
                self.s._host_step_to(min(639, self.s.cur_x + 5), min(479, self.s.cur_y + 5), step=5)
                self.s.drain(0.2, handle_llnub=True)
                continue
            ex, ey = x - pos[0], y - pos[1]
            if abs(ex) <= 1 and abs(ey) <= 1:
                return True
            dx = max(-self.s.cur_x, min(639 - self.s.cur_x, int(round(ex / ratio))))
            dy = max(-self.s.cur_y, min(479 - self.s.cur_y, int(round(ey / ratio))))
            if dx == 0 and dy == 0:
                self.s.home_pointer()          # pinned at a window edge: re-zero the offset
                continue
            self.s._host_step_to(self.s.cur_x + dx, self.s.cur_y + dy, step=2)
            self.s.drain(settle, handle_llnub=True)
            after = self._arrow_locate()
            if after:
                moved = abs(after[0] - pos[0]) + abs(after[1] - pos[1])
                if moved:
                    ratio = max(0.15, min(1.5, moved / (abs(dx) + abs(dy))))
        return False

    def _arrow_confirm(self, x: int, y: int) -> bool:
        """True if the arrow found at (x,y) follows the host pointer down-right and back: a static picture
        of an arrow stays at the target (2026-12-22)."""
        def at_target(cands: list) -> bool:
            return any(abs(cx - x) <= 1 and abs(cy - y) <= 1 for cx, cy in cands)

        self._arrow_cands()
        hx, hy = self.s.cur_x, self.s.cur_y
        self.s._host_step_to(min(639, hx + 6), min(479, hy + 6), step=2)
        self.s.drain(0.3, handle_llnub=True)
        moved = self._arrow_cands()
        self.s._host_step_to(hx, hy, step=2)
        self.s.drain(0.3, handle_llnub=True)
        back = self._arrow_cands()
        followed = any(1 <= cx - x <= 12 and 1 <= cy - y <= 12 for cx, cy in moved)
        return followed and not at_target(moved) and at_target(back)

    def click(self, x: int, y: int, how: str = "click") -> None:
        from copland_stress_env import xdo
        _check_targets((x, y))
        how = how.split("@")[0]   # "@x,y" waypoints are for the PPC reference's seek only
        # "down" with the button already held moves it (a menu item); "up" releases it; anything else would search
        # for the cursor or press again while it is held
        if how not in ("down", "up"):
            self._refuse_while_held(f"click({x}, {y}, {how!r})")
        if how == "click":
            self._require_seek(x, y, "click")
            xdo(self.s.cfg.display, "mousedown", "1")
            self.s.drain(0.3, handle_llnub=True)
            xdo(self.s.cfg.display, "mouseup", "1")
            self.s.drain(1.0, handle_llnub=True)
        elif how == "home":
            # open-loop click that does not need to find the cursor (programs that draw their own, e.g.
            # Lemmings): pin the guest cursor to (0,0) against the screen edges, then walk to the target in
            # small, unaccelerated steps
            # never checked: COPLAND_SEEK_POLICY does not apply (2026-12-22)
            self.s.home_pointer()
            self.s._host_step_to(x, y, step=2)
            self.s.drain(0.3, handle_llnub=True)
            xdo(self.s.cfg.display, "mousedown", "1")
            self.s.drain(0.3, handle_llnub=True)
            xdo(self.s.cfg.display, "mouseup", "1")
            self.s.drain(1.0, handle_llnub=True)
        elif how == "arrow":
            # closed-loop click that finds the classic arrow cursor by its shape, as the 7.5.5 reference's
            # macpoint.py does; the frame-difference seek (seek_pointer) misses it in Lemmings, whose title
            # screen keeps redrawing under the cursor (2026-12-06)
            # a guest slowed by assert halts can lag the host pointer: retry once with a longer settle
            ok = self._arrow_seek(x, y) or self._arrow_seek(x, y, settle=1.0)
            self.note(step="seek", target=[x, y], ok=bool(ok), method="arrow" if ok else "none")
            if not ok:
                if self.seek_policy != "warn":
                    print(f"[compare] arrow seek to ({x},{y}) missed; click not done, step INVALID", flush=True)
                    raise SeekMissed(f"cursor not found at ({x},{y}) before click")
                print(f"[compare] arrow seek to ({x},{y}) missed; clicking where the cursor is", flush=True)
            xdo(self.s.cfg.display, "mousedown", "1")
            self.s.drain(0.3, handle_llnub=True)
            xdo(self.s.cfg.display, "mouseup", "1")
            self.s.drain(1.0, handle_llnub=True)
        elif how == "double":
            self._require_seek(x, y, "double-click")
            xdo(self.s.cfg.display, "click", "--repeat", "2", "--delay", "120", "1")
            self.s.drain(1.0, handle_llnub=True)
        elif how == "down":
            if self._held is None:
                self._require_seek(x, y, "button down")
                xdo(self.s.cfg.display, "mousedown", "1")
                self._held = (x, y)
            else:
                self._held_move(x, y)
            self.s.drain(0.5, handle_llnub=True)
        elif how == "up":
            if self._held is None:
                self.s.seek_pointer(x, y)
            elif (x, y) != self._held:
                self._held_move(x, y)
                self.s.drain(0.5, handle_llnub=True)
            xdo(self.s.cfg.display, "mouseup", "1")
            self._held = None
            self.s.drain(0.5, handle_llnub=True)
        else:
            self.s.seek_pointer(x, y)

    def drag(self, x1: int, y1: int, x2: int, y2: int) -> None:
        from copland_stress_env import xdo
        _check_targets((x1, y1), (x2, y2))   # before the button goes down
        self._require_seek(x1, y1, "drag")
        xdo(self.s.cfg.display, "mousedown", "1")
        self.s.drain(0.5, handle_llnub=True)
        self.s.move_to(x2, y2, step=3)
        self.s.drain(0.5, handle_llnub=True)
        xdo(self.s.cfg.display, "mouseup", "1")
        self.s.drain(0.5, handle_llnub=True)

    def wiggle(self) -> None:
        from copland_stress_env import xdo
        xdo(self.s.cfg.display, "mousemove_relative", "--", "10", "10")
        self.s.drain(0.3, handle_llnub=True)

    def wait(self, s: float) -> None:
        self.s.drain(s, handle_llnub=True)

    def settle(self, max_s: float = 90, polls: int = 3) -> None:
        """Wait until the framebuffer is unchanged for `polls` captures 3 s apart (as settle.sh)."""
        t0, prev, n = time.time(), None, 0
        while n < polls and time.time() - t0 < max_s:
            self.s.drain(3.0, handle_llnub=True)
            try:
                h = hashlib.md5(self.s._grab_frame().tobytes()).hexdigest()
            except Exception:
                h = None
            n = n + 1 if h is not None and h == prev else 0
            prev = h

    def open_path(self, comps: list[str]) -> None:
        for _ in range(6):
            self.s.cmd_key("w")
            self.s.drain(0.4, handle_llnub=True)
        for c in comps:
            self.s.open_by_name(self.comp(c).lower(), 4.0)
        self.settle(240, 3)

    def shot(self, name: str) -> Path:
        p = self.s.snapshot(f"cmp_{name}")
        dst = self.shots / f"{name}.png"
        shutil.copyfile(p, dst)
        return dst

    def events(self) -> list[dict]:
        new = [e for e in self.s.events[self._seen:] if not e.get("duplicate")]
        self._seen = len(self.s.events)
        return [{"type": e.get("type_hex"), "msg": (e.get("msg") or "")[:300]} for e in new
                if e.get("type_hex") in ("0x0451", "0x044d")]

    def disk_image(self) -> Path:
        return self.s.scratch_img


# Programs image per Copland machine. The other Open Firmware 1.0.5 boards boot the pm7500 image; the PDM boards
# (pm6100/pm8100) the pm7100 image, as in run_cst.py (B4 machine-model work). Default location (B4, 2026-12-11;
# the B3 default build/compare/copland_b3_programs_<m>.img dated from 2026-12-02 and predated the B3 fixes):
#   tools/scripts/hfs_sets.sh programs --machine pm7500 --out build/compare/b4/copland_b4_programs_pm7500.img
#   tools/scripts/hfs_sets.sh programs --machine pmg3dt --out build/compare/b4/copland_b4_programs_pmg3dt.img
#   build/pm7100_tools/build_pm7100.sh build/compare/b4/copland_b4_programs_pm7500.img \
#       build/compare/b4/copland_b4_programs_pm7100.img           (local 7100 builder, Apple inputs)
PROGRAMS_IMAGE_FOR = {"pm7500": "pm7500", "pm7200": "pm7500", "pm8500": "pm7500", "pm9500": "pm7500",
                      "pmg3dt": "pmg3dt", "pm7100": "pm7100", "pm6100": "pm7100", "pm8100": "pm7100"}
COPLAND_KINDS = [f"copland_{m}" for m in sorted(PROGRAMS_IMAGE_FOR)]


def make(kind: str, run_dir: Path, copland_image: Path | None = None, ram_mb: int = 128,
         cpu: str | None = None, cpu_mhz: float | None = None) -> Machine:
    if kind == "ref68k":
        return Ref68K(run_dir)
    if kind == "refppc":
        return RefPPC(run_dir)
    if kind in COPLAND_KINDS:
        m = kind.split("_", 1)[1]
        img = copland_image or REPO / f"build/compare/b4/copland_b4_programs_{PROGRAMS_IMAGE_FOR[m]}.img"
        if not img.exists():
            raise FileNotFoundError(f"{img} not found; build it as described above PROGRAMS_IMAGE_FOR in machines.py")
        return Copland(run_dir, img, m, ram_mb=ram_mb, cpu=cpu, cpu_mhz=cpu_mhz)
    raise ValueError(kind)
