/** @file world_imp_heal.h
 *  Endless worlds: Imps heal at their keeper's Dungeon Heart (the user, 2026-12-11).
 */
#ifndef WORLD_IMP_HEAL_H
#define WORLD_IMP_HEAL_H

#include "bflib_basics.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;

/** The rule holds for this creature: a keeper's digger in an endless world whose keeper has a Heart */
TbBool world_imp_heal_applies(const struct Thing *thing);
/** Each turn among its needs: at half health or lower, out of combat, it leaves its work to heal (true: it went) */
TbBool world_imp_heal_due(const struct Thing *thing);
TbBool world_imp_heal_needs(struct Thing *thing);
/** creature_going_to_safety_for_toking: the way to its Heart instead of a flee place (false: the stock way) */
TbBool world_imp_heal_go_to_heart(struct Thing *thing);
/** Dropped by the Hand at its own Heart while hurt: it heals there (true: it went) */
TbBool world_imp_heal_on_drop(struct Thing *thing);

#ifdef __cplusplus
}
#endif
#endif
