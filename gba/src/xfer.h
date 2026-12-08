/* xfer.h -- the editor's side of the file-transfer broker (BROKER.md).
 *
 * Two layers, both portable (the hardware supplies one word's exchange):
 *
 *  - the link layer of the Pokemon Generation III games (pret's link.c), as
 *    GB-Link's GBA link relay (mode 0x01) speaks it: the handshake (0xB9A0,
 *    then 0x8FFF from the parent), then rounds of a checksum word and 8
 *    command words. The editor is always the parent;
 *  - the editor's protocol in those 8 words (16 bytes): requests the editor
 *    sends, each answered by the broker with the same sequence number. The
 *    editor drives every exchange: a request is sent, then zeros (which
 *    the relay drops) until the reply comes, and again if none comes.
 */
#ifndef XFER_H
#define XFER_H
#include <stdint.h>

#define LINK_SLAVE_HANDSHAKE  0xB9A0
#define LINK_MASTER_HANDSHAKE 0x8FFF

/* One 16-bit transfer as the parent: send w, return the child's word, or
 * -1 if there is no child (or no word came). */
typedef int (*xfer_word_fn)(void *ctx, uint16_t w);

typedef struct {
    xfer_word_fn word;
    void *ctx;
    uint16_t sent[8];       /* the last command sent, for the next checksum */
    uint16_t got[8];        /* the last command received */
    uint8_t started;        /* a round has been exchanged */
    uint32_t rounds;        /* rounds exchanged */
    uint32_t bad;           /* checksums that matched neither sum (a diagnostic) */
} xlink_t;

/* The handshake: 0xB9A0 until the child answers 0xB9A0, then 0x8FFF.
 * Returns 1 when linked, 0 after tries words with no answer. Give a
 * multiple of 9 (a round's words): a child already past its handshake then
 * takes the tries as whole rounds and stays in step. */
int xlink_connect(xlink_t *l, int tries);
/* One round: the checksum word, then the 8 words of tx; rx gets the
 * child's 8 words (all zero when the broker has nothing to send).
 * Returns 0 if the child stopped answering. The child's checksum is only
 * counted (l->bad): the adapter computes its own and the tag and the
 * sequence number guard each message. */
int xlink_round(xlink_t *l, const uint16_t tx[8], uint16_t rx[8]);

/* The protocol: a command is 8 halfwords: the tag, type << 8 | seq, then
 * arg, len, 9 payload bytes and a CRC-8 of the 15 bytes before it,
 * little-endian. */
#define XF_TAG      0x504B          /* 'PK': never 0, 0xCAFE or 0x5FFF, which the relay treats specially */
#define XF_PAYLOAD  9
#define XF_VERSION  1
enum {
    XF_HELLO = 1,       /* -> version; reply: the broker's version, how many files */
    XF_NAME,            /* arg: part; payload u16 file index -> 9 letters of its name (len) */
    XF_OPEN,            /* payload u16 file index -> u32 size, u32 CRC-32 */
    XF_READ,            /* payload u32 offset -> up to 9 bytes (len) */
    XF_CREATE,          /* payload u32 size, u32 CRC-32: a new file to come */
    XF_SETNAME,         /* arg: part; 9 letters (len) of the new file's name */
    XF_WRITE,           /* payload u32 offset, then up to 5 bytes (len counts all) */
    XF_CLOSE,           /* -> the broker checks size and CRC and keeps the file */
    XF_REPLY = 0x80,    /* or-ed into a reply's type */
};
enum { XF_OK = 0, XF_ERR_NOFILE, XF_ERR_RANGE, XF_ERR_CHECK, XF_ERR_STATE, XF_ERR_IO };

typedef struct {
    uint8_t type, seq, arg, len;
    uint8_t payload[XF_PAYLOAD];
} xmsg_t;

/* Pack and unpack a command; unpack checks the tag, len and the CRC-8. */
void xmsg_pack(const xmsg_t *m, uint16_t out[8]);
int xmsg_unpack(const uint16_t in[8], xmsg_t *m);

typedef struct {
    xlink_t *link;
    uint8_t seq;
    uint16_t resend;        /* rounds to wait for a reply before sending again */
    uint16_t give_up;       /* rounds in all before a call fails */
    /* called each round with the progress so far; returns 0 to stop (cancel) */
    int (*tick)(void *ctx, uint32_t round);
    void *tick_ctx;
    xmsg_t reply;
} xfer_t;

void xfer_init(xfer_t *x, xlink_t *link);
/* One request and its reply (in x->reply): XF_OK, or -1 if the link failed,
 * no reply came, or tick cancelled. A reply's own status is reply.arg. */
int xfer_call(xfer_t *x, uint8_t type, uint8_t arg, const uint8_t *payload, int n);

/* The operations, each a run of calls. Each returns XF_OK, a broker status
 * (XF_ERR_*), or -1 for the link. */
int xfer_hello(xfer_t *x, uint8_t *broker_version, uint16_t *files);
int xfer_name(xfer_t *x, uint16_t index, char *out, int cap);   /* up to cap-1 letters (ASCII) */
int xfer_get(xfer_t *x, uint16_t index, uint8_t *buf, uint32_t cap, uint32_t *size);
int xfer_put(xfer_t *x, const char *name, const uint8_t *buf, uint32_t size);

uint32_t xfer_crc32(const uint8_t *p, uint32_t n);
#endif
