/** @file world_options.h
 * Endless world generation. Keep this independent of game state for workers,
 * the standalone generator, and Keeper Map. Append only, zero means default. */
#ifndef WORLD_OPTIONS_H
#define WORLD_OPTIONS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum WgSetting {
    WoSize, WoRock, WoCaves, WoWater, WoLava, WoWaterRiver, WoLavaRiver, WoRiverWidth, WoOcean, WoIslands,
    WoSingle, WoBiome, WoGold = WoBiome + 14, WoSeam, WoDense, WoGems, WoCluster, WoGemMode, WoFirst, WoLast,
    WoStartSeams, WoPortal, WoReward, WoPost, WoFort, WoKeeper, WoRival, WoCastle, WoVault, WoPiece,
    WoHome, WoPortalDist, WoDungeon, WoTreasury, WoMoney, WoImps, WoEnemyDist, WoFortDist, WoSpacing,
    WoCircle, WoCount = WoCircle + 8
};
struct WgOptions { int16_t delta[WoCount]; };
struct WgRange { int low, def, high; };
struct WgRange wg_range(int id);
int wg_value(const struct WgOptions *o, int id);
void wg_set(struct WgOptions *o, int id, int value);
int wg_circle_end(const struct WgOptions *o, int circle);
int wg_circle(const struct WgOptions *o, double distance);
int wg_gems_allowed(const struct WgOptions *o, int circle);
#ifdef __cplusplus
}
#endif
#endif
