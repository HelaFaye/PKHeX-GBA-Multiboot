/* test_xfer.c -- the editor's link and protocol cores (src/xfer.c) against
 * a model of GB-Link's GBA link relay and a broker, both in memory.
 *
 * The model, per BROKER.md: the adapter answers the handshake, then each
 * round sends a checksum and a queued command (zeros when none); it relays
 * every non-zero command the GBA sends to the broker. The network between
 * them loses, repeats and delays commands, at rates the test sets. */
#include "../src/xfer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t rng = 1;
static unsigned rnd(unsigned n) { rng = rng * 1103515245u + 12345u; return (rng >> 16) % n; }

/* ---- the broker: a folder of files in memory ---- */
#define MAXF 4
typedef struct { char name[64]; uint8_t data[512]; uint32_t size; } file_t;
static file_t folder[MAXF];
static int nfiles;
static struct { int open; uint32_t size, crc; char name[64]; uint8_t data[512]; } up;
static int replies_sent;

static void broker(const xmsg_t *q, xmsg_t *a)
{
    memset(a, 0, sizeof *a);
    a->type = q->type | XF_REPLY;
    a->seq = q->seq;
    a->arg = XF_OK;
    uint32_t i = q->payload[0] | q->payload[1] << 8;
    uint32_t off = i | q->payload[2] << 16 | (uint32_t)q->payload[3] << 24;
    switch (q->type) {
    case XF_HELLO:
        a->len = 3; a->payload[0] = 1; a->payload[1] = (uint8_t)nfiles;
        break;
    case XF_NAME: {
        if (i >= (uint32_t)nfiles) { a->arg = XF_ERR_NOFILE; break; }
        int nl = (int)strlen(folder[i].name), s = q->arg * XF_PAYLOAD;
        int k = nl - s < 0 ? 0 : nl - s > XF_PAYLOAD ? XF_PAYLOAD : nl - s;
        memcpy(a->payload, folder[i].name + s, (size_t)k);
        a->len = (uint8_t)k;
        break;
    }
    case XF_OPEN:
        if (i >= (uint32_t)nfiles) { a->arg = XF_ERR_NOFILE; break; }
        up.open = 2 + (int)i;
        a->len = 8;
        { uint32_t n = folder[i].size, c = xfer_crc32(folder[i].data, n);
          for (int b = 0; b < 4; b++) { a->payload[b] = (uint8_t)(n >> 8 * b); a->payload[4 + b] = (uint8_t)(c >> 8 * b); } }
        break;
    case XF_READ: {
        if (up.open < 2) { a->arg = XF_ERR_STATE; break; }
        file_t *f = &folder[up.open - 2];
        if (off >= f->size) { a->arg = XF_ERR_RANGE; break; }
        uint32_t k = f->size - off > XF_PAYLOAD ? XF_PAYLOAD : f->size - off;
        memcpy(a->payload, f->data + off, k);
        a->len = (uint8_t)k;
        break;
    }
    case XF_CREATE:
        up.open = 1;
        up.size = q->payload[0] | q->payload[1] << 8 | q->payload[2] << 16 | (uint32_t)q->payload[3] << 24;
        up.crc = q->payload[4] | q->payload[5] << 8 | q->payload[6] << 16 | (uint32_t)q->payload[7] << 24;
        memset(up.name, 0, sizeof up.name);
        if (up.size > sizeof up.data) a->arg = XF_ERR_RANGE, up.open = 0;
        break;
    case XF_SETNAME:
        if (up.open != 1 || q->arg * XF_PAYLOAD + q->len >= (int)sizeof up.name) { a->arg = XF_ERR_STATE; break; }
        memcpy(up.name + q->arg * XF_PAYLOAD, q->payload, q->len);
        up.name[q->arg * XF_PAYLOAD + q->len] = 0;
        break;
    case XF_WRITE:
        if (up.open != 1 || q->len < 4 || off + q->len - 4 > up.size) { a->arg = XF_ERR_RANGE; break; }
        memcpy(up.data + off, q->payload + 4, q->len - 4u);
        break;
    case XF_CLOSE:
        if (up.open != 1) { a->arg = XF_ERR_STATE; break; }
        if (xfer_crc32(up.data, up.size) != up.crc) { a->arg = XF_ERR_CHECK; break; }
        if (nfiles == MAXF) { a->arg = XF_ERR_IO; break; }
        strcpy(folder[nfiles].name, up.name);
        memcpy(folder[nfiles].data, up.data, up.size);
        folder[nfiles++].size = up.size;
        up.open = 0;
        break;
    default:
        a->arg = XF_ERR_STATE;
    }
    replies_sent++;
}

/* ---- the relay and the network ---- */
static struct {
    int lose, repeat, corrupt;  /* per cent */
    int delay;                  /* rounds a command spends in the network, at most */
    int dead;                   /* the adapter stops answering */
    int no_handshake;
} net;

#define QN 256
typedef struct { uint16_t w[8]; int due; } qcmd_t;
static qcmd_t toward_gba[QN], toward_broker[QN];
static int ngba, nbroker;
static int now;

