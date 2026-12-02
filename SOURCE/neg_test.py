#!/usr/bin/env python3
"""Negative checks: the ROM must report faults, not just pass.
 1. Saved-record handling: corrupt one copy, both copies, and fake an old record.
 2. Wrong hardware: run the ROM with an MBC1 header, and as an MBC5 cart with no RAM
    (every RAM test and the result save must fail)."""
import io, os, sys, warnings
warnings.filterwarnings("ignore")
HERE = os.path.dirname(os.path.abspath(__file__))
sys.argv = [sys.argv[0]]
src = open(os.path.join(HERE, "test_emu.py")).read().split("def check")[0]
exec(src)

def check(cond, msg):
    print(("PASS " if cond else "FAIL ") + msg)
    if not cond:
        check.failed += 1
check.failed = 0

REC = 0x40          # record offset in banks 0 and 3

def first_two_boots():
    s = Session(None, False)
    s.press("start"); s.wait_for("Passed", row=14)
    return s.off()

# --- 1. saved record states
ram = bytearray(first_two_boots())
r = bytearray(ram); r[3 * 0x2000 + REC + 20] ^= 0xFF          # damage bank-3 copy
s = Session(bytes(r), False); s.show("one copy bad")
check("From boot" in s.text()[16] and "1 of 2 copies bad" in s.text()[15], "one damaged copy: still shown, flagged")
s.off()
r = bytearray(ram); r[REC + 20] ^= 0xFF; r[3 * 0x2000 + REC + 20] ^= 0xFF
s = Session(bytes(r), False); s.show("both bad")
check("Unreadable" in s.text()[16], "both copies damaged: Unreadable")
s.off()
r = bytearray(ram)
r[0x14] = (r[0x14] + 1) & 0xFF; r[0x17] = r[0x14] ^ 0xFF   # skip a boot
s = Session(bytes(r), False); s.show("old record")
check("Old: boot" in s.text()[16], "record from an earlier boot: Old")
s.off()

# --- 2. wrong hardware (patched headers)
rom = bytearray(open(ROM, "rb").read())
def patched(cart_type, ram_size):
    p = bytearray(rom)
    p[0x147] = cart_type; p[0x149] = ram_size
    c = 0
    for i in range(0x134, 0x14D):
        c = (c - p[i] - 1) & 0xFF
    p[0x14D] = c
    path = os.path.join(HERE, "shots", "patched_%02X.gb" % cart_type)
    open(path, "wb").write(p)
    return path

for ct, rs, label in ((0x03, 0x03, "MBC1 + 32KB RAM"), (0x19, 0x00, "MBC5, no RAM")):
    ROM = patched(ct, rs)
    s = Session(None, False)
    s.press("start"); s.wait_for("failed", row=14, frames=20000)
    for _ in range(12):
        s.press("down", after=14)
    s.show(label)
    txt = s.text()
    check("failed" in txt[14], label + ": reports failures")
    s.press("a"); s.show(label + " detail of last test"); s.press("b")
    s.off()

print("\n%d check(s) failed" % check.failed)
sys.exit(1 if check.failed else 0)
