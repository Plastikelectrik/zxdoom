/*
 * ZX DOOM v1.1 - a DOOM-style raycaster for the ZX Spectrum 128K (runs on 48K too).
 * Copyright (C) 2026 Plastikelectrik
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option)
 * any later version. See LICENSE.
 *
 * Map, textures and sprites are converted from Freedoom (BSD licence).
 *
 * Memory map
 *   0x5B00-0x5FFF  projected wall height table (loader BASIC area, free at runtime)
 *   0x6000-0xDFFF  program + data
 *   0xE000-0xEFFF  back buffer: 32 bytes x 128 lines, linear
 *   0xF000-0xF0FF  column scratch: texels and pattern tables (page aligned)
 *   0xF100-0xF1FF  screen line address table (128 x 2 bytes)
 *   0xF200-0xF3FF  attribute buffer for the 3D view (16 rows x 32)
 *   0xF400-0xF47F  background value per view line (ceiling / floor)
 *   0xF500-0xF8FF  fire effect heat buffer
 *   0xF900-0xF9FF  random byte table
 *   0xFA00-0xFDF0  stack
 *   0xFDFD-0xFF00  IM2 jump and vector table
 */
#pragma output CRT_ORG_CODE = 24576
#pragma output REGISTER_SP = 0xFDF0
#pragma output CLIB_MALLOC_HEAP_SIZE = 0
#pragma output CLIB_STDIO_HEAP_SIZE = 0
#pragma output CRT_ENABLE_CLOSE = 0
#pragma output CLIB_EXIT_STACK_SIZE = 0

#include <string.h>
#include <compress/zx0.h>
#include "assets.h"

#define BUF     ((unsigned char *)0xE000)
#define SCRATCH ((unsigned char *)0xF000)
#define ROWTAB  ((unsigned int *)0xF100)
#define ATTRBUF ((unsigned char *)0xF200)
#define ROWVAL  ((unsigned char *)0xF400)
#define FIRE    ((unsigned char *)0xF500)
#define RNDTAB  ((unsigned char *)0xF900)
#define htab    ((unsigned int *)0x5B00)   /* 640 heights; BASIC area is free once running */
#define SCREEN  ((unsigned char *)0x4000)
#define ATTR    ((unsigned char *)0x5800)

#define VIEW_H  128
#define COLS    64
#define WALLK   65535u     /* projected wall height = WALLK / distance (8.8): walls ~1.2 cells tall */
#define MAXM    32

/* input bits */
#define IN_LEFT   1
#define IN_RIGHT  2
#define IN_UP     4
#define IN_DOWN   8
#define IN_FIRE   16
#define IN_WEAPON 32
#define IN_SLEFT  64
#define IN_SRIGHT 128

/* control methods */
#define CT_KEYS     0
#define CT_KEMPSTON 1
#define CT_SINCL1   2
#define CT_SINCL2   3
#define CT_CURSOR   4
#define CT_FULLER   5

/* fire effect geometry (title.py uses the same values) */
#define FIRE_TOP 9
#define FIRE_H   30

/* menu panel */
#define PX0 5
#define PX1 27
#define PY0 11
#define PY1 20

/* ---------------------------------------------------------------- globals */
unsigned int ticks;              /* incremented by the 50 Hz interrupt */

/* column drawer parameters (read by the asm routines) */
unsigned char *dc_dest;
unsigned char dc_count;
unsigned int dc_v;
unsigned int dc_step;
unsigned char dc_mask;
unsigned char dc_par;

unsigned int px, py;             /* player position, 8.8 cells */
int pa;                          /* player angle 0..1023 */
int health, ammo, kills;
unsigned char weapon, fire_cool, flash, hurt;
unsigned char state;             /* 0 playing, 1 dead, 2 won */
unsigned char prev_in;

unsigned int zbuf[COLS];
unsigned char wspan[192];        /* 0..63 wall top, 64..127 wall bottom, 128..191 colour */

/* raycaster scratch (used by the asm renderer) */
int r_ra, r_sn, r_cs, r_sy;
unsigned int r_ddx, r_ddy, r_sdx, r_sdy, r_dist, r_perp, r_h;
unsigned char r_c, r_sx, r_side, r_t, r_u, r_off, r_row;
unsigned int cw_zp, cw_dst;
int fm_a, fm_b;
const unsigned char *ov_p, *ov_m;
unsigned char ov_y0, ov_rows;
unsigned char patset[128];       /* wall dither patterns [fog*2+side][column parity][8] */
unsigned char sprset[128];       /* sprite dither patterns [shade off][column parity][16] */
unsigned char gun_cov[80];       /* which 8x8 cells each weapon covers (colour) */
unsigned char flash_cov[64];
int mlat[MAXM];
int p_cs, p_sn;
unsigned char cand[MAXM], ncand;
/* sprite column drawer parameters */
unsigned int sp_u, sp_ustep, sp_dep, sp_v;
const unsigned char *sp_frame, *sp_set;
unsigned char *sp_row;
unsigned char sp_c, sp_n, sp_par, sp_count, sp_attr, sp_r0, sp_r1, sp_vis;

unsigned int mx_[MAXM], my_[MAXM];
unsigned char mst[MAXM];         /* 0 idle 1 chase 2 attack 3 pain 4 dead */
signed char mhp[MAXM];
unsigned char mtim[MAXM];
unsigned char mvis[MAXM];
signed char msc[MAXM];           /* screen centre column */
unsigned char mhw[MAXM];         /* half width in columns */
unsigned int mdep[MAXM];

unsigned char order[MAXM];
unsigned int odep[MAXM];

unsigned char keys[8];
unsigned char ri;                /* index into RNDTAB */
unsigned int rnd = 0xACE1;

/* options */
unsigned char control = CT_KEYS;
unsigned char sound = 1;
unsigned char has_ay;
/* redefinable keys: half-row index (0..7) and bit mask, order = input bits */
unsigned char krow[8] = { 5, 5, 2, 1, 7, 7, 0, 0 };
unsigned char kbit[8] = { 2, 1, 1, 1, 1, 4, 2, 4 };

int last_h, last_a, last_k, last_f, last_w;

/* nibble dither patterns for 4 shades, two row parities */
const unsigned char nib[8] = { 0x0, 0x0, 0x8, 0x2, 0xA, 0x5, 0xF, 0xF };
/* 8 density levels over a 4x2 pixel cell (ordered dither), [level][row parity] */
const unsigned char lev2[18] = { 0x0,0x0, 0x8,0x0, 0x8,0x2, 0xA,0x2, 0xA,0x8, 0xA,0xA,
                                 0xE,0xA, 0xE,0xB, 0xF,0xF };
/* wall texel shade 0..3 -> density, per fog level (0 near .. 3 far) and side.
   Far walls lose contrast towards mid grey instead of fading to black. */
const unsigned char wlev[32] = {
    1,3,5,8,  1,2,4,6,      /* fog 0: side x, side y */
    2,3,5,7,  1,3,4,5,      /* fog 1 */
    3,4,5,6,  2,3,4,5,      /* fog 2 */
    3,4,4,5,  2,3,3,4 };    /* fog 3 */
/* fire heat -> attribute ink colour (bit 3 = bright) */
const unsigned char fire_col[6] = { 0, 2, 10, 6, 14, 15 };

const char *ctl_name[6] = { "KEYBOARD  ", "KEMPSTON  ", "SINCLAIR 1", "SINCLAIR 2", "CURSOR    ", "FULLER    " };
const char *act_name[8] = { "LEFT", "RIGHT", "UP", "DOWN", "FIRE", "WEAPON", "STR.L", "STR.R" };
/* key names per half row, bit 0..4 */
const char *key_name[40] = {
    "CAPS", "Z", "X", "C", "V",
    "A", "S", "D", "F", "G",
    "Q", "W", "E", "R", "T",
    "1", "2", "3", "4", "5",
    "0", "9", "8", "7", "6",
    "P", "O", "I", "U", "Y",
    "ENTER", "L", "K", "J", "H",
    "SPACE", "SYMB", "M", "N", "B"
};

/* ------------------------------------------------------------ asm helpers */
void isr_setup(void) __naked
{
#asm
    di
    ld   hl,0xFE00
    ld   de,0xFE01
    ld   bc,256
    ld   (hl),0xFD
    ldir
    ld   a,0xC3
    ld   (0xFDFD),a
    ld   hl,isr
    ld   (0xFDFE),hl
    ld   a,0xFE
    ld   i,a
    im   2
    ei
    ret
isr:
    push af
    push hl
    ld   hl,(_ticks)
    inc  hl
    ld   (_ticks),hl
    pop  hl
    pop  af
    ei
    reti
#endasm
}

