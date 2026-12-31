#!/usr/bin/env python3
"""size_report.py -- code size and static memory of lwIP 2.2.1 + all patches + our port files, for PowerPC.

Builds every object with the flags of `make ppc-check` (powerpc64-linux-gnu-gcc -m32, 601, soft float,
-ffreestanding) at -O1 and -Os (and -O2, what ppc-check uses), in build/size/<opt>/, from a private patched
copy of the lwIP tree (build/size/tree), then prints per-object section sizes, totals, the 20 largest
symbols, the libgcc/libc check and the static data objects.   usage: size_report.py [-O1 -Os -O2] [-DNAME ...]
Needs no network, runs nothing.  Written for tests/net/lwip_host/SIZE_AND_MEMORY.md.
"""
import os, re, subprocess, shutil, sys, glob

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "../../.."))
PORT = os.path.join(ROOT, "source/copland/net/port")
PRIS = os.path.join(ROOT, "third_party/lwip/2.2.1")
PATCHES = sorted(glob.glob(os.path.join(ROOT, "third_party/lwip/patches/[0-9][0-9][0-9][0-9]-*.patch")))
if os.environ.get("SIZE_NO_PATCHES"): PATCHES = []     # pristine 2.2.1, to see what the patches cost
BUILD = os.path.join(HERE, "build/size")
CC = os.environ.get("PPC_CC", "powerpc64-linux-gnu-gcc")
LWIP_SRC = """core/def core/dns core/inet_chksum core/init core/ip core/mem core/memp core/netif core/pbuf
core/stats core/sys core/tcp core/tcp_in core/tcp_out core/timeouts core/udp core/ipv4/acd core/ipv4/dhcp
core/ipv4/etharp core/ipv4/icmp core/ipv4/ip4 core/ipv4/ip4_addr core/ipv4/ip4_frag netif/ethernet""".split()
PORT_SRC = "net_siphash net_port_rand port_sys port_copland_time".split()
BASE = ["-m32", "-mbig-endian", "-mcpu=601", "-msoft-float", "-maix-struct-return", "-msdata=none", "-ffixed-r2",
        "-ffixed-r13", "-fno-pic", "-ffreestanding", "-std=c99", "-Wall", "-Wextra", "-Werror"]

def run(cmd, **kw):
    return subprocess.run(cmd, check=True, capture_output=True, text=True, **kw).stdout

def make_tree():
    tree = os.path.join(BUILD, "tree")
    shutil.rmtree(tree, ignore_errors=True)
    shutil.copytree(PRIS, tree)
    for p in PATCHES:
        subprocess.run(["patch", "-p1", "-F0", "--no-backup-if-mismatch", "-s", "-d", tree, "-i", p], check=True)
    return tree

def build(opt, tree, extra=()):
    base = [a for a in BASE if not (extra and a == "-Werror")]   # a variant that removes asserts leaves variables unused
    out = os.path.join(BUILD, opt.lstrip("-") + re.sub(r"[^A-Za-z0-9]+", "_", "".join(extra)))
    shutil.rmtree(out, ignore_errors=True)
    inc = ["-I" + PORT + "/freestanding", "-I" + PORT, "-I" + tree + "/src/include"]
    objs = []
    for s in LWIP_SRC:
        o = os.path.join(out, "lwip", s + ".o"); os.makedirs(os.path.dirname(o), exist_ok=True)
        run([CC] + base + [opt] + list(extra) + inc + ["-c", tree + "/src/" + s + ".c", "-o", o]); objs.append(o)
    for s in PORT_SRC:
        o = os.path.join(out, "port", s + ".o"); os.makedirs(os.path.dirname(o), exist_ok=True)
        run([CC] + base + [opt] + list(extra) + inc + ["-c", PORT + "/" + s + ".c", "-o", o]); objs.append(o)
    return objs

