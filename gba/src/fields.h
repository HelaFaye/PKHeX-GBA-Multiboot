/* fields.h -- every value an editor shows, as data: where it is in a record
 * or save block (byte offset, bit shift and width), what kind it is, and
 * its range. One editor screen works for all of them (gba/main.c), and one
 * test checks every one against PKHeX (test/test_fields.c).
 *
 * "Anything can be edited": the range is the field's whole width, not what
 * the game would accept. Whether the game accepts a value is for a warning.
 */
#ifndef FIELDS_H
#define FIELDS_H
#include <stdint.h>

enum {
    FK_NUM,        /* a number: shown and stepped as one */
    FK_HEX,        /* a number shown in hex (PID, raw words) */
    FK_BOOL,       /* one bit: yes or no */
    FK_TEXT,       /* game characters (width = length), EOS-padded */
    FK_SPECIES,    /* a number, shown with the ROM's names */
    FK_MOVE,
    FK_ITEM,
    FK_NATURE,     /* shown by name, not stored (derived from the PID) */
    FK_DECOR,      /* a decoration's number, shown with the ROM's names */
};

typedef struct {
    const char *name;
    uint16_t    off;     /* byte offset in the buffer */
    uint8_t     size;    /* 1, 2 or 4 bytes read little-endian; FK_TEXT: characters */
    uint8_t     shift;   /* bit field within that value */
    uint8_t     bits;    /* 0: the whole value */
    uint8_t     kind;
} field_t;

/* A field's value, and its largest. */
uint32_t field_get(const field_t *f, const uint8_t *buf);
uint32_t field_max(const field_t *f);
/* Set it, held to the field's width; other bits are untouched. */
void field_set(const field_t *f, uint8_t *buf, uint32_t v);
/* Step by d (wrapping within 0..max), as the left/right keys do. */
void field_step(const field_t *f, uint8_t *buf, int32_t d);

/* The PK3 record, decrypted (mon_t.b): every field PKHeX's editor tabs have,
 * as PKHeX.Core's PK3 lays them out. pk3_fields_box: the 80-byte part; the
 * party part follows in the same table from pk3_fields_party_first. */
extern const field_t pk3_fields[];
extern const int pk3_fields_count;
extern const int pk3_fields_party_first;
#endif
