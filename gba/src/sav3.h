/* sav3.h -- the save's own fields (not a Pokemon's): the trainer and the bag,
 * as PKHeX.Core lays them out for Emerald (SaveBlock3SmallE, SaveBlock3LargeE,
 * PlayerBag3E). Ruby/Sapphire and FireRed/LeafGreen keep them elsewhere, and
 * are not here yet: sav3_supported() says so.
 *
 * Emerald hides some numbers with the security key (SaveBlock2 + 0xAC): money,
 * coins, Berry Powder, and the counts in every bag pouch but the PC's are
 * stored XORed with it (its low 16 bits for a 16-bit count).
 */
#ifndef SAV3_H
#define SAV3_H
#include "fields.h"
#include "g3save.h"

enum { SB_SMALL, SB_LARGE, SB_HOF };   /* SaveBlock2 (section 0), SaveBlock1 (sections 1..4), Hall of Fame */

typedef struct {
    field_t f;
    uint8_t block;
    uint8_t keyed;              /* stored XORed with the security key */
} sfield_t;

int sav3_supported(const g3_save_t *s);
uint32_t sav3_key(g3_save_t *s);
/* Change the security key, re-encrypting every value it hides (money, coins,
 * Berry Powder, the pouches' counts), so what they hold is unchanged. */
void sav3_set_key(g3_save_t *s, uint32_t key);
uint32_t sav3_get(g3_save_t *s, const sfield_t *f);
void sav3_set(g3_save_t *s, const sfield_t *f, uint32_t v);
/* The block a field is in. */
uint8_t *sav3_block(g3_save_t *s, const sfield_t *f);

extern const sfield_t sav3e_trainer[];
extern const int sav3e_trainer_count;

typedef struct {
    const char *name;
    uint16_t off;               /* in SaveBlock1 */
    uint8_t slots;
    uint8_t keyed;
    uint16_t max_count;         /* the game's most a slot holds (PKHeX's) */
} pouch_t;

/* The Pokedex, by National Dex number (1..386): caught in SaveBlock2 + 0x28,
 * seen in SaveBlock2 + 0x5C and, in Emerald, twice more in SaveBlock1 (0x988,
 * 0x3B24): all three set together, as PKHeX does. */
#define DEX_MAX 386
int sav3_dex_caught(g3_save_t *s, int national);
int sav3_dex_seen(g3_save_t *s, int national);
void sav3_dex_set_caught(g3_save_t *s, int national, int on);
void sav3_dex_set_seen(g3_save_t *s, int national, int on);

/* Box wallpapers: one byte a box, after the 14 box names (9 bytes each). */
uint8_t *sav3_box_wallpaper(g3_save_t *s, int box);

/* Event flags (Emerald: 2400, SaveBlock1 + 0x1270) and variables (256 u16,
 * from 0x4000, SaveBlock1 + 0x139C), as PKHeX's Event Flags editor. */
#define FLAGS_E 2400
#define VARS_E 256
int sav3_flag(g3_save_t *s, int n);
void sav3_set_flag(g3_save_t *s, int n, int on);
uint16_t sav3_var(g3_save_t *s, int n);
void sav3_set_var(g3_save_t *s, int n, uint16_t v);

/* The rest of PKHeX's Gen 3 Misc editors (Emerald): the roamer (SaveBlock1
 * + 0x31DC: Roamer3), the clock (SaveBlock2 + 0x98 initial, + 0xA0 elapsed:
 * RTC3), and the daycare's experience counts and egg seed. */
extern const sfield_t sav3e_misc[];
extern const int sav3e_misc_count;
/* The clock's two buttons in PKHeX's RTC editor (SAV_RTC3): Reset sets the
 * start and running time to 0 (each Day, Hour, Minute, Second; RTC3's other
 * bytes are left), as after a new cartridge battery, before the cartridge's
 * own clock is set to the date (RTCread, FlashGBX); Berry fix makes the
 * running days at least 2 * 366 + 2, which ends Ruby and Sapphire's berry
 * glitch. sav3_clock_field(k) is the k-th of the eight clock fields. */
#define SAV3_BERRY_FIX_DAYS (2 * 366 + 2)
const sfield_t *sav3_clock_field(int k);
void sav3_clock_reset(g3_save_t *s);
void sav3_clock_berry_fix(g3_save_t *s);
/* Mail (Mail3): 16 of 0x24 bytes at SaveBlock1 + 0x2BE0, the party's 6 then
 * the PC mailbox's 10. sav3e_mail's offsets are from a mail's start:
 * sav3_mail_base(k) gives that start in SaveBlock1. */
#define MAILS 16
extern const sfield_t sav3e_mail[];
extern const int sav3e_mail_count;
uint32_t sav3_mail_base(int k);
/* Game stats (52 named, keyed); Trainer Hill, Blender and trendy words;
 * paintings (from sav3_painting_base(k), k < 5); decorations (built at run
 * time: 150 slots by category). */