/* draw one 4-pixel wide textured wall column into the back buffer */
void drawwall(void) __naked
{
#asm
    ld   a,(_dc_count)
    or   a
    ret  z
    push ix
    ld   b,a
    ld   a,(_dc_mask)
    ld   ixh,a
    ld   a,(_dc_par)
    ld   c,a
    exx
    ld   hl,(_dc_v)
    ld   de,(_dc_step)
    exx
    ld   hl,(_dc_dest)
    ld   d,0xF0
dw_loop:
    exx
    ld   a,h
    add  hl,de
    exx
    and  15
    ld   e,a
    ld   a,(de)          ; texel 0..3
    or   c               ; | 0x10 | parity*4
    ld   e,a
    ld   a,(de)          ; dither pattern for this nibble
    xor  (hl)
    and  ixh
    xor  (hl)
    ld   (hl),a
    ld   a,c
    xor  4
    ld   c,a
    ld   a,l
    add  a,32
    ld   l,a
    jr   nc,dw_nc
    inc  h
dw_nc:
    djnz dw_loop
    pop  ix
    ret
#endasm
}

/* draw one sprite column (32 texels, 0 = transparent) */
void drawspr(void) __naked
{
#asm
    ld   a,(_dc_count)
    or   a
    ret  z
    push ix
    ld   b,a
    ld   a,(_dc_mask)
    ld   ixh,a
    ld   a,(_dc_par)
    ld   c,a
    exx
    ld   hl,(_dc_v)
    ld   de,(_dc_step)
    exx
    ld   hl,(_dc_dest)
    ld   d,0xF0
ds_loop:
    exx
    ld   a,h
    add  hl,de
    exx
    and  31
    or   0x20
    ld   e,a
    ld   a,(de)          ; texel 0 = clear, 1..4
    or   a
    jr   z,ds_skip
    or   c               ; | 0x40 | parity*8
    ld   e,a
    ld   a,(de)
    xor  (hl)
    and  ixh
    xor  (hl)
    ld   (hl),a
ds_skip:
    ld   a,c
    xor  8
    ld   c,a
    ld   a,l
    add  a,32
    ld   l,a
    jr   nc,ds_nc
    inc  h
ds_nc:
    djnz ds_loop
    pop  ix
    ret
#endasm
}

/* fill the back buffer with the per-line background value (ceiling / floor) */
void clearbuf(void) __naked
{
#asm
    ld   hl,0xE000
    ld   de,0xF400
    ld   c,128
cb_row:
    ld   a,(de)
    inc  de
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  l
    ld   (hl),a
    inc  hl
    dec  c
    jp   nz,cb_row
    ret
#endasm
}

/* copy back buffer to the top 128 screen lines, then the view attributes */
void blit(void) __naked
{
#asm
    push ix
    ld   hl,0xE000
    ld   ix,0xF100
    ld   a,128
bl_row:
    ex   af,af'
    ld   e,(ix+0)
    ld   d,(ix+1)
    inc  ix
    inc  ix
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ex   af,af'
    dec  a
    jr   nz,bl_row
    ld   hl,0xF200
    ld   de,0x5800
    ld   bc,512
    ldir
    pop  ix
    ret
#endasm
}

/* read the 8 keyboard half rows into keys[] (bit = 0 when pressed) */
void readkeys(void) __naked
{
#asm
    ld   hl,_keys
    ld   bc,0xFEFE
rk_loop:
    in   a,(c)
    ld   (hl),a
    inc  hl
    rlc  b
    jr   c,rk_loop
    ret
#endasm
}

unsigned char inport(unsigned int port) __z88dk_fastcall __naked
{
#asm
    ld   b,h
    ld   c,l
    in   l,(c)
    ld   h,0
    ret
#endasm
}

/* write AY register: H = register, L = value */
void ay(unsigned int rv) __z88dk_fastcall __naked
{
#asm
    ld   bc,0xFFFD
    out  (c),h
    ld   b,0xBF
    out  (c),l
    ret
#endasm
}

void border(unsigned char c) __z88dk_fastcall __naked
{
#asm
    ld   a,l
    out  (254),a
    ret
#endasm
}

/* short noise burst on the beeper (used when there is no AY chip) */
void beep_noise(unsigned int len) __z88dk_fastcall __naked
{
#asm
    ld   b,h
    ld   c,l
    ld   hl,0xF900
bn_loop:
    ld   a,(hl)
    inc  l
    and  0x10
    out  (254),a
    dec  bc
    ld   a,b
    or   c
    jr   nz,bn_loop
    ret
#endasm
}

/* ------------------------------------------------------------ utilities */
unsigned char random8(void)
{
    rnd ^= rnd << 7;
    rnd ^= rnd >> 9;
    rnd ^= rnd << 8;
    return (unsigned char)rnd;
}

int isin(int a)
{
    a &= 1023;
    if (a < 256) return sinq[a];
    if (a < 512) return sinq[512 - a];
    if (a < 768) return -sinq[a - 512];
    return -sinq[1024 - a];
}

#define icos(a) isin((a) + 256)

unsigned int iinv(int a)          /* |1 / cos(a)| in 8.8, clamped */
{
    a &= 511;
    if (a > 256) a = 512 - a;
    return invq[a];
}

unsigned int scr_line(unsigned char y)
{
    return 0x4000 | ((unsigned int)(y & 0xC0) << 5) | ((unsigned int)(y & 7) << 8) | ((unsigned int)(y & 0x38) << 2);
}

void putch(unsigned char col, unsigned char row, unsigned char ch, unsigned char attr)
{
    unsigned char *s;
    const unsigned char *f;
    unsigned char i;
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (ch < 32 || ch > 95) ch = 32;
    f = &font[(ch - 32) << 3];
    s = (unsigned char *)(scr_line(row << 3) + col);
    for (i = 0; i < 8; i++) {
        *s = *f++;
        s += 256;
    }
    ATTR[(row << 5) + col] = attr;
}

void print(unsigned char col, unsigned char row, char *str, unsigned char attr)
{
    while (*str) putch(col++, row, *str++, attr);
}

void printnum(unsigned char col, unsigned char row, int n, unsigned char digits, unsigned char attr)
{
    char b[6];
    unsigned char i;
    if (n < 0) n = 0;
    for (i = 0; i < digits; i++) {
        b[digits - 1 - i] = '0' + (n % 10);
        n /= 10;
    }
    b[digits] = 0;
    print(col, row, b, attr);
}

void clear_cells(unsigned char x0, unsigned char y0, unsigned char x1, unsigned char y1, unsigned char attr)
{
    unsigned char y;
    for (y = y0 << 3; y < (y1 << 3); y++) memset((unsigned char *)(scr_line(y) + x0), 0, x1 - x0);
    for (y = y0; y < y1; y++) memset(ATTR + (y << 5) + x0, attr, x1 - x0);
}

/* ------------------------------------------------------------ sound */
void sfx(unsigned char kind)
{
    if (!sound) return;
    if (has_ay) {
        /* 0 pistol, 1 shotgun, 2 enemy shot, 3 death, 4 menu blip */
        if (kind == 4) {
            ay(0x0040); ay(0x0100); ay(0x073E); ay(0x0810);
            ay(0x0B00); ay(0x0C04); ay(0x0D00);
            return;
        }
        ay(0x0600 | (kind == 0 ? 6 : kind == 1 ? 12 : kind == 2 ? 18 : 31));
        ay(0x0737);
        ay(0x0810);
        ay(0x0B00);
        ay(0x0C00 | (kind == 1 ? 0x20 : kind == 3 ? 0x40 : 0x0C));
        ay(0x0D00);
    } else {
        beep_noise(kind == 1 ? 900 : kind == 3 ? 2000 : kind == 4 ? 60 : 400);
        border(0);
    }
}

void detect_ay(void)
{
    ay(0x0B5A);
    has_ay = (inport(0xFFFD) == 0x5A);
    ay(0x0B00);
    ay(0x073F);
}

/* ------------------------------------------------------------ input */
unsigned char key_down(unsigned char row, unsigned char mask)
{
    return !(keys[row] & mask);
}

unsigned char read_input(void)
{
    unsigned char in = 0, i, j;
    readkeys();
    for (i = 0; i < 8; i++)
        if (key_down(krow[i], kbit[i])) in |= (1 << i);
    switch (control) {
        case CT_KEMPSTON:
            j = inport(0x001F);
            if (j != 0xFF) {                /* no interface: floating bus reads 0xFF */
                if (j & 1) in |= IN_RIGHT;
                if (j & 2) in |= IN_LEFT;
                if (j & 4) in |= IN_DOWN;
                if (j & 8) in |= IN_UP;
                if (j & 16) in |= IN_FIRE;
            }
            break;
        case CT_SINCL1:                     /* 6 left 7 right 8 down 9 up 0 fire */
            if (key_down(4, 16)) in |= IN_LEFT;
            if (key_down(4, 8)) in |= IN_RIGHT;
            if (key_down(4, 4)) in |= IN_DOWN;
            if (key_down(4, 2)) in |= IN_UP;
            if (key_down(4, 1)) in |= IN_FIRE;
            break;
        case CT_SINCL2:                     /* 1 left 2 right 3 down 4 up 5 fire */
            if (key_down(3, 1)) in |= IN_LEFT;
            if (key_down(3, 2)) in |= IN_RIGHT;
            if (key_down(3, 4)) in |= IN_DOWN;
            if (key_down(3, 8)) in |= IN_UP;
            if (key_down(3, 16)) in |= IN_FIRE;
            break;
        case CT_CURSOR:                     /* 5 left 8 right 6 down 7 up 0 fire */
            if (key_down(3, 16)) in |= IN_LEFT;
            if (key_down(4, 4)) in |= IN_RIGHT;
            if (key_down(4, 16)) in |= IN_DOWN;
            if (key_down(4, 8)) in |= IN_UP;
            if (key_down(4, 1)) in |= IN_FIRE;
            break;
        case CT_FULLER:                     /* port 0x7F, active low */
            j = inport(0x007F);
            if (!(j & 1)) in |= IN_UP;
            if (!(j & 2)) in |= IN_DOWN;
            if (!(j & 4)) in |= IN_LEFT;
            if (!(j & 8)) in |= IN_RIGHT;
            if (!(j & 128)) in |= IN_FIRE;
            break;
    }
    return in;
}