static void enqueue(qcmd_t *q, int *n, const uint16_t w[8])
{
    if ((int)rnd(100) < net.lose || *n == QN)
        return;
    int copies = (int)rnd(100) < net.repeat ? 2 : 1;
    for (int c = 0; c < copies && *n < QN; c++) {
        memcpy(q[*n].w, w, 16);
        if ((int)rnd(100) < net.corrupt)
            q[*n].w[rnd(8)] ^= (uint16_t)(1u << rnd(16));
        q[*n].due = now + (net.delay ? (int)rnd((unsigned)net.delay + 1) : 0);
        (*n)++;
    }
}

static int dequeue(qcmd_t *q, int *n, uint16_t w[8])
{
    /* in order, as the relay's queue and a TCP or USB stream keep it */
    if (*n == 0 || q[0].due > now)
        return 0;
    memcpy(w, q[0].w, 16);
    memmove(q, q + 1, sizeof *q * (size_t)--*n);
    return 1;
}

static void network_step(void)
{
    uint16_t w[8];
    while (dequeue(toward_broker, &nbroker, w)) {
        xmsg_t q, a;
        if (!xmsg_unpack(w, &q))
            continue;
        broker(&q, &a);
        uint16_t out[8];
        xmsg_pack(&a, out);
        enqueue(toward_gba, &ngba, out);
    }
}

/* The adapter, one word at a time. */
static struct { int linked, pos; uint16_t tx[8], rx[8], sum, prev_sum; int words; } ad;

static int adapter_word(void *ctx, uint16_t w)
{
    (void)ctx;
    ad.words++;
    if (net.dead)
        return -1;
    if (!ad.linked) {
        if (net.no_handshake)
            return 0xFFFF;
        if (w == LINK_MASTER_HANDSHAKE) {
            ad.linked = 1, ad.pos = 0, ad.prev_sum = LINK_SLAVE_HANDSHAKE;
            return LINK_SLAVE_HANDSHAKE;
        }
        return LINK_SLAVE_HANDSHAKE;
    }
    if (ad.pos == 0) {
        /* a new round: the checksum both ways, then the queued command */
        now++;
        network_step();
        if (!dequeue(toward_gba, &ngba, ad.tx))
            memset(ad.tx, 0, sizeof ad.tx);
        ad.pos = 1;
        return ad.prev_sum;
    }
    int i = ad.pos - 1;
    ad.rx[i] = w;
    uint16_t r = ad.tx[i];
    if (++ad.pos == 9) {
        ad.pos = 0;
        uint16_t s = 0, z = 0;
        for (int k = 0; k < 8; k++)
            s += ad.rx[k] + ad.tx[k], z |= ad.rx[k];
        ad.prev_sum = s;
        if (z)                      /* the relay drops all-zero commands */
            enqueue(toward_broker, &nbroker, ad.rx);
    }
    return r;
}

static void reset(void)
{
    memset(&net, 0, sizeof net);
    memset(&ad, 0, sizeof ad);
    memset(&up, 0, sizeof up);
    nfiles = ngba = nbroker = now = replies_sent = 0;
}

static xlink_t link_;
static xfer_t x;

static int start(void)
{
    link_.word = adapter_word;
    link_.ctx = 0;
    if (!xlink_connect(&link_, 20))
        return 0;
    xfer_init(&x, &link_);
    return 1;
}

static int cancel_at;
static int tick(void *ctx, uint32_t round) { (void)ctx; (void)round; return --cancel_at != 0; }

static void sample(uint8_t *p, int n, int seed)
{
    for (int i = 0; i < n; i++)
        p[i] = (uint8_t)(i * 37 + seed);
}

