/* test_rtc.c -- the cartridge clock's driver (src/rtc.c) against a model of
 * the Seiko S-3511A on the GBA's GPIO port, and against the game's own
 * driver, pret/pokeemerald's siirtc.c (test/fetch_siirtc.py), each way: what
 * one writes, the other reads.
 *
 * The model: pins 0 SCK, 1 SIO, 2 CS. A transfer begins when CS rises. Bits
 * are taken on SCK's rising edge: a command byte MSB first (0110 CCC R),
 * then data LSB first; read data is put on SIO at SCK's falling edge. Only
 * the pins the GBA has set as outputs (0x080000C6) follow its writes, and
 * the port reads back only while enabled (0x080000C8); otherwise reads give
 * the ROM's bytes. Reset sets 2000-01-01 00:00:00 and clears the status (the
 * power-failure flag with it, which nothing else clears: pret's driver resets
 * the chip when it finds the flag); a status write sets only the 24-hour and
 * interrupt bits; in 24-hour mode the hour reads with bit 7 set
 * from noon (the chip's PM flag). */
#include <stdio.h>
#include <string.h>

#include "../src/rtc.h"
#include "../build/ref/siirtc.h"

static int fails, checks;
#define CHECK(what, ok) do { checks++; if (!(ok)) { fails++; printf("  FAIL  %s\n", what); } } while (0)

static struct {
    int present;                          /* 0: no chip on the port */
    uint16_t dir, enable, pins;           /* the GBA's direction, read enable, last levels it drove */
    int sck, cs, sio_out;                 /* the lines as the chip sees them; what it drives on SIO */
    int phase, bits, idx, read, cmd;      /* 0 idle, 1 command, 2 data */
    uint8_t byte;
    uint8_t dt[7], status, alarm[2];
    int writes;                           /* pin writes seen */
} m;

static void chip_reset(void) {
    static const uint8_t epoch[7] = {0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00};
    memcpy(m.dt, epoch, 7);
    m.status = 0;
}

static void model_init(int present, uint8_t status) {
    memset(&m, 0, sizeof m);
    m.present = present;
    m.sck = 1;
    chip_reset();
    m.status = status;
}

static uint8_t *reg(int cmd, int idx, int *n) {
    switch (cmd) {
    case 1: *n = 1; return &m.status;
    case 2: *n = 7; return &m.dt[idx];
    case 3: *n = 3; return &m.dt[4 + idx];
    case 4: *n = 2; return &m.alarm[idx];
    default: *n = 0; return NULL;
    }
}

static uint8_t out_byte(void) {
    int n;
    uint8_t v = *reg(m.cmd, m.idx, &n);
    if (m.cmd == 2 && m.idx == 4 && (m.status & RTC_STATUS_24HOUR) && v >= 0x12) v |= 0x80;
    if (m.cmd == 3 && m.idx == 0 && (m.status & RTC_STATUS_24HOUR) && v >= 0x12) v |= 0x80;
    return v;
}

static void pins(uint16_t v) {
    m.writes++;
    m.pins = v;
    if (!m.present) return;
    const int sck = m.dir & 1 ? v & 1 : m.sck, cs = m.dir & 4 ? v >> 2 & 1 : m.cs;
    const int sio = m.dir & 2 ? v >> 1 & 1 : m.sio_out;
    if (!cs) m.phase = 0;
    else if (!m.cs) { m.phase = 1; m.bits = 0; m.byte = 0; }
    if (cs && m.sck && !sck && m.phase == 2 && m.read) {
        int n;
        if (m.bits == 0) m.byte = reg(m.cmd, m.idx, &n) ? out_byte() : 0xFF;
        m.sio_out = m.byte >> m.bits & 1;
    }
    if (cs && !m.sck && sck) {
        if (m.phase == 1) {
            m.byte = (uint8_t)(m.byte << 1 | sio);
            if (++m.bits == 8) {
                if (m.byte >> 4 != 6) m.phase = 0;
                else {
                    m.cmd = m.byte >> 1 & 7;
                    m.read = m.byte & 1;
                    m.phase = 2; m.bits = 0; m.idx = 0; m.byte = 0;
                    if (m.cmd == 0 && !m.read) chip_reset();
                }
            }
        } else if (m.phase == 2 && !m.read) {
            m.byte |= (uint8_t)(sio << m.bits);
            if (++m.bits == 8) {
                int n;
                uint8_t *r = reg(m.cmd, m.idx, &n);
                if (r && m.idx < n) *r = m.cmd == 1 ? (uint8_t)((m.status & RTC_STATUS_POWER) | (m.byte & 0x6A)) : m.byte;
                m.idx++; m.bits = 0; m.byte = 0;
            }
        } else if (m.phase == 2) {
            if (++m.bits == 8) { m.bits = 0; m.idx++; }
        }
    }
    m.sck = sck;
    m.cs = cs;
}

