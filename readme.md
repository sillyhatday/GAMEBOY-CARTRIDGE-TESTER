# GAMEBOY-CPLD-SRAM-2MB

>[!WARNING]
>This is completely AI generated, apart from the readme. You have been warned.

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


### :yellow_circle: In Progress


### :white_circle: To Do


## Description & Usage

Each test shows ✓ if it passed, or ✗ with a hex count of failed checks.

### ROM BANKS
Checks that all 128 ROM banks (2MB) can be selected and read. In the ROM, each high bank's number is written to `$4000`, its inverse at `$4001` and the number again at `$7FFF`.
The test selects each available ROM bank in sequence. When a bank is selected, the data in that bank ROM space is read back. The data expected back is simply the number of the ROM bank. This confirms the right bank is being read.
To check for issues with stuck data lines, the values in ROM at `$4001` are inverted. ROM bank `b00001100` would be read back as `b11110011`. If data line 3 or 4 were stuck high, this would be picked up. This also detects
if the extra address lines from the mapper are stuck or open. Any of these problems would return the wrong data value. Finally, reading data back from `7FFF` also checks the cartridge bus data lines as A0 to A13 will be high
vs low at `$4000`.

### ROM REG DEC (ROM register decode)
Checks that the mapper decodes the MBC5 ROM registers correctly:
- **2000–2FFF mirror:** the low bank register responds anywhere in that range, not just at `$2000`. Some CPLD mappers or flash carts don't listen to the full range. Nintendo said only to use `$2000` but not every developer listened.
- **Bit 8 at 3000–3FFF and D7 are ignored:** a 2MB cart only uses 7 bank bits, so bank 128 must wrap to bank 0, and so on. Exclusive to a 2MB cartridge.
- **Writes other addresses don't change the ROM bank number:** writes to the RAM enable range (0000–1FFF) or the RAM bank range (4000–7FFF) must leave the ROM bank alone. This catches decoding errors on A12–A14. It would cause game crashes or save corruption.
- **Bank 0 at 4000:** unlike MBC1, MBC5 lets bank 0 be mapped into the switchable window. Some CPLD mappers or flash carts might have lazy MBC5 implementation to improve MBC1 compatible games, at the cost of some MBC5 support. Different mapper mode detection tricks would pass this.

### RAM ENABLE
Checks the save RAM enable register (0000–1FFF):
- Writing `$0A` to the MBC at `$0000` enables RAM. Any other value must not enable RAM. Wrong values are tested.
- The register responds across 1000–1FFF as well, not just at `$0000`. Checks that this works even though Nintendo said not to do this in practice.
- Writes while RAM is disabled must never reach the RAM chip. The test writes to RAM while it should be disabled. RAM is re-enabled and checked to see if the data has changed. A failure here causes mass RAM corruption while writing ROM banks to the mapper.
- Writing the ROM or RAM bank registers must not change the enable state.

### RAM BANKS
Checks that the 32KB save RAM appears as 4 separate 8KB banks (32KB carts only). A unique marker is written to each bank and read back, wrong values could be bad mapper implementation or address/data lines stuck or open.
It also checks that the bank register responds up to `$5FFF` as it should, and that banks 4–15 alias banks 0–3 (MBC5 can read up to 128KB of RAM in 16 banks, values should repeat every 4 banks for 32KB).

### RAM DATA BUS
Writes walking 1s (`01, 02, 04 … 80`) and walking 0s (`FE, FD, FB … 7F`) to RAM and reads them back. This isolates each data line D0–D7. It will report back the exact data line that may have a problem. Shorted, open, stuck, etc. Great to find soldering issues.

### RAM ALL BYTES
Writes and verifies every byte of all 4 banks. Each byte's value is derived from its own address and bank. A fixed pattern can't catch address faults.
The full pass runs twice, with the pattern and then the inverse. Every bit of every cell in the RAM is tested as both 0 and 1. Great for testing Chinese FRAM chips.

### ROM/RAM MIX
Only useful for custom mappers with a shared AA14 address line. This test alternates ROM and RAM reads using every combination: odd and even ROM bank with each setting of RAM bank bit 1.
It catches a line that switches too slowly or keeps the wrong value. ROM is accessed, then RAM alternating. AA14 needs to change its state reliably when required.
A real MBC5 mapper has individual address lines to do this, so will always pass unless the chip is bad. This test alternates ROM and RAM reads using every combination: odd and even 
ROM bank with each setting of RAM bank bit 1. It catches a line that switches too slowly or keeps the wrong value.

### BACK-TO-BACK
In normal program code, the CPU fetches an instruction from ROM between RAM accesses. This time between accesses gives the FRAM time to recover between cycles, known as the precharge. FRAM unlike SRAM needs recovery time
between operations. Reading in FRAM is destructive, the data is moved to the output register and the precharge period puts the data back. It then gets ready for another operation. This test removes the gap in two ways:
- **Stack in cart RAM:** each PUSH or POP does two RAM accesses in consecutive cycles.
- **Code run from cart RAM:** instruction fetches and data accesses all go to RAM.

This really tests the speed of FRAM. Dodgy chips from China might fail here due to being out of spec or marginal. It can also point to a custom mapper being too slow due to the limited time available between operations.
It runs in all 4 banks. A failure here, with the earlier tests passing, points to FRAM /CE timing. SRAM will always pass this test if it passed earlier tests.

Note that this operation is performed by the CPU itself.

### DMA FROM RAM
This is similar to the previous test. This performs multiple multiple back to back writes to RAM using the sprite copier hardware. This is a real world test case where many games spend a lot of time copying sprite attribute data. 
It uses the Game Boy's OAM DMA to copy 160 bytes from cart RAM, then checks the copy. This is the longest unbroken run of RAM reads the hardware can make. Normally this is used to copy data from WRAM but sometimes is used to
copy data from RAM to OAM. Marginal FRAM or mapper software/hardware could be exposed here. On real hardware this can only mean bad hardware or damaged connections. Solder breaks, corrosion, etc.

### DOUBLE SPEED (GBC/GBA only)
Switches the CPU to double speed, which halves every bus cycle and the time the flash, FRAM and CPLD have to respond. It then reruns ROM BANKS, RAM ALL BYTES, ROM/RAM MIX, BACK-TO-BACK and DMA FROM RAM.
On a DMG or Pocket it shows `n/a`. It's the main timing-margin test, useful for slower parts such as the EPM7032S.

## Build Photos
TBC

## Software Versions Versions

| Version | Notes |
| ------- | ------ | ----- |
| V1.0 | Original |
| V1.1 |  |
| V1.2 |  |
| V1.3 |  |
| V1.4 |  |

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
