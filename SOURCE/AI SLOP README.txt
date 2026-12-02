MBC5 CART TEST v1.6.1  -  test ROM for MBC5 carts with 2MB ROM and 32KB save RAM
================================================================================

Written for the CPLD MBC5 carts (FRAM and SRAM boards); runs on any MBC5 cart with 2MB ROM
and 32KB RAM. Other ROM/RAM sizes report failures on the decode and banking tests.
Flash mbc5_cart_test.gb (2MB) like any game and power on. Runs on DMG/Pocket (inverse
highlights) and GBC/GBA (colour, plus the double speed page).

Boot
----
At power-on the ROM records the mapper's power-on state, checks the save area and loads
the results saved by the previous session, then shows the Previous run page and waits.
Nothing runs until you press a button, so after fixing a joint you can power on and see
exactly what failed last time.

Pages (page number top right; LEFT/RIGHT to change)
-----
1/3 Previous run   diagnostic page, shown at boot: the last session's saved results (1x and
                   2x columns, UP/DOWN scrolls), plus
                     Boots      power-on count (shown up to 9999), kept in save RAM
                     Save       New (first run) / OK / x nnn = canary or counter bytes changed
                     Last stop  how the previous session ended: Normal / Rd hammer /
                                Wr hammer / Loop 1x / Loop 2x (a loop here = power cut mid-loop)
2/3 Normal 1x      all 13 tests on one screen, run at normal speed
3/3 Double 2x      the same tests at double CPU speed (GBC/GBA only)

Buttons (listed at the bottom of the test pages)
-------
START        run the current page's tests (on Previous run: runs Normal 1x)
UP/DOWN      select a test
A            first failure of the selected test, both speeds (B goes back)
START + A    loop mode at normal speed  (hold START, press A)
START + B    loop mode at double speed  (GBC/GBA)
SELECT       hammer menu: A read hammer, B write hammer, SELECT back

Results show OK, x + hex count of failed checks, n/a (not applicable) or - (not run).

Loop mode runs the tests again and again: pass counts add up, "bad" counts runs with any
failure, and the first failure of each test is kept. Use it for intermittent faults
(press on the cart, flex the board, warm a joint). Results are saved after every run, so
cutting power mid-loop still leaves them on the Previous page. Hold SELECT to stop.

Saved results
-------------
Results are saved to cart RAM after every run, in two copies (bank 0 and bank 3, which
use different bank lines), each with a checksum. Every save is read back.
  Saved, 1 copy bad      one copy failed its read-back check
  Saved, readback bad    both copies failed their read-back check
