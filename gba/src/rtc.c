/* rtc.c -- see rtc.h. The pin sequences are pret/pokeemerald's siirtc.c:
 * each level written three times before the clock edge, as the game does,
 * for the chip's setup time. */
#include "rtc.h"

enum { SCK = 1, SIO = 2, CS = 4 };
enum { CMD_RESET = 0x60, CMD_STATUS = 0x62, CMD_DATETIME = 0x64, RD = 1 };

static void begin(const rtc_port_t *p, int read) {
    p->enable(p->ctx, 1);
    p->data(p->ctx, SCK);
    p->data(p->ctx, SCK | CS);
    p->dir(p->ctx, SCK | SIO | CS);
    (void)read;
}

static void end(const rtc_port_t *p) {
    p->data(p->ctx, SCK);
    p->data(p->ctx, SCK);
}

static void out_bit(const rtc_port_t *p, int b) {
    const uint16_t v = (uint16_t)((b & 1) << 1);
    p->data(p->ctx, v | CS);
    p->data(p->ctx, v | CS);
    p->data(p->ctx, v | CS);
    p->data(p->ctx, v | SCK | CS);
}

static void command(const rtc_port_t *p, uint8_t c) {
    for (int i = 7; i >= 0; i--) out_bit(p, c >> i);
}

static void put_byte(const rtc_port_t *p, uint8_t v) {
    for (int i = 0; i < 8; i++) out_bit(p, v >> i);
}

static uint8_t get_byte(const rtc_port_t *p) {
    uint8_t v = 0;
    for (int i = 0; i < 8; i++) {
        for (int k = 0; k < 5; k++) p->data(p->ctx, CS);
        p->data(p->ctx, SCK | CS);
        v = (uint8_t)((v >> 1) | ((p->read(p->ctx) & SIO) >> 1) << 7);
    }
    return v;
}

static void to_read(const rtc_port_t *p) { p->dir(p->ctx, SCK | CS); }

int rtc_get_status(const rtc_port_t *p) {
    begin(p, 1);
    command(p, CMD_STATUS | RD);
    to_read(p);
    const uint8_t s = get_byte(p);
    end(p);
    return s;
}

static int from_bcd(uint8_t b, int lo, int hi) {
    if ((b & 0xF) > 9 || (b >> 4) > 9) return -1;
    const int v = (b >> 4) * 10 + (b & 0xF);
    return v < lo || v > hi ? -1 : v;
}

static uint8_t to_bcd(int v) { return (uint8_t)((v / 10) << 4 | v % 10); }

int rtc_days_in_month(int year, int month) {
    static const uint8_t days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 0;
    if (month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) return 29;
    return days[month - 1];
}

/* Sakamoto's method */
int rtc_weekday(int y, int m, int d) {
    static const uint8_t t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

int rtc_valid(const rtc_time_t *t) {
    return t->year >= 2000 && t->year <= 2099 && t->month >= 1 && t->month <= 12 && t->day >= 1 &&
           t->day <= rtc_days_in_month(t->year, t->month) && t->hour < 24 && t->minute < 60 && t->second < 60;
}

int rtc_get(const rtc_port_t *p, rtc_time_t *t) {
    uint8_t b[7];
    begin(p, 1);
    command(p, CMD_DATETIME | RD);
    to_read(p);
    for (int i = 0; i < 7; i++) b[i] = get_byte(p);
    end(p);
    const int y = from_bcd(b[0], 0, 99), mo = from_bcd(b[1], 1, 12), d = from_bcd(b[2], 1, 31),
              w = from_bcd(b[3], 0, 6), h = from_bcd(b[4] & 0x7F, 0, 23), mi = from_bcd(b[5], 0, 59),
              s = from_bcd(b[6], 0, 59);
    if (y < 0 || mo < 0 || d < 0 || w < 0 || h < 0 || mi < 0 || s < 0) return -1;
    t->year = (uint16_t)(2000 + y);
    t->month = (uint8_t)mo;
    t->day = (uint8_t)d;
    t->weekday = (uint8_t)w;
    t->hour = (uint8_t)h;
    t->minute = (uint8_t)mi;
    t->second = (uint8_t)s;
    return rtc_valid(t) ? 0 : -1;
}

int rtc_set(const rtc_port_t *p, const rtc_time_t *t) {
    if (!rtc_valid(t)) return -1;
    begin(p, 0);                              /* reset: the power-failure flag cleared */
    command(p, CMD_RESET);
    end(p);
    begin(p, 0);                              /* 24-hour mode, no interrupts */
    command(p, CMD_STATUS);
    put_byte(p, RTC_STATUS_24HOUR);
    end(p);
    const uint8_t b[7] = {to_bcd(t->year - 2000), to_bcd(t->month), to_bcd(t->day),
                          to_bcd(rtc_weekday(t->year, t->month, t->day)), to_bcd(t->hour), to_bcd(t->minute),
                          to_bcd(t->second)};
    begin(p, 0);
    command(p, CMD_DATETIME);
    for (int i = 0; i < 7; i++) put_byte(p, b[i]);
    end(p);
    return 0;
}