unsigned char any_key(void)
{
    unsigned char i;
    readkeys();
    for (i = 0; i < 8; i++)
        if ((keys[i] & 31) != 31) return 1;
    return 0;
}

void wait_release(void) { while (any_key()) ; }

/* ------------------------------------------------------------ setup */
unsigned char bits8(unsigned char v)
{
    unsigned char n = 0;
    while (v) { n += v & 1; v >>= 1; }
    return n;
}

void build_heights(void)
{
    unsigned int i, perp, h;
    for (i = 0; i < 640; i++) {
        if (i < 256) perp = (i << 2) + 2;
        else if (i < 512) perp = ((i - 256) << 5) + 16;
        else perp = ((i - 512) << 8) + 128;
        if (perp < 40) perp = 40;
        h = WALLK / perp;
        htab[i] = h > 1536 ? 1536 : h;
    }
}

void build_patterns(void)
{
    unsigned char off, cp, p, t, n, w, y, x;
    signed char sh;
    const unsigned char *m;
    for (off = 0; off < 8; off++)
        for (cp = 0; cp < 2; cp++)
            for (p = 0; p < 2; p++)
                for (t = 0; t < 4; t++) {
                    n = lev2[(wlev[(off << 2) + t] << 1) | p];
                    if (!cp) n <<= 4;
                    patset[(off << 4) + (cp << 3) + (p << 2) + t] = n;
                    if (off < 4) {
                        sh = (signed char)t - (signed char)off;
                        if (sh < 0) sh = 0;
                        n = nib[(sh << 1) | p];
                        if (!cp) n <<= 4;
                        sprset[(off << 5) + (cp << 4) + (p << 3) + t + 1] = n;
                    }
                }
    for (w = 0; w < 2; w++) {
        m = w ? gun1_msk : gun0_msk;
        /* count covered pixels per 8x8 cell; colour only cells that are mostly weapon */
        for (y = 0; y < 40; y++)
            for (x = 0; x < 8; x++)
                gun_cov[w * 40 + (((88 + y) >> 3) - 11) * 8 + x] += bits8(m[(y << 3) + x]);
        m = w ? flash1_msk : flash0_msk;
        for (y = 0; y < 24; y++)
            for (x = 0; x < 8; x++)
                flash_cov[w * 32 + (((66 + y) >> 3) - 8) * 8 + x] += bits8(m[(y << 3) + x]);
    }
    for (x = 0; x < 80; x++) gun_cov[x] = gun_cov[x] >= 20;
    for (x = 0; x < 64; x++) flash_cov[x] = flash_cov[x] >= 12;
}

void build_tables(void)
{
    unsigned char y, b, v;
    unsigned int i;
    for (y = 0; y < VIEW_H; y++) {
        ROWTAB[y] = scr_line(y);
        /* ceiling and floor: sparse dither, denser away from the horizon */
        if (y < 64) b = y < 20 ? 2 : y < 44 ? 1 : 0;
        else b = y < 80 ? 0 : y < 104 ? 1 : 2;
        v = lev2[(b << 1) | (y & 1)];
        if (b == 1 && (y & 2)) v = 0;          /* half of level 1: very faint */
        ROWVAL[y] = v | (v << 4);
    }
    for (i = 0; i < 256; i++) RNDTAB[i] = random8();
    build_patterns();
    build_heights();
}

/* ------------------------------------------------------------ HUD */
void hud_frame(void)
{
    unsigned char i;
    memset(SCREEN, 0, 6144);
    memset(ATTR, 0x00, 768);
    for (i = 0; i < 32; i++) {
        *(unsigned char *)(scr_line(129) + i) = 0xFF;
        *(unsigned char *)(scr_line(131) + i) = 0x55;
        *(unsigned char *)(scr_line(133) + i) = 0x22;
    }
    memset(ATTR + 512, 0x42, 32);
    print(1, 17, "HEALTH", 0x42);
    print(25, 17, "AMMO", 0x42);
    print(1, 20, "KILLS", 0x42);
    print(25, 20, "ARMS", 0x42);
    print(8, 22, "ZX DOOM V1.1 E1M1", 0x05);
    for (i = 0; i < 32; i++) {
        *(unsigned char *)(scr_line(185) + i) = 0x55;
        ATTR[23 * 32 + i] = 0x02;
    }
    last_h = last_a = last_k = last_f = last_w = -1;
}

void draw_face(unsigned char f)
{
    unsigned char y, *s;
    const unsigned char *src = &faces[(f & 3) * 72];
    for (y = 0; y < 24; y++) {
        s = (unsigned char *)(scr_line(136 + y) + 14);
        s[0] = *src++;
        s[1] = *src++;
        s[2] = *src++;
    }
    for (y = 17; y < 20; y++) memset(ATTR + y * 32 + 14, (f & 0x80) ? 0x56 : 0x46, 3);
}

void hud_update(void)
{
    unsigned char f, a;
    if (health != last_h) {
        a = health > 50 ? 0x44 : health > 25 ? 0x46 : 0xC2;    /* green, yellow, flashing red */
        printnum(1, 18, health, 3, a); putch(4, 18, '%', a); last_h = health;
    }
    if (ammo != last_a) { printnum(25, 18, ammo, 3, ammo > 10 ? 0x46 : 0xC2); last_a = ammo; }
    if (kills != last_k) {
        printnum(1, 21, kills, 2, 0x45); putch(3, 21, '/', 0x45);
        printnum(4, 21, NUM_MONSTERS, 2, 0x45); last_k = kills;
    }
    if (weapon != last_w) { print(25, 21, weapon ? "SHOTGN" : "PISTOL", 0x47); last_w = weapon; }
    f = health > 66 ? 0 : health > 33 ? 1 : health > 0 ? 2 : 3;
    if (hurt) f |= 0x80;
    if (f != last_f) { draw_face(f); last_f = f; }
}

void level_reset(void)
{
    unsigned char i;
    px = START_X; py = START_Y; pa = START_ANG;
    health = 100; ammo = 50; kills = 0;
    weapon = 0; fire_cool = flash = hurt = 0;
    state = 0; prev_in = 0xFF;
    for (i = 0; i < NUM_MONSTERS; i++) {
        mx_[i] = monster_start[i * 2];
        my_[i] = monster_start[i * 2 + 1];
        mst[i] = 0; mhp[i] = 20; mtim[i] = 0; mvis[i] = 0;
    }
    hud_frame();
}

/* ------------------------------------------------------------ rendering */
/* fixed point helpers, all in asm:
     mul8   A x DE -> C:HL (24 bit)
     div16  AC / DE -> AC
     rsin   HL angle -> HL sin (8.8, signed)
     rinv   HL angle -> HL |1/cos| (8.8)                                   */