def sections(obj):
    """text, rodata, data, bss in bytes (eh_frame, comments, debug are not loaded and not counted)"""
    t = r = d = b = 0
    for line in run(["size", "-A", obj]).splitlines():
        m = re.match(r"^(\S+)\s+(\d+)\s+\d+$", line)
        if not m: continue
        n, sz = m.group(1), int(m.group(2))
        if n.startswith(".text"): t += sz
        elif n.startswith(".rodata") or n.startswith(".sdata2") or n.startswith(".data.rel.ro"): r += sz
        elif n.startswith(".data") or n.startswith(".sdata"): d += sz
        elif n.startswith(".bss") or n.startswith(".sbss") or n == "COMMON": b += sz
    return t, r, d, b

def symbols(objs):
    syms = []
    for o in objs:
        for line in run(["nm", "-S", "--size-sort", "-t", "d", o]).splitlines():
            f = line.split()
            if len(f) == 4:
                syms.append((int(f[1]), f[2], f[3], os.path.basename(o)))
    return sorted(syms, reverse=True)

def report(opt, objs, extra=()):
    print("### %s %s  (%d objects)" % (opt, " ".join(extra), len(objs)))
    print("%-24s %8s %8s %8s %8s" % ("object", ".text", ".rodata", ".data", ".bss"))
    tot = [0, 0, 0, 0]
    for o in objs:
        s = sections(o)
        for i in range(4): tot[i] += s[i]
        print("%-24s %8d %8d %8d %8d" % (os.path.relpath(o, os.path.dirname(os.path.dirname(o))), *s))
    print("%-24s %8d %8d %8d %8d" % ("TOTAL", *tot))
    print("code + rodata = %d bytes = %.1f KB;  .data + .bss = %d bytes = %.1f KB" % (tot[0] + tot[1], (tot[0] + tot[1]) / 1024.0, tot[2] + tot[3], (tot[2] + tot[3]) / 1024.0))
    syms = symbols(objs)
    print("\ntop 20 symbols by size (all sections):")
    for sz, ty, nm, ob in syms[:20]:
        print("  %6d  %s  %-34s %s" % (sz, ty, nm, ob))
    print("\ntop 20 code symbols (T/t):")
    for sz, ty, nm, ob in [x for x in syms if x[1] in "Tt"][:20]:
        print("  %6d  %s  %-34s %s" % (sz, ty, nm, ob))
    print("\nstatic data objects (.bss/.data, > 64 bytes):")
    for sz, ty, nm, ob in [x for x in syms if x[1] in "bBdDsS" and x[0] > 64]:
        print("  %6d  %s  %-34s %s" % (sz, ty, nm, ob))
    # undefined symbols not defined in any object
    und, dfn = set(), set()
    for o in objs:
        for line in run(["nm", o]).splitlines():
            f = line.split()
            if len(f) == 2 and f[0] == "U": und.add(f[1])
            elif len(f) == 3 and f[1] != "U": dfn.add(f[2])
    need = sorted(und - dfn)
    print("\nundefined symbols (libc, our hooks): " + " ".join(need))
    bad = [n for n in need if re.match(r"^(__|_save|_rest)", n)]      # libgcc: 64-bit shifts, out-of-line register save/restore (-Os)
    print("libgcc helpers needed: %s" % (", ".join(bad) if bad else "NONE"))
    if bad:
        who = sorted(set(os.path.relpath(o, os.path.dirname(os.path.dirname(o))) for o in objs if any(re.match(r"^(__|_save|_rest)", l.split()[-1]) for l in run(["nm", "-u", o]).splitlines() if l.strip())))
        print("  referenced from: " + " ".join(who))
    print()
    return tot

def main():
    opts = [a for a in sys.argv[1:] if a.startswith("-O")] or ["-O1", "-Os"]
    extra = [a for a in sys.argv[1:] if a.startswith("-D")]       # e.g. -DNET_NO_ASSERT
    os.makedirs(BUILD, exist_ok=True)
    tree = make_tree()
    if PATCHES: print("lwIP 2.2.1 + %d patches (%s .. %s) + port files; lwipopts.h of the repository\n" % (len(PATCHES), os.path.basename(PATCHES[0])[:4], os.path.basename(PATCHES[-1])[:4]))
    else: print("lwIP 2.2.1 pristine (no patches) + port files; lwipopts.h of the repository\n")
    for o in opts:
        report(o, build(o, tree, extra), extra)

if __name__ == "__main__":
    main()
