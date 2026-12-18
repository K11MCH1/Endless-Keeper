/** @file world_stronghold.h
 * Endless world generator 11. Pure slab plans, also used by the native layout sweep.
 */
#ifndef WORLD_STRONGHOLD_H
#define WORLD_STRONGHOLD_H
#include <stdint.h>
#define SH_SIDE 71
#define SH_ROOMS 16
struct ShChamber {
    int x, y, w, h, role;
};
struct ShLayout {
    int n, fortress, tier, theme, rooms;
    int door, yard, half, walled, moat, bridge, islands, inner;
    int hx, hy;
    struct ShChamber room[SH_ROOMS];
    char cell[SH_SIDE][SH_SIDE];
};
int sh_layout_size(int fortress, int tier);
int sh_layout_make(struct ShLayout *l, int fortress, int tier, uint64_t seed, int bridges);
int sh_layout_valid(const struct ShLayout *l);
#endif
