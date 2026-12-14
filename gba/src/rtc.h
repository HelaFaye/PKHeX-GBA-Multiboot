/* rtc.h -- the cartridge's clock: the Seiko S-3511A that Ruby, Sapphire and
 * Emerald carry, on the cartridge's GPIO port (0x080000C4 data, C6
 * direction, C8 read enable; pins: 0 SCK, 1 SIO, 2 CS).
 *
 * What RTCread and FlashGBX do after a new battery: the chip is reset (it
 * clears the power-failure flag the game reports as "The internal battery
 * has run dry") and set to 24-hour mode, then given the date and time.
 *
 * The protocol is pret/pokeemerald's siirtc.c, the game's own driver: a
 * transfer begins with CS high, a command byte goes out MSB first
 * (0110 CCC R: C the register, R 1 to read), data bytes LSB first; SIO is
 * sampled on SCK's rising edge. The date and time are BCD: year (00..99 for
 * 2000..2099), month, day, day of the week (0 Sunday), hour (24-hour), minute,
 * second. The port goes through rtc_port_t, so the host test can put a model
 * of the chip, and pret's driver, on the other end. */
#ifndef RTC_H
#define RTC_H
#include <stdint.h>

typedef struct {
    void (*data)(void *ctx, uint16_t v);      /* 0x080000C4, written */
    uint16_t (*read)(void *ctx);              /* 0x080000C4, read */
    void (*dir)(void *ctx, uint16_t v);       /* 0x080000C6: 1 = the GBA drives the pin */
    void (*enable)(void *ctx, uint16_t v);    /* 0x080000C8: 1 = the port reads back */
    void *ctx;
} rtc_port_t;

typedef struct {
    uint16_t year;                            /* 2000..2099 */
    uint8_t month, day, weekday, hour, minute, second;
} rtc_time_t;

#define RTC_STATUS_24HOUR 0x40
#define RTC_STATUS_POWER  0x80                /* power failed since the last reset */

int rtc_get_status(const rtc_port_t *p);      /* the raw status byte */
/* The date and time; -1 if what came back is not a date (no chip answered:
 * the port reads as ROM, or all ones). */
int rtc_get(const rtc_port_t *p, rtc_time_t *t);
/* Reset (the power-failure flag cleared), 24-hour mode, the date and time;
 * the day of the week is worked out here. -1 if t is not a valid date. */
int rtc_set(const rtc_port_t *p, const rtc_time_t *t);

int rtc_valid(const rtc_time_t *t);
int rtc_weekday(int year, int month, int day);   /* 0 Sunday */
int rtc_days_in_month(int year, int month);
#endif