void mathlib(void) __naked
{
#asm
mul8:                       ; A x DE -> C:HL, unrolled
    ld   hl,0
    ld   c,l
    add  hl,hl
    rl   c
    rla
    jr   nc,m8s0
    add  hl,de
    jr   nc,m8s0
    inc  c
m8s0:
    add  hl,hl
    rl   c
    rla
    jr   nc,m8s1
    add  hl,de
    jr   nc,m8s1
    inc  c
m8s1:
    add  hl,hl
    rl   c
    rla
    jr   nc,m8s2
    add  hl,de
    jr   nc,m8s2
    inc  c
m8s2:
    add  hl,hl
    rl   c
    rla
    jr   nc,m8s3
    add  hl,de
    jr   nc,m8s3
    inc  c
m8s3:
    add  hl,hl
    rl   c
    rla
    jr   nc,m8s4
    add  hl,de
    jr   nc,m8s4
    inc  c
m8s4:
    add  hl,hl
    rl   c
    rla
    jr   nc,m8s5
    add  hl,de
    jr   nc,m8s5
    inc  c
m8s5:
    add  hl,hl
    rl   c
    rla
    jr   nc,m8s6
    add  hl,de
    jr   nc,m8s6
    inc  c
m8s6:
    add  hl,hl
    rl   c
    rla
    jr   nc,m8s7
    add  hl,de
    jr   nc,m8s7
    inc  c
m8s7:
    ret

div16:
    ld   hl,0
    ld   b,16
d16l:
    sla  c
    rla
    adc  hl,hl
    sbc  hl,de
    jr   c,d16r
    inc  c
    djnz d16l
    ret
d16r:
    add  hl,de
    djnz d16l
    ret

ridx:                       ; A bit0 = odd quadrant, L = angle low -> HL index 0..256
    rra
    jr   c,ri_mir
    ld   h,0
    ret
ri_mir:
    ld   a,l
    or   a
    jr   z,ri_256
    neg
    ld   l,a
    ld   h,0
    ret
ri_256:
    ld   hl,256
    ret

rsin:
    ld   a,h
    and  3
    push af
    call ridx
    add  hl,hl
    ld   de,_sinq
    add  hl,de
    ld   e,(hl)
    inc  hl
    ld   d,(hl)
    ex   de,hl
    pop  af
    and  2
    ret  z
    ld   a,l
    cpl
    ld   l,a
    ld   a,h
    cpl
    ld   h,a
    inc  hl
    ret

hlook:                      ; HL = perpendicular distance -> HL = projected wall height
    ld   a,h
    cp   4
    jr   nc,hl_big
    srl  h
    rr   l
    srl  h
    rr   l
    jr   hl_look
hl_big:
    cp   32
    jr   nc,hl_huge
    add  hl,hl
    add  hl,hl
    add  hl,hl
    ld   l,h
    ld   h,1
    jr   hl_look
hl_huge:
    cp   128
    jr   c,hl_h2
    ld   a,127
hl_h2:
    ld   l,a
    ld   h,2
hl_look:
    add  hl,hl
    ld   de,0x5B00
    add  hl,de
    ld   a,(hl)
    inc  hl
    ld   h,(hl)
    ld   l,a
    ret

rinv:
    ld   a,h
    call ridx
    add  hl,hl
    ld   de,_invq
    add  hl,de
    ld   e,(hl)
    inc  hl
    ld   d,(hl)
    ex   de,hl
    ret
#endasm
}

/* (fm_a * fm_b) >> 8, signed, |fm_b| <= 256 */
int fmul(void) __naked
{
#asm
    ld   hl,(_fm_b)
    ld   de,(_fm_a)
    ld   a,d
    xor  h
    push af
    bit  7,h
    jr   z,fm_bp
    ld   a,l
    cpl
    ld   l,a
    ld   a,h
    cpl
    ld   h,a
    inc  hl
fm_bp:
    ld   a,h
    or   a
    ld   a,l
    jr   z,fm_b8
    ld   a,255
fm_b8:
    bit  7,d
    jr   z,fm_ap
    push af
    ld   a,e
    cpl
    ld   e,a
    ld   a,d
    cpl
    ld   d,a
    inc  de
    pop  af
fm_ap:
    call mul8
    ld   l,h
    ld   h,c
    pop  af
    rla
    ret  nc
    ld   a,l
    cpl
    ld   l,a
    ld   a,h
    cpl
    ld   h,a
    inc  hl
    ret
#endasm
}

unsigned int height_of(unsigned int perp) __z88dk_fastcall __naked
{
#asm
    jp   hlook
#endasm
}

int fm(int a, int b)
{
    fm_a = a; fm_b = b;
    return fmul();
}

