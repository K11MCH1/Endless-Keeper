/** @file creature_shadow.h
 *     Endless Keeper: temporary level loss and the Shadow's melee abilities.
 */
#ifndef DK_CREATURE_SHADOW_H
#define DK_CREATURE_SHADOW_H
#include "globals.h"
#ifdef __cplusplus
extern "C" {
#endif
struct Thing;
struct CreatureControl;
TbBool is_shadow(const struct Thing *t);
TbBool shadow_hidden(const struct Thing *t);
TbBool shadow_turn(struct Thing *t, struct CreatureControl *cc);
TbBool shadow_animation(struct Thing *t, const struct CreatureControl *cc);
int shadow_mist_frame(const struct Thing *t);
CrInstance shadow_weapon(const struct Thing *t, long distance);
long draining_swipe(struct Thing *t, int32_t *params);
long shadow_vanish(struct Thing *t, int32_t *params);
void shadow_drain(struct Thing *victim);
void shadow_restore(struct Thing *victim);
TbBool creature_opportunity_attack(const struct Thing *attacker, CrInstance source);
void creature_ability_strike(struct Thing *attacker, struct Thing *target, CrInstance source);
#ifdef __cplusplus
}
#endif
#endif
