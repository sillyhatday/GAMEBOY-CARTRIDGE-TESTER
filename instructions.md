>[!NOTE]
> This is written by AI. I intend to go through and un-slop it some time. I hate how it reads.

# MBC5 Cart Test v1.6.1

A test ROM for MBC5 carts with 2MB ROM and 32KB save RAM. It was written for the CPLD MBC5 carts (FRAM and SRAM boards), but it runs on any MBC5 cart of that size. Carts with other ROM or RAM sizes will fail the decode and banking tests.

Flash `mbc5_cart_test.gb` (2MB) like any game and power on. It runs on DMG/Pocket (inverse highlights) and on GBC/GBA (colour, plus the double speed page).

> [!WARNING]
> The tests overwrite the cart's save RAM. Back up any save first.

---

## Quick start

1. Power on. The **Previous run** page shows what the last session found and waits for you.
2. Press **START** to run all 13 tests at normal speed.
3. Move to a failed test with **UP/DOWN** and press **A** to see the first failure and which line to check.
4. Fix the fault, power cycle, and the Previous run page shows the old results so you can compare.

---

## Pages

Use **LEFT/RIGHT** to change page. The page number is shown top right.

| Page | Name | What it shows |
| ---- | ---- | ------------- |
| 1/3 | Previous run | Results saved by the last session (1x and 2x columns, UP/DOWN scrolls), plus Boots, Save and Last stop. Shown at boot. |
| 2/3 | Normal 1x | All 13 tests, run at normal CPU speed |
| 3/3 | Double 2x | The same tests at double CPU speed (GBC/GBA only). Power-on shows n/a here. |

### Previous run header

