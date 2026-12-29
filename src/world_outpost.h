/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_outpost.h
 *     Endless world: heroes outposts.
 * @par Purpose:
 *     Hero strongholds found by exploring: heroes outposts (one iron entrance, a Heroes Heart at the far end, rooms
 *     with hero portals, heavy traps) and hero fortresses (walled hero ground over the generator's fortresses), each
 *     in five sizes picked by site since version 11 (by finder in older worlds). Small and Moderate outposts wake when their entrance
 *     breaks (the heart's portal when a creature comes near it); from Medium up each portal room wakes when broken
 *     into. A fallen outpost heart drops heroes' spellbooks (world_progress); their heroes roam.
 */
/******************************************************************************/
#ifndef DK_WORLD_OUTPOST_H
#define DK_WORLD_OUTPOST_H

#include "bflib_basics.h"
#include "globals.h"
#include "world_stronghold.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;
int world_stronghold_finder_level(int64_t wx, int64_t wy, int64_t bx1, int64_t by1, int64_t bx2, int64_t by2);

/* 0x80..0xaf identify individual guards in the saved hero objective byte. */
#define SH_LEAVE 0xb2u
#define SH_FREED 0xb0
#define SH_AVATAR 0xb1
TbBool world_sh_freed(const struct Thing *t);
TbBool world_sh_engage(struct Thing *c, struct Thing *target);
void world_sh_rescue_pages(const struct Thing *t, void (*want)(int64_t,int64_t,int));
void world_sh_death(const struct Thing *t);
long world_sh_damage(struct Thing *t, long hit);
struct Thing *world_sh_target(struct Thing *c);
const char *world_sh_hint(const struct Thing *t);
enum ShStat { ShStat_Armour, ShStat_Defence, ShStat_Dexterity, ShStat_Melee, ShStat_Ranged, ShStat_Magic, ShStat_Healing };
int world_sh_bonus(const struct Thing *t, int stat);
#define SH_TRIAL 0xe8u /* Last Eclipse bosses. Above the freed-prisoner departure range. */
/* The objective byte follows the creature through chunk saves and client snapshots. */
#define SH_LION_KNIGHT 0xebu
#define SH_LION 0xedu
#define SH_MARK 0x80
#define SH_SLOTS 48
static inline TbBool world_stronghold_guard(unsigned int mark)
{
    return (mark >= SH_MARK && mark < SH_MARK + SH_SLOTS) || mark==SH_AVATAR || (mark >= SH_TRIAL && mark < SH_LION+7);
}
TbBool world_stronghold_holds_post(const struct Thing *thing, unsigned int mark);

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
    uint8_t gallery[256];    /* walkable, away from objectives, doors and sentry islands */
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
/** Does a sized hero fortress overlap these world slabs? */
TbBool world_fortress_in_box(int64_t x1, int64_t y1, int64_t x2, int64_t y2);
/** Is there an outpost (or its way in) in this box of world slabs? */
TbBool world_outpost_in_box(int64_t x1, int64_t y1, int64_t x2, int64_t y2);
struct WfSite;
/** Deterministic read-only query of Hero Fortresses and Hero Outposts intersecting
 *  [x1..x2] x [y1..y2], for Dark Forest road routing and entrance protection. */
int world_outpost_forest_sites(int64_t x1, int64_t y1, int64_t x2, int64_t y2, struct WfSite *out, int max_out);
/** Shared Expedition marker for all finds inside one site. */
TbBool world_outpost_mark(int64_t wx, int64_t wy, int64_t *mx, int64_t *my);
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
TbBool world_stronghold_tooltip(MapSlabCoord x, MapSlabCoord y, char *text, size_t length);
/** Test hooks: every size of both kinds as text in the log, with a check that all of it can be walked to; the
 *  outpost (family 0) or fortress (1) nearest a world slab, decided now (its box, size, a portal to break into). */
void world_strongholds_test_dump(void);
TbBool world_stronghold_test_cleared(int64_t cx, int64_t cy);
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
TbBool world_outpost_fortress_at(const struct Thing *t);
/* Solid rock for pathfinding, a rising false fortified wall for rendering. */
#define ARCHIVE_WALL_HEALTH 30000
int world_archive_test_site(int64_t x,int64_t y,int64_t *cx,int64_t *cy,int64_t *gx,int64_t *gy,int64_t *wx,int64_t *wy);
void world_archive_hit(const struct Thing *t);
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
