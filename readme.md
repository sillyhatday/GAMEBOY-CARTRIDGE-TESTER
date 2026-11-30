# GAMEBOY-CPLD-SRAM-2MB

>[!WARNING]
>This is completely AI generated, apart from the readme. You have been warned.

>[!NOTE]
> This is very untested. There will be bugs all over the place. Do not fully trust the clanker with your boi
>
## Introduction:

When building cartridges, I was tiered of reflashing different software to them to test them working. When finding issues I flop back and forth and have now had enough of it. I need the functionality built into one ROM.

AI took those different tests I like to use and built them into one piece of software. It's dead easy to use and visually intuitive.

It performs multiple tests such as: ROM BANKS, ROM REG DEC (ROM register decode), RAM ENABLE, RAM BANKS, RAM DATA BUS, RAM ALL BYTES, ROM/RAM MIX, BACK-TO-BACK, DMA FROM RAM, DOUBLE SPEED (GBC/GBA only).
Descriptions of these are below.

Project benefits:

- More tests than other test ROMs can do.
- All different test ROM features are built into one.
- Simple to use.
- Test your home built cart easier and faster.

## 🟦 Project State:

### :green_circle: Done
- Basic test ROM
- More advanced tests
- Better menu

### :yellow_circle: In Progress
- Documentation

### :white_circle: To Do
- Lots of testing on real hardware.
- Find bugs, eg a missing RAM chip can cause back2back to hang!
- More features
- Better UI layout

## Description & Usage

Each test shows ✓ if it passed, or ✗ with a hex count of failed checks.

>[!NOTE]
>Screenshots are a bit rough looking but on the real hardware they look just fine. You'll never need to run in an emulator. Here the emulators memory was modified to trigger each fault.

### POWER ON
Checks the mapper's state at power-on, before the test ROM has written anything to it. The state is captured the moment the ROM starts, so this result belongs to that power-on: re-running the tests shows the same capture, and a new power cycle gives a new one. Only run at normal speed (shows n/a on the double speed page).

ROM bank 1 at start: a real MBC5 powers up with bank 1 in the $4000-$7FFF window. The bytes at $4000, $4001 and $7FFF must be bank 1's markers. Some games assume this and never select a bank before reading it.
RAM disabled at start: save RAM is read at $A000-$A00F without enabling it. It must not return the save RAM's contents. RAM switched on from power-up means stray writes during power-on can corrupt saves.
RAM bank 0 at start: the first time RAM is enabled, before any bank is selected, it must show bank 0.

The RAM checks compare against marker bytes saved on the previous boot, so on the very first boot only the ROM bank is checked. A CPLD mapper that relies on its reset line, or whose registers come up in a random state, is caught here.

<img width="682" height="358" alt="00_power_on" src="https://github.com/user-attachments/assets/8e3d4259-7d7b-4d41-97d0-6cf24dd437d7" />

### ROM BANKS
Checks that all 128 ROM banks (2MB) can be selected and read. In the ROM, each high bank's number is written to `$4000`, its inverse at `$4001` and the number again at `$7FFF`.
The test selects each available ROM bank in sequence. When a bank is selected, the data in that bank ROM space is read back. The data expected back is simply the number of the ROM bank. This confirms the right bank is being read.
To check for issues with stuck data lines, the values in ROM at `$4001` are inverted. ROM bank `b00001100` would be read back as `b11110011`. If data line 3 or 4 were stuck high, this would be picked up. This also detects
if the extra address lines from the mapper are stuck or open. Any of these problems would return the wrong data value. Finally, reading data back from `7FFF` also checks the cartridge bus data lines as A0 to A13 will be high
vs low at `$4000`.

<img width="682" height="358" alt="01_rom_banks" src="https://github.com/user-attachments/assets/ad49f312-6e86-434b-a863-95bf88e21f54" />

### ROM REG DEC (ROM register decode)
Checks that the mapper decodes the MBC5 ROM registers correctly:
- **2000–2FFF mirror:** the low bank register responds anywhere in that range, not just at `$2000`. Some CPLD mappers or flash carts don't listen to the full range. Nintendo said only to use `$2000` but not every developer listened.
- **Bit 8 at 3000–3FFF and D7 are ignored:** a 2MB cart only uses 7 bank bits, so bank 128 must wrap to bank 0, and so on. Exclusive to a 2MB cartridge.
- **Writes other registers don't change the ROM bank:** writes to the RAM enable range (0000–1FFF) or the RAM bank range (4000–7FFF) must leave the ROM bank alone. This catches decoding errors on A12–A14. It would cause game crashes or save corruption.
- **Bank 0 at 4000:** unlike MBC1, MBC5 lets bank 0 be mapped into the switchable window. Some CPLD mappers or flash carts might have lazy MBC5 implementation to improve MBC1 compatible games, at the cost of some MBC5 support. Different mapper mode detection tricks would pass this.