static uint16_t port_read(void) {
    if (!m.enable || !m.present) return 0x4E41;              /* the ROM's bytes there */
    uint16_t v = 0;
    for (int b = 0; b < 3; b++) {
        const int level = m.dir >> b & 1 ? m.pins >> b & 1 : b == 1 ? m.sio_out : 0;
        v |= (uint16_t)(level << b);
    }
    return v;
}

/* the two drivers' ways onto the port */
void gpio_data(uint16_t v) { pins(v); }
void gpio_dir(uint16_t v) { m.dir = v; }
void gpio_enable(uint16_t v) { m.enable = v; }
uint16_t gpio_read(void) { return port_read(); }
static void p_data(void *c, uint16_t v) { (void)c; pins(v); }
static uint16_t p_read(void *c) { (void)c; return port_read(); }
static void p_dir(void *c, uint16_t v) { (void)c; m.dir = v; }
static void p_enable(void *c, uint16_t v) { (void)c; m.enable = v; }
static const rtc_port_t port = {p_data, p_read, p_dir, p_enable, 0};

int main(void) {
    char msg[160];

    CHECK("weekdays: 2000-01-01 Sat, 2026-12-14 Mon, 2024-02-29 Thu, 2099-12-31 Thu",
          rtc_weekday(2000, 1, 1) == 6 && rtc_weekday(2026, 12, 14) == 1 && rtc_weekday(2024, 2, 29) == 4 &&
          rtc_weekday(2099, 12, 31) == 4);
    CHECK("February: 29 days in 2000 and 2024, 28 in 2001 and 2100",
          rtc_days_in_month(2000, 2) == 29 && rtc_days_in_month(2024, 2) == 29 && rtc_days_in_month(2001, 2) == 28 &&
          rtc_days_in_month(2100, 2) == 28 && rtc_days_in_month(2026, 4) == 30 && rtc_days_in_month(2026, 12) == 31);

    /* a cartridge with a new battery: the power-failure flag, 12-hour mode */
    model_init(1, RTC_STATUS_POWER);
    CHECK("the status read: the power-failure flag", rtc_get_status(&port) == RTC_STATUS_POWER);
    rtc_time_t t;
    CHECK("the date read after a power failure: 2000-01-01",
          rtc_get(&port, &t) == 0 && t.year == 2000 && t.month == 1 && t.day == 1 && t.hour == 0);

    const rtc_time_t set = {2026, 12, 14, 0, 15, 5, 3};
    CHECK("set 2026-12-14 15:05:03", rtc_set(&port, &set) == 0);
    static const uint8_t want[7] = {0x26, 0x12, 0x14, 0x01, 0x15, 0x05, 0x03};
    snprintf(msg, sizeof msg, "... the chip holds it in BCD, Monday worked out (%02x %02x %02x %02x %02x %02x %02x)",
             m.dt[0], m.dt[1], m.dt[2], m.dt[3], m.dt[4], m.dt[5], m.dt[6]);
    CHECK(msg, !memcmp(m.dt, want, 7));
    snprintf(msg, sizeof msg, "... its status: 24-hour, the power-failure flag cleared (%#x)", m.status);
    CHECK(msg, m.status == RTC_STATUS_24HOUR);
    CHECK("... the transfer ended with CS low", !m.cs && m.phase == 0);
    memset(&t, 0, sizeof t);
    CHECK("read back by the editor: 15:05:03 (the PM flag taken off the hour), Monday",
          rtc_get(&port, &t) == 0 && t.year == 2026 && t.month == 12 && t.day == 14 && t.weekday == 1 &&
          t.hour == 15 && t.minute == 5 && t.second == 3);

    /* the game's own driver reads what the editor wrote */
    struct SiiRtcInfo r;
    memset(&r, 0, sizeof r);
    SiiRtcUnprotect();
    CHECK("pret's SiiRtcGetDateTime reads the editor's date", SiiRtcGetDateTime(&r) && r.year == 0x26 &&
          r.month == 0x12 && r.day == 0x14 && r.dayOfWeek == 1 && r.hour == 0x15 && r.minute == 0x05 && r.second == 0x03);
    CHECK("... and SiiRtcGetStatus: 24-hour, no power failure",
          SiiRtcGetStatus(&r) && (r.status & SIIRTCINFO_24HOUR) && !(r.status & SIIRTCINFO_POWER));
    CHECK("... and SiiRtcProbe finds nothing to fix (1: no reset)", SiiRtcProbe() == 1);

    /* the editor reads what the game's driver wrote */
    struct SiiRtcInfo w = {0x31, 0x01, 0x31, 0x05, 0x23, 0x59, 0x58, 0, 0, 0};
    CHECK("pret's SiiRtcSetDateTime writes 2031-01-31 23:59:58", SiiRtcSetDateTime(&w));
    CHECK("... the editor reads it", rtc_get(&port, &t) == 0 && t.year == 2031 && t.month == 1 && t.day == 31 &&
                                     t.weekday == 5 && t.hour == 23 && t.minute == 59 && t.second == 58);

    /* SiiRtcReset after a power failure, as the game's probe does: the
     * editor's status read agrees with the game's */
    model_init(1, RTC_STATUS_POWER);
    SiiRtcUnprotect();
    CHECK("after pret's SiiRtcReset, the editor reads 24-hour, no power failure",
          SiiRtcReset() && rtc_get_status(&port) == RTC_STATUS_24HOUR);

    /* what it must not write */
    model_init(1, RTC_STATUS_POWER);
    const rtc_time_t bad[] = {{2026, 2, 29, 0, 0, 0, 0}, {2100, 1, 1, 0, 0, 0, 0}, {1999, 12, 31, 0, 0, 0, 0},
                              {2026, 13, 1, 0, 0, 0, 0}, {2026, 4, 31, 0, 0, 0, 0}, {2026, 1, 1, 0, 24, 0, 0},
                              {2026, 1, 1, 0, 0, 60, 0}, {2026, 1, 1, 0, 0, 0, 60}};
    int refused = 1;
    for (unsigned k = 0; k < sizeof bad / sizeof bad[0]; k++) refused &= rtc_set(&port, &bad[k]) == -1;
    CHECK("no date that is not one: 2026-02-29, 2100, 1999, month 13, April 31, 24h, 60 min, 60 s", refused);
    CHECK("... nothing put on the port for them", m.writes == 0 && m.status == RTC_STATUS_POWER);
    CHECK("2024-02-29 is a date", rtc_set(&port, &(rtc_time_t){2024, 2, 29, 0, 12, 0, 0}) == 0 && m.dt[2] == 0x29 &&
                                  m.dt[3] == 0x04);

    /* no chip: the port reads as ROM */
    model_init(0, 0);
    CHECK("no chip on the port: no date", rtc_get(&port, &t) == -1);

    printf("test_rtc: %d checks, %s\n", checks, fails ? "FAILED" : "all passed");
    return fails != 0;
}