static void round_trip(const char *what, int lose, int repeat, int corrupt, int delay)
{
    reset();
    net.lose = lose, net.repeat = repeat, net.corrupt = corrupt, net.delay = delay;
    CHECK(start(), "%s: handshake", what);
    uint8_t v = 0;
    uint16_t files = 9;
    CHECK(xfer_hello(&x, &v, &files) == XF_OK && v == 1 && files == 0, "%s: hello v%d files %d", what, v, files);

    /* export a .pk3-sized record and a larger one with a long name */
    uint8_t pk[80], big[300], back[512];
    sample(pk, 80, 1);
    sample(big, 300, 7);
    int r = xfer_put(&x, "0288 - ZIGZAGOON - 1A2B3C4D.pk3", pk, 80);
    CHECK(r == XF_OK, "%s: put %d", what, r);
    r = xfer_put(&x, "", big, 300);
    CHECK(r == XF_OK, "%s: put (no name) %d", what, r);
    CHECK(nfiles == 2 && folder[0].size == 80 && !memcmp(folder[0].data, pk, 80), "%s: broker kept the record", what);
    CHECK(!strcmp(folder[0].name, "0288 - ZIGZAGOON - 1A2B3C4D.pk3"), "%s: name '%s'", what, folder[0].name);
    CHECK(folder[1].size == 300 && !memcmp(folder[1].data, big, 300) && folder[1].name[0] == 0, "%s: second file", what);

    /* import both back */
    CHECK(xfer_hello(&x, &v, &files) == XF_OK && files == 2, "%s: hello files %d", what, files);
    char name[40];
    r = xfer_name(&x, 0, name, sizeof name);
    CHECK(r == XF_OK && !strcmp(name, "0288 - ZIGZAGOON - 1A2B3C4D.pk3"), "%s: name %d '%s'", what, r, name);
    r = xfer_name(&x, 0, name, 8);
    CHECK(r == XF_OK && !strcmp(name, "0288 - "), "%s: short name '%s'", what, name);
    uint32_t n = 0;
    r = xfer_get(&x, 0, back, sizeof back, &n);
    CHECK(r == XF_OK && n == 80 && !memcmp(back, pk, 80), "%s: get %d n %u", what, r, (unsigned)n);
    r = xfer_get(&x, 1, back, sizeof back, &n);
    CHECK(r == XF_OK && n == 300 && !memcmp(back, big, 300), "%s: get big %d n %u", what, r, (unsigned)n);
    r = xfer_get(&x, 1, back, 100, &n);
    CHECK(r == XF_ERR_RANGE, "%s: get into a small buffer %d", what, r);
    r = xfer_get(&x, 5, back, sizeof back, &n);
    CHECK(r == XF_ERR_NOFILE, "%s: get a missing file %d", what, r);
    printf("%-28s %6u rounds, %4d replies, %u checksum mismatches\n", what,
           (unsigned)link_.rounds, replies_sent, (unsigned)link_.bad);
    CHECK(link_.bad == 0, "%s: checksums", what);
}

int main(void)
{
    /* packing */
    xmsg_t m = { XF_WRITE, 0x7E, 3, 9, { 1, 2, 3, 4, 5, 6, 7, 8, 9 } }, u;
    uint16_t w[8];
    xmsg_pack(&m, w);
    CHECK(w[0] == 0x504B && w[1] == (XF_WRITE << 8 | 0x7E) && w[2] == (3 | 9 << 8) && w[3] == 0x0201 && (w[7] & 0xFF) == 9,
          "pack %04X %04X %04X %04X", w[0], w[1], w[2], w[3]);
    for (int k = 1; k < 8; k++)
        for (int bit = 0; bit < 16; bit++) {
            xmsg_pack(&m, w);
            w[k] ^= (uint16_t)(1u << bit);
            CHECK(!xmsg_unpack(w, &u), "a flipped bit (word %d bit %d) is caught", k, bit);
        }
    xmsg_pack(&m, w);
    CHECK(xmsg_unpack(w, &u) && !memcmp(&u, &m, sizeof m), "unpack");
    w[0] = 0;
    CHECK(!xmsg_unpack(w, &u), "a command without the tag is not ours");
    xmsg_pack(&m, w);
    w[2] = 3 | 10 << 8;
    CHECK(!xmsg_unpack(w, &u), "len past the payload");
    CHECK(xfer_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926u, "CRC-32 check value");
    for (int t = 1; t < 256; t++) {
        m.type = (uint8_t)t;
        for (int s = 0; s < 256; s++) {
            m.seq = (uint8_t)s;
            xmsg_pack(&m, w);
            int special = 0;
            for (int k = 0; k < 8; k++)
                special |= w[k] == 0xCAFE && k + 1 < 8 && w[k + 1] == 0x0011;
            CHECK(!special || t >= XF_REPLY, "type %d seq %d makes CAFE,0011", t, s);
        }
    }

    /* the link: handshake, a dead adapter, no adapter */
    reset();
    CHECK(start() && ad.linked, "handshake");
    reset();
    net.no_handshake = 1;
    CHECK(!start(), "no handshake: not linked");
    CHECK(ad.words == 20, "tries %d words", ad.words);
    reset();
    CHECK(start(), "handshake");
    net.dead = 1;
    uint8_t v;
    uint16_t files;
    CHECK(xfer_hello(&x, &v, &files) == -1, "a dead adapter fails the call");

    /* no broker: HELLO goes unanswered and gives up */
    reset();
    CHECK(start(), "handshake");
    net.lose = 100;
    x.give_up = 50;
    CHECK(xfer_hello(&x, &v, &files) == -1 && link_.rounds == 50, "no broker: %u rounds", (unsigned)link_.rounds);

    /* cancel */
    reset();
    CHECK(start(), "handshake");
    net.lose = 100;
    x.tick = tick;
    cancel_at = 10;
    CHECK(xfer_hello(&x, &v, &files) == -1 && link_.rounds == 9, "cancel after %u rounds", (unsigned)link_.rounds);

    round_trip("clean", 0, 0, 0, 0);
    round_trip("delayed (up to 6 rounds)", 0, 0, 0, 6);
    round_trip("lossy (20%)", 20, 0, 0, 2);
    round_trip("repeats (30%)", 0, 30, 0, 3);
    round_trip("corrupt (10%)", 0, 0, 10, 1);
    round_trip("all of it", 15, 15, 5, 12);

    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
