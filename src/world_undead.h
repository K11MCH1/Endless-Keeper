/** @file world_undead.h
 * Endless world: Black set-piece keepers and linked seals.
 */
#ifndef WORLD_UNDEAD_H
#define WORLD_UNDEAD_H
#include "bflib_basics.h"
#include "globals.h"
#ifdef __cplusplus
extern "C" {
#endif
#define UD_POINTS 32
#define UD_EYE_HP 200
struct Thing;
/* WorldThing.extra for an authored Black defender. Two 7-bit local slab coordinates. */
#define UD_POST 0x8000
#define UD_ELITE 0x4000
#define TAF_UndeadPost 0x200000
#define TAF_BloodySplash 0x400000
#define TAF_BloodyHeal 0x800000
#define TAF_HeartShield 0x1000000
TbBool undead_heart_guarded(const struct Thing *t);
TbBool undead_castle_vampire(const struct Thing *t);
TbBool bloody_pool_protects(const struct Thing *t);
TbBool bloody_pool_blocks_flight(const struct Thing *t);
TbBool world_castle_loaded(int k);
/* Endless texture pack 20 on water is the Bloody Pool. Like ordinary water
 * it can be bridged and the slab keeps its original pack under the bridge. */
#define BLOODY_POOL_SET 20
/* The outer rim is 2.2 model units at 224 map units per model unit. */
#define BLOODY_FOUNTAIN_RADIUS 493
struct Coord3d;
TbBool bloody_fountain_at(MapSubtlCoord x, MapSubtlCoord y);
TbBool bloody_fountain_overlaps(const struct Coord3d *pos, long radius);
void bloody_fountain_clip_move(const struct Thing *thing, struct Coord3d *pos);
TbBool bloody_pool_at(MapSubtlCoord x, MapSubtlCoord y);
void bloody_pool_tick(struct Thing *t);
TbBool water_splash_model(ThingModel model);
int undead_guard_level(int keeper, int roll);
uint16_t undead_post(const struct Thing *t);
void undead_post_set(struct Thing *t, uint16_t post);
TbBool undead_patrol(struct Thing *t);
struct WardPoint { uint8_t x, y, group, door; };
struct WardPlan { uint8_t count; struct WardPoint point[UD_POINTS]; };
struct SetPieceKeeper;
void undead_register(int k, const struct SetPieceKeeper *sk);
void undead_bind(int k, PlayerNumber p);
TbBool undead_keeper(PlayerNumber p);
TbBool undead_player_creature(const struct Thing *thing);
ThingModel undead_digger(PlayerNumber p, ThingModel configured);
void undead_setup(PlayerNumber p);
void restore_wisp_lights(void);
void undead_turn(void);
RoomKind undead_room(ThingModel m);
TbBool undead_eye(const struct Thing *t);
TbBool undead_eye_update(struct Thing *t);
int undead_eye_petals(const struct Thing *t);
TbBool undead_sealed(const struct Thing *t);
TbBool undead_castle_wards_alive(PlayerNumber p);
TbBool undead_castle_finish_wards(PlayerNumber p);
struct Thing *undead_target(struct Thing *c);
void undead_hit(struct Thing *t);
int ward_remains_age(int64_t x, int64_t y); /* turns since destruction, -1 if absent */
size_t ward_remains_size(void);
void ward_remains_save(uint8_t *buf);
TbBool ward_remains_load(const uint8_t *buf, size_t len);
void ward_remains_reset(void);
size_t undead_save_size(void);
void undead_save(uint8_t *buf);
TbBool undead_load(const uint8_t *buf, size_t len);
void undead_reset(void);
#ifdef __cplusplus
}
#endif
#endif
