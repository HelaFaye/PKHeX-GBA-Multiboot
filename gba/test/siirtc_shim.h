/* siirtc_shim.h -- what pret's siirtc.c needs from gba/gba.h, on the host;
 * its GPIO port as calls into test_rtc.c's model of the S-3511A. */
#ifndef SIIRTC_SHIM_H
#define SIIRTC_SHIM_H
#include <stddef.h>
#include <stdint.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef volatile uint16_t vu16;
typedef uint8_t bool8;
#define TRUE 1
#define FALSE 0
#define UNUSED __attribute__((unused))
#define UBFIX 1
void gpio_data(uint16_t v);
void gpio_dir(uint16_t v);
void gpio_enable(uint16_t v);
uint16_t gpio_read(void);
#endif
