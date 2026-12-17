#!/usr/bin/env python3
"""Compute which recompiled functions to ignore, and report host-implementation gaps.

N64Recomp drops (does not recompile) any function whose name is in its built-in
reimplemented/ignored lists (lib/N64Recomp/src/symbol_lists.cpp). Unnamed libultra statics
that are only used by such functions would still be recompiled and fail to link, so this
tool adds them to the config's `ignored` list: a function is ignorable when every function
that calls it or takes its address is itself ignored. Iterated to a fixpoint.

It also reports "gaps": recompiled functions that call an ignored function which neither the
runtime nor our host (symbols/host_funcs.txt) implements. Those calls would not link.

Usage: ignore_closure.py [--write]   (--write rewrites the ignored block in config/superman64.eu.toml)
"""
import re
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SYMS = ROOT / "symbols/superman64.eu.syms.toml"
CONFIG = ROOT / "config/superman64.eu.toml"
ASM = ROOT / "build/splat/asm"
LISTS = ROOT / "lib/N64Recomp/src/symbol_lists.cpp"
RUNTIME_SRC = [ROOT / "lib/N64ModernRuntime/librecomp/src", ROOT / "lib/N64ModernRuntime/ultramodern/src"]
HOST_FUNCS = ROOT / "symbols/host_funcs.txt"

BEGIN, END = "# BEGIN ignore_closure.py", "# END ignore_closure.py"


def n64recomp_list(src, name):
    m = re.search(name + r"\s*\{(.*?)\n\};", src, re.S)
    return set(re.findall(r'"([^"]+)"', m.group(1)))


def main():
    src = LISTS.read_text()
    lists = n64recomp_list(src, "reimplemented_funcs") | n64recomp_list(src, "ignored_funcs")

    funcs = {int(v, 16): n for n, v in re.findall(r'name = "([^"]+)", vram = 0x([0-9A-F]+)', SYMS.read_text())}
    by_name = {n: v for v, n in funcs.items()}
    starts = sorted(funcs)

    # call graph and address references from the splat asm (which uses func_XXXXXXXX labels)
    callers = defaultdict(set)   # callee vram -> caller vrams
    referrers = defaultdict(set)  # vram -> vrams of functions (or None for data) taking its address
    for path in ASM.rglob("*.s"):
        cur = None
        in_data = "/data/" in str(path)
        for line in open(path, encoding="utf-8"):
            m = re.match(r"^glabel (func_([0-9A-F]{8})|\S+)", line)
            if m and not in_data:
                cur = int(m.group(2), 16) if m.group(2) else by_name.get(m.group(1))
                continue
            for kind, target in re.findall(r"\b(jal|j|%lo\(|%hi\(|\.word)\s*func_([0-9A-F]{8})", line):
                t = int(target, 16)
                if kind in ("jal", "j"):
                    callers[t].add(cur)
                elif kind == "%lo(":
                    referrers[t].add(None if in_data else cur)
                elif kind == ".word":
                    referrers[t].add(None)

    ignored = {v for v, n in funcs.items() if n in lists}
    named_ignored = set(ignored)
    added = set()
    changed = True
    while changed:
        changed = False
        for v in funcs:
            if v in ignored or v == 0x80000400:
                continue
            users = callers[v] | referrers[v]
            if users and None not in users and users <= ignored:
                ignored.add(v)
                added.add(v)
                changed = True

    # gaps: recompiled callers of ignored-but-unimplemented names
    impl = set()
    for d in RUNTIME_SRC:
        for f in d.rglob("*.cpp"):
            impl |= set(re.findall(r"\b(\w+)_recomp\s*\(", f.read_text(errors="ignore")))
    if HOST_FUNCS.exists():
        impl |= {l.split("#")[0].strip() for l in open(HOST_FUNCS) if l.split("#")[0].strip()}
    gaps = defaultdict(set)
    for v in named_ignored:
        name = funcs[v]
        if name in impl:
            continue
        for c in callers[v]:
            if c is not None and c not in ignored:
                gaps[name].add(funcs.get(c, f"{c:08X}"))

    print(f"{len(named_ignored)} ignored by name, {len(added)} more by closure")
    for v in sorted(added):
        print(f"  + {funcs[v]}  (used by {', '.join(sorted(funcs.get(u, '?') for u in callers[v] | referrers[v]))})")
    if gaps:
        print("GAPS: recompiled code calls ignored functions with no runtime/host implementation:")
        for name in sorted(gaps):
            print(f"  {name}  <- {', '.join(sorted(gaps[name]))}")

    if "--write" in sys.argv:
        text = CONFIG.read_text()
        block = BEGIN + "\n" + "".join(f'    "{funcs[v]}",\n' for v in sorted(added)) + "    " + END
        if BEGIN in text:
            text = re.sub(re.escape(BEGIN) + r".*?" + re.escape(END), lambda _: block, text, flags=re.S)
        else:
            text = text.replace("ignored = [\n", "ignored = [\n    " + block + "\n", 1)
        CONFIG.write_text(text)
        print(f"updated {CONFIG}")
    return 1 if gaps else 0


if __name__ == "__main__":
    sys.exit(main())