/* cast and draw all 64 wall columns */
void render_walls(void) __naked
{
#asm
    push ix
    xor  a
    ld   (_r_c),a
rw_col:
    ; ---- ray angle and trig
    ld   a,(_r_c)
    ld   l,a
    ld   h,0
    add  hl,hl
    ld   de,_colang
    add  hl,de
    ld   e,(hl)
    inc  hl
    ld   d,(hl)
    ld   hl,(_pa)
    add  hl,de
    ld   a,h
    and  3
    ld   h,a
    ld   (_r_ra),hl
    call rsin
    ld   (_r_sn),hl
    ld   hl,(_r_ra)
    inc  h
    call rsin
    ld   (_r_cs),hl
    ld   hl,(_r_ra)
    call rinv
    ld   (_r_ddx),hl
    ld   hl,(_r_ra)
    inc  h
    call rinv
    ld   (_r_ddy),hl
    ; ---- initial side distance x
    ld   a,(_r_cs+1)
    rla
    ld   a,(_px)
    jr   c,rw_xneg
    ld   b,1
    neg
    jr   nz,rw_xmul
    ld   hl,(_r_ddx)
    jr   rw_xset
rw_xneg:
    ld   b,0xFF
    or   a
    jr   nz,rw_xmul
    ld   hl,0
    jr   rw_xset
rw_xmul:
    push bc
    ld   de,(_r_ddx)
    call mul8
    ld   l,h
    ld   h,c
    pop  bc
rw_xset:
    ld   (_r_sdx),hl
    ld   a,b
    ld   (_r_sx),a
    ; ---- initial side distance y
    ld   a,(_r_sn+1)
    rla
    ld   a,(_py)
    jr   c,rw_yneg
    ld   bc,64
    neg
    jr   nz,rw_ymul
    ld   hl,(_r_ddy)
    jr   rw_yset
rw_yneg:
    ld   bc,0xFFC0
    or   a
    jr   nz,rw_ymul
    ld   hl,0
    jr   rw_yset
rw_ymul:
    push bc
    ld   de,(_r_ddy)
    call mul8
    ld   l,h
    ld   h,c
    pop  bc
rw_yset:
    ld   (_r_sdy),hl
    ld   (_r_sy),bc
    ; ---- map pointer
    ld   a,(_py+1)
    ld   l,a
    ld   h,0
    add  hl,hl
    add  hl,hl
    add  hl,hl
    add  hl,hl
    add  hl,hl
    add  hl,hl
    ld   a,(_px+1)
    or   l
    ld   l,a
    ld   de,_map_grid
    add  hl,de
    ld   b,h
    ld   c,l
    ; ---- patch the DDA loop with the constants of this ray (self-modifying code)
    push bc
    ld   hl,(_r_ddx)
    ld   a,l
    ld   (smc_dxl+1),a
    ld   a,h
    ld   (smc_dxh+1),a
    ld   hl,(_r_ddy)
    ld   a,l
    ld   (smc_dyl+1),a
    ld   a,h
    ld   (smc_dyh+1),a
    ld   hl,(_r_sy)
    ld   a,l
    ld   (smc_syl+1),a
    ld   a,h
    ld   (smc_syh+1),a
    ld   a,(_r_sx)
    or   a
    ld   a,0x03          ; inc bc
    jp   p,rw_sxp
    ld   a,0x0B          ; dec bc
rw_sxp:
    ld   (smc_xs),a
    pop  bc
    ld   hl,(_r_sdx)
    ld   de,(_r_sdy)
rw_dda:                  ; the map is closed, so every ray ends on a wall
    ld   a,l
    sub  e
    ld   a,h
    sbc  a,d
    jr   nc,rw_dy
    ld   a,l
smc_dxl:
    add  a,0
    ld   l,a
    ld   a,h
smc_dxh:
    adc  a,0
    ld   h,a
smc_xs:
    inc  bc
    ld   a,(bc)
    or   a
    jr   z,rw_dda
    ld   (_r_t),a
    xor  a
    ld   (_r_side),a
    jr   rw_hit
rw_dy:
    ld   a,e
smc_dyl:
    add  a,0
    ld   e,a
    ld   a,d
smc_dyh:
    adc  a,0
    ld   d,a
    ld   a,c
smc_syl:
    add  a,0
    ld   c,a
    ld   a,b
smc_syh:
    adc  a,0
    ld   b,a
    ld   a,(bc)
    or   a
    jr   z,rw_dda
    ld   (_r_t),a
    ld   a,1
    ld   (_r_side),a
rw_hit:
    ; ---- distance along the ray
    ld   a,(_r_side)
    or   a
    jr   nz,rw_disty
    ld   de,(_r_ddx)
    or   a
    sbc  hl,de
    jr   rw_dset
rw_disty:
    ex   de,hl
    ld   de,(_r_ddy)
    or   a
    sbc  hl,de
rw_dset:
    ld   (_r_dist),hl
    ; ---- perpendicular distance (fisheye correction)
    ex   de,hl
    ld   hl,_colcos
    ld   a,(_r_c)
    add  a,l
    ld   l,a
    jr   nc,rw_cc
    inc  h
rw_cc:
    ld   a,(hl)
    call mul8
    ld   l,h
    ld   h,c
    ld   de,40
    push hl
    or   a
    sbc  hl,de
    pop  hl
    jr   nc,rw_pok
    ex   de,hl
rw_pok:
    ld   (_r_perp),hl
    ex   de,hl
    ld   a,(_r_c)
    ld   l,a
    ld   h,0
    add  hl,hl
    ld   bc,_zbuf
    add  hl,bc
    ld   (hl),e
    inc  hl
    ld   (hl),d
    ; ---- texture column u
    ld   a,(_r_side)
    or   a
    jr   nz,rw_uy
    ld   a,(_py)
    ld   (_r_u),a
    ld   a,(_r_cs+1)
    rla
    sbc  a,a
    ld   (_r_off),a
    ld   hl,(_r_sn)
    jr   rw_ucalc
rw_uy:
    ld   a,(_px)
    ld   (_r_u),a
    ld   de,(_r_sn)
    ld   a,d
    rla
    jr   c,rw_unf
    ld   a,d
    or   e
    jr   z,rw_unf
    ld   a,0xFF
    jr   rw_usf
rw_unf:
    xor  a
rw_usf:
    ld   (_r_off),a
    ld   hl,(_r_cs)
rw_ucalc:
    ld   a,h
    rla
    push af
    jr   nc,rw_kpos
    ld   a,l
    cpl
    ld   l,a
    ld   a,h
    cpl
    ld   h,a
    inc  hl
rw_kpos:
    ld   a,h
    or   a
    ld   a,l
    jr   z,rw_k8
    ld   a,255
rw_k8:
    ld   de,(_r_dist)
    call mul8
    pop  af
    ld   a,(_r_u)
    jr   c,rw_ksub
    add  a,h
    jr   rw_kd
rw_ksub:
    sub  h
rw_kd:
    rrca
    rrca
    rrca
    rrca
    and  15
    ld   b,a
    ld   a,(_r_off)
    xor  b
    and  15
    ld   (_r_u),a
    ; ---- copy texture column to 0xF000
    ld   a,(_r_t)
    dec  a
    ld   h,a
    ld   a,(_r_u)
    add  a,a
    add  a,a
    add  a,a
    add  a,a
    ld   l,a
    ld   de,_wall_tex
    add  hl,de
    ld   de,0xF000
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ; ---- distance shading -> dither pattern set
    ld   a,(_r_perp+1)       ; fog level = cells / 4, max 3
    srl  a
    srl  a
    cp   4
    jr   c,rw_o1
    ld   a,3
rw_o1:
    add  a,a
    ld   b,a
    ld   a,(_r_side)         ; y-facing walls use the darker set
    add  a,b
    ld   b,a
    ld   a,(_r_t)
    cp   5
    jr   nz,rw_o2
    ld   b,0
rw_o2:
    ld   a,b
    add  a,a
    add  a,a
    add  a,a
    add  a,a
    ld   b,a
    ld   a,(_r_c)
    and  1
    add  a,a
    add  a,a
    add  a,a
    add  a,b
    ld   l,a
    ld   h,0
    ld   de,_patset
    add  hl,de
    ld   de,0xF010
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ; ---- colour attribute: texture ink, bright when close
    ld   a,(_r_t)
    ld   e,a
    dec  a
    ld   l,a
    ld   h,0
    ld   bc,_tex_ink
    add  hl,bc
    ld   b,(hl)
    ld   a,e
    cp   5
    jr   z,rw_bright
    ld   hl,(_r_perp)
    ld   de,640
    or   a
    sbc  hl,de
    jr   nc,rw_dim
rw_bright:
    ld   a,b
    or   0x40
    ld   b,a
rw_dim:
    ld   hl,_wspan+128
    ld   a,(_r_c)
    add  a,l
    ld   l,a
    jr   nc,rw_wa
    inc  h
rw_wa:
    ld   (hl),b
    ; ---- projected height (table) and texture step (perp / 16)
    ld   hl,(_r_perp)
    ld   a,h
    cp   4
    jr   nc,rw_hbig
    srl  h
    rr   l
    srl  h
    rr   l
    jr   rw_hlook
rw_hbig:
    cp   32
    jr   nc,rw_hhuge
    add  hl,hl
    add  hl,hl
    add  hl,hl
    ld   l,h
    ld   h,1
    jr   rw_hlook
rw_hhuge:
    cp   128
    jr   c,rw_hh2
    ld   a,127
rw_hh2:
    ld   l,a
    ld   h,2
rw_hlook:
    add  hl,hl
    ld   de,0x5B00
    add  hl,de
    ld   a,(hl)
    inc  hl
    ld   h,(hl)
    ld   l,a
    ld   (_r_h),hl
    ld   hl,(_r_perp)        ; texture step = 4096 / h = perp / 16
    srl  h
    rr   l
    srl  h
    rr   l
    srl  h
    rr   l
    srl  h
    rr   l
    ld   (_dc_step),hl
    ld   hl,(_r_h)
    ld   a,h
    or   a
    jr   nz,rw_tall
    ld   a,l
    cp   128
    jr   nc,rw_tall
    ld   (_dc_count),a
    srl  a
    ld   b,a
    ld   a,64
    sub  b
    ld   (_r_row),a
    ld   hl,0
    ld   (_dc_v),hl
    jr   rw_place
rw_tall:
    ld   a,128
    ld   (_dc_count),a
    xor  a
    ld   (_r_row),a
    ld   de,128
    or   a
    sbc  hl,de
    srl  h
    rr   l
    ex   de,hl
    ld   a,(_dc_step)
    call mul8
    ld   (_dc_v),hl
rw_place:
    ; ---- wall span for the attribute pass
    ld   a,(_r_c)
    ld   e,a
    ld   d,0
    ld   hl,_wspan
    add  hl,de
    ld   a,(_r_row)
    ld   (hl),a
    ld   hl,_wspan+64
    add  hl,de
    ld   b,a
    ld   a,(_dc_count)
    add  a,b
    ld   (hl),a
    ; ---- column drawer parameters
    ld   a,(_r_row)
    ld   l,a
    ld   h,0
    add  hl,hl
    add  hl,hl
    add  hl,hl
    add  hl,hl
    add  hl,hl
    ld   a,(_r_c)
    srl  a
    ld   e,a
    ld   d,0
    add  hl,de
    ld   de,0xE000
    add  hl,de
    ld   (_dc_dest),hl
    ld   a,(_r_c)
    and  1
    ld   a,0xF0
    jr   z,rw_m
    ld   a,0x0F
rw_m:
    ld   (_dc_mask),a
    ld   a,(_r_row)
    and  1
    add  a,a
    add  a,a
    or   0x10
    ld   (_dc_par),a
    call _drawwall
    ; ---- solid top and bottom edge lines (skipped when the wall fills the view)
    ld   a,(_dc_count)
    cp   128
    jr   nc,rw_noedge
    dec  a
    ld   l,a
    ld   h,0
    add  hl,hl
    add  hl,hl
    add  hl,hl
    add  hl,hl
    add  hl,hl
    ld   de,(_dc_dest)
    add  hl,de
    ld   a,(_dc_mask)
    ld   b,a
    or   (hl)
    ld   (hl),a
    ex   de,hl
    ld   a,b
    or   (hl)
    ld   (hl),a
rw_noedge:
    ld   a,(_r_c)
    inc  a
    ld   (_r_c),a
    cp   64
    jp   nz,rw_col
    pop  ix
    ret
#endasm
}

/* build view attributes from wall spans: ceiling, wall colour, floor */
void colour_walls(void) __naked
{
#asm
    push ix
    ld   ix,_wspan+64
    ld   hl,_zbuf
    ld   (_cw_zp),hl
    ld   hl,0xF200
    ld   (_cw_dst),hl
    ld   b,32
cw_loop:
    push bc
    ld   hl,(_cw_zp)
    ld   c,(hl)
    inc  hl
    ld   b,(hl)
    inc  hl
    ld   e,(hl)
    inc  hl
    ld   d,(hl)
    inc  hl
    ld   (_cw_zp),hl
    ex   de,hl
    or   a
    sbc  hl,bc
    ld   a,(ix+64)
    jr   nc,cw_a
    ld   a,(ix+65)
cw_a:
    ld   c,a
    ld   a,(ix-64)
    cp   (ix-63)
    jr   c,cw_t
    ld   a,(ix-63)
cw_t:
    srl  a
    srl  a
    srl  a
    ld   b,a
    ld   a,(ix+0)
    cp   (ix+1)
    jr   nc,cw_b
    ld   a,(ix+1)
cw_b:
    add  a,7
    srl  a
    srl  a
    srl  a
    ld   e,a
    ld   hl,(_cw_dst)
    ld   d,0
cw_row:
    ld   a,d
    cp   b
    ld   a,0x01
    jr   c,cw_put
    ld   a,d
    cp   e
    ld   a,c
    jr   c,cw_put
    ld   a,0x07
cw_put:
    ld   (hl),a
    ld   a,l
    add  a,32
    ld   l,a
    jr   nc,cw_nc
    inc  h
cw_nc:
    inc  d
    ld   a,d
    cp   16
    jr   nz,cw_row
    ld   hl,(_cw_dst)
    inc  hl
    ld   (_cw_dst),hl
    inc  ix
    inc  ix
    pop  bc
    djnz cw_loop
    pop  ix
    ret
#endasm
}