Previous page status:
  From boot nnnnnnnn     valid record from the previous boot
  Old: boot nnnnnnnn     valid, but from an earlier boot (the last save didn't happen)
  1 of 2 copies bad      one copy failed its checksum (itself a sign of a RAM fault)
  RAM faulty that run    RAM tests (other than RAM enable) failed in that session, so treat
                         the record as a hint
  Unreadable             both copies corrupt
  No saved results       first run, or the RAM isn't working at all

Tests
-----
  POWER-ON     state before anything is written: ROM bank 1 at $4000, RAM disabled,
               RAM bank 0 when first enabled. RAM checks need a previous boot. 1x only.
  ROM BANKS    all 128 banks: each has n at $4000, ~n at $4001, n at $7FFF.
               Detail names the ROM bank line (RA14-RA20).
  ROM REGS     2000-2FFF mirror, bit 8 at 3000 and D7 ignored (2MB wraps), writes to
               0000-1FFF / 4000-7FFF don't move the ROM bank, bank 0 selectable at 4000
  ROM ADDR     CPU address lines A0-A13 to the flash: unique markers at $0F80 and
               $0F80 with each single address bit flipped, banks 1-127. Detail names the line.
  RAM ENABLE   only $0A enables (one-bit-off values $0B,$08,$0E,$02,$1A,$2A,$4A and
               $00,$7F,$FF must not), 1000-1FFF mirror, writes while disabled never land,
               other registers don't change enable. Detail names the value that enabled RAM.
  RAM BANKS    4 distinct 8KB banks (AA13, RRA14), 5FFF mirror, banks 4-15 alias 0-3
  ISOLATION    with RAM enabled, writes to WRAM ($D000), echo RAM ($F000) and every mapper
               register range must not reach the save RAM (catches a RAM decode that
               ignores A13/A14 or responds to register writes)
  RAM DATA     walking 1s/0s on D0-D7. Detail names the data line.
  RAM ADDR     RAM address lines A0-A12, same method as ROM ADDR, in all 4 banks
  RAM BYTES    every byte of all 4 banks, address/bank-unique pattern, true + inverted
  ROM/RAM      alternating ROM/RAM reads with both parities of the shared RRA14 line
               (a real MBC5 has separate lines and always passes)
  BACK2BACK    RAM cycles with no ROM fetch between them (FRAM /CE precharge): stack in
               cart RAM, code run from cart RAM reading it, and code run from cart RAM
               writing and pushing to it, in all 4 banks
  RAM DMA      OAM DMA from cart RAM: 160 consecutive reads, 2 pages x 4 banks
The Double 2x page runs the same tests (except Power-on) at double CPU speed.

Hammers
-------
A (read)   reads the save canaries non-stop. Cut power any time, power on again and check
           Save area = OK and Last stop = Rd hammer.
B (write)  writes scratch RAM (bank 3 $B000-$BFFF) non-stop. Cut power, check Save area.
Plain power cycling (RAM disabled) is tested every boot: Save area should stay OK.
A Save area failure repairs the canaries, so the next boot shows OK unless it happens again.

Save RAM map
------------
$A000-$A13F of every bank is reserved; tests use $A140-$BFFF only.
  bank n  $A000-$A00F   canaries          bank 0  $A010-$A01B  boot counter + last stop
  banks 0 and 3  $A040-$A13B   saved results (v1.3 boot counts carry over)

Rebuild / extend
----------------
Needs SDCC 4.2+ and Python 3. SDCC on its own (sdcc.sourceforge.net) has everything on
PATH:   python build.py
GBDK-2020's bundled SDCC also works:
    SDCC_BIN=<gbdk>/bin SDCC_CFLAGS=-I<gbdk>/include SDCC_LDFLAGS=-L<gbdk>/lib/sm83 python3 build.py
Add a test: write  static uint16_t t_name(void)  that calls fail(exp, got, addr, bank, kind,
hint) for each failed check and returns t_err (or TEST_NA), then add it to tests[] in main.c
and raise NT. Names are max 10 characters. Saved results are stored by test index, so
adding tests changes the record layout (bump the "RSL4" magic). ~3.8KB of bank 0 is free.
font.h is pre-generated (genfont.py rebuilds it from Adafruit GFX glcdfont.c, BSD licence,
see adafruit_gfx_license.txt).
test_emu.py / neg_test.py re-run the emulator checks (pip install pyboy).

Changes
-------
v1.6.1 Clearer diagnosis: a bank 0 write giving bank 1 (MBC1-style) is reported as
      "Bank 0 maps to 1" instead of a bad RA14 line; a $3000 write moving the ROM bank
      is named; a RAM enable failure no longer flags the record as "RAM faulty that run".
v1.6  Previous run is page 1/3; its header fits on two lines (Boots + Save, Last stop) and
      the status line only appears when needed, so more results fit; darker button hints;
      buttons debounced (holding SELECT no longer closes the hammer menu).
v1.5  Layout: test pages show all 13 tests on one screen with the controls listed at
      the bottom; boots / save area / last stop only on the Previous run page; page
      number in the title bar; clearer hammer menu.
v1.4  Pages (1x / 2x / previous run), boot waits for input, saved results with two
      checked copies, first-failure detail naming the faulty line, loop mode, hammer menu,
      new tests: Power-on, ROM addr, Isolation, RAM addr, RAM-code writes in Back2back.
      Reserved save area grown to $A000-$A13F.
v1.3  v1.1 tests with the purple/pink colours (v1.2 reverted after crashing on hardware)
v1.1  Back-to-back, DMA and double speed tests; GBC colour mode
v1.0  First version