extern const sfield_t sav3e_records[];
extern const int sav3e_records_count;
extern const sfield_t sav3e_hill[];
extern const int sav3e_hill_count;
#define PAINTINGS 5
extern const sfield_t sav3e_painting[];
extern const int sav3e_painting_count;
uint32_t sav3_painting_base(int k);
#define DECOR_SLOTS 150
void sav3e_decor_table(sfield_t out[DECOR_SLOTS]);
/* Mystery Gift: Wonder News, the Wonder Card, its stats (Gen3MysteryData:
 * a CRC), and the record-mixing gift (a byte sum), Western Emerald's layout.
 * The checksum is the structure's first u16; sav3_gift_fix sets it, and the
 * editor calls it only for a structure that was edited. */
#define GIFTS 4
enum { GIFT_CRC, GIFT_SUM };
typedef struct {
    const char *name;
    uint16_t off, size;         /* in SaveBlock1 */
    uint8_t kind;
} sav3_gift_t;
extern const sav3_gift_t sav3e_gifts[GIFTS];
extern const sfield_t *const sav3e_gift_fields[GIFTS];   /* offsets from the structure's start */
extern const int sav3e_gift_field_count[GIFTS];
int sav3_gift_ok(g3_save_t *s, const sav3_gift_t *g);
void sav3_gift_fix(g3_save_t *s, const sav3_gift_t *g);
/* The e-Reader berry (EnigmaBerry, pret's include/global.berry.h): 0x34 bytes
 * at SaveBlock1 + 0x31F8 (PKHeX's SaveBlock3LargeE). Its last u32 is the sum
 * of the bytes before it (pret's GetEnigmaBerryChecksum); the game uses the
 * berry only if that holds and its stage duration and max yield are not 0.
 * The fields are from its own start; sav3_eberry_fix sets the checksum, and
 * the editor calls it only if the berry was edited. */
#define EBERRY_OFF 0x31F8
#define EBERRY_SIZE 0x34
extern const sfield_t sav3e_eberry[];
extern const int sav3e_eberry_count;
int sav3_eberry_ok(g3_save_t *s);
void sav3_eberry_fix(g3_save_t *s);
/* A Hall of Fame team member (HallFame3PKM), from its own start in s->hof:
 * g3_hof_member's offset. The species is internal, in 9 bits, under the
 * level's 7. */
extern const sfield_t sav3_hof_member[];
extern const int sav3_hof_member_count;
/* A field of a record table moved to a record's start in its block. */
sfield_t sav3_at(const sfield_t *f, uint32_t base);
/* The daycare's two Pokemon (80-byte box records, each followed by mail and
 * its experience: 0x8C a slot, SaveBlock1 + 0x3030). */
uint8_t *sav3_daycare_mon(g3_save_t *s, int slot);
/* The Pokeblock case: 40 blocks of 8 bytes (colour, spicy, dry, sweet, bitter,
 * sour, feel), SaveBlock1 + 0x848: PokeBlock3. */
#define POKEBLOCKS 40
uint8_t *sav3_pokeblock(g3_save_t *s, int k);

/* The Battle Frontier (BattleFrontier3, SaveBlock2 + 0xCDC): each facility's
 * u16 records, by battle mode (Singles, Doubles, Multi, Linked: as many as
 * the facility has), level class (Lv. 50, Open) and stat, at the offsets
 * PKHeX computes; and its symbols, event flags 0x8C4 + 2 * facility (Silver)
 * and + 1 (Gold). */
enum { BF_TOWER, BF_DOME, BF_PALACE, BF_ARENA, BF_FACTORY, BF_PIKE, BF_PYRAMID, BF_FACILITIES };
enum { BF_CHAMPS, BF_CUR, BF_CUR_SWAP, BF_REC_CLEARED, BF_REC, BF_REC_SWAP };
extern const char *const bf_facility_names[BF_FACILITIES];
extern const char *const bf_stat_names[6];
int bf_modes(int facility);
/* The valid stats of a facility, into out (at most 4); returns how many. */
int bf_stats(int facility, uint8_t out[4]);
/* A record's offset in the Frontier block, or -1. */
int bf_offset(int facility, int mode, int level50_or_open, int stat);
uint16_t sav3_bf_get(g3_save_t *s, int offset);
void sav3_bf_set(g3_save_t *s, int offset, uint16_t v);
int bf_symbol_flag(int facility, int gold);

#define POUCHES 6
extern const pouch_t sav3e_pouches[POUCHES];
void sav3_item_get(g3_save_t *s, const pouch_t *p, int slot, uint16_t *item, uint16_t *count);
void sav3_item_set(g3_save_t *s, const pouch_t *p, int slot, uint16_t item, uint16_t count);
#endif
