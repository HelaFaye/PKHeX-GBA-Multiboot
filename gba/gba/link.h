/* link.h -- the link port as the parent of a Multi-Player link (SIO
 * Multi-Player mode, 115200 bit/s), one 16-bit word at a time, for
 * src/xfer.c's xlink_t (BROKER.md). */
#ifndef LINK_H
#define LINK_H
#include <stdint.h>

void link_init(void);
/* Send w as the parent and return the first child's word (0xFFFF with no
 * child): -1 if this GBA is not the parent or the transfer did not finish. */
int link_word(void *ctx, uint16_t w);
#endif
