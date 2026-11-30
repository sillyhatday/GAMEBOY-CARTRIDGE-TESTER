; Startup for the MBC5 cart test ROM (SDCC sdasgb syntax)
; The cartridge header (logo, title, checksums) is filled in by build.py.
;
; Before anything writes to the mapper, the power-on state is captured to HRAM:
;   $FFF0-$FFF2  bytes read at $4000, $4001, $7FFF   (expect bank 1: $01, $FE, $01)
;   $FFE0-$FFEF  $A000-$A00F read with RAM never enabled (should NOT be the canaries)
; main.c then enables RAM and checks the default RAM bank itself.
        .module crt0
        .globl  _main
        .globl  _boot_a

        .area   _HEADER (ABS)

        ; Bank-0 signature: with ROM bank 0 selected, $4000/$4001 read these.
        .org    0x0000
        .db     0x00, 0xFF

        .org    0x0100
        nop
        jp      init

        .org    0x0150
init:
        di
        ldh     (0xFD), a               ; boot ROM leaves $11 in A on GBC/GBA
        ld      sp, #0xE000

        ld      a, (0x4000)             ; power-on ROM bank markers
        ldh     (0xF0), a
        ld      a, (0x4001)
        ldh     (0xF1), a
        ld      a, (0x7FFF)
        ldh     (0xF2), a

        ld      hl, #0xA000             ; save RAM area, RAM not enabled yet
        ld      de, #0xFFE0
        ld      b, #16
1$:     ld      a, (hl+)
        ld      (de), a
        inc     e
        dec     b
        jr      nz, 1$

        ld      hl, #0xC000             ; clear WRAM (all C variables start at 0)
        ld      bc, #0x2000
2$:     xor     a
        ld      (hl+), a
        dec     bc
        ld      a, b
        or      c
        jr      nz, 2$

        ldh     a, (0xFD)
        ld      (_boot_a), a
        call    _main
3$:     jr      3$

        ; Area order for the linker
        .area   _HOME
        .area   _CODE
        .area   _INITIALIZER
        .area   _GSINIT
        .area   _GSFINAL
        .area   _DATA
_boot_a::
        .ds     1
        .area   _INITIALIZED
        .area   _BSEG
        .area   _BSS
        .area   _HEAP
