/** @file creature_cube.h
 *     Endless Keeper: contact and digestion for the Gelatinous Cube.
 */
#ifndef DK_CREATURE_CUBE_H
#define DK_CREATURE_CUBE_H
#include "globals.h"
#ifdef __cplusplus
extern "C" {
#endif
struct Thing;
struct ShotConfigStats;
TbBool is_gelatinous_cube(const struct Thing *t);
TbBool cube_ignores_shot(const struct Thing *t, const struct ShotConfigStats *shot);
TbBool is_cube_trap(const struct Thing *t);
void cube_arm_trap(struct Thing *trap);
TbBool cube_spring_trap(struct Thing *trap);
TbBool cube_bound(const struct Thing *t);
void cube_spell_hit(struct Thing *cube, const struct Thing *caster, long damage);
TbBool cube_airborne(struct Thing *t);
TbBool cube_flee(struct Thing *t);
void cube_contacts(void);
TbBool cube_drives(const struct Thing *t);
TbBool cube_digest(struct Thing *t);
void cube_resist_motion(struct Thing *t);
void cube_carry(struct Thing *t);
TbBool cube_struggle(struct Thing *t);
#ifdef __cplusplus
}
#endif
#endif
