"""Copies a ROM for the converter, blanking everything outside the given code ranges.  code_only.py rom ranges.txt out"""
import sys
rom = open(sys.argv[1], "rb").read()
out = bytearray(b"\xff" * len(rom))
for line in open(sys.argv[2]):
    if line.strip() and not line.startswith("#"):
        low, high = (int(x, 16) for x in line.split())
        out[low:high] = rom[low:high]
try:
    same = open(sys.argv[3], "rb").read() == out
except OSError:
    same = False
if not same:
    open(sys.argv[3], "wb").write(out)
