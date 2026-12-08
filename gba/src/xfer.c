/* xfer.c -- see xfer.h and BROKER.md. Portable: no GBA registers here. */
#include "xfer.h"
#include <string.h>

int xlink_connect(xlink_t *l, int tries)
{
    memset(l->sent, 0, sizeof l->sent);
    memset(l->got, 0, sizeof l->got);
    l->started = 0;
    l->rounds = l->bad = 0;
    for (int i = 0; i < tries; i++) {
        int r = l->word(l->ctx, LINK_SLAVE_HANDSHAKE);
        if (r == LINK_SLAVE_HANDSHAKE) {
            l->word(l->ctx, LINK_MASTER_HANDSHAKE);
            return 1;
        }
    }
    return 0;
}

int xlink_round(xlink_t *l, const uint16_t tx[8], uint16_t rx[8])
{
    uint16_t mine = 0, both = 0;
    for (int i = 0; i < 8; i++) {
        mine += l->sent[i];
        both += l->sent[i] + l->got[i];
    }
    uint16_t sum = l->started ? both : LINK_SLAVE_HANDSHAKE;
    int c = l->word(l->ctx, sum);
    if (c < 0)
        return 0;
    if (l->started && c != both && c != mine && c != (uint16_t)(both - mine))
        l->bad++;
    for (int i = 0; i < 8; i++) {
        int r = l->word(l->ctx, tx[i]);
        if (r < 0)
            return 0;
        rx[i] = (uint16_t)r;
    }
    memcpy(l->sent, tx, sizeof l->sent);
    memcpy(l->got, rx, sizeof l->got);
    l->started = 1;
    l->rounds++;
    return 1;
}

/* CRC-8, polynomial 0x07, over the tag, the type and seq, and the rest. */
static uint8_t crc8(uint16_t w1, const uint8_t *b, int n)
{
    uint8_t h[4] = { (uint8_t)XF_TAG, XF_TAG >> 8, (uint8_t)w1, (uint8_t)(w1 >> 8) };
    uint8_t c = 0;
    for (int i = 0; i < 4 + n; i++) {
        c ^= i < 4 ? h[i] : b[i - 4];
        for (int k = 0; k < 8; k++)
            c = (uint8_t)(c & 0x80 ? c << 1 ^ 0x07 : c << 1);
    }
    return c;
}

void xmsg_pack(const xmsg_t *m, uint16_t out[8])
{
    uint8_t b[12];
    b[0] = m->arg;
    b[1] = m->len;
    memcpy(b + 2, m->payload, XF_PAYLOAD);
    b[11] = crc8((uint16_t)(m->type << 8 | m->seq), b, 11);
    out[0] = XF_TAG;
    out[1] = (uint16_t)(m->type << 8 | m->seq);
    for (int i = 0; i < 6; i++)
        out[2 + i] = (uint16_t)(b[2 * i] | b[2 * i + 1] << 8);
}

int xmsg_unpack(const uint16_t in[8], xmsg_t *m)
{
    if (in[0] != XF_TAG)
        return 0;
    m->type = (uint8_t)(in[1] >> 8);
    m->seq = (uint8_t)in[1];
    uint8_t b[12];
    for (int i = 0; i < 6; i++) {
        b[2 * i] = (uint8_t)in[2 + i];
        b[2 * i + 1] = (uint8_t)(in[2 + i] >> 8);
    }
    m->arg = b[0];
    m->len = b[1];
    memcpy(m->payload, b + 2, XF_PAYLOAD);
    return m->len <= XF_PAYLOAD && b[11] == crc8(in[1], b, 11);
}

void xfer_init(xfer_t *x, xlink_t *link)
{
    memset(x, 0, sizeof *x);
    x->link = link;
    x->resend = 8;
    x->give_up = 600;
}

