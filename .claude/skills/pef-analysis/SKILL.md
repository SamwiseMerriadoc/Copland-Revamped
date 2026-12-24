---
name: pef-analysis
description: Reverse-engineer Copland D11E4 PowerPC PEF code fragments (System Libraries, drivers, Emulator, KernelCore, apps such as Power Mac Debugger) with headless Ghidra 12.1.4 + GhidraMCP, traceback-table names and pef_dump. Use whenever a failure dissection, crash address, assert, symbol+offset (e.g. "RunEmulator+0x43C", "WindowNudging.c:685") or import/export question needs the code behind it — decompiling or disassembling a D11E4 function, finding callers/xrefs, mapping an address to a function, recovering internal function names, or checking what a library imports — even if the user just says "look at the code for X" or "what does this function do".
---

# PEF analysis (D11E4)

D11E4 fragments are MPW/MrC-built PowerPC PEF (`Joy!peffpwpc`). Ghidra's PEF loader understands
the container and names exports, but internal functions only become visible after seeding them from
the traceback tables that MrC left after every function. The pipeline below does that once per
binary; after that, decompiles and xrefs carry real Apple function names.

Everything Apple-derived stays local: extracted binaries, Ghidra projects and decompiler output
live under `copland-os/build/ghidra/` (git-ignored). Never copy them into tracked paths; quote only
the minimum needed (a few lines, offsets, names) in project docs.

## Toolchain (installed 2026-11-30)

| Piece | Location |
|---|---|
| Ghidra 12.1.4 (official, SHA-256 verified) | `~/.local/opt/ghidra_12.1.4_PUBLIC` |
| JDK 21 | Flatpak Ghidra's bundled JDK, `/var/lib/flatpak/app/org.ghidra_sre.Ghidra/current/active/files/jdk` |
| GhidraMCP 2.0 (LaurieWired) server + PyGhidra 3.1.0 / JPype 1.5.2 | uv tool `ghidra-mcp` (Python 3.13); its Python: `~/.local/share/uv/tools/ghidra-mcp/bin/python` |
| Launcher (headless, `PowerPC:BE:32:default`, per-binary project, saves on exit) | `~/.local/bin/ghidra-mcp-copland` |
| MCP server `ghidra` | not registered (owner, 2026-12-23): on only when necessary, shut down again after use; see "Interactive server" |

Language matters: left to itself Ghidra picks `PowerPC:BE:64:VLE-32addr`, which mis-decodes
601/604/750 code. The launcher and `tb_seed.py` force `PowerPC:BE:32:default`.

## Workflow

Run from `copland-os/`. `PY=~/.local/share/uv/tools/ghidra-mcp/bin/python`; scripts live in
`.claude/skills/pef-analysis/scripts/`.

1. **Extract** the fragment's data fork, read-only, from a golden image (Rule 15 — the image is
   never written):
   ```bash
   python3 .claude/skills/pef-analysis/scripts/extract_pef.py \
     --image assets/disk-images/copland_b3_piedmont_256mb_pm7500.img \
     --path "System Libraries:Windows:Windows"
   ```
   Output: `build/ghidra/bin/System_Libraries__Windows__Windows.pef` plus its SHA-256. Record that
   hash in any finding. `--set-target` points the interactive `ghidra` server at it, if one is in
   use.
2. **Names** — list traceback-table functions (offsets are code-section relative):
   ```bash
   python3 .claude/skills/pef-analysis/scripts/tb_names.py build/ghidra/bin/X.pef | grep -i nudge
   ```
3. **Seed** the Ghidra project once per binary (creates and names every traceback function,
   re-analyses, saves; first run on a large library takes a few minutes):
   ```bash
   $PY -I .claude/skills/pef-analysis/scripts/tb_seed.py build/ghidra/bin/X.pef
   ```
4. **Query** with GhidraMCP tools, headless, any binary, no MCP reconfiguration:
   ```bash
   $PY -I .claude/skills/pef-analysis/scripts/ghidra_query.py build/ghidra/bin/X.pef \
     --log /tmp/…/ghidra.log \
     --call 'decompile_function {"name": "DefaultNudgeWindowHandler"}' \
     --call 'get_xrefs_to {"address": "10012b94"}'
   ```
   Useful tools: `get_program_info`, `list_segments`, `search_functions_by_name {"query"}`,
   `decompile_function {"name"}`, `decompile_function_by_address {"address"}`,
   `disassemble_function {"address"}`, `get_xrefs_to/get_xrefs_from {"address"}`,
   `get_function_calls`, `list_imports`, `list_exports`, `list_strings`, `read_memory
   {"address","length"}`, plus rename/comment/prototype setters (persisted in the project).
   The script starts Ghidra, prints the answers and closes it: this is the normal way. After the work
   `pgrep -af ghidra-mcp` must show nothing.
5. **Imports/exports quick look** without Ghidra:
   `python3 tools/binary-analysis/pef_dump.py --image <img> --path "<HFS path>" [--json]`.

## Interactive server

Only when a session really needs it: `claude mcp add ghidra -s local -- ~/.local/bin/ghidra-mcp-copland`, and
straight after the work `claude mcp remove ghidra -s local`. Each running helper holds several hundred MB, and a
helper left idle can keep the emulators from starting.

## Addresses

Ghidra maps section 0 (code) at `0x10000000` for these fragments; confirm with `list_segments`.
So `Ghidra address = code-segment start + code-section offset`. Runtime addresses from emulator
logs differ (the CFM loads fragments anywhere); convert a runtime PC by subtracting the fragment's
runtime code base (from loader telemetry or a known export) and adding the Ghidra code start. A
`Fragment:Symbol+0xNN` from a crash report converts directly: find `Symbol`'s address in Ghidra and
add `0xNN`.

## Reporting findings

Follow the project's evidence rules: classify each claim as VERIFIED (read from the binary or a
run), STRONGLY SUPPORTED, HYPOTHESIS, UNKNOWN or DISPROVEN. Cite fragment path, its SHA-256,
Ghidra address and the code-section offset, so anyone can reproduce it. Decompiler output is a
reading aid — confirm anything load-bearing in the disassembly (`disassemble_function`).

## When something fails

- `HeadlessError … locked`: the same binary is open in another session or in an interactive server that was
  left running. Query a different binary, or wait until that work is done.
- `FUNCTION_NOT_FOUND` for a known name: the binary was not seeded — run `tb_seed.py`.
- `LaunchSupport … -jdk_home` errors: `JAVA_HOME` is not a JDK; the host's
  `java-25-openjdk-headless` has no `javac`. The Flatpak path above must exist.
- First query on an unseeded large binary waits for analysis; `ghidra_query.py` waits up to
  900 s (launcher `--ready-timeout`).