/* draw the visible columns of one sprite (parameters in sp_*) */
void sprite_cols(void) __naked
{
#asm
sc_col:
    ; occluded by a nearer wall?
    ld   a,(_sp_c)
    ld   l,a
    ld   h,0
    add  hl,hl
    ld   de,_zbuf
    add  hl,de
    ld   e,(hl)
    inc  hl
    ld   d,(hl)
    ld   hl,(_sp_dep)
    or   a
    sbc  hl,de
    jp   nc,sc_next
    ld   a,1
    ld   (_sp_vis),a
    ; texels: frame + (u >> 8) * 32 -> 0xF020
    ld   a,(_sp_u+1)
    ld   l,a
    ld   h,0
    add  hl,hl
    add  hl,hl
    add  hl,hl
    add  hl,hl
    add  hl,hl
    ld   de,(_sp_frame)
    add  hl,de
    ld   de,0xF020
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ; dither patterns for this column parity -> 0xF040
    ld   a,(_sp_c)
    and  1
    add  a,a
    add  a,a
    add  a,a
    add  a,a
    ld   l,a
    ld   h,0
    ld   de,(_sp_set)
    add  hl,de
    ld   de,0xF040
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ldi
    ; column drawer parameters
    ld   a,(_sp_c)
    srl  a
    ld   e,a
    ld   d,0
    ld   hl,(_sp_row)
    add  hl,de
    ld   (_dc_dest),hl
    ld   a,(_sp_c)
    and  1
    ld   a,0xF0
    jr   z,sc_m
    ld   a,0x0F
sc_m:
    ld   (_dc_mask),a
    ld   hl,(_sp_v)
    ld   (_dc_v),hl
    ld   a,(_sp_count)
    ld   (_dc_count),a
    ld   a,(_sp_par)
    ld   (_dc_par),a
    call _drawspr
    ; colour the cells it covers
    ld   a,(_sp_r0)
    ld   b,a
    ld   a,(_sp_r1)
    sub  b
    jr   z,sc_next
    jr   c,sc_next
    ld   c,a
    ld   l,b
    ld   h,0
    add  hl,hl
    add  hl,hl
    add  hl,hl
    add  hl,hl
    add  hl,hl
    ld   a,(_sp_c)
    srl  a
    add  a,l
    ld   l,a
    ld   de,0xF200
    add  hl,de
    ld   de,32
    ld   a,(_sp_attr)
sc_attr:
    ld   (hl),a
    add  hl,de
    dec  c
    jr   nz,sc_attr
sc_next:
    ld   hl,(_sp_u)
    ld   de,(_sp_ustep)
    add  hl,de
    ld   (_sp_u),hl
    ld   hl,_sp_c
    inc  (hl)
    ld   hl,_sp_n
    dec  (hl)
    jp   nz,sc_col
    ret
#endasm
}

/* camera space position of every monster: mdep (depth) and mlat (lateral) */
void project_all(void) __naked
{
#asm
    xor  a
    ld   (_ncand),a
    ld   b,NUM_MONSTERS
    ld   hl,0
pj_loop:
    push bc
    push hl                      ; monster index * 2
    ld   de,_mx_
    add  hl,de
    ld   e,(hl)
    inc  hl
    ld   d,(hl)
    ex   de,hl
    ld   de,(_px)
    or   a
    sbc  hl,de                   ; dx
    ld   (pj_dx),hl
    ld   de,6000
    add  hl,de
    ld   de,12001
    or   a
    sbc  hl,de
    jp   nc,pj_far
    pop  hl
    push hl
    ld   de,_my_
    add  hl,de
    ld   e,(hl)
    inc  hl
    ld   d,(hl)
    ex   de,hl
    ld   de,(_py)
    or   a
    sbc  hl,de                   ; dy
    ld   (pj_dy),hl
    ld   de,6000
    add  hl,de
    ld   de,12001
    or   a
    sbc  hl,de
    jp   nc,pj_far
    ; depth = dx*cs + dy*sn
    ld   hl,(pj_dx)
    ld   (_fm_a),hl
    ld   hl,(_p_cs)
    ld   (_fm_b),hl
    call _fmul
    ld   (pj_t),hl
    ld   hl,(pj_dy)
    ld   (_fm_a),hl
    ld   hl,(_p_sn)
    ld   (_fm_b),hl
    call _fmul
    ld   de,(pj_t)
    add  hl,de
    ld   (pj_dep),hl
    ; behind the player (depth < 64, signed)? -> not visible
    bit  7,h
    jp   nz,pj_far
    ld   a,h
    or   a
    jr   nz,pj_front
    ld   a,l
    cp   64
    jp   c,pj_far
pj_front:
    ; lat = dy*cs - dx*sn
    ld   hl,(pj_dy)
    ld   (_fm_a),hl
    ld   hl,(_p_cs)
    ld   (_fm_b),hl
    call _fmul
    ld   (pj_t),hl
    ld   hl,(pj_dx)
    ld   (_fm_a),hl
    ld   hl,(_p_sn)
    ld   (_fm_b),hl
    call _fmul
    ex   de,hl
    ld   hl,(pj_t)
    or   a
    sbc  hl,de
    ex   de,hl                   ; DE = lat
    ; outside the 2:1 cone (|lat| > 2 * depth)? -> not visible
    push de
    bit  7,d
    jr   z,pj_lpos
    ld   a,e
    cpl
    ld   e,a
    ld   a,d
    cpl
    ld   d,a
    inc  de
pj_lpos:
    ld   hl,(pj_dep)             ; limit = depth * 3/4 + 128 (view is +-30 deg)
    ld   b,h
    ld   c,l
    srl  b
    rr   c
    srl  b
    rr   c
    or   a
    sbc  hl,bc
    ld   bc,128
    add  hl,bc
    or   a
    sbc  hl,de
    pop  de
    jp   c,pj_far
    pop  hl
    push hl
    ld   bc,_mlat
    add  hl,bc
    ld   (hl),e
    inc  hl
    ld   (hl),d
    pop  hl                      ; monster index * 2
    push hl
    ld   a,l
    srl  a
    ld   c,a                     ; monster index
    ld   a,(_ncand)
    ld   e,a
    ld   d,0
    ld   hl,_cand
    add  hl,de
    inc  a
    ld   (_ncand),a
    ld   (hl),c
    ld   de,(pj_dep)
    jr   pj_store
pj_far:
    ld   de,0xFFFF               ; depth -1: not visible
pj_store:
    pop  hl
    push hl
    ld   bc,_mdep
    add  hl,bc
    ld   (hl),e
    inc  hl
    ld   (hl),d
    pop  hl
    inc  hl
    inc  hl
    pop  bc
    dec  b
    jp   nz,pj_loop
    ret
pj_dx:  defw 0
pj_dy:  defw 0
pj_t:   defw 0
pj_dep: defw 0
#endasm
}

void render_sprites(void)
{
    unsigned char i, j, n, k, frame, at, r0, r1;
    int lat, sc, top, bottom, first;
    unsigned int dep, h, sh, w, ustep, alat, q, js, je;
    unsigned char off;

    p_cs = icos(pa);
    p_sn = isin(pa);
    project_all();
    n = 0;
    memset(mvis, 0, NUM_MONSTERS);
    for (k = 0; k < ncand; k++) {
        i = cand[k];
        dep = mdep[i];
        lat = mlat[i];
        /* screen column = 32 + lat * 55 / depth, in 16-bit arithmetic */
        alat = (unsigned int)(lat < 0 ? -lat : lat);
        if (alat < 1191) q = (alat * 55u) / dep;
        else q = ((alat >> 4) * 55u) / (dep >> 4);
        sc = lat < 0 ? 32 - (int)q : 32 + (int)q;
        if (sc < -40 || sc > 104) continue;
        mdep[i] = dep;
        msc[i] = (signed char)sc;
        /* insertion sort, far first */
        j = n;
        while (j && odep[j - 1] < dep) { odep[j] = odep[j - 1]; order[j] = order[j - 1]; j--; }
        odep[j] = dep; order[j] = i; n++;
    }
    for (k = 0; k < n; k++) {
        i = order[k];
        dep = mdep[i];
        sc = msc[i];
        h = height_of(dep);                    /* wall height at this depth */
        sh = (h * 3) >> 2;                     /* sprite height */
        if (sh < 4) continue;
        if (sh > 600) sh = 600;
        w = (sh * 3) >> 4;                     /* width in columns */
        if (w < 1) w = 1;
        mhw[i] = (unsigned char)((w >> 1) + 1);
        ustep = (16u << 8) / w;
        bottom = 64 + (int)(h >> 1);
        top = bottom - (int)sh;
        first = sc - (int)(w >> 1);
        switch (mst[i]) {
            case 2: frame = 1; at = 0x46; break;    /* firing: yellow */
            case 3: frame = 2; at = 0x42; break;    /* pain: red */
            case 4: frame = 3; at = 0x02; break;    /* dead: dark red */
            default: frame = 0; at = 0x44;          /* green */
        }
        off = (unsigned char)(dep >> 11);
        if (off > 2) off = 2;
        dc_step = 8192u / sh;
        r0 = (unsigned char)((top < 0 ? 0 : top) >> 3);
        r1 = (unsigned char)(((bottom > VIEW_H ? VIEW_H : bottom) + 7) >> 3);
        if (frame == 3) r0 = r1 - 1;            /* corpse only colours its own row */
        /* clip the column range to the screen before looping */
        js = first < 0 ? (unsigned int)(-first) : 0;
        je = (first + (int)w > COLS) ? (unsigned int)(COLS - first) : w;
        if (first >= COLS || js >= je) continue;
        sp_u = js * ustep;
        sp_ustep = ustep;
        sp_c = (unsigned char)(first + (int)js);
        sp_n = (unsigned char)(je - js);
        sp_frame = &zombie_spr[frame << 9];
        sp_set = &sprset[off << 5];
        sp_dep = dep;
        if (top < 0) { sp_v = (unsigned int)(-top) * dc_step; sp_row = BUF; sp_par = 0x40; }
        else { sp_v = 0; sp_row = BUF + ((unsigned int)top << 5); sp_par = 0x40 | ((top & 1) << 3); }
        sp_count = (unsigned char)((bottom > VIEW_H ? VIEW_H : bottom) - (top < 0 ? 0 : top));
        sp_attr = at;
        sp_r0 = r0;
        sp_r1 = r1 > 16 ? 16 : r1;
        sp_vis = 0;
        sprite_cols();
        mvis[i] = sp_vis;
    }
}

