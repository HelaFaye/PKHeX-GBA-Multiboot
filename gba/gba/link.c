/* link.c -- see link.h. */
#include "link.h"

#define REG_SIOMULTI1   (*(volatile uint16_t *)0x04000122)
#define REG_SIOCNT      (*(volatile uint16_t *)0x04000128)
#define REG_SIOMLT_SEND (*(volatile uint16_t *)0x0400012A)
#define REG_RCNT        (*(volatile uint16_t *)0x04000134)
#define REG_TM3CNT_L    (*(volatile uint16_t *)0x0400010C)
#define REG_TM3CNT_H    (*(volatile uint16_t *)0x0400010E)

#define SIO_MULTI   0x2000
#define SIO_115200  0x0003
#define SIO_CHILD   0x0004      /* SI: high on a child */
#define SIO_ERROR   0x0040
#define SIO_START   0x0080

/* Timer 3 at 1/64 of the clock: 262144 ticks a second, 3.8 us each. */
#define GAP_TICKS   160         /* about 610 us between words, as the games pace them */
#define WAIT_TICKS  1000        /* a transfer takes about 180 us: give up after 3.8 ms */

void link_init(void)
{
    REG_RCNT = 0;
    REG_SIOCNT = SIO_MULTI | SIO_115200;
    REG_TM3CNT_H = 0;
    REG_TM3CNT_L = 0;
    REG_TM3CNT_H = 0x0081;      /* on, prescaler 64 */
}

static uint16_t ticks(void) { return REG_TM3CNT_L; }

int link_word(void *ctx, uint16_t w)
{
    (void)ctx;
    static uint16_t last;
    while ((uint16_t)(ticks() - last) < GAP_TICKS) {}
    if (REG_SIOCNT & SIO_CHILD)
        return -1;
    REG_SIOMLT_SEND = w;
    REG_SIOCNT |= SIO_START;
    const uint16_t t0 = ticks();
    while (REG_SIOCNT & SIO_START)
        if ((uint16_t)(ticks() - t0) > WAIT_TICKS) {
            REG_SIOCNT = SIO_MULTI | SIO_115200;   /* stop it */
            last = ticks();
            return -1;
        }
    last = ticks();
    if (REG_SIOCNT & SIO_ERROR)
        return -1;
    return REG_SIOMULTI1;       /* 0xFFFF with no child: never the handshake */
}
