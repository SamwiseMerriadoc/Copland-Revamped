#!/usr/bin/env python3
"""Run GhidraMCP tool calls against any PEF in a headless session, without reconfiguring MCP.

Uses the installed launcher ~/.local/bin/ghidra-mcp-copland (GhidraMCP 2.0 + Ghidra 12.1.4,
language PowerPC:BE:32:default, persistent project build/ghidra/projects, saved on exit).
Must run under the ghidra-mcp tool's Python (it has the `mcp` client library):

  ~/.local/share/uv/tools/ghidra-mcp/bin/python -I ghidra_query.py BINARY \
      --call list_segments --call 'search_functions_by_name {"query": "Nudge"}' \
      [--max-chars 6000] [--log server.log]

--call takes a tool name optionally followed by a JSON argument object. Calls run in order.
Run tb_seed.py on the binary first so traceback-table functions exist and carry their names.
Prints each result to stdout. Fails with a lock error if the same binary is open elsewhere
(e.g. it is the current target of the registered "ghidra" MCP server).
"""
import argparse
import asyncio
import json
import os
import sys
from pathlib import Path

from mcp import ClientSession, StdioServerParameters
from mcp.client.stdio import stdio_client

LAUNCHER = os.path.expanduser("~/.local/bin/ghidra-mcp-copland")


def parse_call(s: str) -> tuple[str, dict]:
    name, _, rest = s.strip().partition(" ")
    return name, (json.loads(rest) if rest.strip() else {})


async def call(s: ClientSession, name: str, args: dict, want_error: bool = False):
    res = await s.call_tool(name, args)
    text = "\n".join(getattr(c, "text", str(c)) for c in res.content)
    return (text, bool(res.isError)) if want_error else text


async def run(a) -> int:
    env = {**os.environ, "GHIDRA_MCP_BINARY": str(a.binary.resolve())}
    params = StdioServerParameters(command=LAUNCHER, args=[], env=env)
    async with stdio_client(params, errlog=open(a.log, "a") if a.log else sys.stderr) as (r, w):
        async with ClientSession(r, w) as s:
            await s.initialize()
            for spec in a.call:
                name, args = parse_call(spec)
                out = await call(s, name, args)
                print(f"=== {name} {json.dumps(args)}\n{out[:a.max_chars]}", flush=True)
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("binary", type=Path)
    ap.add_argument("--call", action="append", default=[], help="tool name [JSON args]")
    ap.add_argument("--max-chars", type=int, default=6000, help="truncate each result")
    ap.add_argument("--log", help="append server stderr here instead of the terminal")
    a = ap.parse_args()
    return asyncio.run(run(a))


if __name__ == "__main__":
    raise SystemExit(main())
