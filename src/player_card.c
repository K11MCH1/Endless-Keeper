/** Session-only portraits. Decode personal files locally. Other players receive
 * bounded, cropped raw pixels and counters, never a file for an image decoder. */
#include "pre_inc.h"
#include "player_card.h"
#include "player_portrait.h"
#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "post_inc.h"

enum { CardVersion = 1 };
_Static_assert(sizeof(struct ProfileTotals) == 128, "Profile summary layout");
_Static_assert(offsetof(struct PlayerCard,pixels) == 364,"Player card version 1");
static struct PlayerCard local_card;
static unsigned revision = 1, stamp;
unsigned player_card_stamp(void) { return stamp; }

void player_card_changed(void)
{
    local_card.version = 0;
    ++revision;
    ++stamp;
}

unsigned player_card_revision(void) { return revision; }

size_t player_card_size(const struct PlayerCard *card)
{
    return offsetof(struct PlayerCard,pixels)+2u*card->frames*card->side*card->side;
}

static TbBool make_thumbnail(struct PlayerCard *out, const struct Portrait *p)
{
    if (!p) return false;
    uint32_t period;
    int frames = portrait_frames(p,&period);
    out->frames = frames < CardFrames ? frames : CardFrames;
    /* More room for detail on stills. Long GIFs sample one complete loop. */
    int side = frames == 1 && portrait_index(p) >= 0 ? 48 : CardSide;
    while (side*side*out->frames > CardPixels) side -= 4;
    out->side = side;
    uint8_t *pixels = malloc(side*side*4);
    if (!pixels) return false;
    for (int i = 0; i < out->frames; ++i) {
        int frame = i;
        if (frames > CardFrames) {
            uint32_t start = (uint64_t)period*i/CardFrames;
            frame = portrait_frame_at(p,start);
            out->duration[i] = (uint64_t)period*(i+1)/CardFrames-start;
        } else out->duration[i] = portrait_frame_delay(p,i);
        portrait_pixels(p,frame,pixels,side);
        for (int y = 0; y < side; ++y) {
            for (int x = 0; x < side; ++x) {
                int dx = 2*x+1-side, dy = 2*y+1-side;
                const uint8_t *c = pixels+4*(y*side+x);
                if (dx*dx+dy*dy > side*side || !c[3]) continue;
                /* Flatten partial transparency, so transparent pixels never carry hidden colour. */
                int r = c[0]*c[3]/255, g = c[1]*c[3]/255, b = c[2]*c[3]/255;
                out->pixels[(i*side+y)*side+x] = 0x8000 | (r>>3)<<10 | (g>>3)<<5 | (b>>3);
            }
        }
    }
    free(pixels);
    return true;
}

/* Online profiles without an uploaded image use a deterministic creature.
 * Never substitute a local player's face when showing another account. */
TbBool player_card_finish(struct PlayerCard *out, uint64_t created)
{
    if (!out->version) {
        struct Portrait *creature = portrait_creature((int)(out->id%PortraitCreatures));
        TbBool ok = make_thumbnail(out,creature);
        portrait_release(creature);
        if (!ok) return false;
        out->version = CardVersion;
        ++stamp;
    }
    const time_t when = (time_t)created;
    const struct tm *date = gmtime(&when);
    if (date) out->date = (date->tm_year+1900)*10000+(date->tm_mon+1)*100+date->tm_mday;
    return true;
}

const struct PlayerCard *player_card_local(void)
{
    if (local_card.version) return &local_card;
    const struct Career *db = profile_read();
    if (!db) return NULL;
    struct PlayerCard *out = &local_card;
    memset(out,0,sizeof(*out));
    if (!make_thumbnail(out,portrait_current())) return NULL;
    const time_t created = (time_t)db->created;
    const struct tm *date = localtime(&created);
    if (date) out->date = (date->tm_year+1900)*10000+(date->tm_mon+1)*100+date->tm_mday;
    out->id = (uint32_t)db->id;
    for (uint32_t i = 0; i < db->count; ++i) {
        const struct CareerEntry *e = &db->rows[i];
        profile_add_totals(e->result == CareerWorld ? &out->worlds : &out->matches,e);
    }
    out->version = CardVersion;
    return out;
}

/* A malformed packet must never replace a previously valid card. */
TbBool player_card_receive(struct PlayerCard *dest, const void *data, size_t len, int slot)
{
    if (len < offsetof(struct PlayerCard,pixels) || len > sizeof(*dest) || slot < 0 || slot >= 255)
        return false;
    /* Network input can be unaligned. Read only the fixed header before validation. */
    const uint8_t *bytes = data;
    const int side = bytes[offsetof(struct PlayerCard,side)];
    const int frames = bytes[offsetof(struct PlayerCard,frames)];
    if (bytes[offsetof(struct PlayerCard,version)] != CardVersion ||
        !frames || frames > CardFrames || !side || side > CardSide ||
        frames*side*side > CardPixels || len != offsetof(struct PlayerCard,pixels)+2u*frames*side*side) return false;
    uint32_t date;
    memcpy(&date,bytes+offsetof(struct PlayerCard,date),sizeof(date));
    if (date && (date/10000 < 1970 || date/10000 > 9999 || date/100%100 < 1 ||
                 date/100%100 > 12 || date%100 < 1 || date%100 > 31)) return false;
    struct ProfileTotals stats;
    memcpy(&stats,bytes+offsetof(struct PlayerCard,matches),sizeof(stats));
    if ((uint64_t)stats.wins+stats.losses+stats.draws+stats.pending != stats.count ||
        stats.undead > stats.count-stats.pending || stats.best > stats.wins) return false;
    for (int i = 0; i < frames; ++i) {
        uint32_t ms;
        memcpy(&ms,bytes+offsetof(struct PlayerCard,duration)+4*i,sizeof(ms));
        if (frames > 1 && (ms < 20 || ms > 15000000)) return false;
    }
    memcpy(dest,data,len);
    dest->slot = slot;
    ++stamp;
    return true;
}

int player_card_frame(const struct PlayerCard *card)
{
    if (card->frames < 2) return 0;
    uint32_t period = 0;
    for (int i = 0; i < card->frames; ++i) period += card->duration[i];
    uint32_t t = SDL_GetTicks()%period;
    for (int i = 0; i < card->frames; ++i) {
        if (t < card->duration[i]) return i;
        t -= card->duration[i];
    }
    return 0;
}

void player_card_pixels(const struct PlayerCard *card, int frame, uint8_t *rgba)
{
    const int n = card->side*card->side;
    for (int i = 0; i < n; ++i, rgba += 4) {
        const uint16_t px = card->pixels[frame*n+i];
        rgba[0] = ((px>>10)&31)*255/31;
        rgba[1] = ((px>>5)&31)*255/31;
        rgba[2] = (px&31)*255/31;
        rgba[3] = px & 0x8000 ? 255 : 0;
    }
}
