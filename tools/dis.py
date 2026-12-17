#!/usr/bin/env python3
"""Quick MIPS disassembly of a ROM range: dis.py ROM START END [VRAM_DELTA]
VRAM_DELTA defaults to main segment mapping (vram = rom - 0x1000 + 0x80000400)."""
import sys, rabbitizer
rom = open(sys.argv[1], "rb").read()
start, end = int(sys.argv[2], 16), int(sys.argv[3], 16)
delta = int(sys.argv[4], 16) if len(sys.argv) > 4 else 0x80000400 - 0x1000
for o in range(start, end, 4):
    word = int.from_bytes(rom[o:o + 4], "big")
    ins = rabbitizer.Instruction(word, vram=(o + delta) & 0xFFFFFFFF)
    print(f"{o:06X} {(o + delta) & 0xFFFFFFFF:08X} {word:08X}  {ins.disassemble()}")
