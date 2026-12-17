#!/usr/bin/env python3
"""List likely busy-wait loops in the splat asm.

On hardware, a thread spinning on a flag is preempted by the thread that sets it. Under
N64ModernRuntime threads are cooperative, so such a spin hangs the game unless it yields.
This reports small loops (a backward branch whose body has at most --max instructions) that
poll memory (a load from a global, or a call to a tiny function) and store nothing. Fix each
one with a [[patches.hook]] that calls yield_self_1ms at the loop head.

usage: tools/find_spins.py [--max N]
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ASM = ROOT / "build/splat/asm"
SYMS = ROOT / "symbols/superman64.eu.syms.toml"

INSN = re.compile(r"/\* [0-9A-F]+ ([0-9A-F]{8}) [0-9A-F]{8} \*/\s+(\S+)\s*(.*)")
BRANCHES = {"b", "beq", "bne", "beqz", "bnez", "blez", "bgtz", "bltz", "bgez", "bc1t", "bc1f",
            "beql", "bnel", "beqzl", "bnezl", "bc1tl", "bc1fl"}
LOADS = {"lw", "lh", "lhu", "lb", "lbu", "ld", "lwc1"}
STORES = {"sw", "sh", "sb", "sd", "swc1", "sdc1"}


def main():
    max_len = int(sys.argv[sys.argv.index("--max") + 1]) if "--max" in sys.argv else 16
    syms = {int(v, 16): (n, int(s, 16)) for n, v, s in
            re.findall(r'name = "([^"]+)", vram = 0x([0-9A-F]+), size = 0x([0-9A-F]+)', SYMS.read_text())}
    tiny = {f"func_{v:08X}" for v, (n, s) in syms.items() if s <= 0x20} | \
           {n for v, (n, s) in syms.items() if s <= 0x20}
    name_of = {f"func_{v:08X}": n for v, (n, s) in syms.items()}

    for path in sorted(ASM.glob("*.s")):
        func, insns, labels = None, [], {}

        def flush():
            if func is None:
                return
            for i, (addr, op, args) in enumerate(insns):
                if op not in BRANCHES:
                    continue
                target = args.split(",")[-1].strip()
                if target not in labels or labels[target] > i:
                    continue
                body = insns[labels[target]:i + 2]  # include the delay slot
                if len(body) > max_len:
                    continue
                ops = [o for _, o, _ in body]
                if any(o in STORES for o in ops):
                    continue
                global_load = any(o in LOADS and "%lo(" in a for _, o, a in body)
                calls = [a.strip() for _, o, a in body if o == "jal"]
                if calls and not all(c in tiny for c in calls):
                    continue
                if not (global_load or calls):
                    continue
                head = body[0][0]
                what = ", ".join(name_of.get(c, c) for c in calls) or "global load"
                print(f"{name_of.get(func, func):32} loop head 0x{head}  len {len(body):2}  polls: {what}")

        for line in open(path, encoding="utf-8"):
            m = re.match(r"^glabel (\S+)", line)
            if m:
                flush()
                func, insns, labels = m.group(1), [], {}
                continue
            m = re.match(r"^\s*(\.L[0-9A-F_]+):", line)
            if m:
                labels[m.group(1)] = len(insns)
                continue
            m = INSN.search(line)
            if m and func:
                insns.append((m.group(1), m.group(2), m.group(3)))
        flush()


if __name__ == "__main__":
    main()