| Field | Meaning |
| ----- | ------- |
| Boots | Power-on count, kept in save RAM (shown up to 9999) |
| Save `New` | First boot with this ROM, nothing to check yet |
| Save `✓ OK` | Canaries, boot counter and last-stop bytes survived the power cycle |
| Save `✗nnn` | That many (hex) save bytes changed while the power was off or cut. See [Save area](#save-area-and-power-cuts). |
| Last stop | How the previous session ended: `Normal`, `Rd hammer`, `Wr hammer`, `Loop 1x` or `Loop 2x`. A loop here means the power was cut in the middle of the loop. |

---

## Buttons

| Button | Action |
| ------ | ------ |
| START | Run the current page's tests (on Previous run, it runs Normal 1x) |
| UP/DOWN | Select a test |
| A | Detail: first failure of the selected test, both speeds (B goes back) |
| START + A | Loop mode at normal speed (hold START, press A) |
| START + B | Loop mode at double speed (GBC/GBA) |
| SELECT | Hammer menu: A = read hammer, B = write hammer, SELECT = back |

---

## Reading the results

### Result column

| Shown | Meaning |
| ----- | ------- |
| `✓ OK` | Every check in the test passed |
| `✗0012` | Failed. The number is a **hex count of failed checks** (here 18). Large counts mean a solid fault; a count of 1 or 2 usually means a marginal or intermittent one. |
| `n/a` | Test doesn't apply (Power-on on the 2x page, or the 2x page on a DMG) |
| `-` | Not run this session |

The summary bar shows `Passed` or `n failed` (the number of tests that failed, not checks).

### Detail screen (press A)

Shows the **first** failure of the selected test at each speed:

```
Normal 1x    ✗0003
  Bank 05 Addr 4F80
  Exp 06  Got 26
  Check line A13
```

| Line | Meaning |
| ---- | ------- |
| Bank | ROM or RAM bank selected when it failed |
| Addr | CPU address that was read or written |
| Exp / Got | The byte expected and the byte read back. XOR the two to see which data bits are wrong. |
| Last line | The diagnosis (below) |

### Diagnosis messages

| Message | Meaning | Check |
| ------- | ------- | ----- |
| `Check line A0`–`A13` | A CPU address line to the flash or RAM is open, shorted or bridged. The wrong byte came from an address with that one bit flipped. | Cart edge to flash/RAM pin for that line; bridges to the next pin |
| `Check line D0`–`D7` | Data bit stuck or wrong | Data line between edge, flash and RAM |
| `Check line RA14`–`RA20` | A ROM bank output from the mapper is wrong (RA14 = bank bit 0 … RA20 = bank bit 6) | CPLD output pin to flash, CPLD bank register logic |
| `Check line AA13` | RAM bank bit 0 wrong | CPLD AA13 output to RAM A13 |
| `Check line RRA14` | RAM bank bit 1 wrong | CPLD RRA14 output to RAM A14 (shared with flash A14 on the CPLD carts) |
| `$xx enabled RAM` | A value other than `$0A` written to 0000-1FFF turned the RAM on | RAM enable decode in the CPLD; a stuck data line can make a near value look like `$0A` |
| `ROM bank not 1` | At power-on, $4000 didn't hold bank 1 | Bank register power-up state / reset |
| `RAM on at boot` | Save RAM was readable before the ROM enabled it | RAM enable power-up state, RAM /CS gating |
| `RAM bank not 0` | First RAM enable didn't show bank 0 | RAM bank register power-up state |
| `Bank 0 maps to 1` | Selecting ROM bank 0 gave bank 1 (MBC1 behaviour) | Mapper firmware: MBC5 allows bank 0 at $4000 |
| `$3000 set ROM bank` | A write to $3000 (bank bit 8) changed the bank; on a 2MB cart it must not | Bit 8 handling / register address decode |
| `Stray write` | A write meant for WRAM, echo RAM or a mapper register reached the save RAM | RAM /CS decode (A13/A14/A15, console /CS) |
| `RRA14 switching` | Swapping between ROM and RAM accesses gave wrong data | RRA14 mux timing; RAM or flash A14 |
| `Stack in RAM` | Push/pop to cart RAM with no ROM fetch in between failed | FRAM /CE precharge, RAM /CS timing |
| `Code run from RAM` | Code running from cart RAM read back the wrong sum | As above |
| `Writes by RAM code` | Writes made by code running from cart RAM were wrong | As above, plus /WR timing |
| `Pushes by RAM code` | Pushes made by code running from cart RAM were wrong | As above |

---

## Tests

### 1. Power-on
Checks the mapper's state before the ROM writes anything: ROM bank 1 at $4000, RAM disabled, RAM bank 0 when first enabled. The RAM checks compare against the previous boot's canaries, so they only run from the second boot onwards. 1x only.

*Example problems:* registers powering up with random values (missing reset or Power-Up setting), RAM chip select active at power-on.

### 2. ROM banks
Reads all 128 ROM banks. Each bank has its number at $4000, the inverse at $4001 and the number again at $7FFF. The detail names the faulty ROM bank line (RA14–RA20).

*Example problems:* a CPLD bank output not soldered (half the banks mirror the other half), two bank lines bridged, wrong pin assignment in the .qsf, an MBC1-style bank 0 → 1 remap.

### 3. ROM regs
Checks register address decoding: the 2000-2FFF mirror, that $3000 (bank bit 8) and D7 are ignored on a 2MB cart, that writes to 0000-1FFF and 4000-7FFF don't move the ROM bank, and that bank 0 can be selected at $4000.

*Example problems:* the bank register responding to the wrong address range (missing A12/A13 in the decode), D7 not ignored.

### 4. ROM addr
Checks CPU address lines A0–A13 to the flash. Unique markers sit at $0F80 and at $0F80 with each single address bit flipped, in banks 1–127. The detail names the line.

*Example problems:* an open or bridged address pin on the flash, a cold joint at the cart edge.

### 5. RAM enable
Only $0A may enable the RAM. The one-bit-off values $0B, $08, $0E, $02, $1A, $2A, $4A and also $00, $7F and $FF must not. It also checks the 1000-1FFF mirror, that writes while disabled never land, and that the other registers don't change the enable. The detail names the value that wrongly enabled the RAM.

*Example problems:* enable decode only looking at the low nibble, a stuck data line, the enable latch reacting to other register writes.

> A RAM enable failure is a mapper fault, so it doesn't mark the saved record as "RAM faulty".

### 6. RAM banks
Checks that the 4 × 8KB banks are distinct (AA13 and RRA14), the 4000-5FFF mirror, and that banks 4–15 wrap to 0–3.

*Example problems:* AA13 or RRA14 not connected (banks alias in pairs), the bank register not latching.

### 7. Isolation
With the RAM enabled, writes to WRAM ($D000), echo RAM ($F000) and every mapper register range must not reach the save RAM.

*Example problems:* a RAM decode that ignores A13 or A14 (WRAM/echo writes leak into the cart), RAM /CS active during register writes, console /CS not used.

### 8. RAM data
Walking 1s and 0s on D0–D7, with a decoy write in between so bus capacitance can't fake a pass. The detail names the data line.

*Example problems:* an open data pin on the RAM, two data lines bridged.

### 9. RAM addr
RAM address lines A0–A12, using the same method as ROM addr, in all 4 banks.

*Example problems:* an open or bridged RAM address pin.

### 10. RAM bytes
Writes and checks every byte of all 4 banks with an address- and bank-unique pattern, then repeats it inverted.

*Example problems:* a faulty RAM chip, a stuck bit, address aliasing that the line tests didn't catch, a weak battery/supervisor on SRAM boards.

### 11. ROM/RAM
Alternates ROM and RAM reads with both settings of the shared RRA14 line. On the CPLD carts, flash A14 (ROM bank bit 0) and RAM A14 (RAM bank bit 1) share one pin, so the mapper has to switch it between every ROM and RAM access. A real MBC5 has separate lines and always passes.

*Example problems:* the RRA14 mux settling too slowly, the mux selecting on the wrong signal.

### 12. Back2back
RAM cycles with no ROM fetch between them, which matters for FRAM's /CE precharge time. It uses a stack in cart RAM, code run from cart RAM reading it, and code run from cart RAM writing and pushing to it, in all 4 banks.

*Example problems:* FRAM /CE not going high between accesses (RAM_CS not gated by console /CS or CLK), timing too tight at the edge of the FRAM spec. Often passes at 1x and fails at 2x.

> [!NOTE]
> Known issue: if the save RAM is dead or missing, the ROM can hang at this test, because it runs code from the RAM. Fixed in the next version.

### 13. RAM DMA
OAM DMA from cart RAM: 160 consecutive full-speed reads, from 2 pages × 4 banks.

*Example problems:* the same timing faults as Back2back, under the heaviest read load.

---

## Loop mode

**START + A** (1x) or **START + B** (2x) runs the tests again and again. Pass counts add up, "bad" counts the runs with any failure, and the first failure of each test is kept. Results are saved after every run, so cutting the power mid-loop still leaves them on the Previous run page. Hold **SELECT** to stop.

Use it for intermittent faults: press on the cart, flex the board, or warm a joint while it runs.

The status line shows `Loop1x rrrr bad bbbb` (runs and bad runs, in hex).

---

## Save area and power cuts

Every bank has a 16-byte canary pattern at $A000-$A00F, checked at each boot along with the boot counter and last-stop bytes. Plain power cycling (RAM disabled) is tested on every boot, so **Save** should always stay OK.

The hammer menu (**SELECT**) keeps the RAM busy so you can cut the power mid-access:

| Hammer | What it does | After power-on, expect |
| ------ | ------------ | ---------------------- |
| A Read | Reads the canaries non-stop | Save `OK`, Last stop `Rd hammer` |
| B Write | Writes scratch RAM (bank 3 $B000-$BFFF) non-stop | Save `OK` |

A Save failure (`✗nnn`) means bytes were corrupted on power loss. On SRAM boards, look at the supervisor (TPS3613) and the /CS gating; on FRAM boards, look at /CE behaviour while 5V falls. The canaries are repaired after a failure, so the next boot shows OK unless it happens again.

---

## Saved results

Results are saved to cart RAM after every run, in two copies (bank 0 and bank 3, which use different bank lines), each with a checksum. Every save is read back.

| Message | Meaning |
| ------- | ------- |
| `Saved, 1 copy bad` | One copy failed its read-back check |
| `Saved, readback bad` | Both copies failed their read-back check |
| `From boot nnnn` | Valid record from the previous boot |
| `Old: boot nnnn` | Valid, but from an earlier boot (the last save didn't happen) |
| `1 of 2 copies bad` | One copy failed its checksum (itself a sign of a RAM fault) |
| `RAM faulty that run` | RAM tests failed in that session, so treat the record as a hint |
| `Unreadable` | Both copies are corrupt |
| `No saved results` | First run, or the RAM isn't working at all |

---

## Save RAM map

$A000-$A13F of every bank is reserved; the tests only use $A140-$BFFF.

| Bank | Address | Contents |
| ---- | ------- | -------- |
| all | $A000-$A00F | Canaries |
| 0 | $A010-$A01B | Magic, boot counter, last stop |
| 0 and 3 | $A040-$A13B | Saved results |

---

## Rebuild

Needs SDCC 4.2+ and Python 3. With SDCC on its own on PATH:

```
python3 build.py
```

With GBDK-2020's bundled SDCC:

```
SDCC_BIN=<gbdk>/bin SDCC_CFLAGS=-I<gbdk>/include SDCC_LDFLAGS=-L<gbdk>/lib/sm83 python3 build.py
```

`test_emu.py` and `neg_test.py` re-run the emulator checks (`pip install pyboy`).

`font.h` is pre-generated by `genfont.py` from Adafruit GFX `glcdfont.c` (BSD licence, see `adafruit_gfx_license.txt`).
