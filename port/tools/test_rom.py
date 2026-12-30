"""Writes a tiny ROM of our own that only cycles the background color. For testing the player where no real ROM can go,
such as the public Android build.    python3 tools/test_rom.py out.bin"""
import struct, sys

rom = bytearray(0x100000)
struct.pack_into(">64I", rom, 0, 0x00FFFFF6, 0x200, *[0x300] * 62)      # stack, start, and every interrupt just returns
rom[0x100:0x110] = b"SEGA GENESIS    "
rom[0x150:0x180] = b"COLOR TEST".ljust(48)
control, data = 0x00C00004, 0x00C00000
code = b"".join([
    struct.pack(">HHI", 0x33FC, 0x8004, control),               # video: plain colors
    struct.pack(">HHI", 0x33FC, 0x8174, control),               # picture and frame interrupt on
    struct.pack(">HHI", 0x33FC, 0x8700, control),               # background is color 0
    struct.pack(">HH", 0x303C, 0x0200),                         # d0 = a dark blue
    struct.pack(">HH", 0x46FC, 0x2000),                         # allow interrupts
])
loop = len(code)
code += struct.pack(">HII", 0x23FC, 0xC0000000, control) + struct.pack(">HI", 0x33C0, data)     # color 0 = d0
code += struct.pack(">HHHH", 0x0640, 0x0222, 0x0240, 0x0EEE)    # next color
code += struct.pack(">HI", 0x223C, 0x00018000) + struct.pack(">HH", 0x5381, 0x66FC)             # wait
code += struct.pack(">Bb", 0x60, loop - len(code) - 2)
rom[0x200:0x200 + len(code)] = code
rom[0x300:0x302] = b"\x4E\x73"
open(sys.argv[1], "wb").write(rom)
