/** Public profile summary for the current session. No save records or source files. */
#ifndef DK_PLAYER_CARD_H
#define DK_PLAYER_CARD_H
#include "player_profile.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { CardSide = 112, CardFrames = 24, CardPixels = 24*32*32 };
/* Fixed-width, little-endian. Only the used part of pixels is transmitted.
 * Slot is assigned by the host. It is never an identity claim from a client. */
struct PlayerCard {
    struct ProfileTotals worlds, matches;
    uint32_t date; /* owner's calendar date (YYYYMMDD), no timestamp or time zone */
    uint32_t id;
    uint8_t version, slot, frames, side;
    uint32_t duration[CardFrames];
    uint16_t pixels[CardPixels]; /* transparent zero or opaque RGB555 */
};

const struct PlayerCard *player_card_local(void);
TbBool player_card_finish(struct PlayerCard *card, uint64_t created);
void player_card_changed(void);
unsigned player_card_revision(void);
unsigned player_card_stamp(void);
size_t player_card_size(const struct PlayerCard *card);
TbBool player_card_receive(struct PlayerCard *dest, const void *data, size_t len, int slot);
int player_card_frame(const struct PlayerCard *card);
void player_card_pixels(const struct PlayerCard *card, int frame, uint8_t *rgba);
const struct PlayerCard *dm_player_card(int seat);
const struct PlayerCard *world_player_card(int player);
void profile_inspect(TbBool frontend, const struct PlayerCard *card, const char *name);

/* One narrow strip per visible list. Animated portraits don't invalidate its text. */
struct ProfileBadge {
    const struct PlayerCard *card;
    float x, y, side;
    int key;
};
void profile_badges_draw(const struct ProfileBadge *list, int count);
int profile_badge_hit(const struct ProfileBadge *list, int count, int x, int y);

#ifdef __cplusplus
}
#endif
#endif
