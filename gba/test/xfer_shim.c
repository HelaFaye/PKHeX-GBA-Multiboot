/* xfer_shim.c -- src/xfer.c as a shared library for test/test_broker.py:
 * one link and one transfer, the word exchange given by the test. */
#include "../src/xfer.h"

static xlink_t l;
static xfer_t x;

void shim_init(xfer_word_fn word, int resend, int give_up)
{
    l.word = word;
    l.ctx = 0;
    xfer_init(&x, &l);
    if (resend) x.resend = (uint16_t)resend;
    if (give_up) x.give_up = (uint16_t)give_up;
}
int shim_connect(int tries) { return xlink_connect(&l, tries); }
int shim_hello(uint8_t *v, uint16_t *files) { return xfer_hello(&x, v, files); }
int shim_name(int i, char *out, int cap) { return xfer_name(&x, (uint16_t)i, out, cap); }
int shim_get(int i, uint8_t *buf, uint32_t cap, uint32_t *size) { return xfer_get(&x, (uint16_t)i, buf, cap, size); }
int shim_put(const char *name, const uint8_t *buf, uint32_t n) { return xfer_put(&x, name, buf, n); }
uint32_t shim_rounds(void) { return l.rounds; }
uint32_t shim_bad(void) { return l.bad; }
void shim_pack(int type, int seq, int arg, const uint8_t *p, int n, uint16_t out[8])
{
    xmsg_t m = {(uint8_t)type, (uint8_t)seq, (uint8_t)arg, (uint8_t)n, {0}};
    for (int i = 0; i < n && i < XF_PAYLOAD; i++) m.payload[i] = p[i];
    xmsg_pack(&m, out);
}
