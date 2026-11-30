/*
 * MBC5 cart test ROM v1.6.1  (2MB ROM, 32KB save RAM; written for the CPLD FRAM/SRAM carts)
 * Build: python3 build.py   (SDCC 4.2+ sm83 port)
 *
 * Pages (LEFT/RIGHT): Normal 1x, Double 2x (GBC/GBA), Previous run (saved results).
 * Boot shows the Previous page and waits. START runs the current page's tests,
 * START+A loops at 1x, START+B loops at 2x, A shows the selected test's first failure,
 * SELECT opens the hammer menu. UP/DOWN moves through the 13 tests.
 *
 * Save RAM map ($A000-$A13F of every bank is reserved; tests never touch it):
 *   bank n $A000-$A00F   16-byte canary pattern (checked every boot)
 *   bank 0 $A010-$A013   magic "CTST"
 *   bank 0 $A014-$A019   boot counter (24-bit LE) + complement
 *   bank 0 $A01A/$A01B   last-session mode + complement
 *   banks 0 and 3 $A040-$A13B   saved test results (two copies, checksummed)
 *   everything else      scratch for destructive tests
 *
 * ROM image (build.py): bank n has n at $4000, ~n at $4001, n at $7FFF, and address-line
 * markers at offset $0F80 and $0F80^(1<<k), k = 0..13.
 */
#include <stdint.h>
#include "font.h"

#define VERSION "1.6.1"

/* ---------- hardware ---------- */
#define REG(a)   (*(volatile uint8_t *)(a))
#define rP1      REG(0xFF00)
#define rNR52    REG(0xFF26)
#define rLCDC    REG(0xFF40)
#define rSCY     REG(0xFF42)
#define rSCX     REG(0xFF43)
#define rLY      REG(0xFF44)
#define rBGP     REG(0xFF47)
#define rKEY1    REG(0xFF4D)
#define rVBK     REG(0xFF4F)
#define rBCPS    REG(0xFF68)
#define rBCPD    REG(0xFF69)
#define rIE      REG(0xFFFF)

#define ROMX     ((volatile uint8_t *)0x4000)
#define SRAM     ((volatile uint8_t *)0xA000)
#define OAM      ((volatile uint8_t *)0xFE00)
#define HRAM     ((volatile uint8_t *)0xFF80)
#define PO_ROM   ((volatile uint8_t *)0xFFF0)   /* captured by crt0 */
#define PO_RAM   ((volatile uint8_t *)0xFFE0)

#define BTN_A      0x01
#define BTN_B      0x02
#define BTN_SELECT 0x04
#define BTN_START  0x08
#define BTN_RIGHT  0x10
#define BTN_LEFT   0x20
#define BTN_UP     0x40
#define BTN_DOWN   0x80

extern volatile uint8_t boot_a;     /* set by crt0: $11 on CGB/AGB */
static uint8_t is_cgb;

static void ram_enable(void)        { REG(0x0000) = 0x0A; }
static void ram_disable(void)       { REG(0x0000) = 0x00; }
static void set_rom_bank(uint8_t b) { REG(0x2000) = b; }
static void set_ram_bank(uint8_t b) { REG(0x4000) = b; }
static void mbc_defaults(void)      { REG(0x3000) = 0; REG(0x6000) = 0; set_rom_bank(1); set_ram_bank(0); ram_disable(); }

/* ---------- text screen ---------- */
#define COLS 20
#define ROWS 18
#define ROW_TITLE   0
#define ROW_SUMMARY 15      /* overlay rows (hammer menu / hammer status): 15-17 */
#define ROW_MENU1   16
#define ROW_MENU2   17
#define COL_RESULT  14

#define TILE_INV    96
#define TILE_EXTRA  192
#define CH_TICK     "\x80"
#define CH_CROSS    "\x81"
#define CH_RULE     0x82
#define CH_ARROW    "\x83"

enum { ST_NORM, ST_INV, ST_PASS, ST_FAIL, ST_DIM, ST_ACC, ST_HINT };
#define NSTYLES 7
static const uint8_t st_tiles[NSTYLES] = { 0, TILE_INV, 0, TILE_INV, 0, TILE_INV, 0 };

#define RGB(r, g, b) ((uint16_t)((r) | ((g) << 5) | ((b) << 10)))
static const uint16_t cgb_pal[NSTYLES][4] = {
    { RGB(31,29,31), RGB(24,20,26), RGB(14,10,18), RGB( 8, 2,12) },   /* normal: plum on pale pink */
    { RGB(31,31,31), RGB(26,20,28), RGB(20,10,24), RGB(15, 3,19) },   /* title bar: purple         */
    { RGB(31,29,31), RGB(20,28,20), RGB(10,22,10), RGB( 2,17, 6) },   /* pass: green               */
    { RGB(31,31,31), RGB(28,18,18), RGB(26,10,10), RGB(25, 3, 6) },   /* fail: red                 */
    { RGB(31,29,31), RGB(26,22,27), RGB(23,16,25), RGB(20,12,22) },   /* dim: mauve                */
    { RGB(31,31,31), RGB(31,22,27), RGB(31,16,24), RGB(30, 8,20) },   /* accent: pink              */
    { RGB(31,29,31), RGB(22,16,24), RGB(17,10,20), RGB(13, 5,16) },   /* hints: darker mauve       */
};

uint8_t screen[ROWS * COLS];        /* global so test_emu.py can read it */
static uint8_t attr[ROWS * COLS];
static uint8_t cx, cy, style;

static void lcd_off(void)
{
    if (rLCDC & 0x80) {
        while (rLY != 144) ;
        rLCDC = 0;
    }
}
static void lcd_on(void) { rLCDC = 0x91; }

static void copy_row(uint8_t r)
{
    uint8_t c, *s = screen + (uint16_t)r * COLS, *a = attr + (uint16_t)r * COLS;
    volatile uint8_t *d = (volatile uint8_t *)(0x9800 + (uint16_t)r * 32);
    for (c = 0; c < COLS; c++) d[c] = s[c];
    if (is_cgb) {
        rVBK = 1;
        for (c = 0; c < COLS; c++) d[c] = a[c];
        rVBK = 0;
    }
}

static void flush(void)                     /* full redraw (brief blank) */
{
    uint8_t r;
    lcd_off();
    for (r = 0; r < ROWS; r++) copy_row(r);
    lcd_on();
}

static void wait_vbl(void)
{
    if (rLCDC & 0x80) {
        while (rLY == 144) ;
        while (rLY != 144) ;
    }
}