<img width="682" height="358" alt="02_rom_regs" src="https://github.com/user-attachments/assets/93adca71-407b-40ed-a600-666cd74b9a87" />

### ROM ADDRESS
Checks the CPU address lines A0-A13 between the cartridge connector and the flash. Uses unique data patterns to locate a bad address line. Shorted, stuck, open, etc. ROM BANK test can miss this in a lot of cases.

<img width="682" height="358" alt="03_rom_addr" src="https://github.com/user-attachments/assets/876163eb-cb30-4bd6-8b22-13a90efd8c11" />

### RAM ENABLE
Checks the save RAM enable register (0000–1FFF):
- Writing `$0A` to the MBC at `$0000` enables RAM. Any other value must not enable RAM. Wrong values are tested.
- The register responds across 1000–1FFF as well, not just at `$0000`. Checks that this works even though Nintendo said not to do this in practice.
- Writes while RAM is disabled must never reach the RAM chip. The test writes to RAM while it should be disabled. RAM is re-enabled and checked to see if the data has changed. A failure here causes mass RAM corruption while writing ROM banks to the mapper.
- Writing the ROM or RAM bank registers must not change the enable state.

<img width="682" height="358" alt="04_ram_enable" src="https://github.com/user-attachments/assets/8c1d910f-5095-4e60-bc6f-6fc157fc685b" />

### RAM BANKS
Checks that the 32KB save RAM appears as 4 separate 8KB banks (32KB carts only). A unique marker is written to each bank and read back, wrong values could be bad mapper implementation or address/data lines stuck or open.
It also checks that the bank register responds up to `$5FFF` as it should, and that banks 4–15 alias banks 0–3 (MBC5 can read up to 128KB of RAM in 16 banks, values should repeat every 4 banks for 32KB).

<img width="682" height="358" alt="05_ram_banks" src="https://github.com/user-attachments/assets/203a7698-0b96-4a09-aa32-f1ad1f43267f" />

## RAM ISOLATION
Checks that nothing except a save RAM access reaches the save RAM. With RAM enabled, the test writes to the Game Boy's own work RAM ($D000), its echo ($F000) and every mapper register range, then checks the save RAM is unchanged in all 4 banks. The cartridge's /CS line is active for work RAM too, so a mapper whose RAM decode ignores A13 or A14 writes game variables straight into the save. That kind of fault corrupts saves quietly while games still seem to run.

<img width="682" height="358" alt="06_isolation" src="https://github.com/user-attachments/assets/908a354c-40a1-4275-95a4-a050567b1a22" />

### RAM DATA
Writes walking 1s (`01, 02, 04 … 80`) and walking 0s (`FE, FD, FB … 7F`) to RAM and reads them back. This isolates each data line D0–D7. It will report back the exact data line that may have a problem. Shorted, open, stuck, etc. Great to find soldering issues.

<img width="682" height="358" alt="07_ram_data" src="https://github.com/user-attachments/assets/6089630a-bdd2-443c-a1ef-7db141e4d08d" />

### RAM ADDRESS
Checks RAM address lines A0-A12 in each bank, the same way as ROM ADDRESS: unique values at $AF80 and at that address with each single address bit flipped.

<img width="682" height="358" alt="08_ram_addr" src="https://github.com/user-attachments/assets/574e1dd7-449c-42e9-b581-927b001143b7" />

### RAM BYTES
Writes and verifies every byte of all 4 banks. Each byte's value is derived from its own address and bank because a fixed pattern can't catch address faults.
The full pass runs twice, with the pattern and then the inverse, so every bit of every cell in the RAM is tested as both 0 and 1. Great for testing Chinese FRAM chips.

<img width="682" height="358" alt="09_ram_bytes" src="https://github.com/user-attachments/assets/a7081777-c11f-4a62-9c00-b438ccba4708" />

### ROM/RAM MIX
Only useful for mappers with a shared AA14 address line. This test alternates ROM and RAM reads using every combination: odd and even ROM bank with each setting of RAM bank bit 1.
It catches a line that switches too slowly or keeps the wrong value. ROM is accessed, then RAM alternating. AA14 needs to change its state reliably when required.
A real MBC5 mapper has individual address lines to do this, so will always pass unless the chip is bad. This test alternates ROM and RAM reads using every combination: odd and even 
ROM bank with each setting of RAM bank bit 1. It catches a line that switches too slowly or keeps the wrong value.

<img width="682" height="358" alt="10_rom_ram" src="https://github.com/user-attachments/assets/5442dacd-6ce1-4bd7-a558-c05ebcb61e25" />

### BACK-TO-BACK
In normal program code, the CPU fetches an instruction from ROM between RAM accesses. That gap gives FRAM time to recover between cycles. Unlike SRAM, FRAM needs its chip enable (/CE) to go high for a minimum time between accesses, known as the precharge.
FRAM reads are destructive internally: the data is restored as part of each access cycle, and the precharge time lets that complete before the next access starts. This test removes the gap in two ways:
- **Stack in cart RAM:** each PUSH or POP does two RAM accesses in consecutive cycles.
- **Code run from cart RAM:** instruction fetches and data reads all go to RAM.

