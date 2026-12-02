/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_outpost.h
 *     Endless world: heroes outposts.
 * @par Purpose:
 *     Hero strongholds found by exploring: heroes outposts (one iron entrance, a Heroes Heart at the far end, rooms
 *     with hero portals, heavy traps) and hero fortresses (walled hero ground over the generator's fortresses), each
 *     in five sizes picked by the finder's best creature level. Small and Moderate outposts wake when their entrance
 *     breaks (the heart's portal when a creature comes near it); from Medium up each portal room wakes when broken
 *     into. A fallen outpost heart drops heroes' spellbooks (world_progress); their heroes roam.
 */
/******************************************************************************/
#ifndef DK_WORLD_OUTPOST_H
#define DK_WORLD_OUTPOST_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;

#define OUTPOST_OVERLAY_THINGS 192

/** What the outposts put into one generated chunk (16x16 slabs, index ly*16+lx). */
struct OutpostOverlayThing {
    uint8_t oclass;          /* TCls_Object, TCls_Trap, TCls_Creature (a fortress's guard) */
    uint8_t heroes;          /* owned by the heroes (else neutral) */
    uint8_t level;           /* creatures: 1-based */
    uint16_t model;
    int32_t x, y;            /* map coordinates relative to the chunk's first subtile */
    uint16_t extra;          /* hero gate number, trap shots, a book's kind, a creature's hero objective */
};
struct OutpostOverlay {
    uint8_t set[256];        /* 1: the outpost decides this cell */
    uint8_t kind[256];       /* engine slab kind */
    uint8_t heroes[256];     /* owned by the heroes */
    uint8_t wall[256];       /* an automatic wall */
    uint8_t door[256];       /* door model, 0 none */
    int thing_count;
    struct OutpostOverlayThing things[OUTPOST_OVERLAY_THINGS];
};

/** The outposts' and fortresses' cells and things in world chunk (cx, cy) (a stronghold's size is decided the first
 *  time); returns how many cells they decide. */
int world_outpost_overlay(int32_t cx, int32_t cy, struct OutpostOverlay *ov);
/** Is there an outpost (or its way in) in this box of world slabs? */
TbBool world_outpost_in_box(int64_t x1, int64_t y1, int64_t x2, int64_t y2);
/** A new start's heart counts as not yet there when a stronghold that may reach either of two boxes of world slabs
 *  (x1, y1, x2, y2: the ground that used to be made before the heart's own chunk) is sized; until the turn given,
 *  or world_outpost_heart_here. */
void world_outpost_heart_late(PlayerNumber plyr_idx, const int64_t above[4], const int64_t beside[4], GameTurn until);
void world_outpost_heart_here(PlayerNumber plyr_idx);
/** Test hook (KFX_WORLD_OPSURVEY=range): decides every outpost region within range slabs of the start and logs how
 *  many have one and the biomes they stand in. */
void world_outpost_survey(int64_t range);
/** Test hooks: the outpost nearest a world slab (within 3 regions): its box corner, entrance and outward step, heart
 *  centre and the heart's portal, in world slabs. */
TbBool world_outpost_nearest(int64_t wx, int64_t wy, int64_t *x0, int64_t *y0, int64_t *ex, int64_t *ey, int *odx,
    int *ody, int64_t *hx, int64_t *hy, int64_t *gx, int64_t *gy);
/** The nearest outpost whose heart has not fallen (box corner, entrance); *opened: its entrance door is broken. */
TbBool world_outpost_nearest_unbeaten(int64_t wx, int64_t wy, int64_t *x0, int64_t *y0, int64_t *ex, int64_t *ey,
    TbBool *opened);
/** The simulating machine's turn: entrances broken, hearts approached, portal rooms broken into. */
void world_outposts_turn(void);
/** Test hooks: every size of both kinds as text in the log, with a check that all of it can be walked to; the
 *  outpost (family 0) or fortress (1) nearest a world slab, decided now (its box, size, a portal to break into). */
void world_strongholds_test_dump(void);
TbBool world_stronghold_test_target(int family, int64_t wx, int64_t wy, int64_t *x0, int64_t *y0, int *n, int64_t *gx,
    int64_t *gy, int64_t *ex, int64_t *ey, int *tier);
/** The hero AI with nothing to do: an outpost's or fortress's hero walks off somewhere (true when it set off). */
TbBool world_stronghold_hero_wanders(struct Thing *creatng);
/** Crusade roads (world_crusade.c): a region's outpost state (-1 undecided, 0 none, 1 one), an outpost answering a
 *  road's alarm, the hero fortresses decided so far (n from 0; false past the last). */
int world_outpost_region_state(int64_t rx, int64_t ry);
void world_outpost_answer(int64_t rx, int64_t ry, int level);
TbBool world_outpost_fortress_get(int n, int32_t *id_cx, int32_t *id_cy, int64_t *cx, int64_t *cy, TbBool *disturbed);
/** A heroes heart is gone: an outpost's drops its spellbook. */
void world_outpost_heart_destroyed(const struct Thing *heartng);
/** A new world, a load, the end: outposts on (a world made before them turns them off while it loads). */
void world_outposts_reset(void);
void world_outposts_set_enabled(TbBool on);
size_t world_outposts_save_size(void);
void world_outposts_save(uint8_t *buf);
TbBool world_outposts_load(const uint8_t *buf, size_t len);

#ifdef __cplusplus
}
#endif
#endif
