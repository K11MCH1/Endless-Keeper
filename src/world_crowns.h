/* War of the Five Crowns. A colour identifies a keep across slot changes. */
#ifndef DK_WORLD_CROWNS_H
#define DK_WORLD_CROWNS_H
#include "globals.h"
#include "bflib_basics.h"
#ifdef __cplusplus
extern "C" {
#endif
struct Thing;
struct Coord3d;
TbBool world_crown_reserved(int64_t x, int64_t y, int radius);
void world_crown_bind(PlayerNumber p, int64_t hx, int64_t hy);
void world_crown_release(PlayerNumber p);
void world_crown_fallen(PlayerNumber p);
int world_crown_colour(PlayerNumber p);
TbBool world_crown_awake(PlayerNumber p);
TbBool world_crown_ground(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, TbBool mining);
TbBool world_crown_work(PlayerNumber p, struct Coord3d *rally);
#define CROWN_RAIDER 200
PlayerNumber world_crown_target(const struct Thing *t, PlayerNumber fallback);
#ifdef __cplusplus
}
#endif
#endif