This really tests the speed of the FRAM and the mapper. Dodgy chips from China might fail here due to being out of spec or marginal. It can also point to a custom mapper being too slow due to the limited time available between operations.
It runs in all 4 banks. A failure here, with the earlier tests passing, points to FRAM /CE timing. SRAM will always pass this test if it passed the earlier tests.

These accesses are all made by the CPU itself.

<img width="682" height="358" alt="11_back2back" src="https://github.com/user-attachments/assets/33b6cf22-ef0d-4ef4-a7c8-9644072d6675" />

### RAM DMA
This is similar to the previous test. This performs multiple multiple back to back reads from RAM using the sprite copier hardware. This is a real world test case where many games spend a lot of time copying sprite attribute data. 
It uses the Game Boy's OAM DMA to copy 160 bytes from cart RAM, then checks the copy. This is the longest unbroken run of RAM reads the hardware can make. Games normally use OAM DMA to copy sprite data from work RAM every frame, but some copy from cart RAM, so this is a real-world case. Marginal FRAM or a slow mapper could be exposed here. On a cart that passes the other RAM tests, a failure points to timing; on an original cart with SRAM it points to bad hardware or damaged connections, such as solder breaks or corrosion.

<img width="682" height="358" alt="12_ram_dma" src="https://github.com/user-attachments/assets/e5d41a58-59cd-4e17-a2ea-9dff1c59a9db" />

### DOUBLE SPEED (GBC/GBA only)
Switches the CPU to double speed, which halves every bus cycle and the time the flash, FRAM and CPLD have to respond. It then reruns ROM BANKS, RAM ALL BYTES, ROM/RAM MIX, BACK-TO-BACK and DMA FROM RAM.
On a DMG or Pocket it shows `n/a`. It's the main timing-margin test, useful for slower parts such as the EPM7032S.

<img width="682" height="358" alt="13_double_speed" src="https://github.com/user-attachments/assets/742345b1-06de-4c90-852b-c3c13516de01" />

## Realistic Faults

In reality one fault is likely to cause many errors. Below are a few examples of what might be expected.

### Double Speed Test Failure

Marginal components not up to spec with the speed rating. Factory reject (China FRAM), failing parts, bad mapper implementation, etc.

<img width="682" height="358" alt="a_ram_d3" src="https://github.com/user-attachments/assets/1c5200b8-abb3-4346-b698-5dae9f84a4f2" />

### Trace Held Low

Specific to my CPLD based cartridges, if the RRA14 is held low all the time, this would be the expected result.

<img width="682" height="358" alt="b_rra14_low" src="https://github.com/user-attachments/assets/86ec3b9c-68ef-4f41-bec1-2a774175c360" />

### Data Line Held High

Data line 3 is shorted to 5v or something else holding it high. Many many faults but RAM data shows suspected problem.

<img width="682" height="358" alt="c_slow_parts" src="https://github.com/user-attachments/assets/f29f30d0-f7a3-4afb-a20a-0a8e071e7730" />

## Software Versions Versions

| Version | Notes |
| ------- | ------ | ----- |
| V1.0 | Original |
| V1.1 | Back to back, DMA and double speed tests |
| V1.2 | Attempt to keep the screen from blanking, version skipped |
| V1.3 | Same as V1.1 with a better colour scheme |
| V1.4 | Pages added for each speed and save information. Many new tests added.
| V1.5 | Page layout adjustments for better clarity |
| V1.6 | Fixed page order, further adjusted page layout, button debounce adjustment |
| V1.6.1 | Bank 0 giving bank 1 is reported as "Bank 0 maps to 1" instead of a bad RA14 line; a $3000 write moving the ROM bank is named; RAM enable failure, no longer flags the record as "RAM faulty that run". |

## 🩷 Links

🛍️ Inside Gadgets Shop: https://shop.insidegadgets.com <br>
📎 Inside Gadgets GitHub: https://github.com/insidegadgets <br>
📷 Inside Gadgets Insta: https://www.instagram.com/inside.gadgets <br>
🖇️ Bytendo Mods GitHub: https://github.com/bytendomods <br>
🐭 Bucket Mouse: https://github.com/Bucket-Mouse <br>
🛒 Natalie Shop: https://nataliethenerd.com/ <br>
🤓 Natalie GitHub: https://github.com/natalie-lang/natalie <br>

Thanks to Xukkorz, Drew, Jamo, Alex, Deceptive Thinker, Natalie the Nerd & anyone else who I may have forgotten.

## License

This work is licensed under a Creative Commons Attribution-ShareAlike 4.0 International License. You are able to copy and redistribute the material in any medium or format, as well as remix, transform, or build upon the material for any purpose (even commercial) - but you must give appropriate credit, provide a link to the license, and indicate if any changes were made.
