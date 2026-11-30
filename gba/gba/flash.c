/* flash.c -- GBA cartridge flash, from code running in EWRAM (as code that
 * sends flash commands must). Adapted from gbagate's rom/savetool.c
 * (GPL-3.0), which is tested against mGBA's emulated chip; see there for
 * the chips and their IDs.
 *
 * Only 128 KB chips: every Generation 3 Pokemon game has one, and main.c
 * refuses any other. Those are the Sanyo and Macronix parts, which take the
 * same commands: a 4 KB sector erase, then a byte at a time, each polled
 * until it reads back (DQ7 data polling). Atmel's GBA parts are all 64 KB, so
 * their 128-byte page programming is not here.
 *
 * Every access goes through FL_RD / FL_WR, so test/test_flash.c can run this
 * file on the host against a model of the chips, faults included. */
#include "flash.h"

#ifdef FLASH_HOST
uint8_t fl_rd(uint32_t off);
void fl_wr(uint32_t off, uint8_t v);
extern volatile uint16_t fl_waitcnt, fl_ime;
#define FL_RD(o)    fl_rd(o)
#define FL_WR(o, v) fl_wr((o), (v))
#define REG_WAITCNT fl_waitcnt
#define REG_IME     fl_ime
#else
#define FL_RD(o)    (((volatile uint8_t *)0x0E000000)[o])
#define FL_WR(o, v) (((volatile uint8_t *)0x0E000000)[o] = (v))
#define REG_WAITCNT (*(volatile uint16_t *)0x04000204)
#define REG_IME     (*(volatile uint16_t *)0x04000208)
#endif

static uint32_t s_id;

static void cmd(uint8_t c) {
    FL_WR(0x5555, 0xAA);
    FL_WR(0x2AAA, 0x55);
    FL_WR(0x5555, c);
}
static void bank(uint32_t b) { cmd(0xB0); FL_WR(0, (uint8_t)b); }
/* Poll until off reads want, or about spins reads. */
static int wait_for(uint32_t off, uint8_t want, uint32_t spins) {
    while (spins--) if (FL_RD(off) == want) return 1;
    return 0;
}

uint32_t flash_chip_id(void) {
    REG_WAITCNT = 0x4317;          /* SRAM/flash: 8 wait states */
    cmd(0x90);
    for (volatile int i = 0; i < 2000; i++) {}
    s_id = (uint32_t)FL_RD(0) | (uint32_t)FL_RD(1) << 8;
    cmd(0xF0);
    cmd(0xF0);
    for (volatile int i = 0; i < 2000; i++) {}
    return s_id;
}

uint32_t flash_chip_size(uint32_t id) {
    switch (id) {
    case 0x1362: case 0x09C2: return 0x20000;                       /* Sanyo, Macronix 1M */
    case 0x3D1F: case 0x1B32: case 0xD4BF: case 0x1CC2: return 0x10000;
    default: return 0;
    }
}

int flash_read(void *ctx, unsigned sector, uint8_t *buf) {
    (void)ctx;
    if (sector >= 32) return -1;
    const uint32_t off = sector * 0x1000u;
    bank(off >> 16);
    for (uint32_t k = 0; k < 0x1000; k++) buf[k] = FL_RD((off & 0xFFFF) + k);
    bank(0);
    return 0;
}

int flash_write(void *ctx, unsigned sector, const uint8_t *src) {
    (void)ctx;
    if (sector >= 32) return -1;
    const uint32_t off = sector * 0x1000u, base = off & 0xFFFF;
    bank(off >> 16);
    const uint16_t ime = REG_IME;
    REG_IME = 0;
    cmd(0x80);                                         /* erase the 4 KB sector */
    FL_WR(0x5555, 0xAA);
    FL_WR(0x2AAA, 0x55);
    FL_WR(base, 0x30);
    int ok = wait_for(base, 0xFF, 2000000);
    for (uint32_t k = 0; k < 0x1000 && ok; k++) {
        if (src[k] == 0xFF) continue;                  /* erased already */
        cmd(0xA0);
        FL_WR(base + k, src[k]);
        ok = wait_for(base + k, src[k], 20000);
    }
    if (!ok) cmd(0xF0);                                /* a chip left mid-command: back to reading */
    REG_IME = ime;
    bank(0);
    return ok ? 0 : -1;
}