/* masked 64 pixel wide overlay into the back buffer at byte column 12 */
void overlay_asm(void) __naked
{
#asm
    push ix
    ld   a,(_ov_y0)
    ld   l,a
    ld   h,0
    add  hl,hl
    add  hl,hl
    add  hl,hl
    add  hl,hl
    add  hl,hl
    ld   de,0xE00C
    add  hl,de
    ld   ix,(_ov_m)
    ld   de,(_ov_p)
    ld   a,(_ov_rows)
    ld   b,a
ov_row:
    push bc
    ld   b,8
ov_byte:
    ld   a,(ix+0)
    cpl
    and  (hl)
    ex   de,hl
    or   (hl)
    ex   de,hl
    ld   (hl),a
    inc  hl
    inc  de
    inc  ix
    djnz ov_byte
    ld   bc,24
    add  hl,bc
    pop  bc
    djnz ov_row
    pop  ix
    ret
#endasm
}

void overlay(const unsigned char *p, const unsigned char *m, unsigned char y0, unsigned char rows)
{
    if (y0 + rows > VIEW_H) rows = VIEW_H - y0;
    ov_p = p; ov_m = m; ov_y0 = y0; ov_rows = rows;
    overlay_asm();
}

void render_weapon(void)
{
    unsigned char i, y0 = flash ? 90 : 88;
    unsigned char *cov = &gun_cov[weapon * 40];
    if (weapon) overlay(gun1_pix, gun1_msk, y0, 40);
    else overlay(gun0_pix, gun0_msk, y0, 40);
    for (i = 0; i < 40; i++)
        if (cov[i]) ATTRBUF[((11 + (i >> 3)) << 5) + 12 + (i & 7)] = 0x47;
    if (flash) {
        if (weapon) overlay(flash1_pix, flash1_msk, 66, 24);
        else overlay(flash0_pix, flash0_msk, 66, 24);
        cov = &flash_cov[weapon * 32];
        for (i = 0; i < 32; i++)
            if (cov[i]) ATTRBUF[((8 + (i >> 3)) << 5) + 12 + (i & 7)] = 0x46;
    }
}

/* ------------------------------------------------------------ game logic */
unsigned char solid_at(unsigned int x, unsigned int y)
{
    unsigned char t;
    t = map_grid[(((y - 64) >> 8) << 6) + ((x - 64) >> 8)]; if (t) return t;
    t = map_grid[(((y - 64) >> 8) << 6) + ((x + 64) >> 8)]; if (t) return t;
    t = map_grid[(((y + 64) >> 8) << 6) + ((x - 64) >> 8)]; if (t) return t;
    return map_grid[(((y + 64) >> 8) << 6) + ((x + 64) >> 8)];
}

unsigned char monster_at(unsigned int x, unsigned int y, unsigned char self)
{
    unsigned char i;
    int dx, dy;
    for (i = 0; i < NUM_MONSTERS; i++) {
        if (i == self || mst[i] == 4) continue;
        dx = (int)(mx_[i] - x); dy = (int)(my_[i] - y);
        if (dx > -128 && dx < 128 && dy > -128 && dy < 128) return 1;
    }
    return 0;
}

void try_move(int dx, int dy)
{
    unsigned char t;
    unsigned int nx = px + dx, ny = py + dy;
    t = solid_at(nx, py);
    if (!t && !monster_at(nx, py, 255)) px = nx;
    else if (t == 5) state = 2;
    t = solid_at(px, ny);
    if (!t && !monster_at(px, ny, 255)) py = ny;
    else if (t == 5) state = 2;
}

void damage(unsigned char i, unsigned char dmg)
{
    mhp[i] -= dmg;
    if (mhp[i] <= 0) {
        mst[i] = 4; kills++; ammo += 4;
    } else {
        mst[i] = 3; mtim[i] = 10;
    }
}

void shoot(void)
{
    unsigned char i, best, hits, spread, cost;
    unsigned int bd;
    cost = weapon ? 2 : 1;
    if (fire_cool || ammo < cost) return;
    ammo -= cost;
    fire_cool = weapon ? 32 : 14;
    flash = 2;
    sfx(weapon);
    spread = weapon ? 4 : 0;
    /* pistol: nearest target on the crosshair. shotgun: up to 3 targets in a cone */
    for (hits = 0; hits < (weapon ? 3 : 1); hits++) {
        best = 255; bd = 0xFFFF;
        for (i = 0; i < NUM_MONSTERS; i++) {
            if (!mvis[i] || mst[i] == 4 || mst[i] == 5) continue;
            if (msc[i] - (int)mhw[i] - spread > 32 || msc[i] + (int)mhw[i] + spread < 31) continue;
            if (mdep[i] > zbuf[msc[i] < 0 ? 0 : msc[i] > 63 ? 63 : msc[i]] + 64 || mdep[i] >= bd) continue;
            bd = mdep[i]; best = i;
        }
        if (best == 255) break;
        if (weapon) damage(best, 14 + (random8() & 15) + (bd < 768 ? 12 : 0));
        else damage(best, 5 + (random8() & 7) + (bd < 512 ? 6 : 0));
        if (mst[best] != 4) break;      /* only a kill lets pellets continue */
        mvis[best] = 0;
    }
}

void monsters_think(unsigned char dt)
{
    unsigned char i;
    int dx, dy, adx, ady, d, sx, sy;
    unsigned int nx, ny, spd;
    for (i = 0; i < NUM_MONSTERS; i++) {
        if (mst[i] == 4) continue;
        dx = (int)(px - mx_[i]); dy = (int)(py - my_[i]);
        adx = dx < 0 ? -dx : dx; ady = dy < 0 ? -dy : dy;
        if (adx > 8000 || ady > 8000) continue;
        d = adx > ady ? adx + (ady >> 1) : ady + (adx >> 1);
        if (mtim[i] > dt) mtim[i] -= dt; else mtim[i] = 0;
        switch (mst[i]) {
            case 0:
                if (mvis[i] && d < 2560) { mst[i] = 1; mtim[i] = 20 + (random8() & 31); }
                break;
            case 1:
                if (!mtim[i] && mvis[i]) { mst[i] = 2; mtim[i] = 12; break; }
                if (!mtim[i]) mtim[i] = 25;
                if (d > 320) {
                    spd = 6 * dt;
                    sx = dx > 64 ? (int)spd : dx < -64 ? -(int)spd : 0;
                    sy = dy > 64 ? (int)spd : dy < -64 ? -(int)spd : 0;
                    nx = mx_[i] + sx; ny = my_[i] + sy;
                    if (!solid_at(nx, my_[i]) && !monster_at(nx, my_[i], i)) mx_[i] = nx;
                    if (!solid_at(mx_[i], ny) && !monster_at(mx_[i], ny, i)) my_[i] = ny;
                }
                break;
            case 2:
                if (!mtim[i]) {
                    if (mvis[i]) {
                        sfx(2);
                        if (random8() > (unsigned char)(d >> 5) + 60) {
                            health -= 3 + (random8() & 7);
                            hurt = 6;
                        }
                    }
                    mst[i] = 1; mtim[i] = 30 + (random8() & 63);
                }
                break;
            case 3:
                if (!mtim[i]) { mst[i] = 1; mtim[i] = 10; }
                break;
        }
    }
}

void message(char *a, char *b)
{
    unsigned char i;
    for (i = 4; i < 28; i++) {
        putch(i, 6, '-', 0x16);
        putch(i, 7, ' ', 0x56);
        putch(i, 8, ' ', 0x56);
        putch(i, 9, '-', 0x16);
    }
    print(16 - (strlen(a) >> 1), 7, a, 0x56);
    print(16 - (strlen(b) >> 1), 8, b, 0xD6);
}

/* ------------------------------------------------------------ menu + fire */
void fire_init(void)
{
    unsigned char y, t, b, ct, cb;
    unsigned char *comb = (unsigned char *)0xFA00;
    memset(FIRE, 0, 32 * (FIRE_H + 1));
    memset(FIRE + 32 * FIRE_H, 5, 32);
    /* attribute for every (top heat, bottom heat) pair: index top*8 + bottom */
    for (t = 0; t < 6; t++)
        for (b = 0; b < 6; b++) {
            ct = fire_col[t]; cb = fire_col[b];
            comb[(t << 3) | b] = (ct & 7) | ((cb & 7) << 3) | (((ct | cb) & 8) << 3);
        }
    /* top half of every fire cell = ink, bottom half = paper */
    for (y = FIRE_TOP << 3; y < 192; y++)
        memset((unsigned char *)scr_line(y), (y & 7) < 4 ? 0xFF : 0x00, 32);
}

