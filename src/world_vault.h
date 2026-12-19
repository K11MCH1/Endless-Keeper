#ifndef WORLD_VAULT_H
#define WORLD_VAULT_H
#include "globals.h"
#include "slab_data.h"
#include "world_vault_plan.h"
#ifdef __cplusplus
extern "C" {
#endif
struct Thing;
struct Coord3d;
enum VaultObject { VoStatue=1,VoCold,VoLit,VoWard,VoEntrance,VoBroken };
#define VAULT_LIFT_TURNS 40
static inline TbBool vault_dirt(int kind) { return kind==SlbT_EARTH || kind==SlbT_TORCHDIRT; }
TbBool vault_false_wall(MapSlabCoord x,MapSlabCoord y);
TbBool vault_object(const struct Thing *t,int type);
const char *vault_hint(const struct Thing *t);
TbBool vault_use(struct Thing *t,int type);
TbBool vault_shelf(PlayerNumber player,MapSubtlCoord x,MapSubtlCoord y);
TbBool vault_cold_at(MapSubtlCoord x,MapSubtlCoord y);
TbBool vault_bolt(MapSubtlCoord x,MapSubtlCoord y);
TbBool vault_test_reload(void);
void vault_fire(const struct Thing *caster,ThingModel shot,const struct Coord3d *a,const struct Coord3d *b);
void vault_ward_hit(struct Thing *t);
void undead_track_ward(const struct Thing *t);
#ifdef __cplusplus
}
#endif
#endif
