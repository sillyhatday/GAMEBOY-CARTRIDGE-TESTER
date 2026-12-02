#!/usr/bin/env python3
"""Build mbc5_cart_test.gb (2MB, MBC5+RAM+BATTERY, 32KB RAM, CGB-compatible).

Needs SDCC 4.2+ (sdcc, sdasgb, makebin on PATH, or SDCC_BIN set to their folder) and Python 3.
Steps: assemble crt0, compile main.c, link at $0200, then build the 2MB image:
  - bank 0 = program (must fit below $3FFF)
  - banks 1-127 = filler + markers:
      $4000 = n, $4001 = ~n, $7FFF = n                      (ROM banks test)
      offsets B=$0F80 and B^(1<<k), k=0..13: unique values   (ROM address line test)
  - Nintendo logo, title, cart type, sizes, header + global checksums
"""
import os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = "mbc5_cart_test.gb"
TITLE = b"MBC5 CARTTEST"           # 15 bytes max; byte $143 is the CGB flag
ROM_BANKS = 128                     # 2MB
CART_TYPE = 0x1B                    # MBC5 + RAM + BATTERY
ROM_SIZE = 0x06                     # 2MB
RAM_SIZE = 0x03                     # 32KB (4 x 8KB)
ALINE_BASE = 0x0F80                 # must match main.c

LOGO = bytes.fromhex(
    "CEED6666CC0D000B03730083000C000D0008111F8889000E"
    "DCCC6EE6DDDDD999BBBB67636E0EECCCDDDC999FBBB9333E")

def tool(name):
    d = os.environ.get("SDCC_BIN")
    return os.path.join(d, name) if d else name

def run(*cmd):
    print(" ".join(cmd))
    subprocess.check_call(cmd, cwd=HERE)

def aline_values(n):
    """(offset, value) markers for the ROM address line test in bank n. Must match main.c."""
    out = [(ALINE_BASE, (n * 5 + 0xE1) & 0xFF)]
    for k in range(14):
        out.append((ALINE_BASE ^ (1 << k), (n * 5 + k * 17 + 0x29) & 0xFF))
    return out

def main():
    os.chdir(HERE)
    if not os.path.exists("font.h"):
        run(sys.executable, "genfont.py")
    run(tool("sdasgb"), "-plosgff", "-o", "crt0.rel", "crt0.s")
    extra = os.environ.get("SDCC_CFLAGS", "").split()      # e.g. -I<dir> if stdint.h isn't found
    run(tool("sdcc"), "-msm83", "--std-sdcc11", "-c", "--opt-code-size", *extra, "main.c", "-o", "main.rel")
    ldx = os.environ.get("SDCC_LDFLAGS", "").split()     # e.g. -L<dir of sm83.lib>
    run(tool("sdcc"), "-msm83", "--no-std-crt0", "--code-loc", "0x0200", "--data-loc", "0xC000",
        *ldx, "-o", "cart_test.ihx", "crt0.rel", "main.rel")
    run(tool("makebin"), "-s", "32768", "cart_test.ihx", "bank0.bin")

    bank0 = bytearray(open("bank0.bin", "rb").read())
    code_end = 0                                  # end of ROM areas, from the linker map
    for line in open("cart_test.map"):
        p = line.split()
        if len(p) >= 4 and p[0].startswith("_") and p[3] == "=":
            a, n = int(p[1], 16), int(p[2], 16)
            if a < 0x8000 and n:
                code_end = max(code_end, a + n)
    if code_end > 0x3FFF:
        sys.exit("program too big for bank 0 (ends at $%04X)" % code_end)
    print("program ends at $%04X (%d bytes free in bank 0)" % (code_end, 0x3FFF - code_end))

    # WRAM check: variables must stay below $D000 (RAM isolation test scribbles $D000-$D3FF)
    syms = {}
    for line in open("cart_test.map"):
        p = line.split()
        if len(p) >= 2 and p[-1] in ("s__BSS", "l__BSS", "s__DATA", "l__DATA"):
            syms[p[-1]] = int(p[-2], 16)
    wram_end = max(syms.get("s__BSS", 0) + syms.get("l__BSS", 0), syms.get("s__DATA", 0) + syms.get("l__DATA", 0))
    print("WRAM variables end at $%04X" % wram_end)
    if wram_end > 0xD000:
        sys.exit("WRAM variables overlap the isolation test area at $D000")
    rom = bytearray(b"\xFF" * (ROM_BANKS * 0x4000))
    rom[0:0x4000] = bank0[0:0x4000]
    rom[0x3FFF] = 0x00
    for n in range(1, ROM_BANKS):
        base = n * 0x4000
        for i in range(0x4000):
            rom[base + i] = (n * 7 + (i >> 8) + i) & 0xFF
        rom[base + 0] = n
        rom[base + 1] = n ^ 0xFF
        rom[base + 0x3FFF] = n
        marks = aline_values(n)
        assert len({v for _, v in marks}) == len(marks), "address-line markers not unique"
        for off, v in marks:
            assert off not in (0, 1, 0x3FFF)
            rom[base + off] = v

    rom[0x104:0x134] = LOGO
    t = TITLE.ljust(15, b"\x00")
    rom[0x134:0x143] = t
    rom[0x143] = 0x80                  # CGB-compatible (colour + double speed on GBC)
    rom[0x144:0x146] = b"00"
    rom[0x146] = 0x00
    rom[0x147] = CART_TYPE
    rom[0x148] = ROM_SIZE
    rom[0x149] = RAM_SIZE
    rom[0x14A] = 0x01
    rom[0x14B] = 0x33
    rom[0x14C] = 0x00
    c = 0
    for i in range(0x134, 0x14D):
        c = (c - rom[i] - 1) & 0xFF
    rom[0x14D] = c
    rom[0x14E] = rom[0x14F] = 0
    g = sum(rom) & 0xFFFF
    rom[0x14E] = g >> 8
    rom[0x14F] = g & 0xFF
    open(OUT, "wb").write(rom)
    print("wrote", OUT, len(rom), "bytes")

if __name__ == "__main__":
    main()
