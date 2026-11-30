#!/usr/bin/env python3
"""Seed a binary's Ghidra project with every traceback-table function, named, then re-analyse.

Ghidra's PEF loader only names exports, and auto-analysis misses functions reached only through
transition vectors, so internal D11E4 functions (e.g. Windows' DefaultNudgeWindowHandler) have no
Function object and the decompiler cannot see them. This script, run before ghidra_query.py or the
MCP server, creates a Function at each traceback-table start (code section base + offset), names it
(SourceType.IMPORTED), re-runs auto-analysis and saves the project used by ghidra-mcp-copland
(build/ghidra/projects/<stem>.gpr, program "/<file name>").

  ~/.local/share/uv/tools/ghidra-mcp/bin/python -I tb_seed.py build/ghidra/bin/X.pef
"""
import argparse
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import tb_names  # noqa: E402

REPO = Path(__file__).resolve().parents[4]
os.environ.setdefault("JAVA_HOME", "/var/lib/flatpak/app/org.ghidra_sre.Ghidra/current/active/files/jdk")
os.environ.setdefault("GHIDRA_INSTALL_DIR", os.path.expanduser("~/.local/opt/ghidra_12.1.4_PUBLIC"))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("binary", type=Path)
    ap.add_argument("--language", default="PowerPC:BE:32:default")
    a = ap.parse_args()
    binary = a.binary.resolve()
    _sec, code = tb_names.code_section(binary.read_bytes())
    funcs = tb_names.scan(code)

    import pyghidra
    pyghidra.start()
    from ghidra.program.flatapi import FlatProgramAPI
    from ghidra.program.model.symbol import SourceType
    from ghidra.util.task import TaskMonitor

    proj_dir = REPO / "build" / "ghidra" / "projects"
    proj_dir.mkdir(parents=True, exist_ok=True)
    project = pyghidra.open_project(str(proj_dir), binary.stem, create=True)
    path = "/" + binary.name
    if project.getProjectData().getFile(path) is None:
        loader = pyghidra.program_loader().project(project).source(str(binary)).name(binary.name)
        results = loader.language(a.language).load()
        try:
            results.getPrimary().save(TaskMonitor.DUMMY)
        finally:
            results.close()
    program, consumer = pyghidra.consume_program(project, path)
    try:
        if program.getLanguageID().getIdAsString() != a.language:
            print(f"warning: program language is {program.getLanguageID()}, not {a.language}", file=sys.stderr)
        flat = FlatProgramAPI(program)
        block = next(b for b in program.getMemory().getBlocks() if b.isExecute())
        base = block.getStart()
        created = renamed = skipped = 0
        tx = program.startTransaction("tb_seed")
        try:
            for start, _tb, name in funcs:
                addr = base.add(start)
                f = flat.getFunctionAt(addr)
                if f is None:
                    outer = flat.getFunctionContaining(addr)
                    if outer is not None:  # an over-long neighbour swallowed this entry: trim it
                        outer.setBody(outer.getBody().subtract(
                            program.getAddressFactory().getAddressSet(addr, outer.getBody().getMaxAddress())))
                    flat.disassemble(addr)
                    f = flat.createFunction(addr, name)
                    if f is None:
                        skipped += 1
                        continue
                    created += 1
                if f.getName() != name:
                    f.setName(name, SourceType.IMPORTED)
                    renamed += 1
        finally:
            program.endTransaction(tx, True)
        pyghidra.analyze(program, TaskMonitor.DUMMY)
        program.save("tb_seed: traceback-table functions", TaskMonitor.DUMMY)
        print(f"{binary.name}: {len(funcs)} traceback names; created {created}, renamed {renamed}, "
              f"skipped {skipped}; code base {base}; functions now {program.getFunctionManager().getFunctionCount()}")
    finally:
        program.release(consumer)
        project.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