/* one step of the classic fire: every cell copies the one below,
   sometimes cooling and drifting sideways; then convert to attributes */
void fire_step(void) __naked
{
#asm
    push ix
    exx
    ld   a,(_ri)
    ld   l,a
    ld   h,0xF9          ; alt HL = random table
    exx
    ld   de,0xF520       ; source = row below
    ld   ix,FIRE_H*32
fs_cell:
    ld   a,(de)
    ld   b,a             ; heat
    exx
    ld   a,(hl)
    inc  l
    exx
    ld   c,a             ; random byte
    and  7
    cp   2
    jr   nc,fs_keep      ; cool down with probability 1/4
    ld   a,b
    or   a
    jr   z,fs_keep
    dec  b
fs_keep:
    ld   a,c
    rrca
    rrca
    rrca
    and  3               ; sideways drift: 0 -> -1, 1/2 -> 0, 3 -> +1
    jr   z,fs_m1
    cp   3
    jr   z,fs_p1
    xor  a
    jr   fs_drift
fs_m1:
    ld   a,0xFF
    jr   fs_drift
fs_p1:
    ld   a,1
fs_drift:
    add  a,e
    and  31
    ld   l,a
    ld   a,e
    and  0xE0
    or   l               ; same row as source, drifted x
    sub  32              ; one row up
    ld   l,a
    ld   h,d
    jr   nc,fs_nb
    dec  h
fs_nb:
    ld   (hl),b
    inc  de
    dec  ix
    ld   a,ixh
    or   ixl
    jr   nz,fs_cell
    exx
    ld   a,l
    ld   (_ri),a
    exx

    ; ---- render to attributes
    ld   hl,0xF500
    ld   de,0x5800+FIRE_TOP*32
    ld   c,FIRE_TOP
fr_row:
    ld   b,0
fr_cell:
    ld   a,c
    cp   PY0
    jr   c,fr_draw
    cp   PY1
    jr   nc,fr_draw
    ld   a,b
    cp   PX0
    jr   c,fr_draw
    cp   PX1
    jr   c,fr_skip
fr_draw:
    push bc
    ld   a,(hl)
    add  a,a
    add  a,a
    add  a,a
    ld   c,a
    push hl
    ld   a,l
    add  a,32
    ld   l,a
    jr   nc,fr_nc1
    inc  h
fr_nc1:
    ld   a,(hl)
    or   c
    ld   l,a
    ld   h,0xFA
    ld   a,(hl)
    ld   (de),a
    pop  hl
    pop  bc
fr_skip:
    inc  hl
    inc  de
    inc  b
    ld   a,b
    cp   32
    jr   nz,fr_cell
    ld   a,l
    add  a,32
    ld   l,a
    jr   nc,fr_nc2
    inc  h
fr_nc2:
    inc  c
    ld   a,c
    cp   24
    jr   nz,fr_row
    pop  ix
    ret
#endasm
}

void draw_menu(void)
{
    unsigned char i;
    clear_cells(PX0, PY0, PX1, PY1, 0x00);
    for (i = PX0; i < PX1; i++) { putch(i, PY0, '-', 0x02); putch(i, PY1 - 1, '-', 0x02); }
    print(PX0 + 2, PY0 + 1, "1 START GAME", 0x47);
    print(PX0 + 2, PY0 + 2, "2 JOY", 0x46);
    print(PX0 + 8, PY0 + 2, (char *)ctl_name[control], 0x45);
    print(PX0 + 2, PY0 + 3, "3 REDEFINE KEYS", 0x46);
    print(PX0 + 2, PY0 + 4, "4 SOUND", 0x46);
    print(PX0 + 10, PY0 + 4, sound ? "ON " : "OFF", 0x45);
    print(PX0 + 2, PY0 + 6, has_ay ? "AY SOUND (128K)" : "BEEPER (48K)  ", 0x03);
    print(PX0 + 2, PY0 + 7, "FIRE TO PLAY", 0xC7);
}

void show_key(unsigned char col, unsigned char row, unsigned char k)
{
    unsigned char b;
    for (b = 0; b < 5; b++)
        if (kbit[k] == (1 << b)) break;
    print(col, row, "     ", 0x45);
    print(col, row, (char *)key_name[krow[k] * 5 + b], 0x45);
}

void redefine(void)
{
    unsigned char k, r, b, done, x, y;
    clear_cells(PX0, PY0, PX1, PY1, 0x00);
    for (r = PX0; r < PX1; r++) { putch(r, PY0, '-', 0x02); putch(r, PY1 - 1, '-', 0x02); }
    print(PX0 + 4, PY0 + 1, "REDEFINE KEYS", 0x47);
    print(PX0 + 2, PY0 + 7, "PRESS EACH KEY", 0x03);
    for (k = 0; k < 8; k++) {
        x = PX0 + 1 + (k >> 2) * 11;
        y = PY0 + 2 + (k & 3);
        print(x, y, (char *)act_name[k], 0xC6);        /* flashing: waiting for this one */
        wait_release();
        done = 0;
        while (!done) {
            ri = random8(); fire_step();
            readkeys();
            for (r = 0; r < 8 && !done; r++)
                for (b = 0; b < 5; b++)
                    if (!(keys[r] & (1 << b))) { krow[k] = r; kbit[k] = 1 << b; done = 1; break; }
        }
        sfx(4);
        print(x, y, (char *)act_name[k], 0x06);
        show_key(x + 6, y, k);
    }
    print(PX0 + 2, PY0 + 7, "  ALL DONE!   ", 0x44);
    wait_release();
    for (k = 0; k < 40; k++) { ri = random8(); fire_step(); }
}

void menu(void)
{
    unsigned char go = 0, in;
    border(0);
    dzx0_standard(title_zx0, SCREEN);
    fire_init();
    draw_menu();
    wait_release();
    while (!go) {
        ri = random8(); fire_step();
        readkeys();
        if (key_down(3, 1)) go = 1;                         /* 1 */
        else if (key_down(3, 2)) {                          /* 2 */
            control = (control + 1) % 6; sfx(4); draw_menu(); wait_release();
        } else if (key_down(3, 4)) {                        /* 3 */
            sfx(4); redefine(); draw_menu();
        } else if (key_down(3, 8)) {                        /* 4 */
            sound ^= 1; sfx(4); draw_menu(); wait_release();
        } else {
            in = read_input();
            if (in & IN_FIRE) go = 1;
        }
    }
    rnd ^= ticks | 1;
    sfx(4);
    wait_release();
}

/* ------------------------------------------------------------ main loop */
void play(void)
{
    unsigned int last;
    unsigned char dt, in;
    int cs, sn;

    level_reset();
    last = ticks;
    for (;;) {
        dt = (unsigned char)(ticks - last);
        last = ticks;
        if (dt > 8) dt = 8;
        if (dt == 0) dt = 1;

        in = read_input();
        if (in & IN_LEFT) pa = (pa - 8 * dt) & 1023;
        if (in & IN_RIGHT) pa = (pa + 8 * dt) & 1023;
        cs = icos(pa); sn = isin(pa);
        if (in & IN_UP) try_move(fm(20 * dt, cs), fm(20 * dt, sn));
        if (in & IN_DOWN) try_move(-fm(16 * dt, cs), -fm(16 * dt, sn));
        if (in & IN_SLEFT) try_move(fm(16 * dt, sn), -fm(16 * dt, cs));
        if (in & IN_SRIGHT) try_move(-fm(16 * dt, sn), fm(16 * dt, cs));
        if ((in & IN_WEAPON) && !(prev_in & IN_WEAPON)) { weapon ^= 1; sfx(4); }
        prev_in = in;
        if (fire_cool > dt) fire_cool -= dt; else fire_cool = 0;
        if (in & IN_FIRE) shoot();

        monsters_think(dt);

        clearbuf();
        render_walls();
        colour_walls();
        render_sprites();
        render_weapon();
        blit();
        border(hurt ? 2 : flash ? 6 : 0);
        if (flash) flash--;
        if (hurt) hurt--;
        if (health <= 0) { health = 0; state = 1; }
        hud_update();

        if (state) {
            border(0);
            if (state == 1) { sfx(3); message("YOU DIED", "PRESS FIRE"); }
            else {
                message("LEVEL COMPLETE!", "PRESS FIRE");
                print(10, 9, " KILLS ", 0x16);
                printnum(17, 9, kills, 2, 0x16);
                putch(19, 9, '/', 0x16);
                printnum(20, 9, NUM_MONSTERS, 2, 0x16);
            }
            wait_release();
            while (!(read_input() & IN_FIRE)) ;
            wait_release();
            return;
        }
    }
}

void main(void)
{
    isr_setup();
    build_tables();
    detect_ay();
    for (;;) {
        menu();
        play();
    }
}