static uint16_t ci;                         /* screen index of (cx, cy) */
static void at(uint8_t x, uint8_t y) { cx = x; cy = y; ci = (uint16_t)y * COLS + x; }
static void putch(char ch)
{
    uint8_t c = (uint8_t)ch, t;
    if (cx < COLS && cy < ROWS) {
        t = (c >= 0x80) ? (uint8_t)(TILE_EXTRA + c - 0x80) : (uint8_t)(c - 32 + st_tiles[style]);
        screen[ci] = t;
        attr[ci] = style;
    }
    cx++;
    ci++;
}
static void print(const char *s) { while (*s) putch(*s++); }
static void print_at(uint8_t x, uint8_t y, const char *s) { at(x, y); print(s); }
static void fill_row(uint8_t r, uint8_t st)
{
    uint8_t c;
    style = st;
    at(0, r);
    for (c = 0; c < COLS; c++) putch(' ');
}
static const char hx[] = "0123456789ABCDEF";
static void puthex4(uint8_t v)  { putch(hx[v & 15]); }
static void puthex8(uint8_t v)  { putch(hx[v >> 4]); putch(hx[v & 15]); }
static void puthex16(uint16_t v) { puthex8((uint8_t)(v >> 8)); puthex8((uint8_t)v); }
static void putdec(uint32_t v, uint8_t digits)       /* zero-padded decimal, no division */
{
    static const uint32_t p10[] = { 10000000UL, 1000000UL, 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    uint8_t i, d;
    for (i = 8 - digits; i < 8; i++) {
        d = 0;
        while (v >= p10[i]) { v -= p10[i]; d++; }
        putch((char)('0' + d));
    }
}
static void putdec_small(uint8_t v)                 /* 0..99, no leading zero */
{
    if (v >= 10) putdec(v, 2); else putdec(v, 1);
}

/* ---------- joypad ---------- */
static uint8_t joypad(void)
{
    uint8_t b, d;
    rP1 = 0x20;                 /* select d-pad */
    d = rP1; d = rP1;
    rP1 = 0x10;                 /* select buttons */
    b = rP1; b = rP1; b = rP1; b = rP1;
    rP1 = 0x30;
    return (uint8_t)((~b & 0x0F) | ((~d & 0x0F) << 4));
}
static void frame_wait(void)
{
    uint16_t i;
    if (rLCDC & 0x80) wait_vbl();
    else for (i = 0; i < 800; i++) __asm__("nop");
}
/* Wait until no button has been pressed for 6 frames in a row. Debounces real buttons and
 * ignores keyboard auto-repeat gaps in emulators. */
static void wait_release(void)
{
    uint8_t n = 0;
    while (n < 6) { frame_wait(); if (joypad()) n = 0; else n++; }
}

/* ---------- failure recording ---------- */
#define NT       13
#define TEST_NA  0xFFFF
#define CNT_MAX  0xFFFE

enum { K_NONE, K_ADDR, K_DATA, K_ROMBANK, K_RAMBANK, K_ENVAL, K_NOTE };
enum { N_ROMBANK1, N_RAMON, N_RAMBANK0, N_STRAY, N_RRA14, N_STACK, N_CODE, N_WRCODE, N_PUSHCODE,
       N_BANK0IS1, N_3000BANK };
static const char * const notes[] = {
    "ROM bank not 1", "RAM on at boot", "RAM bank not 0", "Stray write",
    "RRA14 switching", "Stack in RAM", "Code run from RAM", "Writes by RAM code",
    "Pushes by RAM code", "Bank 0 maps to 1", "$3000 set ROM bank"
};

typedef struct {            /* first failure of a test */
    uint8_t  exp, got;
    uint16_t addr;
    uint8_t  bank, kind, hv;
} detail_t;                 /* 7 bytes */

typedef struct {
    uint16_t count;         /* failed checks, TEST_NA = not applicable */
    detail_t d;
} result_t;                 /* 9 bytes */

static uint16_t t_err;
static detail_t t_det;

static void fail(uint8_t exp, uint8_t got, uint16_t addr, uint8_t bank, uint8_t kind, uint8_t hv)
{
    if (t_err == 0) {
        t_det.exp = exp; t_det.got = got; t_det.addr = addr;
        t_det.bank = bank; t_det.kind = kind; t_det.hv = hv;
    }
    if (t_err < CNT_MAX) t_err++;
}
static void fail_n(uint8_t n, uint16_t addr, uint8_t bank, uint8_t note)
{
    while (n--) fail(0, 0, addr, bank, K_NOTE, note);
}
static uint8_t lowbit(uint8_t x)
{
    uint8_t i = 0;
    if (!x) return 0;
    while (!(x & 1)) { x >>= 1; i++; }
    return i;
}

/* ---------- low-level helpers in assembly ---------- */
static uint16_t saved_sp;
static uint8_t  b2b_err;
static uint8_t  exec_sum;
static uint8_t  dma_src;

/* Stack in cart RAM ($A200-$A2FF): 128 PUSHes then 128 POPs checked against the sequence. */
static void stack_asm(void) __naked
{
    __asm
        ld      (_saved_sp), sp
        ld      sp, #0xA300
        ld      de, #0x5AA5
        ld      c, #128
    101$:
        push    de
        ld      a, e
        add     a, #0x03
        ld      e, a
        ld      a, d
        adc     a, #0x01
        ld      d, a
        dec     c
        jr      nz, 101$
        ld      c, #128
    102$:
        ld      a, e
        sub     a, #0x03
        ld      e, a
        ld      a, d
        sbc     a, #0x01
        ld      d, a
        pop     hl
        ld      a, l
        cp      a, e
        jr      nz, 103$
        ld      a, h
        cp      a, d
        jr      z, 104$
    103$:
        ld      a, (_b2b_err)
        inc     a
        ld      (_b2b_err), a
    104$:
        dec     c
        jr      nz, 102$
        ld      hl, #_saved_sp
        ld      a, (hl)
        inc     hl
        ld      h, (hl)
        ld      l, a
        ld      sp, hl
        ret
    __endasm;
}

/* Call RAM code at $A300 with the stack also in cart RAM (SP = $A3F0). */
static void call_ram_stack(void) __naked
{
    __asm
        ld      (_saved_sp), sp
        ld      sp, #0xA3F0
        call    0xA300
        ld      hl, #_saved_sp
        ld      a, (hl)
        inc     hl
        ld      h, (hl)
        ld      l, a
        ld      sp, hl
        ret
    __endasm;
}

/* OAM DMA must run from HRAM: copied to $FF80 at start-up, called with A = source page. */
static const uint8_t dma_hram_code[] = {
    0xE0, 0x46,         /* ldh  [$46], a  */
    0x3E, 0x28,         /* ld   a, 40     */
    0x3D,               /* dec  a         */
    0x20, 0xFD,         /* jr   nz, -3    */
    0xC9                /* ret            */
};
static void dma_asm(void) __naked
{
    __asm
        ld      a, (_dma_src)
        call    0xFF80
        ret
    __endasm;
}

/* Code executed from cart RAM ($A300): sums 64 bytes at $A400 (fetch + read back to back). */
static const uint8_t exec_code[] = {
    0x21, 0x00, 0xA4,   /* ld   hl, $A400    */
    0x06, 0x00,         /* ld   b, 0         */
    0x0E, 0x40,         /* ld   c, 64        */
    0x2A,               /* ld   a, [hl+]     */
    0x80,               /* add  a, b         */
    0x47,               /* ld   b, a         */
    0x0D,               /* dec  c            */
    0x20, 0xFA,         /* jr   nz, -6       */
    0x78,               /* ld   a, b         */
    0xEA, 0x00, 0x00,   /* ld   [exec_sum], a (address patched) */
    0xC9                /* ret               */
};

/* Code executed from cart RAM ($A300) that WRITES to cart RAM: fetch + write back to back.
 * Fills $A400-$A43F, then pushes 32 words onto the cart-RAM stack and pops them again. */
static const uint8_t exec_wr_code[] = {
    0x21, 0x00, 0xA4,   /*  0 ld   hl, $A400   */
    0x06, 0x5C,         /*  3 ld   b, $5C      */
    0x0E, 0x40,         /*  5 ld   c, 64       */
    0x79,               /*  7 ld   a, c        */
    0xA8,               /*  8 xor  b           */
    0x22,               /*  9 ld   [hl+], a    */
    0x0D,               /* 10 dec  c           */
    0x20, 0xFA,         /* 11 jr   nz, 7       */
    0x0E, 0x20,         /* 13 ld   c, 32       */
    0x11, 0xA5, 0x5A,   /* 15 ld   de, $5AA5   */
    0xD5,               /* 18 push de          */
    0x13,               /* 19 inc  de          */
    0x0D,               /* 20 dec  c           */
    0x20, 0xFB,         /* 21 jr   nz, 18      */
    0x0E, 0x20,         /* 23 ld   c, 32       */
    0xE1,               /* 25 pop  hl          */
    0x0D,               /* 26 dec  c           */
    0x20, 0xFC,         /* 27 jr   nz, 25      */
    0xC9                /* 29 ret              */
};

static void set_speed(uint8_t dbl)          /* CGB only */
{
    if (((rKEY1 & 0x80) ? 1 : 0) == dbl) return;
    lcd_off();
    rIE = 0;
    rP1 = 0x30;
    rKEY1 = 0x01;
    __asm__("stop");
}

/* ---------- persistence ---------- */
#define REC      (SRAM + 0x10)
#define MODE_NORMAL  0
#define MODE_RDHAM   1
#define MODE_WRHAM   2
#define MODE_LOOP1   3
#define MODE_LOOP2   4

static uint32_t boots;
static uint16_t save_err;
static uint8_t  first_boot, last_mode, canary0_ok;
static uint8_t  po_en[16];                   /* $A000-$A00F right after the first RAM enable */

static uint8_t canary(uint8_t b, uint8_t i) { return (uint8_t)(i * 0x3B) ^ (uint8_t)(b * 0x11) ^ 0xC3; }

static void write_mode(uint8_t m)            /* leaves RAM enabled, bank 0 */
{
    ram_enable();
    set_ram_bank(0);
    REC[10] = m;
    REC[11] = (uint8_t)~m;
}

static void persist_boot(void)
{
    static const uint8_t magic[4] = { 'C', 'T', 'S', 'T' };
    uint8_t b, i, e;

    ram_enable();
    set_ram_bank(0);
    last_mode = 0xFF;
    for (i = 0; i < 4; i++) if (REC[i] != magic[i]) first_boot = 1;

    if (!first_boot) {
        for (i = 0; i < 3; i++) if (REC[4 + i] != (uint8_t)~REC[7 + i]) save_err++;
        if (REC[11] == (uint8_t)~REC[10]) last_mode = REC[10]; else save_err++;
        boots = REC[4] | ((uint16_t)REC[5] << 8) | ((uint32_t)REC[6] << 16);
        for (b = 0; b < 4; b++) {
            set_ram_bank(b);
            e = 0;
            for (i = 0; i < 16; i++) if (SRAM[i] != canary(b, i)) e++;
            if (b == 0 && e == 0) canary0_ok = 1;
            save_err += e;
        }
    }

    boots = (boots + 1) & 0xFFFFFFUL;
    for (b = 0; b < 4; b++) {
        set_ram_bank(b);
        for (i = 0; i < 16; i++) SRAM[i] = canary(b, i);
    }
    set_ram_bank(0);
    for (i = 0; i < 4; i++) REC[i] = magic[i];
    REC[4] = (uint8_t)boots;         REC[7] = (uint8_t)~REC[4];
    REC[5] = (uint8_t)(boots >> 8);  REC[8] = (uint8_t)~REC[5];
    REC[6] = (uint8_t)(boots >> 16); REC[9] = (uint8_t)~REC[6];
    write_mode(MODE_NORMAL);
    ram_disable();
}

/* ---------- tests ----------
 * Each returns the number of failed checks (0 = pass, TEST_NA = not applicable) and
 * records the first failure in t_det via fail(). The runner restores ROM bank 1 /
 * RAM bank 0 / RAM off after every test. Tests never touch $A000-$A13F of any bank. */
#define SCR 0x140           /* first scratch offset in each RAM bank */

static uint16_t t_power(void)
{
    uint8_t i, m;
    if (is_cgb && (rKEY1 & 0x80)) return TEST_NA;   /* power-on state is a 1x-page result */
    if (PO_ROM[0] != 0x01) fail(0x01, PO_ROM[0], 0x4000, 0, K_NOTE, N_ROMBANK1);
    if (PO_ROM[1] != 0xFE) fail(0xFE, PO_ROM[1], 0x4001, 0, K_NOTE, N_ROMBANK1);
    if (PO_ROM[2] != 0x01) fail(0x01, PO_ROM[2], 0x7FFF, 0, K_NOTE, N_ROMBANK1);
    if (canary0_ok) {                       /* needs last boot's canaries to compare with */
        m = 0;
        for (i = 0; i < 16; i++) if (PO_RAM[i] == canary(0, i)) m++;
        if (m == 16) fail(0xFF, PO_RAM[0], 0xA000, 0, K_NOTE, N_RAMON);
        for (i = 0; i < 16; i++)
            if (po_en[i] != canary(0, i)) { fail(canary(0, i), po_en[i], 0xA000 + i, 0, K_NOTE, N_RAMBANK0); break; }
    }
    return t_err;
}

static void rb_check(uint8_t exp, uint8_t got, uint16_t addr, uint8_t n)
{
    uint8_t d = exp ^ got;
    if (!d) return;
    if (n == 0 && got == (uint8_t)(exp ^ 1))       /* bank 0 select mapped to bank 1 (MBC1-style) */
        fail(exp, got, addr, n, K_NOTE, N_BANK0IS1);
    else if (d & 0x7F) fail(exp, got, addr, n, K_ROMBANK, lowbit(d & 0x7F));
    else          fail(exp, got, addr, n, K_DATA, 7);
}

/* All 128 ROM banks map correctly (RA14..RA20 and the bank register's D0-D6). */
static uint16_t t_rom_banks(void)
{
    uint8_t n = 0;
    REG(0x3000) = 0;
    do {
        set_rom_bank(n);
        rb_check(n, ROMX[0], 0x4000, n);
        rb_check((uint8_t)~n, ROMX[1], 0x4001, n);
        rb_check(n, REG(0x7FFF), 0x7FFF, n);
    } while (++n < 128);
    return t_err;
}

/* Register address decoding: mirrors, ignored areas, D7 / bank bit 8. */
static void rr_check(uint8_t exp, uint16_t reg)
{
    uint8_t g = ROMX[0];
    if (g == exp) return;
    if (reg == 0x3000)                  fail(exp, g, reg, 0, K_NOTE, N_3000BANK);
    else if (exp == 0 && g == 1)        fail(exp, g, reg, 0, K_NOTE, N_BANK0IS1);
    else                                fail(exp, g, reg, 0, K_NONE, 0);
}
static uint16_t t_rom_decode(void)
{
    REG(0x2FFF) = 5;    rr_check(5, 0x2FFF);                /* 2000-2FFF mirror           */
    REG(0x3000) = 1;    rr_check(5, 0x3000);                /* bank bit 8: wraps in 2MB   */
    REG(0x3000) = 0;
    REG(0x2000) = 0x85; rr_check(5, 0x2000);                /* D7 unused for 2MB          */
    REG(0x2000) = 5;
    REG(0x6000) = 0x7E; REG(0x7FFF) = 0x7E; rr_check(5, 0x6000);   /* 6000-7FFF unused (bit 0
                                                     clear: an MBC1 stays in mode 0, no crash) */
    REG(0x4000) = 0x7F; REG(0x5FFF) = 0x7F; rr_check(5, 0x4000);   /* RAM bank reg        */
    REG(0x0000) = 0x0A; REG(0x1FFF) = 0x00; rr_check(5, 0x0000);   /* RAM enable reg      */
    REG(0x2000) = 0x7F; rr_check(0x7F, 0x2000);
    REG(0x2000) = 0x00; rr_check(0x00, 0x2000);             /* MBC5: bank 0 at 4000 OK    */
    return t_err;
}

/* ROM address lines A0-A13 (CPU to flash), checked in banks 1-127. */
static uint16_t t_rom_addr(void)
{
    uint8_t n, k, v, g, vb;
    uint16_t off;
    for (n = 1; n < 128; n++) {
        set_rom_bank(n);
        vb = (uint8_t)(n * 5 + 0xE1);
        g = ROMX[0x0F80];
        if (g != vb) {
            for (k = 0; k < 14; k++) if (g == (uint8_t)(n * 5 + k * 17 + 0x29)) break;
            fail(vb, g, 0x4F80, n, k < 14 ? K_ADDR : K_NONE, k);
        }
        for (k = 0; k < 14; k++) {
            off = 0x0F80 ^ ((uint16_t)1 << k);
            v = (uint8_t)(n * 5 + k * 17 + 0x29);
            g = ROMX[off];
            if (g != v) fail(v, g, 0x4000 + off, n, K_ADDR, k);
        }
    }
    return t_err;
}

/* RAM enable: only $0A enables (checks D0-D6), 1000-1FFF mirror, writes while disabled
 * never reach the RAM, other registers don't change enable. */
static uint16_t t_ram_enable(void)
{
    static const uint8_t no_enable[] = { 0x00, 0x0B, 0x08, 0x0E, 0x02, 0x1A, 0x2A, 0x4A, 0x7F, 0xFF };
    uint8_t i, g;

    set_ram_bank(0);
    ram_enable();
    SRAM[SCR] = 0x11;
    SRAM[SCR + 1] = 0x00;
    g = SRAM[SCR]; if (g != 0x11) fail(0x11, g, 0x0000, 0, K_NONE, 0);

    for (i = 0; i < sizeof(no_enable); i++) {
        ram_enable();
        SRAM[SCR] = 0x11;
        REG(0x0000) = no_enable[i];     /* must leave RAM disabled */
        SRAM[SCR] = 0xEE;               /* must not land           */
        ram_enable();
        g = SRAM[SCR]; if (g != 0x11) fail(0x11, g, 0x0000, 0, K_ENVAL, no_enable[i]);
    }

    REG(0x1FFF) = 0x0A; SRAM[SCR] = 0x44;   /* enable via mirror  */
    REG(0x1000) = 0x00; SRAM[SCR] = 0x55;   /* disable via mirror */
    ram_enable();
    g = SRAM[SCR]; if (g != 0x44) fail(0x44, g, 0x1000, 0, K_NONE, 0);

    REG(0x2000) = 0x00; REG(0x4000) = 0x00; REG(0x6000) = 0x00;   /* stays enabled  */
    SRAM[SCR] = 0x66;
    g = SRAM[SCR]; if (g != 0x66) fail(0x66, g, 0x2000, 0, K_NONE, 0);

    ram_disable();
    REG(0x2000) = 0x0A; REG(0x4000) = 0x0A; REG(0x4000) = 0x00;   /* stays disabled */
    REG(0x6000) = 0x0A; REG(0x7FFF) = 0x0A;
    SRAM[SCR] = 0x77;
    ram_enable();
    g = SRAM[SCR]; if (g != 0x66) fail(0x66, g, 0x2000, 0, K_NONE, 0);
    return t_err;
}

/* RAM bank select: 4 distinct banks (AA13, RRA14), 4000-5FFF mirror, upper bits ignored. */
static void rk_check(uint8_t exp, uint8_t b)
{
    uint8_t g = SRAM[SCR], d = (exp ^ g) & 3;
    if (g != exp) fail(exp, g, 0xA000 + SCR, b, d ? K_RAMBANK : K_NONE, lowbit(d));
}
static uint16_t t_ram_banks(void)
{
    uint8_t b;
    ram_enable();
    for (b = 0; b < 4; b++) { set_ram_bank(b); SRAM[SCR] = 0xB0 | b; }
    for (b = 0; b < 4; b++) { set_ram_bank(b); rk_check(0xB0 | b, b); }
    for (b = 0; b < 4; b++) { REG(0x5FFF) = b; rk_check(0xB0 | b, b); }
    for (b = 4; b < 16; b++) { set_ram_bank(b); rk_check(0xB0 | (b & 3), b); }
    return t_err;
}

/* RAM isolation: writes to WRAM $D000-$D3FF, echo RAM $F000-$F3FF and every mapper
 * register range must never reach the save RAM. Regions $A800-$ABFF and $B000-$B3FF
 * (the offsets those writes would land on) are checked in all 4 banks. */
static uint8_t isop(uint16_t off, uint8_t b) { return 0x80 | ((uint8_t)(off ^ (off >> 7) ^ (b * 0x2B)) & 0x7F); }
static void iso_region(uint8_t verify, uint16_t start)
{
    uint8_t b, g, e;
    uint16_t off;
    for (b = 0; b < 4; b++) {
        set_ram_bank(b);
        for (off = start; off < start + 0x400; off++) {
            e = isop(off, b);
            if (!verify) SRAM[off] = e;
            else if ((g = SRAM[off]) != e) fail(e, g, 0xA000 + off, b, (g & 0x80) ? K_NONE : K_NOTE, N_STRAY);
        }
    }
}
static uint16_t t_iso(void)
{
    uint8_t b;
    uint16_t i;
    volatile uint8_t *w = (volatile uint8_t *)0xD000;
    volatile uint8_t *e = (volatile uint8_t *)0xF000;
    ram_enable();
    iso_region(0, 0x0800);
    iso_region(0, 0x1000);
    for (b = 0; b < 4; b++) {
        set_ram_bank(b);
        for (i = 0; i < 0x400; i++) w[i] = (uint8_t)i & 0x7F;          /* WRAM (A13 = 0)  */
        for (i = 0; i < 0x400; i++) e[i] = (uint8_t)(i + 0x33) & 0x7F; /* echo (A13 = 1)  */
        for (i = 0; i < 0x400; i += 7) {                               /* mapper registers */
            REG(0x0800 + i) = 0x0A; REG(0x1000 + i) = 0x0A;
            REG(0x2800 + i) = 0x01; REG(0x3000 + i) = 0x00;
            REG(0x4800 + i) = b;    REG(0x5000 + i) = b;
            REG(0x6800 + i) = 0x5A; REG(0x7000 + i) = 0x5A;
        }
    }
    iso_region(1, 0x0800);
    iso_region(1, 0x1000);
    return t_err;
}

/* Data bus D0-D7 to the RAM: walking 1s and 0s (decoy write defeats bus capacitance). */
static void db_check(uint8_t v)
{
    uint8_t g = SRAM[SCR];
    if (g != v) fail(v, g, 0xA000 + SCR, 0, K_DATA, lowbit(v ^ g));
}
static uint16_t t_data_bus(void)
{
    uint8_t i, v;
    ram_enable();
    set_ram_bank(0);
    for (i = 0; i < 8; i++) {
        v = (uint8_t)(1 << i);
        SRAM[SCR] = v;           SRAM[SCR + 1] = (uint8_t)~v; db_check(v);
        SRAM[SCR] = (uint8_t)~v; SRAM[SCR + 1] = v;           db_check((uint8_t)~v);
    }
    return t_err;
}

/* RAM address lines A0-A12: base $0F80 and $0F80^(1<<k) hold unique values, in each bank. */
static uint16_t t_ram_addr(void)
{
    uint8_t b, k, v, g, vb;
    uint16_t off;
    ram_enable();
    for (b = 0; b < 4; b++) {
        set_ram_bank(b);
        vb = (uint8_t)(0xF1 + b * 0x31);
        SRAM[0x0F80] = vb;
        for (k = 0; k < 13; k++) SRAM[0x0F80 ^ ((uint16_t)1 << k)] = (uint8_t)(0x05 + k * 19 + b * 0x31);
        g = SRAM[0x0F80];
        if (g != vb) {
            for (k = 0; k < 13; k++) if (g == (uint8_t)(0x05 + k * 19 + b * 0x31)) break;
            fail(vb, g, 0xAF80, b, k < 13 ? K_ADDR : K_NONE, k);
        }
        for (k = 0; k < 13; k++) {
            off = 0x0F80 ^ ((uint16_t)1 << k);
            v = (uint8_t)(0x05 + k * 19 + b * 0x31);
            g = SRAM[off];
            if (g != v) fail(v, g, 0xA000 + off, b, K_ADDR, k);
        }
    }
    return t_err;
}

/* Fill (verify=0) or check (verify=1) all four banks with an address/bank-unique pattern. */
static void ram_pattern(uint8_t verify, uint8_t x)
{
    uint8_t b, hi, lo, base, e, g;
    volatile uint8_t *p;
    for (b = 0; b < 4; b++) {
        set_ram_bank(b);
        p = SRAM + SCR;
        for (hi = 0xA1; hi < 0xC0; hi++) {
            base = (uint8_t)(hi + b * 0x55) ^ x;
            lo = (hi == 0xA1) ? 0x40 : 0x00;
            do {
                e = (uint8_t)(lo ^ base);
                if (verify) { if ((g = *p) != e) fail(e, g, (uint16_t)p, b, K_NONE, 0); }
                else        *p = e;
                p++;
            } while (++lo);
        }
    }
}

/* Every byte of all 4 banks (A0-A12 + bank lines, no aliasing), true and inverted. */
static uint16_t t_ram_full(void)
{
    ram_enable();
    ram_pattern(0, 0x00); ram_pattern(1, 0x00);
    ram_pattern(0, 0xFF); ram_pattern(1, 0xFF);
    return t_err;
}

/* RRA14 is shared by flash A14 (ROM bank bit 0) and RAM A14 (RAM bank bit 1):
 * alternate ROM and RAM reads with both parities of each. */
static uint16_t t_rom_ram_mix(void)
{
    static const uint8_t rbs[] = { 0x55, 0x2A, 0x7F, 0x01, 0x40 };
    uint8_t i, b, k, rb, tag, g;
    ram_enable();
    for (i = 0; i < sizeof(rbs); i++) {
        rb = rbs[i];
        set_rom_bank(rb);
        for (b = 0; b < 4; b++) {
            set_ram_bank(b);
            tag = rb ^ (uint8_t)(b * 0x11);
            SRAM[SCR + 0x10] = tag;
            for (k = 0; k < 64; k++) {
                if ((g = ROMX[0]) != rb)             fail(rb, g, 0x4000, rb, K_NOTE, N_RRA14);
                if ((g = SRAM[SCR + 0x10]) != tag)   fail(tag, g, 0xA000 + SCR + 0x10, b, K_NOTE, N_RRA14);
            }
        }
    }
    return t_err;
}

/* Back-to-back RAM cycles (no ROM fetch in between, so /CE precharge matters):
 * stack in RAM, code executed from RAM reading RAM, and RAM code writing/pushing to RAM. */
static uint16_t t_b2b(void)
{
    uint16_t sa = (uint16_t)&exec_sum, w;
    uint8_t b, i, v, sum, g;
    volatile uint8_t *p;
    ram_enable();
    for (b = 0; b < 4; b++) {
        set_ram_bank(b);
        b2b_err = 0;
        stack_asm();
        fail_n(b2b_err, 0xA200, b, N_STACK);

        sum = 0;
        for (i = 0; i < 64; i++) { v = (uint8_t)(i * 13 + b * 0x71 + 7); SRAM[0x400 + i] = v; sum += v; }
        p = SRAM + 0x300;
        for (i = 0; i < sizeof(exec_code); i++) p[i] = exec_code[i];
        p[15] = (uint8_t)sa;
        p[16] = (uint8_t)(sa >> 8);
        exec_sum = (uint8_t)~sum;
        ((void (*)(void))0xA300)();
        if (exec_sum != sum) fail(sum, exec_sum, 0xA300, b, K_NOTE, N_CODE);

        for (i = 0; i < 64; i++) SRAM[0x400 + i] = 0xFF;
        for (i = 0; i < 0x40; i++) SRAM[0x3AE + i] = 0xFF;
        for (i = 0; i < sizeof(exec_wr_code); i++) p[i] = exec_wr_code[i];
        call_ram_stack();
        for (i = 0; i < 64; i++) {                  /* fill: $A400+j = (64-j) ^ $5C */
            v = (uint8_t)(64 - i) ^ 0x5C;
            if ((g = SRAM[0x400 + i]) != v) fail(v, g, 0xA400 + i, b, K_NOTE, N_WRCODE);
        }
        for (i = 0; i < 32; i++) {                  /* push k at $A3EC-2k: $5AA5+k */
            w = 0x5AA5 + i;
            if ((g = SRAM[0x3EC - 2 * i]) != (uint8_t)w)        fail((uint8_t)w, g, 0xA3EC - 2 * i, b, K_NOTE, N_PUSHCODE);
            if ((g = SRAM[0x3ED - 2 * i]) != (uint8_t)(w >> 8)) fail((uint8_t)(w >> 8), g, 0xA3ED - 2 * i, b, K_NOTE, N_PUSHCODE);
        }
    }
    return t_err;
}

/* OAM DMA from cart RAM: 160 back-to-back reads at full speed, from two pages per bank. */
static uint16_t t_dma(void)
{
    static const uint8_t pages[] = { 0xA5, 0xB7 };
    uint8_t b, k, i, pg, x, g;
    volatile uint8_t *s;
    ram_enable();
    lcd_off();                              /* so OAM can be read back */
    for (b = 0; b < 4; b++) {
        set_ram_bank(b);
        for (k = 0; k < 2; k++) {
            pg = pages[k];
            x = (uint8_t)(b * 0x35) ^ pg;
            s = (volatile uint8_t *)((uint16_t)pg << 8);
            for (i = 0; i < 160; i++) { s[i] = i ^ x; OAM[i] = (uint8_t)~(i ^ x); }
            dma_src = pg;
            dma_asm();
            for (i = 0; i < 160; i++)
                if ((g = OAM[i]) != (uint8_t)(i ^ x)) fail(i ^ x, g, ((uint16_t)pg << 8) + i, b, K_NONE, 0);
        }
    }
    for (i = 0; i < 160; i++) OAM[i] = 0;
    return t_err;
}

typedef uint16_t (*test_fn)(void);
typedef struct { const char *name; test_fn fn; } test_t;

/* Add new tests here (name max 10 chars). Results are saved by index. */
static const test_t tests[NT] = {
    { "Power-on",   t_power       },
    { "ROM banks",  t_rom_banks   },
    { "ROM regs",   t_rom_decode  },
    { "ROM addr",   t_rom_addr    },
    { "RAM enable", t_ram_enable  },
    { "RAM banks",  t_ram_banks   },
    { "Isolation",  t_iso         },
    { "RAM data",   t_data_bus    },
    { "RAM addr",   t_ram_addr    },
    { "RAM bytes",  t_ram_full    },
    { "ROM/RAM",    t_rom_ram_mix },
    { "Back2back",  t_b2b         },
    { "RAM DMA",    t_dma         },
};
#define FIRST_RAM_TEST 4

/* ---------- results + saved record ---------- */
typedef struct {
    uint8_t  magic[4];      /* "RSL4" */
    uint8_t  boot[3];
    uint8_t  ran;           /* bit0 = 1x run, bit1 = 2x run */
    uint8_t  loop;          /* 0 none, 1 = loop 1x, 2 = loop 2x */
    uint8_t  pad;
    uint16_t runs, badruns;
    result_t r[2][NT];
    uint16_t sum, nsum;
} record_t;                 /* 252 bytes, saved at $A040 in banks 0 and 3 */

#define REC_OFF   0x40
#define REC_BODY  (sizeof(record_t) - 4)

static record_t cur;        /* this session */
static record_t prev;       /* loaded at boot */
static record_t tmp;
static uint8_t  save_status;    /* 0 ok, 1 one copy bad, 2 both bad, 0xFF = not saved yet */

enum { PS_NONE, PS_UNREAD, PS_VALID, PS_OLD };
static uint8_t prev_status, prev_onebad;

static uint16_t rec_sum(const record_t *r)
{
    const uint8_t *p = (const uint8_t *)r;
    uint16_t s = 0x1234, i;
    for (i = 0; i < REC_BODY; i++) s += p[i] + (uint8_t)i;
    return s;
}
static uint8_t rec_magic(const record_t *r)
{
    return r->magic[0] == 'R' && r->magic[1] == 'S' && r->magic[2] == 'L' && r->magic[3] == '4';
}
static uint8_t rec_valid(const record_t *r)
{
    uint16_t s = rec_sum(r);
    return rec_magic(r) && r->sum == s && r->nsum == (uint16_t)~s;
}
static void rec_read(record_t *r, uint8_t bank)
{
    uint8_t *p = (uint8_t *)r;
    uint16_t i;
    set_ram_bank(bank);
    for (i = 0; i < sizeof(record_t); i++) p[i] = SRAM[REC_OFF + i];
}
static uint8_t rec_write_check(const record_t *r, uint8_t bank)   /* returns 1 if read-back bad */
{
    const uint8_t *p = (const uint8_t *)r;
    uint16_t i;
    uint8_t bad = 0;
    set_ram_bank(bank);
    for (i = 0; i < sizeof(record_t); i++) SRAM[REC_OFF + i] = p[i];
    for (i = 0; i < sizeof(record_t); i++) if (SRAM[REC_OFF + i] != p[i]) bad = 1;
    return bad;
}

static void load_prev(void)
{
    uint8_t v0, v1, m;
    uint32_t pb;
    ram_enable();
    rec_read(&prev, 0);
    rec_read(&tmp, 3);
    ram_disable();
    set_ram_bank(0);
    v0 = rec_valid(&prev);
    v1 = rec_valid(&tmp);
    m = rec_magic(&prev) || rec_magic(&tmp);
    prev_onebad = (uint8_t)(v0 != v1);
    if (!v0 && v1) prev = tmp;
    if (v0 || v1) {
        pb = prev.boot[0] | ((uint16_t)prev.boot[1] << 8) | ((uint32_t)prev.boot[2] << 16);
        prev_status = (pb + 1 == boots) ? PS_VALID : PS_OLD;
    } else {
        prev_status = m ? PS_UNREAD : PS_NONE;
        prev_onebad = 0;
    }
}

static void save_results(void)
{
    uint16_t s;
    cur.magic[0] = 'R'; cur.magic[1] = 'S'; cur.magic[2] = 'L'; cur.magic[3] = '4';
    cur.boot[0] = (uint8_t)boots; cur.boot[1] = (uint8_t)(boots >> 8); cur.boot[2] = (uint8_t)(boots >> 16);
    s = rec_sum(&cur);
    cur.sum = s;
    cur.nsum = (uint16_t)~s;
    ram_enable();
    save_status = rec_write_check(&cur, 0) + rec_write_check(&cur, 3);
    ram_disable();
    set_ram_bank(0);
}

/* ---------- screens ---------- */
enum { P_NORM, P_DBL, P_PREV };
static uint8_t page, cursor, top;
static uint8_t row_t0, n_vis, row_sum;     /* layout of the current page */

/* Previous page: header rows 1-3, 11-12 test rows (scrolling), optional status line 15,
 * summary 16, help 17.
 * Test pages:    tests in rows 1-13 (all visible), summary 14, help 15-17. */
static uint8_t prev_note(void);
static void set_layout(void)
{
    if (page == P_PREV) { row_t0 = 4; n_vis = prev_note() ? 11 : 12; row_sum = 16; }
    else                { row_t0 = 1; n_vis = NT; row_sum = 14; top = 0; }
    if (cursor < top) top = cursor;
    if (cursor >= top + n_vis) top = cursor - n_vis + 1;
}

static void title_bar(const char *t, uint8_t pg)     /* pg = page number 1-3, 0 = none */
{
    fill_row(ROW_TITLE, ST_INV);
    print_at(1, ROW_TITLE, t);
    if (pg) { at(16, ROW_TITLE); putch((char)('0' + pg)); print("/3"); }
}

static void show_header(void)          /* Previous run page only: rows 1-3 */
{
    uint8_t c;
    fill_row(1, ST_NORM); print_at(0, 1, "Boots");
    at(6, 1); putdec(boots > 9999 ? 9999 : boots, 4);
    print_at(11, 1, "Save");
    at(16, 1);
    if (first_boot)         { style = ST_DIM;  print("New"); }
    else if (save_err == 0) { style = ST_PASS; print(CH_TICK " OK"); }
    else                    { style = ST_FAIL; print(CH_CROSS); puthex4((uint8_t)((save_err > 0xFFF ? 0xFFF : save_err) >> 8)); puthex8((uint8_t)(save_err > 0xFFF ? 0xFFF : save_err)); }

    fill_row(2, ST_NORM); print_at(0, 2, "Last stop");
    at(11, 2);
    style = ST_DIM;
    if (first_boot)                    print("-");
    else if (last_mode == MODE_NORMAL) print("Normal");
    else if (last_mode == MODE_RDHAM)  print("Rd hammer");
    else if (last_mode == MODE_WRHAM)  print("Wr hammer");
    else if (last_mode == MODE_LOOP1)  print("Loop 1x");
    else if (last_mode == MODE_LOOP2)  print("Loop 2x");
    else                               print("?");

    style = ST_DIM;
    at(0, 3);
    for (c = 0; c < COLS; c++) putch((char)CH_RULE);
    print_at(1, 3, "v" VERSION);
    print_at(12, 3, "1x");
    print_at(16, 3, "2x");
}

static void result_wide(const result_t *r, uint8_t ran)     /* 1x/2x pages, at cursor */
{
    if (!ran)                      { style = ST_DIM;  print("-    "); }
    else if (r->count == TEST_NA)  { style = ST_DIM;  print("n/a  "); }
    else if (r->count == 0)        { style = ST_PASS; print(CH_TICK " OK "); }
    else                           { style = ST_FAIL; print(CH_CROSS); puthex16(r->count); }
}
static void result_cell(const result_t *r, uint8_t ran)     /* Previous page, 4 chars */
{
    uint16_t c = r->count;
    if (!ran)                 { style = ST_DIM;  print("-   "); }
    else if (c == TEST_NA)    { style = ST_DIM;  print("n/a "); }
    else if (c == 0)          { style = ST_PASS; print(CH_TICK "   "); }
    else {
        style = ST_FAIL; print(CH_CROSS);
        if (c > 0xFFF) c = 0xFFF;
        puthex4((uint8_t)(c >> 8)); puthex8((uint8_t)c);
    }
}

static void draw_test_row(uint8_t i)
{
    uint8_t row = row_t0 + i - top;
    const record_t *r = (page == P_PREV) ? &prev : &cur;
    uint8_t prev_ok = (page != P_PREV) || prev_status == PS_VALID || prev_status == PS_OLD;
    fill_row(row, ST_NORM);
    if (i == cursor) { style = ST_ACC; print_at(0, row, CH_ARROW); }
    style = ST_NORM; print_at(1, row, tests[i].name);
    if (page == P_PREV) {
        at(12, row); result_cell(&r->r[0][i], prev_ok && (r->ran & 1));
        at(16, row); result_cell(&r->r[1][i], prev_ok && (r->ran & 2));
    } else {
        at(COL_RESULT, row); result_wide(&r->r[page][i], cur.ran & (1 << page));
    }
}

static uint8_t count_fails(const record_t *r, uint8_t s)
{
    uint8_t i, f = 0;
    for (i = 0; i < NT; i++) if (r->r[s][i].count && r->r[s][i].count != TEST_NA) f++;
    return f;
}
static uint8_t ram_faulty(const record_t *r)
{
    uint8_t i, s;
    for (s = 0; s < 2; s++)
        for (i = FIRST_RAM_TEST + 1; i < NT; i++)      /* RAM enable excluded: mapper decode */
            if ((r->ran & (1 << s)) && r->r[s][i].count && r->r[s][i].count != TEST_NA) return 1;
    return 0;
}

static void show_loop_line(uint8_t row, const record_t *r)
{
    fill_row(row, ST_NORM);
    style = ST_DIM;
    print_at(0, row, r->loop == 2 ? "Loop2x " : "Loop1x ");
    puthex16(r->runs); print(" bad "); puthex16(r->badruns);
}

static void show_summary(void)
{
    uint8_t f;
    uint32_t pb;
    fill_row(row_sum, ST_INV);
    if (page == P_PREV) {
        pb = prev.boot[0] | ((uint16_t)prev.boot[1] << 8) | ((uint32_t)prev.boot[2] << 16);
        if (prev_status == PS_NONE)        print_at(1, row_sum, "No saved results");
        else if (prev_status == PS_UNREAD) { fill_row(row_sum, ST_FAIL); print_at(1, row_sum, "Unreadable"); }
        else {
            print_at(1, row_sum, prev_status == PS_OLD ? "Old: boot " : "From boot ");
            putdec(pb > 9999 ? 9999 : pb, 4);
        }
        return;
    }
    if (page == P_DBL && !is_cgb)       { print_at(1, row_sum, "Needs GBC/GBA"); return; }
    if (!(cur.ran & (1 << page)))      { print_at(1, row_sum, "START to run"); return; }
    f = count_fails(&cur, page);
    if (f == 0) { fill_row(row_sum, ST_ACC); print_at(1, row_sum, "Passed"); }
    else { fill_row(row_sum, ST_FAIL); at(1, row_sum); putdec_small(f); print(" failed"); }
}

static void save_msg(uint8_t row)
{
    fill_row(row, ST_FAIL);
    print_at(1, row, save_status == 1 ? "Saved, 1 copy bad" : "Saved, readback bad");
}

/* Previous page status line: 0 none, 1 save msg, 2 copy bad, 3 RAM faulty, 4 loop */
static uint8_t prev_note(void)
{
    if (save_status) return 1;
    if (prev_status < PS_VALID) return 0;
    if (prev_onebad) return 2;
    if (ram_faulty(&prev)) return 3;
    if (prev.loop) return 4;
    return 0;
}

static void show_help(void)
{
    uint8_t r, n;
    for (r = row_sum + 1; r < ROWS; r++) fill_row(r, ST_NORM);
    if (page == P_PREV) {
        n = prev_note();
        if (n == 1)      save_msg(15);
        else if (n == 2) { fill_row(15, ST_FAIL); print_at(1, 15, "1 of 2 copies bad"); }
        else if (n == 3) { fill_row(15, ST_FAIL); print_at(1, 15, "RAM faulty that run"); }
        else if (n == 4) show_loop_line(15, &prev);
        style = ST_HINT; print_at(0, 17, "START run  ^v scroll");
        return;
    }
    if (save_status) save_msg(15);
    else { style = ST_HINT; print_at(1, 15, "START run  A detail"); }
    style = ST_HINT;
    print_at(0, 16, "START+A/B loop 1x/2x");
    print_at(0, 17, "SELECT hammer menu");
}

static void draw_page(void)
{
    uint8_t i;
    static const char * const titles[] = { "Normal 1x", "Double 2x", "Previous run" };
    set_layout();
    for (i = 1; i < ROWS; i++) fill_row(i, ST_NORM);
    title_bar(titles[page], page == P_PREV ? 1 : page + 2);
    if (page == P_PREV) show_header();
    for (i = top; i < top + n_vis; i++) draw_test_row(i);
    show_summary();
    show_help();
    flush();
}

/* Run one speed's tests. acc = loop mode (add counts, keep first failure). Returns tests
 * failed in this run, or 0xFF if SELECT aborted a loop. */
static uint8_t run_suite(uint8_t s, uint8_t acc)
{
    uint8_t i, fails = 0, row, abort = 0;
    uint16_t e, c;
    result_t *r;
    cur.ran |= (uint8_t)(1 << s);
    if (s == 1 && is_cgb) set_speed(1);
    for (i = 0; i < NT; i++) {
        r = &cur.r[s][i];
        if (i >= top && i < top + n_vis) {
            row = row_t0 + i - top;
            style = ST_DIM; print_at(COL_RESULT, row, "...  ");
            flush();
        }
        t_err = 0;
        if (s == 1 && !is_cgb) e = TEST_NA;
        else { e = tests[i].fn(); mbc_defaults(); }
        if (!acc || i == 0 || e == TEST_NA) {
            r->count = e;
            r->d = t_det;
        } else if (e) {
            if (r->count == 0) r->d = t_det;
            c = r->count + e;
            r->count = (c < r->count || c > CNT_MAX) ? CNT_MAX : c;
        }
        if (e && e != TEST_NA) fails++;
        if (i >= top && i < top + n_vis) draw_test_row(i);
        if (acc && (joypad() & BTN_SELECT)) { abort = 1; break; }
    }
    if (s == 1 && is_cgb) set_speed(0);
    return abort ? 0xFF : fails;
}

static void clear_results(uint8_t s)
{
    uint8_t i;
    uint8_t *p = (uint8_t *)&cur.r[s][0];
    for (i = 0; i < sizeof(result_t) * NT; i++) p[i] = 0;
}

static void run_page(void)
{
    uint8_t s;
    if (page == P_PREV) page = P_NORM;
    s = page;
    clear_results(s);
    cur.loop = 0; cur.runs = 0; cur.badruns = 0;
    draw_page();
    fill_row(row_sum, ST_INV); print_at(1, row_sum, "Running...");
    run_suite(s, 0);
    save_results();
    draw_page();
}

static void loop_mode(uint8_t s)
{
    uint8_t f;
    page = s;
    if (s == 1 && !is_cgb) { draw_page(); return; }
    draw_page();
    write_mode(s ? MODE_LOOP2 : MODE_LOOP1);
    ram_disable();
    clear_results(s);
    cur.ran &= (uint8_t)~(1 << s);
    cur.loop = s + 1; cur.runs = 0; cur.badruns = 0;
    wait_release();
    for (;;) {
        title_bar(s ? "Loop 2x" : "Loop 1x", 0);
        show_loop_line(row_sum, &cur);
        fill_row(15, ST_NORM);
        if (save_status) save_msg(15);
        fill_row(16, ST_NORM);
        fill_row(17, ST_NORM); style = ST_HINT; print_at(1, 17, "Hold SELECT to stop");
        f = run_suite(s, 1);
        if (f == 0xFF) break;
        cur.runs++;
        if (f) cur.badruns++;
        save_results();
    }
    save_results();
    write_mode(MODE_NORMAL);
    ram_disable();
    mbc_defaults();
    wait_release();
    draw_page();
}

/* Detail view: first failure of the selected test, both speeds. */
static void show_detail_part(uint8_t row, uint8_t s, const record_t *r, uint8_t ok)
{
    const result_t *x = &r->r[s][cursor];
    const detail_t *d = &x->d;
    uint8_t ran = ok && (r->ran & (1 << s));
    fill_row(row, ST_NORM);
    style = ST_ACC; print_at(1, row, s ? "Double 2x" : "Normal 1x");
    at(12, row); result_wide(x, ran);
    if (!ran || x->count == 0 || x->count == TEST_NA) return;
    style = ST_NORM;
    print_at(2, row + 1, "Bank "); puthex8(d->bank);
    print(" Addr "); puthex16(d->addr);
    if (d->kind != K_NOTE || d->exp != d->got) {
        print_at(2, row + 2, "Exp "); puthex8(d->exp);
        print("  Got "); puthex8(d->got);
    }
    style = ST_FAIL;
    at(2, row + 3);
    switch (d->kind) {
    case K_ADDR:    print("Check line A"); putdec_small(d->hv); break;
    case K_DATA:    print("Check line D"); putdec_small(d->hv); break;
    case K_ROMBANK: print("Check line RA"); putdec_small(14 + d->hv); break;
    case K_RAMBANK: print(d->hv ? "Check line RRA14" : "Check line AA13"); break;
    case K_ENVAL:   print("$"); puthex8(d->hv); print(" enabled RAM"); break;
    case K_NOTE:    print(notes[d->hv]); break;
    default: break;
    }
}

static void detail(void)
{
    uint8_t r;
    const record_t *rec = (page == P_PREV) ? &prev : &cur;
    uint8_t ok = (page != P_PREV) || prev_status == PS_VALID || prev_status == PS_OLD;
    for (r = 0; r < ROWS; r++) fill_row(r, ST_NORM);
    title_bar(tests[cursor].name, 0);
    style = ST_DIM;
    print_at(1, 1, page == P_PREV ? "Previous run" : "This session");
    print_at(1, 2, "First failure:");
    show_detail_part(4, 0, rec, ok);
    show_detail_part(9, 1, rec, ok);
    style = ST_HINT; print_at(0, ROW_MENU2, "B back");
    flush();
    wait_release();
    while (!(joypad() & (BTN_A | BTN_B))) ;
    wait_release();
    draw_page();
}

/* Hammer: keep the RAM busy so you can cut power mid-access, then check Save area on
 * the next boot. Read hammer only reads the canaries; write hammer writes bank 3
 * $B000-$BFFF (scratch) to catch stray writes. */
static void hammer(uint8_t mode)
{
    uint16_t passes = 0;
    uint8_t b, i, v = 0;
    volatile uint8_t *p;

    write_mode(mode);                        /* RAM left enabled */
    fill_row(ROW_SUMMARY, ST_ACC);
    print_at(1, ROW_SUMMARY, mode == MODE_RDHAM ? "Read hammer" : "Write hammer");
    fill_row(ROW_MENU1, ST_NORM); print_at(1, ROW_MENU1, "Cut power any time");
    fill_row(ROW_MENU2, ST_NORM);
    style = ST_ACC;  print_at(1, ROW_MENU2, " SELECT ");
    style = ST_NORM; print(" Stop");
    flush();
    wait_release();

    for (;;) {
        if (mode == MODE_RDHAM) {
            for (b = 0; b < 4; b++) {
                set_ram_bank(b);
                for (i = 0; i < 16; i++) v ^= SRAM[i];
            }
        } else {
            set_ram_bank(3);
            p = SRAM + 0x1000;
            do { *p++ = v++; } while (p != SRAM + 0x2000);
        }
        if ((++passes & (mode == MODE_RDHAM ? 0x3F : 0x01)) == 0) {
            style = ST_ACC; at(15, ROW_SUMMARY); puthex16(passes);
            wait_vbl(); copy_row(ROW_SUMMARY);
            if (joypad() & BTN_SELECT) break;
        }
    }
    write_mode(MODE_NORMAL);
    ram_disable();
    mbc_defaults();
    wait_release();
}

static void hammer_menu(void)
{
    uint8_t k;
    fill_row(ROW_SUMMARY, ST_ACC); print_at(1, ROW_SUMMARY, "Hammer  SELECT=back");
    fill_row(ROW_MENU1, ST_NORM);
    style = ST_ACC;  print_at(1, ROW_MENU1, " A ");
    style = ST_NORM; print(" Read hammer");
    fill_row(ROW_MENU2, ST_NORM);
    style = ST_ACC;  print_at(1, ROW_MENU2, " B ");
    style = ST_NORM; print(" Write hammer");
    flush();
    wait_release();                         /* SELECT may still be held: wait it out */
    for (;;) {
        frame_wait();
        k = joypad();
        if (k & BTN_A)      { hammer(MODE_RDHAM); break; }
        if (k & BTN_B)      { hammer(MODE_WRHAM); break; }
        if (k & BTN_SELECT) { wait_release(); break; }
    }
    draw_page();
}

/* ---------- start-up ---------- */
static void video_init(void)
{
    uint16_t i;
    uint8_t c, r, k;
    volatile uint8_t *d;

    lcd_off();
    d = (volatile uint8_t *)0x8000;
    for (c = 0; c < 96; c++)
        for (r = 0; r < 8; r++) { k = font[c][r]; *d++ = k; *d++ = k; }
    for (c = 0; c < 96; c++)
        for (r = 0; r < 8; r++) { k = (uint8_t)~font[c][r]; *d++ = k; *d++ = k; }
    for (c = 0; c < NEXTRA; c++)
        for (r = 0; r < 8; r++) { k = font_extra[c][r]; *d++ = k; *d++ = k; }

    d = (volatile uint8_t *)0x9800;
    for (i = 0; i < 0x400; i++) d[i] = 0;
    if (is_cgb) {
        rVBK = 1;
        for (i = 0; i < 0x400; i++) d[i] = 0;
        rVBK = 0;
        rBCPS = 0x80;
        for (c = 0; c < NSTYLES; c++)
            for (r = 0; r < 4; r++) {
                rBCPD = (uint8_t)cgb_pal[c][r];
                rBCPD = (uint8_t)(cgb_pal[c][r] >> 8);
            }
    }
    rSCX = 0; rSCY = 0;
    rBGP = 0xE4;
    for (c = 0; c < sizeof(dma_hram_code); c++) HRAM[c] = dma_hram_code[c];
}

void main(void)
{
    uint8_t k, old = 0, nw, rel, combo = 0, i;

    is_cgb = (boot_a == 0x11);
    rIE = 0;
    rNR52 = 0;

    REG(0x0000) = 0x0A;                       /* power-on RAM bank check: no bank write yet */
    for (i = 0; i < 16; i++) po_en[i] = SRAM[i];
    REG(0x0000) = 0x00;

    mbc_defaults();
    video_init();
    persist_boot();
    load_prev();
    save_status = 0;

    page = P_PREV;
    draw_page();
    wait_release();

    for (;;) {
        wait_vbl();
        k = joypad();
        nw = k & (uint8_t)~old;
        rel = old & (uint8_t)~k;
        old = k;
        if (nw & BTN_LEFT)  { page = page ? page - 1 : 2; draw_page(); }
        if (nw & BTN_RIGHT) { page = (page == 2) ? 0 : page + 1; draw_page(); }
        if (nw & (BTN_UP | BTN_DOWN)) {
            if ((nw & BTN_UP) && cursor > 0) cursor--;
            if ((nw & BTN_DOWN) && cursor < NT - 1) cursor++;
            draw_page();                    /* set_layout() scrolls to the cursor */
        }
        if (nw & BTN_A) {
            if (k & BTN_START) { combo = 1; loop_mode(0); }
            else detail();
            old = joypad();
        }
        if (nw & BTN_B) {
            if (k & BTN_START) { combo = 1; loop_mode(1); old = joypad(); }
        }
        if (nw & BTN_SELECT) { hammer_menu(); old = joypad(); }
        if (rel & BTN_START) {
            if (!combo) { run_page(); old = joypad(); }
            combo = 0;
        }
        if (!(k & BTN_START) && !(old & BTN_START)) combo = 0;
    }
}
