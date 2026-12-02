#!/usr/bin/env python3
"""Emulator checks for the cart test ROM (pip install pyboy).

Simulates power cycles by carrying the cart RAM between emulator sessions, presses buttons,
and reads the on-screen text from the ROM's screen buffer (symbol _screen in cart_test.map).
Usage: python3 test_emu.py [rom]   (screenshots go to shots/)
"""
import io, os, sys, warnings
warnings.filterwarnings("ignore")
from pyboy import PyBoy

HERE = os.path.dirname(os.path.abspath(__file__))
ROM = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "mbc5_cart_test.gb")
os.makedirs(os.path.join(HERE, "shots"), exist_ok=True)

def sym(name):
    for line in open(os.path.join(HERE, "cart_test.map")):
        p = line.split()
        if len(p) >= 2 and p[1] == name:
            return int(p[0], 16)
    raise KeyError(name)

SCREEN = sym("_screen")
CH = {192: "✓", 193: "✗", 194: "-", 195: ">"}

class Session:
    def __init__(self, ram, cgb):
        self.pb = PyBoy(ROM, window="null", cgb=cgb, sound_emulated=False,
                        ram_file=io.BytesIO(ram) if ram else None, log_level="ERROR")
        self.cgb = cgb
        self.tick(200)

    def tick(self, n=1):
        for _ in range(n):
            self.pb.tick()

    def press(self, *btns, hold=4, after=20):
        for b in btns:
            self.pb.button_press(b)
        self.tick(hold)
        for b in btns:
            self.pb.button_release(b)
        self.tick(after)

    def combo(self, first, second):          # hold first, press second, release both
        self.pb.button_press(first); self.tick(4)
        self.pb.button_press(second); self.tick(4)
        self.pb.button_release(second); self.tick(2)
        self.pb.button_release(first); self.tick(20)

    def text(self):
        m = self.pb.memory
        rows = []
        for r in range(18):
            s = ""
            for c in range(20):
                t = m[SCREEN + r * 20 + c]
                s += CH.get(t, chr(32 + (t % 96)) if t < 192 else "?")
            rows.append(s)
        return rows

    def show(self, label):
        print("---- %s (%s)" % (label, "CGB" if self.cgb else "DMG"))
        for r in self.text():
            print("|" + r + "|")

    def shot(self, name):
        self.pb.screen.image.save(os.path.join(HERE, "shots", name + ".png"))

    def wait_for(self, txt, frames=6000, row=None):
        for _ in range(frames // 10):
            self.tick(10)
            rows = self.text()
            if any(txt in r for r in (rows if row is None else [rows[row]])):
                self.tick(10)
                return True
        return False

    def off(self):
        out = io.BytesIO()
        self.pb.stop(ram_file=out)
        return out.getvalue()

def check(cond, msg):
    print(("PASS " if cond else "FAIL ") + msg)
    if not cond:
        check.failed += 1
check.failed = 0

def run(cgb):
    tag = "cgb" if cgb else "dmg"
    s = Session(None, cgb)
    s.show("first boot"); s.shot(tag + "_1_boot")
    check("Previous run" in s.text()[0] and "1/3" in s.text()[0], "boots to the Previous page (1/3)")
    check("No saved results" in s.text()[16], "first boot: no saved results")
    s.press("start")
    check(s.wait_for("Passed", row=14) or s.wait_for("failed", row=14), "normal run finishes")
    s.show("normal run"); s.shot(tag + "_2_normal")
    check("Passed" in s.text()[14], "normal 1x run passes")
    s.press("right")
    s.press("start")
    s.wait_for("Passed", row=14) or s.wait_for("failed", row=14) or s.wait_for("Needs", row=14)
    s.show("double page"); s.shot(tag + "_3_double")
    if cgb:
        check("Passed" in s.text()[14], "double 2x run passes")
    else:
        check("Needs GBC/GBA" in s.text()[14], "DMG: double page says it needs GBC")
    for _ in range(12):
        s.press("down", after=6)
    s.show("scrolled"); s.shot(tag + "_4_scrolled")
    check("RAM DMA" in "".join(s.text()), "scrolling reaches the last test")
    ram = s.off()

    s = Session(ram, cgb)
    s.show("second boot"); s.shot(tag + "_5_prev")
    check("From boot 0001" in s.text()[16], "second boot: previous results from boot 1")
    check("Power-on" in s.text()[4] and "✓" in s.text()[4], "power-on test shown and passed")
    # loop mode: DMG cuts power mid-loop, CGB stops with SELECT
    s.combo("start", "a")
    s.wait_for("Loop1x 0002", row=14, frames=20000)
    s.show("loop 1x"); s.shot(tag + "_6_loop")
    if cgb:
        s.pb.button_press("select"); s.tick(400); s.pb.button_release("select"); s.tick(30)
        s.show("after loop")
    ram = s.off()

    s = Session(ram, cgb)
    s.show("third boot (after loop)")
    check(("Normal" if cgb else "Loop 1x") in s.text()[2],
          "last stop shows " + ("Normal (SELECT)" if cgb else "Loop 1x (power cut)"))
    check("Loop1x" in s.text()[15], "previous page shows loop counts")
    s.press("a")
    s.show("detail"); s.shot(tag + "_7_detail")
    s.press("b")
    s.press("select", hold=60, after=30)          # long hold must not close the menu
    s.show("hammer menu"); s.shot(tag + "_8_hammer")
    check("Hammer" in s.text()[15], "hammer menu stays open after a long SELECT hold")
    s.press("select")
    check("Hammer" not in s.text()[15], "SELECT closes the hammer menu")
    s.off()

for cgb in (False, True):
    run(cgb)
print("\n%d check(s) failed" % check.failed)
sys.exit(1 if check.failed else 0)