int xfer_call(xfer_t *x, uint8_t type, uint8_t arg, const uint8_t *payload, int n)
{
    xmsg_t m;
    uint16_t req[8], none[8] = {0}, rx[8];
    if (n < 0 || n > XF_PAYLOAD)
        return -1;
    memset(&m, 0, sizeof m);
    m.type = type;
    m.seq = ++x->seq;
    m.arg = arg;
    m.len = (uint8_t)n;
    if (n)
        memcpy(m.payload, payload, (size_t)n);
    xmsg_pack(&m, req);
    for (uint32_t r = 0; r < x->give_up; r++) {
        if (x->tick && !x->tick(x->tick_ctx, r))
            return -1;
        if (!xlink_round(x->link, r % x->resend == 0 ? req : none, rx))
            return -1;
        xmsg_t a;
        if (xmsg_unpack(rx, &a) && a.type == (type | XF_REPLY) && a.seq == m.seq) {
            x->reply = a;
            return XF_OK;
        }
    }
    return -1;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

/* A call whose reply carries a status in arg. */
static int call(xfer_t *x, uint8_t type, uint8_t arg, const uint8_t *payload, int n)
{
    int r = xfer_call(x, type, arg, payload, n);
    return r != XF_OK ? r : x->reply.arg;
}

int xfer_hello(xfer_t *x, uint8_t *broker_version, uint16_t *files)
{
    uint8_t v = XF_VERSION;
    int r = call(x, XF_HELLO, 0, &v, 1);
    if (r != XF_OK)
        return r;
    if (x->reply.len < 3)
        return XF_ERR_STATE;
    *broker_version = x->reply.payload[0];
    *files = (uint16_t)(x->reply.payload[1] | x->reply.payload[2] << 8);
    return XF_OK;
}

int xfer_name(xfer_t *x, uint16_t index, char *out, int cap)
{
    int n = 0;
    uint8_t p[2] = { (uint8_t)index, (uint8_t)(index >> 8) };
    for (uint8_t part = 0; n < cap - 1; part++) {
        int r = call(x, XF_NAME, part, p, 2);
        if (r != XF_OK)
            return r;
        for (int i = 0; i < x->reply.len && n < cap - 1; i++) {
            char c = (char)x->reply.payload[i];
            out[n++] = c >= 0x20 && c < 0x7F ? c : '?';
        }
        if (x->reply.len < XF_PAYLOAD || part == 255)
            break;
    }
    out[n] = 0;
    return XF_OK;
}

int xfer_get(xfer_t *x, uint16_t index, uint8_t *buf, uint32_t cap, uint32_t *size)
{
    uint8_t p[4] = { (uint8_t)index, (uint8_t)(index >> 8) };
    int r = call(x, XF_OPEN, 0, p, 2);
    if (r != XF_OK)
        return r;
    if (x->reply.len < 8)
        return XF_ERR_STATE;
    uint32_t n = get32(x->reply.payload), crc = get32(x->reply.payload + 4);
    if (n > cap)
        return XF_ERR_RANGE;
    for (uint32_t off = 0; off < n;) {
        put32(p, off);
        r = call(x, XF_READ, 0, p, 4);
        if (r != XF_OK)
            return r;
        uint32_t k = x->reply.len;
        if (k == 0 || k > n - off)
            return XF_ERR_STATE;
        memcpy(buf + off, x->reply.payload, k);
        off += k;
    }
    if (xfer_crc32(buf, n) != crc)
        return XF_ERR_CHECK;
    *size = n;
    return XF_OK;
}

int xfer_put(xfer_t *x, const char *name, const uint8_t *buf, uint32_t size)
{
    uint8_t p[XF_PAYLOAD];
    put32(p, size);
    put32(p + 4, xfer_crc32(buf, size));
    int r = call(x, XF_CREATE, 0, p, 8);
    if (r != XF_OK)
        return r;
    int nl = 0;
    while (name[nl])
        nl++;
    for (int part = 0; part * XF_PAYLOAD <= nl && part < 256; part++) {
        int k = nl - part * XF_PAYLOAD;
        if (k > XF_PAYLOAD)
            k = XF_PAYLOAD;
        r = call(x, XF_SETNAME, (uint8_t)part, (const uint8_t *)name + part * XF_PAYLOAD, k);
        if (r != XF_OK)
            return r;
    }
    for (uint32_t off = 0; off < size;) {
        uint32_t k = size - off > XF_PAYLOAD - 4 ? XF_PAYLOAD - 4 : size - off;
        put32(p, off);
        memcpy(p + 4, buf + off, k);
        r = call(x, XF_WRITE, 0, p, (int)(4 + k));
        if (r != XF_OK)
            return r;
        off += k;
    }
    return call(x, XF_CLOSE, 0, 0, 0);
}

uint32_t xfer_crc32(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++)
            c = c >> 1 ^ (0xEDB88320u & -(c & 1));
    }
    return ~c;
}
