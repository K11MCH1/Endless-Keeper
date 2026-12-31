/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file thing_stats.c
 *     thing_stats support functions.
 * @par Purpose:
 *     Functions to thing_stats.
 * @par Comment:
 *     None.
 * @author   Tomasz Lis
 * @date     11 Mar 2010 - 12 May 2010
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"

#include <string.h>
#include "bflib_basics.h"
#include "bflib_math.h"
#include "bflib_joyst.h"
#include "config_creature.h"
#include "config_crtrstates.h"
#include "config_effects.h"
#include "config_magic.h"
#include "net_state.h"
#include "config_objects.h"
#include "config_terrain.h"
#include "config_trapdoor.h"
#include "creature_control.h"
#include "creature_cube.h"
#include "creature_states.h"
#include "game_legacy.h"
#include "game_merge.h"
#include "globals.h"
#include "creature_shadow.h"
#include "world_boss.h"
#include "player_data.h"
#include "player_instances.h"
#include "player_utils.h"
#include "thing_effects.h"
#include "thing_list.h"
#include "thing_physics.h"
#include "thing_stats.h"
#include "thing_shots.h"
#include "vidfade.h"
#include "lua_triggers.h"

#include "thing_creature.h"
#include "world_progress.h"
#include "world_stream.h"
#include "world_deathmatch.h"
#include "world_misdeeds.h"
#include "world_truce.h"
#include "world_pentagram_hooks.h"
#include "world_champion.h"
#include "world_keepsake.h"
#include "world_setpiece.h"
#include "world_outpost.h"
#include "world_undead.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
const char *blood_types[] = {
    "ARh+",
    "O-",
    "MoO+",
    "BA",
    "PoE",
    "BO",
    "IkI",
    "C++",
    "AB-",
    "IgG",
    "RhoD",
    "A-",
    "A+",
    "ABO",
    "B+",
};

const char *thing_classes[] = {
    "EMPTY",
    "OBJECT",
    "SHOT",
    "EFFECTELEM",
    "CREATUREBODY",
    "CREATURE",
    "EFFECT",
    "EFFECTGEN",
    "TRAP",
    "DOOR",
    "UNUSEDPARAM10",
    "UNUSEDPARAM11",
    "AMBIENTSND",
    "CAVEIN",
    "UNUSEDPARAM14",
};
/******************************************************************************/
const char *thing_class_code_name(ThingClass class_id)
{
    if ((class_id >= sizeof(thing_classes)/sizeof(thing_classes[0])))
    {
        return "INVALID";
    }
    return thing_classes[class_id];
}

/**
 * Gives name of a thing model.
 * @note This function cannot be called more than once in a parameter to something - it has only one static buffer.
 * @param thing The thing which model is to be described.
 * @return The model name string, static buffer.
 */
const char *thing_class_and_model_name(ThingClass class_id, ThingModel model)
{
    static char name_buffer[4][64];
    static int bid = 0;
    bid = (bid+1)%4;
    switch (class_id)
    {
    case TCls_Creature:
        snprintf(name_buffer[bid], sizeof(name_buffer[0]), "creature %s", creature_code_name(model));
        break;
    case TCls_DeadCreature:
        snprintf(name_buffer[bid], sizeof(name_buffer[0]), "dead %s", creature_code_name(model));
        break;
    case TCls_Trap:
        snprintf(name_buffer[bid], sizeof(name_buffer[0]), "%s trap", trap_code_name(model));
        break;
    case TCls_Door:
        snprintf(name_buffer[bid], sizeof(name_buffer[0]), "%s door", door_code_name(model));
        break;
    case TCls_Shot:
        snprintf(name_buffer[bid], sizeof(name_buffer[0]), "%s shot", shot_code_name(model));
        break;
    case TCls_Object:
        snprintf(name_buffer[bid], sizeof(name_buffer[0]), "object %s", object_code_name(model));
        break;
    case TCls_Effect:
        snprintf(name_buffer[bid], sizeof(name_buffer[0]), "%s effect", effect_code_name(model));
        break;
    case TCls_EffectElem:
        snprintf(name_buffer[bid], sizeof(name_buffer[0]), "%s effect element", effect_element_code_name(model));
        break;
    case TCls_EffectGen:
        snprintf(name_buffer[bid], sizeof(name_buffer[0]), "%s effectgenerator", effectgenerator_code_name(model));
        break;
    default:
        snprintf(name_buffer[bid], sizeof(name_buffer[0]), "%s model %d", thing_class_code_name(class_id), (int)model);
        break;
    }
    return name_buffer[bid];
}

/**
 * Gives name of a thing model.
 * @note This function cannot be called more than once in a parameter to something - it has only one static buffer.
 * @param thing The thing which model is to be described.
 * @return The model name string, static buffer.
 */
const char *thing_model_name(const struct Thing *thing)
{
    return thing_class_and_model_name(thing->class_id, thing->model);
}

const char *thing_model_only_name(ThingClass class_id, ThingModel model)
{
        switch (class_id)
    {
    case TCls_Creature:
        return creature_code_name(model);
        break;
    case TCls_DeadCreature:
        return creature_code_name(model);
        break;
    case TCls_Trap:
        return trap_code_name(model);
        break;
    case TCls_Door:
        return door_code_name(model);
        break;
    case TCls_Shot:
        return shot_code_name(model);
        break;
    case TCls_Object:
        return object_code_name(model);
        break;
    case TCls_Effect:
        return effect_code_name(model);
        break;
    case TCls_EffectGen:
        return effectgenerator_code_name(model);
        break;
    default:
        return thing_class_code_name(class_id);
        break;
    }
}

const char *creatrtng_actstate_name(const struct Thing *thing)
{
    return creature_state_code_name(thing->active_state);
}

const char *creatrtng_realstate_name(const struct Thing *thing)
{
    return creature_state_code_name(get_creature_state_besides_interruptions(thing));
}

TbBool things_stats_debug_dump(void)
{
    int count[THING_CLASSES_COUNT];
    int realcnt[THING_CLASSES_COUNT];
    int i;
    for (i=0; i < THING_CLASSES_COUNT; i++)
    {
        count[i] = 0;
        realcnt[i] = 0;
    }
    count[TCls_Object] = game.thing_lists[TngList_Objects].count;
    count[TCls_Shot] = game.thing_lists[TngList_Shots].count;
    count[TCls_EffectElem] = game.thing_lists[TngList_EffectElems].count;
    count[TCls_DeadCreature] = game.thing_lists[TngList_DeadCreatrs].count;
    count[TCls_Creature] = game.thing_lists[TngList_Creatures].count;
    count[TCls_Effect] = game.thing_lists[TngList_Effects].count;
    count[TCls_EffectGen] = game.thing_lists[TngList_EffectGens].count;
    count[TCls_Trap] = game.thing_lists[TngList_Traps].count;
    count[TCls_Door] = game.thing_lists[TngList_Doors].count;
    count[TCls_AmbientSnd] = game.thing_lists[TngList_AmbientSnds].count;
    count[TCls_CaveIn] = game.thing_lists[TngList_CaveIns].count;
    int total = 0;
    for (i=0; i < THING_CLASSES_COUNT; i++)
    {
        total += count[i];
    }
    JUSTMSG("Check things: Creats%d, Objs%d, Bods%d, Trps%d, Drs%d, Shts%d, Effs%d, EffEls%d Othrs%d Total%d",
        count[TCls_Creature],
        count[TCls_Object],
        count[TCls_DeadCreature],
        count[TCls_Trap],
        count[TCls_Door],
        count[TCls_Shot],
        count[TCls_Effect],
        count[TCls_EffectElem],
        count[TCls_EffectGen] + count[TCls_AmbientSnd] + count[TCls_CaveIn],
        total
        );
    for (i=1; i < THINGS_COUNT; i++)
    {
        struct Thing* thing = thing_get(i);
        if (thing_exists(thing))
        {
            realcnt[thing->class_id]++;
        }
    }
    int rltotal = 0;
    int rldiffers = 0;
    for (i=0; i < THING_CLASSES_COUNT; i++)
    {
        rltotal += realcnt[i];
        if (realcnt[i] != count[i])
        {
            rldiffers++;
        }
    }
    if (rldiffers) {
        WARNMSG("Real: Creats%d, Objs%d, Bods%d, Trps%d, Drs%d, Shts%d, Effs%d, EffEls%d Othrs%d Total%d",
            realcnt[TCls_Creature],
            realcnt[TCls_Object],
            realcnt[TCls_DeadCreature],
            realcnt[TCls_Trap],
            realcnt[TCls_Door],
            realcnt[TCls_Shot],
            realcnt[TCls_Effect],
            realcnt[TCls_EffectElem],
            realcnt[TCls_EffectGen] + realcnt[TCls_AmbientSnd] + realcnt[TCls_CaveIn],
            rltotal
            );
        return true;
    }
    return false;
}

TbBool is_neutral_thing(const struct Thing *thing)
{
    return (thing->owner == game.neutral_player_num);
}

TbBool is_hero_thing(const struct Thing *thing)
{
    return (player_is_roaming(thing->owner));
}

/**
 * Returns a value which decays around some epicenter, like blast damage.
 * @param magnitude Magnitude in nearest whereabouts of the epicenter.
 * @param decay_start Distance after which the magnitude starts decaying.
 * @param decay_length Length of the decaying region.
 * @param distance Distance at which we want to compute the value.
 * @return Value at specified distance from epicenter.
 */
long get_radially_decaying_value(long magnitude, long decay_start, long decay_length, long distance)
{
    if (distance >= decay_start + decay_length)
    {
        return 0;
    }
    else if (distance >= decay_start)
    {
        return magnitude * (decay_length - (distance-decay_start)) / decay_length;
    }
    else
    {
        return magnitude;
    }
}

/**
 * Returns a value which is stronger around some epicenter but can't go beyond, like implosion damage.
 * @param magnitude Magnitude in nearest whereabouts of the epicenter.
 * @param decay_start Distance after which the magnitude starts decaying.
 * @param decay_length Length of the decaying region.
 * @param distance Distance at which we want to compute the value.
 * @param friction is used to calculate the deacceleration and therefore the expected distance travelled.
 * @return Value at how fast it's pulled to epicenter.
 */
long get_radially_growing_value(long magnitude, long decay_start, long decay_length, long distance, long friction)
{
    if (distance >= decay_start + decay_length)
    {
        return 0; // Outside the max range, nothing is pulled inwards.
    }
    if (distance >= decay_start) // Too far away to pull with full power.
    {
        if (decay_length == 0)
        {
            decay_length = 1;
        }
        magnitude = magnitude * (decay_length - (distance - decay_start)) / decay_length;
    }
    if (friction == 0)
    {
        friction = 1;
    }
    long total_distance = abs((COORD_PER_STL / friction * magnitude + magnitude) / 2); // The intended distance to push the thing.
    if (total_distance > distance) // Never return a value that would go past the epicentre.
    {
        short factor = COORD_PER_STL / friction * 3 / 4; // Creatures slide so move further then expected.
        if (factor == 0)
        {
            factor = 1;
        }
        return -(distance / factor);
    }
    return magnitude;
}

long compute_creature_kind_score(ThingModel crkind, CrtrExpLevel exp_level)
{
    struct CreatureModelConfig* crconf = creature_stats_get(crkind);
    return compute_creature_max_health(crconf->health, exp_level)
           + compute_creature_max_defense(crconf->defense, exp_level)
           + compute_creature_max_dexterity(crconf->dexterity, exp_level)
           + compute_creature_max_armour(crconf->armour, exp_level)
           + compute_creature_max_strength(crconf->strength, exp_level);
}

/** How many levels creatures of a player can have: the MaxCreatureLevel rule, 10..CREATURE_MAX_LEVEL_LIMIT. */
CrtrExpLevel creature_max_levels_for_owner(PlayerNumber owner)
{
    if ((owner < 0) || (owner >= PLAYERS_COUNT))
        return CREATURE_MAX_LEVEL;
    long n = game.conf.rules[owner].gameplay.max_creature_level;
    if (n < CREATURE_MAX_LEVEL)
        n = CREATURE_MAX_LEVEL;
    if (n > CREATURE_MAX_LEVEL_LIMIT)
        n = CREATURE_MAX_LEVEL_LIMIT;
    return (CrtrExpLevel)n;
}

/** How many levels this creature can have. A creature that grows up into another one (GrowUp) still does so at
 *  level 10, and a creature whose config has no training values stays at 10 as before. */
CrtrExpLevel creature_levels_count(const struct Thing *thing)
{
    const struct CreatureModelConfig *crconf = creature_stats_get_from_thing(thing);
    if ((crconf->grow_up != 0) || (crconf->to_level[CREATURE_MAX_LEVEL - 2] == 0))
        return CREATURE_MAX_LEVEL;
    return creature_max_levels_for_owner(thing->owner);
}

/** Experience needed to go from exp_level to the next level (without the <<8 scaling). Levels past the config's
 *  table (LevelsTrainValues, 9 values) each need the table's last step more than the level before. */
long creature_exp_to_next_level(const struct CreatureModelConfig *crconf, CrtrExpLevel exp_level)
{
    if (exp_level < CREATURE_MAX_LEVEL - 1)
        return crconf->to_level[exp_level];
    if ((exp_level == CREATURE_MAX_LEVEL - 1) && (crconf->grow_up != 0))
        return crconf->to_level[exp_level];
    int64_t last = crconf->to_level[CREATURE_MAX_LEVEL - 2];
    int64_t prev = crconf->to_level[CREATURE_MAX_LEVEL - 3];
    int64_t step = last - prev;
    if (step < last / 10)
        step = last / 10;
    if (step < 1)
        step = 1;
    int64_t need = last + step * ((int64_t)exp_level - (CREATURE_MAX_LEVEL - 2));
    // the caller shifts it left by 8 into 32 bits
    if (need > 0x7FFFFF)
        need = 0x7FFFFF;
    return (long)need;
}

/** Experience a creature needs for its next level (without the <<8 scaling). Endless worlds: three times the config's
 *  for every creature but diggers (Imps; the user, 2026-11-22: "Make leveling 3x take more time for Creatures"). */
long creature_thing_exp_to_next_level(const struct Thing *thing)
{
    const struct CreatureModelConfig *crconf = creature_stats_get_from_thing(thing);
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    long need = creature_exp_to_next_level(crconf, cctrl->exp_level + !!cctrl->drain_until);
    if (world_uses_endless_rules() && !thing_is_creature_digger(thing))
        need = min(need * 3L, 0x7FFFFFL);
    return need;
}

/** Endless worlds: how many levels a keeper's creature may reach now: 5 for each Training Room level (the user,
 *  2026-11-22: 5 levels free, the Training Room's 20 levels open the rest, up to 100). Computer keepers too (2026-11-23:
 *  "Enemy Keepers operate under the same rules as the Player"). Imps, heroes and the wild have no such cap. A creature
 *  already above it keeps its level. */
CrtrExpLevel creature_level_cap(const struct Thing *thing)
{
    if (dm_classic_active()) return CREATURE_MAX_LEVEL;
    if (!world_mode_active() || thing_is_creature_digger(thing) || !player_is_keeper(thing->owner))
        return CREATURE_MAX_LEVEL_LIMIT; /* (computer keepers too: the same rules as the player, 2026-11-23) */
    return (CrtrExpLevel)world_creature_level_cap(thing->owner);
}

/** The creature is at its keeper's level cap (creature_level_cap): no more levels, no experience. */
TbBool creature_at_level_cap(const struct Thing *thing)
{
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    return (int)cctrl->exp_level + 1 + !!cctrl->drain_until >= (int)creature_level_cap(thing);
}

/** Creatures grow in size with their level up to level 10, not further. */
CrtrExpLevel creature_size_exp_level(CrtrExpLevel exp_level)
{
    return (exp_level < CREATURE_MAX_LEVEL) ? exp_level : (CREATURE_MAX_LEVEL - 1);
}

/* endless: the level curve (the user, 2026-12-14: "Diminishing HP/strength growth past level 10"). The stock game
   adds the same share of the base every level, so at level 100 health and melee damage were 35.65 times level 1's while
   creature spells were 8.92 times and defence and dexterity stop at 255 early: high-level creatures shrugged off spells
   and Lightning, and hit each other half the time. Up to level 10 a stat still grows by pct_per_level of its base each
   level, exactly as stock. Past level 10 it grows on a square-root curve that joins that line smoothly (the same slope
   at level 10): after endless_level_curve_falloff levels past 10 a level adds half of what a level below 10 does,
   after three times as many a third... With creature.cfg's 35% and 10, level 50 is about 10x and level 100 about 14x.
   Integers only (the game must stay the same on every machine and in replays). */
static uint64_t wls_isqrt(uint64_t v)
{
    if (v < 2)
        return v;
    uint64_t x = v, y = v / 2 + 1;
    while (y < x)
    {
        x = y;
        y = (x + v / x) / 2;
    }
    return x;
}

int32_t world_level_scale_permille(int exp_level, int pct_per_level)
{
    if (exp_level < 0)
        exp_level = 0;
    if (exp_level >= CREATURE_MAX_LEVEL_LIMIT)
        exp_level = CREATURE_MAX_LEVEL_LIMIT - 1;
    const int64_t g = pct_per_level;
    const int64_t h = endless_level_curve_falloff;
    int64_t m;
    if ((exp_level < CREATURE_MAX_LEVEL) || (g <= 0) || (h <= 0))
    {
        m = 1000 + 10 * g * exp_level; /* (the stock straight line) */
    } else
    {
        /* past level 10, x levels: the line's slope times (2h/3) * (sqrt(1 + 3x/h) - 1), in millionths */
        const int64_t x = exp_level - (CREATURE_MAX_LEVEL - 1);
        const int64_t one = 1000000;
        const int64_t root = (int64_t)wls_isqrt((uint64_t)((h + 3 * x) * one * one / h));
        const int64_t f = 2 * h * (root - one) / 3;
        m = 1000 + 10 * g * (CREATURE_MAX_LEVEL - 1) + 10 * g * f / one;
    }
    return (int32_t)max((int64_t)0, min(m, (int64_t)INT32_MAX));
}

/** endless: base times the level curve's multiplier, saturated to 32 bits. */
static int64_t wls_scaled(int64_t base, int exp_level, int pct_per_level)
{
    const int64_t v = base * world_level_scale_permille(exp_level, pct_per_level) / 1000;
    return max((int64_t)INT32_MIN, min(v, (int64_t)INT32_MAX));
}

/* Computes max health of a creature on given level. */
HitPoints compute_creature_max_health(HitPoints base_health, CrtrExpLevel exp_level)
{
    if (exp_level >= CREATURE_MAX_LEVEL_LIMIT)
    {
        exp_level = CREATURE_MAX_LEVEL_LIMIT-1;
    }
    if (world_uses_endless_rules()) /* endless: the level curve */
        return (HitPoints)wls_scaled(base_health, exp_level, game.conf.crtr_conf.exp.health_increase_on_exp);
    // Compute max health using 64-bit arithmetic to ensure precision when multiplied by 'health_increase_on_exp'.
    int64_t compute_max_health = (int64_t)base_health + ((int64_t)game.conf.crtr_conf.exp.health_increase_on_exp * (int64_t)base_health * (int64_t)exp_level) / 100;
    if (compute_max_health >= INT32_MAX)
    {
        compute_max_health = INT32_MAX;
    }
    HitPoints max_health = compute_max_health;
    return max_health;
}

/* Computes strength of a creature on given level. */
long compute_creature_max_strength(long base_param, CrtrExpLevel exp_level)
{
    if (exp_level >= CREATURE_MAX_LEVEL_LIMIT)
    {
        exp_level = CREATURE_MAX_LEVEL_LIMIT-1;
    }
    long max_param = base_param + (game.conf.crtr_conf.exp.strength_increase_on_exp * base_param * (long)exp_level) / 100;
    if (world_uses_endless_rules()) /* endless: the level curve, in step with health */
        max_param = (long)wls_scaled(base_param, exp_level, game.conf.crtr_conf.exp.strength_increase_on_exp);
    if (flag_is_set(game.conf.rules[0].gameplay.classic_bugs_flags, ClscBug_Overflow8bitVal))
    {
        return min(max_param, UCHAR_MAX+1); // DK1 limited shot damage to 256, not 255.
    }
    return max_param;
}

/* Computes armour of a creature on given level. */
long compute_creature_max_armour(long base_param, CrtrExpLevel exp_level)
{
    if (base_param <= 0)
        return 0;
    if (base_param > 60000)
        base_param = 60000;
    if (exp_level >= CREATURE_MAX_LEVEL_LIMIT)
        exp_level = CREATURE_MAX_LEVEL_LIMIT-1;
    long max_param = base_param + (game.conf.crtr_conf.exp.armour_increase_on_exp * base_param * (long)exp_level) / 100;
    return max_param;
}

/* Computes defense of a creature on given level. */
long compute_creature_max_defense(long base_param, CrtrExpLevel exp_level)
{
    if (base_param <= 0)
        return 0;
    if (base_param > 10000)
        base_param = 10000;
    if (exp_level >= CREATURE_MAX_LEVEL_LIMIT)
        exp_level = CREATURE_MAX_LEVEL_LIMIT-1;
    long max_param = base_param + (game.conf.crtr_conf.exp.defense_increase_on_exp * base_param * (long)exp_level) / 100;
    unsigned long long overflow = (1 << (8)) - 1;
    if ((max_param >= overflow) && (!emulate_integer_overflow(8)))
        return overflow; // This is for maps with ClscBug_Overflow8bitVal flag enabled.
    return max_param;
}

/* Computes dexterity of a creature on given level. */
long compute_creature_max_dexterity(long base_param, CrtrExpLevel exp_level)
{
    if (base_param <= 0)
        return 0;
    if (base_param > 10000)
        base_param = 10000;
    if (exp_level >= CREATURE_MAX_LEVEL_LIMIT)
        exp_level = CREATURE_MAX_LEVEL_LIMIT-1;
    long max_param = base_param + (game.conf.crtr_conf.exp.dexterity_increase_on_exp * base_param * (long)exp_level) / 100;
    return saturate_set_unsigned(max_param, 8);
}

/* Computes loyalty of a creature on given level. */
long compute_creature_max_loyalty(long base_param, CrtrExpLevel exp_level)
{
    if (base_param <= 0)
        return 0;
    if (base_param > 60000)
        base_param = 60000;
    if (exp_level >= CREATURE_MAX_LEVEL_LIMIT)
        exp_level = CREATURE_MAX_LEVEL_LIMIT-1;
    long max_param = base_param + (game.conf.crtr_conf.exp.loyalty_increase_on_exp * base_param * (long)exp_level) / 100;
    if (world_uses_endless_rules()) /* endless: the level curve */
        max_param = (long)wls_scaled(base_param, exp_level, game.conf.crtr_conf.exp.loyalty_increase_on_exp);
    return saturate_set_unsigned(max_param, 24);
}

/* Computes salary of a creature on given level. */
GoldAmount compute_creature_max_pay(GoldAmount base_param, CrtrExpLevel exp_level)
{
    if (base_param <= 0)
        return 0;
    if (base_param > 100000)
        base_param = 100000;
    if (exp_level >= CREATURE_MAX_LEVEL_LIMIT)
        exp_level = CREATURE_MAX_LEVEL_LIMIT-1;
    if (world_uses_endless_rules()) /* endless: 2% more for every level (world_progress.h) */
        return world_level_scaled_gold(base_param, exp_level, WORLD_PAY_PERCENT_A_LEVEL);
    GoldAmount max_param = base_param + (game.conf.crtr_conf.exp.pay_increase_on_exp * base_param * (long)exp_level) / 100;
    return saturate_set_signed(max_param, 16);
}

/* Computes training cost of a creature on given level. */
GoldAmount compute_creature_max_training_cost(GoldAmount base_param, CrtrExpLevel exp_level)
{
    if (base_param <= 0)
        return 0;
    if (base_param > 100000)
        base_param = 100000;
    if (exp_level >= CREATURE_MAX_LEVEL_LIMIT)
        exp_level = CREATURE_MAX_LEVEL_LIMIT-1;
    if (world_uses_endless_rules()) /* endless: 3% more for every level (world_progress.h) */
        return world_level_scaled_gold(base_param, exp_level, WORLD_TRAINING_PERCENT_A_LEVEL);
    GoldAmount max_param = base_param + (game.conf.crtr_conf.exp.training_cost_increase_on_exp * base_param * (long)exp_level) / 100;
    return saturate_set_signed(max_param, 16);
}

/* Computes scavenging cost of a creature on given level. */
GoldAmount compute_creature_max_scavenging_cost(GoldAmount base_param, CrtrExpLevel exp_level)
{
    if (base_param <= 0)
        return 0;
    if (base_param > 100000)
        base_param = 100000;
    if (exp_level >= CREATURE_MAX_LEVEL_LIMIT)
        exp_level = CREATURE_MAX_LEVEL_LIMIT-1;
    if (world_uses_endless_rules()) /* endless: 2% more for every level (world_progress.h) */
        return world_level_scaled_gold(base_param, exp_level, WORLD_PAY_PERCENT_A_LEVEL);
    GoldAmount max_param = base_param + (game.conf.crtr_conf.exp.scavenging_cost_increase_on_exp * base_param * (long)exp_level) / 100;
    return saturate_set_signed(max_param, 16);
}

/**
 * Projects expected damage of a melee attack, taking luck and creature level into account.
 * Uses no random factors - instead, projects a best estimate.
 * This function allows evaluating damage creature can make. It shouldn't be used to actually inflict the damage.
 * @param base_param Base damage.
 * @param luck Creature luck, scaled 0..100.
 * @param exp_level Creature level, 0..9.
 */
long project_creature_attack_melee_damage(long base_param, short damage_percent, long luck, CrtrExpLevel exp_level, const struct Thing* thing)
{
    long max_param = base_param;
    if (damage_percent != 0)
    {
        max_param = (max_param * damage_percent) / 100;
    }
    if (luck > 0)
    {
        if (luck > 100) luck = 100;
            max_param += luck*max_param/100;
    }
    return max_param;
}

/**
 * Computes damage of a melee attack, taking luck and creature level into account.
 * @param base_param Base damage.
 * @param luck Creature luck, scaled 0..100.
 * @param exp_level Creature level, 0..9.
 */
long compute_creature_attack_melee_damage(long base_param, long luck, CrtrExpLevel exp_level, struct Thing* thing)
{
    long max_param = base_param;
    if (luck > 0)
    {
        if (THING_RANDOM(thing, 100) < luck)
            max_param *= 2;
    }
    return max_param;
}

/* Same classification for the Spell Power gem and the Keeper damage trial. */
TbBool world_is_spell_shot(ThingModel model)
{
    const struct ShotConfigStats *shot = get_shot_model_stats(model);
    return model != ShM_Dig && shot && !(shot->model_flags & ShMF_StrengthBased)
        && !strstr(shot->code_name, "ARROW");
}

/* Endless balance trial. Apply once per damage component after its caster
 * bonuses. The underlying curve is shared with traps and healing. */
#define KEEPER_CREATURE_SPELL_PERCENT 50
long world_keeper_spell_damage(PlayerNumber owner, long damage)
{
    if (damage <= 0 || !world_uses_endless_rules() || undead_keeper(owner)
        || !(world_player_is_human(owner) || world_player_is_keeper(owner)))
        return damage;
    return max(1L, (long)((int64_t)damage * KEEPER_CREATURE_SPELL_PERCENT / 100));
}

/**
 * Computes damage of an attack shot, taking luck and creature level into account.
 * @param base_param Base damage.
 * @param luck Creature luck, scaled 0..100.
 * @param exp_level Creature level, 0..9.
 */
long compute_creature_attack_spell_damage(long base_param, long luck, CrtrExpLevel exp_level, PlayerNumber plyr_idx)
{
    struct Dungeon* dungeon = get_dungeon(plyr_idx);
    if (exp_level >= CREATURE_MAX_LEVEL_LIMIT)
        exp_level = CREATURE_MAX_LEVEL_LIMIT-1;
    long max_param = base_param + (game.conf.crtr_conf.exp.spell_damage_increase_on_exp * base_param * (long)exp_level) / 100;
    if (world_uses_endless_rules()) /* endless: the level curve, at EndlessSpellDamageIncreaseOnExp (keeps up with health) */
        max_param = (long)wls_scaled(base_param, exp_level, endless_spell_damage_increase_on_exp);
    // Apply modifier.
    if (!dungeon_invalid(dungeon))
    {
        unsigned short modifier = dungeon->modifier.spell_damage;
        max_param = (max_param * modifier) / 100;
    }
    if (luck > 0)
    {
        if (PLAYER_RANDOM(plyr_idx,100) < luck)
            max_param *= 2;
    }
    return max_param;
}

/* Computes spell range/area of effect for a creature on given level. */
long compute_creature_attack_range(long base_param, long luck, CrtrExpLevel exp_level)
{
    if (base_param <= 0)
        return 0;
    if (base_param > 100000)
        base_param = 100000;
    if (exp_level >= CREATURE_MAX_LEVEL_LIMIT)
        exp_level = CREATURE_MAX_LEVEL_LIMIT-1;
    long max_param = base_param + (game.conf.crtr_conf.exp.range_increase_on_exp * base_param * (long)exp_level) / 100;
    return saturate_set_signed(max_param, 16);
}

/**
 * Computes damage of a spell with damage over time.
 * @param spell_damage Base Damage.
 * @param caster_level Caster Level.
 * @param caster_owner Caster Owner.
 */
HitPoints compute_creature_spell_damage_over_time(HitPoints spell_damage, CrtrExpLevel caster_level, PlayerNumber caster_owner)
{
    struct Dungeon* dungeon;
    if (caster_level >= CREATURE_MAX_LEVEL_LIMIT)
    {
        caster_level = CREATURE_MAX_LEVEL_LIMIT-1;
    }
    HitPoints max_damage = spell_damage + (game.conf.crtr_conf.exp.spell_damage_increase_on_exp * spell_damage * caster_level) / 100;
    if (world_uses_endless_rules()) /* endless: the level curve, as creature spells' first blow */
        max_damage = (HitPoints)wls_scaled(spell_damage, caster_level, endless_spell_damage_increase_on_exp);
    // Apply modifier.
    if (!player_is_neutral(caster_owner))
    {
        dungeon = get_dungeon(caster_owner);
        unsigned short modifier = dungeon->modifier.spell_damage;
        max_damage = (max_damage * modifier) / 100;
    }
    return max_damage;
}

/**
 * Computes work value, taking creature level into account.
 * The job value is an efficiency of doing a job by a creature.
 * @param base_param Base value of the parameter.
 * @param efficiency Room efficiency, scaled 0..ROOM_EFFICIENCY_MAX.
 * @param exp_level Creature level.
 */
long compute_creature_work_value(long base_param, long efficiency, CrtrExpLevel exp_level)
{
    if (base_param < -100000)
        base_param = -100000;
    if (base_param > 100000)
        base_param = 100000;
    if (exp_level >= CREATURE_MAX_LEVEL_LIMIT)
        exp_level = CREATURE_MAX_LEVEL_LIMIT-1;
    if (efficiency > 1024)
        efficiency = 1024;
    long max_param = base_param + (game.conf.crtr_conf.exp.job_value_increase_on_exp * base_param * (long)exp_level) / 100;
    if (world_uses_endless_rules()) /* endless: the level curve */
        max_param = (long)wls_scaled(base_param, exp_level, game.conf.crtr_conf.exp.job_value_increase_on_exp);
    return (max_param * efficiency) / ROOM_EFFICIENCY_MAX;
}

long compute_creature_work_value_for_room_role(const struct Thing *creatng, RoomRole rrole, long efficiency)
{
    struct CreatureModelConfig* crconf = creature_stats_get_from_thing(creatng);
    struct CreatureControl* cctrl = creature_control_get_from_thing(creatng);
    long i = 256;
    if ((rrole & RoRoF_Research) != 0)
    {
        i = compute_creature_work_value(crconf->research_value* game.conf.rules[creatng->owner].rooms.research_efficiency, efficiency, cctrl->exp_level);
    }
    if ((rrole & RoRoF_CratesManufctr) != 0)
    {
        i = compute_creature_work_value(crconf->manufacture_value* game.conf.rules[creatng->owner].rooms.work_efficiency, efficiency, cctrl->exp_level);
    }
    if ((rrole & RoRoF_CrTrainExp) != 0)
    {
        // Training speed does not grow with experience - otherwise it would be too fast.
        i = compute_creature_work_value(crconf->training_value* game.conf.rules[creatng->owner].rooms.train_efficiency, efficiency, 0);
    }
    if ((rrole & RoRoF_CrScavenge) != 0)
    {
        i = compute_creature_work_value(crconf->scavenge_value* game.conf.rules[creatng->owner].rooms.scavenge_efficiency, efficiency, cctrl->exp_level);
    }
    return world_pentagram_work(creatng, rrole, process_work_speed_on_work_value(creatng, i)); /* endless: the Pentagram */
}

long compute_controlled_speed_increase(long prev_speed, long speed_limit)
{
    long speed;
    if (speed_limit < 4)
        speed = prev_speed + 1;
    else
        speed = prev_speed + speed_limit/4;
    if (speed < -speed_limit)
        return -speed_limit;
    else
    if (speed > speed_limit)
        return speed_limit;
    return speed;
}

long compute_controlled_speed_decrease(long prev_speed, long speed_limit)
{
    long speed;
    if (speed_limit < 4)
        speed = prev_speed-1;
    else
    speed = prev_speed - speed_limit/4;
    if (speed < -speed_limit)
        return -speed_limit;
    else
    if (speed > speed_limit)
        return speed_limit;
    return speed;
}

HitPoints calculate_correct_creature_max_health(const struct Thing *thing)
{
    struct Dungeon* dungeon;
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    HitPoints max_health = compute_creature_max_health(world_combat_stats(thing).health, cctrl->exp_level);
    // Apply modifier.
    if (!is_neutral_thing(thing))
    {
        dungeon = get_dungeon(thing->owner);
        unsigned short modifier = dungeon->modifier.health;
        // Compute max health using 64-bit arithmetic to ensure precision when multiplied by 'modifier'.
        int64_t compute_max_health = ((int64_t)max_health * (int64_t)modifier) / 100;
        if (compute_max_health >= INT32_MAX)
        {
            compute_max_health = INT32_MAX;
        }
        max_health = compute_max_health;
    }
    max_health = world_pentagram_max_health(thing, max_health); /* endless: the Pentagram */
    max_health = world_champion_max_health(thing, max_health); /* endless: the Keeper's Champion */
    max_health = world_misdeeds_regimen_stat(thing, 4, max_health); /* endless: Regimens */
    return world_keepsake_stat(thing, WksS_Health, max_health); /* endless: Keepsakes */
}

long calculate_correct_creature_strength(const struct Thing *thing)
{
    struct Dungeon* dungeon;
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    long max_param = compute_creature_max_strength(world_combat_stats(thing).strength, cctrl->exp_level);
    // Apply modifier.
    if (!is_neutral_thing(thing))
    {
        dungeon = get_dungeon(thing->owner);
        unsigned short modifier = dungeon->modifier.strength;
        max_param = (max_param * modifier) / 100;
    }
    /* endless: Regimens, Keepsakes */
    return world_keepsake_stat(thing, WksS_Strength, world_misdeeds_regimen_stat(thing, 1, max_param));
}

long calculate_correct_creature_armour(const struct Thing *thing)
{
    struct Dungeon* dungeon;
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    long max_param = compute_creature_max_armour(world_combat_stats(thing).armour, cctrl->exp_level);
    max_param = max_param * world_boss_armour_percent(thing) / 100; /* endless: a World Boss's armour */
    max_param = max_param * world_champion_armour_percent(thing) / 100; /* endless: the Keeper's Champion */
    max_param = max_param * world_sh_bonus(thing,ShStat_Armour) / 100;
    long armour_cap = 204;
    if (creature_under_spell_effect(thing, CSAfF_Armour))
    {
        /* endless worlds: Protect Monster's level (0 otherwise), in one step so small armour keeps it too */
        const int protect = world_power_bonus(thing->owner, WPB_ProtectArmour);
        max_param = (320 * max_param * (100 + protect)) / (256 * 100);
        armour_cap = armour_cap * (100 + protect) / 100;
    }
    // This limit makes armour absorb up to 80% of damage even with the buff.
    if (max_param > armour_cap)
        max_param = armour_cap;
    if (max_param < 0)
        max_param = 0;
    // Apply modifier after the buff.
    if (!is_neutral_thing(thing))
    {
        dungeon = get_dungeon(thing->owner);
        unsigned short modifier = dungeon->modifier.armour;
        max_param = (max_param * modifier) / 100;
    }
    /* Endless: Gems can exceed ordinary Armour's cap, up to WKS_ARMOUR_CAP.
       Existing non-Gem modifiers retain their own limit. */
    max_param = world_keepsake_stat(thing, WksS_Armour, max_param);
    // Value cannot exceed 255 with modifier.
    if (max_param >= 255)
        max_param = 255;
    return max_param;
}

long calculate_correct_creature_defense(const struct Thing *thing)
{
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    long max_param = compute_creature_max_defense(world_combat_stats(thing).defense, cctrl->exp_level);
    max_param = max_param * world_sh_bonus(thing,ShStat_Defence) / 100;
    // TODO: Add a dungeon modifier.
    /* endless: Regimens; Keepsakes; a Champion's aura near (+2% each, 2026-12-12) */
    return world_champion_stat(thing, world_keepsake_stat(thing, WksS_Defence, world_misdeeds_regimen_stat(thing, 2, max_param)), 255);
}

long calculate_correct_creature_dexterity(const struct Thing *thing)
{
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    long max_param = compute_creature_max_dexterity(world_combat_stats(thing).dexterity, cctrl->exp_level);
    max_param = max_param * world_sh_bonus(thing,ShStat_Dexterity) / 100;
    // TODO: Add a dungeon modifier.
    /* endless: Regimens; Keepsakes; a Champion's aura near (+2% each, 2026-12-12) */
    return world_champion_stat(thing, world_keepsake_stat(thing, WksS_Dexterity, world_misdeeds_regimen_stat(thing, 3, max_param)), 255);
}

long calculate_correct_creature_maxspeed(const struct Thing *thing)
{
    struct Dungeon* dungeon;
    long speed = world_combat_stats(thing).base_speed;
    if ((creature_affected_by_slap(thing)) || (creature_under_spell_effect(thing, CSAfF_Timebomb)))
        speed *= 2;
    if (creature_under_spell_effect(thing, CSAfF_Speed))
    {
        speed *= 2;
        speed = speed * (100 + world_power_bonus(thing->owner, WPB_SpeedEffect)) / 100; /* endless: its level */
    }
    if (creature_under_spell_effect(thing, CSAfF_Slow))
        speed /= 2;
    // Apply modifier.
    if (!is_neutral_thing(thing))
    {
        dungeon = get_dungeon(thing->owner);
        unsigned short modifier = dungeon->modifier.speed;
        speed = (speed * modifier) / 100;
        if (dungeon->tortured_creatures[thing->model] > 0)
            speed = 5 * speed / 4;
        if (player_uses_power_obey(thing->owner))
            speed = 5 * speed / 4;
    }
    speed = world_pentagram_speed(thing, speed); /* endless: the Pentagram */
    speed = world_champion_speed(thing, speed); /* endless: the Keeper's Champion */
    return world_misdeeds_speed(thing, speed); /* endless: the vices */
}

long calculate_correct_creature_loyalty(const struct Thing *thing)
{
    struct Dungeon* dungeon;
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    struct CreatureModelConfig* crconf = creature_stats_get_from_thing(thing);
    long max_param = compute_creature_max_loyalty(crconf->scavenge_require, cctrl->exp_level);
    // Apply modifier.
    if (!is_neutral_thing(thing))
    {
        dungeon = get_dungeon(thing->owner);
        unsigned short modifier = dungeon->modifier.loyalty;
        max_param = (max_param * modifier) / 100;
    }
    return max_param;
}

GoldAmount calculate_correct_creature_pay_base(const struct Thing *thing)
{
    struct Dungeon* dungeon;
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    struct CreatureModelConfig* crconf = creature_stats_get_from_thing(thing);
    GoldAmount pay = compute_creature_max_pay(crconf->pay, cctrl->exp_level);
    // Apply modifier.
    if (!is_neutral_thing(thing))
    {
        dungeon = get_dungeon(thing->owner);
        unsigned short modifier = dungeon->modifier.pay;
        pay = (pay * modifier) / 100;
        // If torturing creature of that model, change the salary with a percentage set in rules.cfg.
        if (dungeon->tortured_creatures[thing->model] > 0)
            pay = (pay * game.conf.rules[dungeon->owner].gameplay.torture_payday) / 100;
        pay = pay * (100 - world_room_bonus(thing->owner, WRB_TreasuryPay)) / 100; /* endless: the Treasury's level */
        pay = world_pentagram_pay(thing, pay); /* endless: the Pentagram */
    }
    return pay;
}

GoldAmount calculate_correct_creature_pay(const struct Thing *thing)
{
    const GoldAmount wage = world_misdeeds_pay(thing, calculate_correct_creature_pay_base(thing));
    return (undead_player_creature(thing) ? 2 * wage : wage) * (world_keepsake_curse(thing,WksC_Greed) ? 4 : 1); /* endless: Contracts */
}

GoldAmount calculate_correct_creature_training_cost(const struct Thing *thing)
{
    struct Dungeon* dungeon;
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    struct CreatureModelConfig* crconf = creature_stats_get_from_thing(thing);
    GoldAmount training_cost = compute_creature_max_training_cost(crconf->training_cost, cctrl->exp_level);
    // Apply modifier.
    if (!is_neutral_thing(thing))
    {
        dungeon = get_dungeon(thing->owner);
        unsigned short modifier = dungeon->modifier.training_cost;
        training_cost = (training_cost * modifier) / 100;
        // If torturing creature of that model, change the training cost with a percentage set in rules.cfg.
        if (dungeon->tortured_creatures[thing->model] > 0)
            training_cost = (training_cost * game.conf.rules[dungeon->owner].gameplay.torture_training_cost) / 100;
    }
    return world_pentagram_training_cost(thing, training_cost); /* endless: the Pentagram */
}

GoldAmount calculate_correct_creature_scavenging_cost(const struct Thing *thing)
{
    struct Dungeon* dungeon;
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    struct CreatureModelConfig* crconf = creature_stats_get_from_thing(thing);
    GoldAmount scavenger_cost = compute_creature_max_scavenging_cost(crconf->scavenger_cost, cctrl->exp_level);
    // Apply modifier.
    if (!is_neutral_thing(thing))
    {
        dungeon = get_dungeon(thing->owner);
        unsigned short modifier = dungeon->modifier.scavenging_cost;
        scavenger_cost = (scavenger_cost * modifier) / 100;
        // If torturing creature of that model, change the scavenging cost with a percentage set in rules.cfg.
        if (dungeon->tortured_creatures[thing->model] > 0)
            scavenger_cost = (scavenger_cost * game.conf.rules[dungeon->owner].gameplay.torture_scavenging_cost) / 100;
    }
    return scavenger_cost;
}

long calculate_correct_creature_scavenge_required(const struct Thing *thing, PlayerNumber callplyr_idx)
{
    struct Dungeon* dungeon = get_dungeon(callplyr_idx);
    long scavngpts = (dungeon->creatures_scavenged[thing->model] + 1) * calculate_correct_creature_loyalty(thing);
    return scavngpts;
}

/* Computes parameter (luck, armour) of a creature on given level. Applies for situations where the level doesn't really matters. */
long compute_creature_max_unaffected(long base_param, CrtrExpLevel exp_level)
{
    if (base_param <= 0)
        return 0;
    if (base_param > 10000)
        base_param = 10000;
    // TODO: Need to remove this and make new function 'compute_creature_max_luck' along with 'calculate_correct_creature_luck' for a luck dungeon modifier.
    return saturate_set_unsigned(base_param, 8);
}

/** Computes percentage of given value.
 * @param base_val Value to compute percentage of.
 * @param npercent Percentage; 0..100%, but may be higher too.
 * @return Gives npercent of base_val, with proper rounding.
 */
long compute_value_percentage(long base_val, short npercent)
{
    if (base_val > 0)
    {
        if (base_val > INT32_MAX/(abs(npercent)+1))
            base_val = INT32_MAX/(abs(npercent)+1);
    } else
    if (base_val < 0)
    {
        if (base_val < INT32_MIN/(abs(npercent)+1))
            base_val = INT32_MIN/(abs(npercent)+1);
    }
    return (base_val*(long)npercent+49)/100;
}

/**
 * Re-computes max health of a creature and changes it current health to max.
 * @param thing
 * @return
 */
TbBool update_creature_health_to_max(struct Thing * creatng)
{
    struct CreatureControl* cctrl = creature_control_get_from_thing(creatng);
    cctrl->max_health = calculate_correct_creature_max_health(creatng);
    creatng->health = cctrl->max_health;
    return true;
}

HitPoints get_thing_max_health(const struct Thing *thing)
{
    switch (thing->class_id)
    {
    case TCls_Creature:
        struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
        return cctrl->max_health;
    case TCls_Object:
        struct ObjectConfigStats* objst = get_object_model_stats(thing->model);
        return thing_is_dungeon_heart(thing) ? world_pentagram_heart_max(thing, objst->health) : objst->health; /* endless: the Pentagram */
    case TCls_Door:
        struct DoorConfigStats* doorst = get_door_model_stats(thing->model);
        /* endless: the Workshop's door levels, then the Pentagram (Bolted Doors) */
        return world_pentagram_door_max(thing, world_door_level_health(thing->owner, thing->model, doorst->health));
    case TCls_Shot:
        struct ShotConfigStats* shotst = get_shot_model_stats(thing->model);
        return shotst->health;
    case TCls_Trap:
        struct TrapConfigStats* trapst = get_trap_model_stats(thing->model);
        return trapst->health;
    case TCls_EffectElem:
    case TCls_EffectGen:
    default:
        ERRORLOG("class %s not supported in get_thing_max_health()", thing_class_code_name(thing->class_id) );
        return 0;
    }
}

/**
 * Re-computes new max health of a creature and updates the health value to stay relative to the old max.
 * @param thing
 * @return
 */
TbBool update_relative_creature_health(struct Thing* creatng)
{
    HitPoints health_permil = get_creature_health_permil(creatng);
    struct CreatureControl* cctrl = creature_control_get_from_thing(creatng);
    cctrl->max_health = calculate_correct_creature_max_health(creatng);
    // Compute max health using 64-bit arithmetic to ensure precision when multiplied by 'health_permil'.
    int64_t health_scaled = (int64_t)cctrl->max_health * (int64_t)health_permil / 1000;
    creatng->health = health_scaled;
    return true;
}

TbBool set_creature_health_to_max_with_heal_effect(struct Thing* thing)
{ // Hardcoded function for 'SpcKind_HealAll'. TODO: Refactor when specials are made more configurable.
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    if (cctrl->max_health > thing->health) // 'SpcKind_HealAll' bypasses immunity.
    {
        cctrl->spell_aura = -TngEffElm_Heal;
        cctrl->spell_aura_duration = 50;
        thing->health = cctrl->max_health;
    }
    return true;
}

TbBool apply_health_to_thing(struct Thing *thing, HitPoints amount)
{
    if (amount>0 && world_sh_bonus(thing,ShStat_Healing)>100)
        amount+=amount/4;
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    HitPoints new_health = thing->health;
    amount = world_pentagram_heal(thing, amount); /* endless: the Pentagram (Second Wind) */
    if ((cctrl->max_health != new_health) && (amount > 0))
    {
        new_health += amount;
        if (new_health >= cctrl->max_health)
            new_health = cctrl->max_health;
        thing->health = new_health;
        return true;
    }
    return false;
}

void apply_health_to_thing_and_display_health(struct Thing *thing, HitPoints amount)
{
    if (apply_health_to_thing(thing, amount)) {
        thing->creature.health_bar_turns = 8;
    }
}

/**
 * Applies given amount of damage to a creature, with armour based modifier.
 * @param thing The thing which is going to be modified.
 * @param dmg Amount of damage.
 * @return Amount of damage really inflicted.
 * @see apply_damage_to_thing() should be called instead of this function.
 */
static HitPoints apply_damage_to_creature(struct Thing *thing, HitPoints dmg, TbBool acid)
{
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    if ((cctrl->creature_control_flags & CCFlg_PreventDamage) != 0) {
        return 0;
    }
    // Endless Keeper: only a successful hit reaches here, after truce, dodge and invulnerability.
    // Shift out the outermost image. The last hit also clears the active spell bit.
    if ((cctrl->spell_flags & CSAfF_MirrorImage) && !netstate_is_client()) /* mp: server */
    {
        const uint32_t images = MIRROR_IMAGE_BITS(cctrl->spell_flags);
        cctrl->spell_flags = (cctrl->spell_flags & ~MIRROR_IMAGES_MASK) | ((images >> 1) * CSAfF_MirrorImage);
        return 0;
    }
    // Get correct armour value.
    long carmor = acid ? 0 : calculate_correct_creature_armour(thing);
    // Now compute damage.
    HitPoints cdamage = (dmg * (256 - carmor)) / 256;
    if (cdamage <= 0)
      cdamage = 1;
    // False life absorbs the final loss, after armour and other defences.
    if (cctrl->false_life && (GameTurnDelta)(cctrl->death_aura_until - get_gameturn()) > 0)
    {
        const int spent = min(cdamage,cctrl->false_life);
        cctrl->false_life -= spent;
        cdamage -= spent;
        if (!cdamage) return 0;
    }
    cdamage = world_keepsake_absorb(thing,cdamage);
    if (!cdamage) return 0;
    thing->health -= cdamage;
    thing->last_turn_damaged = get_gameturn() + 1;
    // Red palette if the possessed creature is hit very strong.
    if (user_controls_thing(ANY_USER, thing, UCT_Selected))
    {
        HitPoints max_health = cctrl->max_health;
        if (max_health < 1)
            max_health = 1;
        long i = (10 * cdamage) / max_health;
        if (i > 10) {
            i = 10;
        } else
        if (i <= 0) {
            i = 1;
        }
        /* the red flash and the pad's rumble, for the user who has it (local_ui.c; a co-op partner's screen stays) */
        user_ui_pain(get_user_controlling_thing(thing, UCT_Selected), i);
    }
    return cdamage;
}

static HitPoints apply_damage_to_object(struct Thing *thing, HitPoints dmg)
{
    HitPoints cdamage = dmg;
    thing->health -= cdamage;
    thing->last_turn_damaged = get_gameturn() + 1;
    return cdamage;
}

static HitPoints apply_damage_to_door(struct Thing *thing, HitPoints dmg)
{
    HitPoints cdamage = dmg;
    thing->health -= cdamage;
    return cdamage;
}

HitPoints reduce_damage_for_midas(PlayerNumber owner, HitPoints damage, short multiplier)
{
    if (multiplier == 0)
        return 0;
    HitPoints cost = (damage + multiplier - 1) / multiplier; // This ensures we round up the division.
    GoldAmount received = take_money_from_dungeon(owner, cost, 0); // Take gold from the player.
    return (received * multiplier);
}

HitPoints calculate_shot_real_damage_to_door(const struct Thing *doortng, const struct Thing *shotng)
{
    HitPoints dmg;
    const struct ShotConfigStats* shotst = get_shot_model_stats(shotng->model);
    const struct DoorConfigStats* doorst = get_door_model_stats(doortng->model);
    if (flag_is_set(doorst->model_flags, DoMF_ResistNonMagic) && (!shotst->is_magical))
    {
        dmg = shotng->shot.damage / 8;
        if (dmg < 1)
        {
            dmg = 1;
        }
    }
    else
    {
        dmg = shotng->shot.damage;
    }
    if (flag_is_set(doorst->model_flags, DoMF_Midas))
    {
        HitPoints absorbed = reduce_damage_for_midas(doortng->owner, dmg, doorst->health);
        dmg -= absorbed;
        // Generate effects for the gold taken.
        for (int i = absorbed; i > 0; i -= 32)
        {
            create_effect(&shotng->mappos, TngEff_CoinFountain, doortng->owner);
        }
    }
    return dmg;
}

HitPoints collide_door_and_boulder(struct Thing* doortng, struct Thing* boulder)
{
    const struct DoorConfigStats* doorst = get_door_model_stats(doortng->model);
    TbBool is_magic = flag_is_set(doorst->model_flags, DoMF_ResistNonMagic);
    TbBool is_midas = flag_is_set(doorst->model_flags, DoMF_Midas);

    if (doortng->flags & TAF_ShSealed) return 0;
    if (undead_sealed(doortng))
    {
        boulder->health = 0;
        return doortng->health;
    }
    HitPoints boulder_damage = boulder->health;
    HitPoints door_health = doortng->health;
    HitPoints boulder_health = boulder->health;
    HitPoints absorbed = 0;

    if (is_magic)
    {
        boulder_damage /= 8;
        if (boulder_damage < 1)
            boulder_damage = 1;
    }

    if (is_midas)
    {
        absorbed = reduce_damage_for_midas(doortng->owner, max(door_health, boulder_damage), doorst->health);
    }

    // Generate effects for the gold taken.
    for (int i = absorbed; i > 0; i -= 32)
    {
        create_effect(&doortng->mappos, TngEff_CoinFountain, doortng->owner);
    }
    //Door health is reduced by the damage done by the boulder, what is not absorbed by midas. But never more than it has health.
    door_health -= min((boulder_damage - absorbed), door_health);

    if (is_magic)
    {
        absorbed *= 8;
    }
    boulder_health -= ((doortng->health - door_health)*(1+(is_magic*7)) + absorbed);

    doortng->health = door_health;
    boulder->health = boulder_health;
    if (door_health > 0 && boulder_health > 0)
    {
        ERRORLOG("%s (health %d) and %s (health %d) both survived a collision. Only one should have health remaining.", thing_model_name(doortng), doortng->health, thing_model_name(boulder), boulder->health);
    }
    return doortng->health;
}

enum DamageSource { DamageOrdinary, DamageSpell, DamageAcid, DamageFixedSpell };

/**
 * Applies given damage points to a thing.
 * In case of targeting creature, uses its defense values to compute the actual damage.
 * Can be used only to make damage - never to heal creature.
 * @param thing
 * @param dmg
 * @param inflicting_plyr_idx
 * @return Amount of damage really inflicted.
 */
static HitPoints damage_thing(struct Thing *thing, HitPoints dmg, PlayerNumber dealing_plyr_idx, enum DamageSource source)
{
    // We're here to damage, not to heal.
    SYNCDBG(19, "Dealing %d damage to %s by player %d", (int)dmg, thing_model_name(thing), (int)dealing_plyr_idx);
    if (dmg <= 0)
        return 0;
    // If it's already dead, then don't interfere.
    if (thing->health < 0)
        return 0;
    if (world_setpiece_play_protected(thing)) return 0;
    if (shadow_hidden(thing)) return 0;
    if (undead_sealed(thing) || undead_heart_guarded(thing) || bloody_pool_protects(thing) ||
        (undead_eye(thing) && thing->health <= 0))
        return 0;
    if ((thing->flags&TAF_Vault) && !undead_eye(thing)) return 0;
    if (thing->flags & (TAF_ShSealed|TAF_Perched)) return 0;
    if (thing->flags & TAF_ShObjective) return world_sh_damage(thing,dmg);
    if (source==DamageSpell && thing->class_id==TCls_Creature)
        dmg=(HitPoints)((int64_t)dmg*world_sh_bonus(thing,ShStat_Magic)/100);
    /* Unclassified damage (including slap, cleave and terrain) cannot
     * affect a cube. Reject it before hit callbacks and damage reports. */
    if (source != DamageSpell && source != DamageFixedSpell && is_gelatinous_cube(thing))
        return 0;
    if (world_truce_no_harm(thing, dmg, dealing_plyr_idx))
        return 0; /* endless: friendly fire off protects allied Hearts and allied or truced creatures */
    if (world_dormant(thing->owner) || world_boss_thing_paused(thing))
        return 0; /* endless: what stands round a dungeon whose keeper is at a World Boss fight is paused, unharmed */
    world_boss_note_harm(thing, dmg, dealing_plyr_idx); /* endless: test KFX_WORLD_BOSSHITS: a World Boss's harm, logged */
    lua_on_apply_damage_to_thing(thing, dmg, dealing_plyr_idx);

    HitPoints cdamage;
    switch (thing->class_id)
    {
    case TCls_Creature:
        cdamage = apply_damage_to_creature(thing, dmg, source == DamageAcid || source == DamageFixedSpell);
        /* A cube dies at exactly zero. The engine reserves negative HP for death. */
        if (cdamage > 0 && thing->health == 0 && is_gelatinous_cube(thing))
            thing->health = -1;
        world_misdeeds_on_damage(thing, cdamage, dealing_plyr_idx); /* endless: Misdeeds */
        world_boss_on_damage(thing, cdamage, dealing_plyr_idx); /* endless: the World Boss's Battle Report */
        if (cdamage > 0 && thing->owner==PLAYER_GOOD && world_lion_stage(thing) && world_lion_damage(thing))
            break;
        if (thing->health <= 0 && world_boss_escape(thing))
            break;
        if (thing->health < 0)
        {
            struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
            if ((cctrl->fighting_player_idx == -1) && (dealing_plyr_idx != -1))
            {
                cctrl->fighting_player_idx = dealing_plyr_idx;
            }
        }
        break;
    case TCls_Trap:
    case TCls_Object:
        cdamage = apply_damage_to_object(thing, dmg);
        if (undead_eye(thing))
            undead_hit(thing);
        break;
    case TCls_Door:
        cdamage = apply_damage_to_door(thing, dmg);
        break;
    default:
        cdamage = 0;
        break;
    }
    return cdamage;
}

HitPoints apply_damage_to_thing(struct Thing *thing, HitPoints dmg, PlayerNumber dealing_plyr_idx)
{
    return damage_thing(thing, dmg, dealing_plyr_idx, DamageOrdinary);
}

HitPoints apply_spell_damage_and_display_health(struct Thing *thing, HitPoints dmg, PlayerNumber owner)
{
    const HitPoints dealt = damage_thing(thing, dmg, owner, DamageSpell);
    if (dealt > 0)
        thing->creature.health_bar_turns = 8;
    return dealt;
}

/* Boulder Throw and Shatter deal fixed spell hits, independent of armour and spell bonuses. */
HitPoints apply_fixed_spell_damage(struct Thing *thing, HitPoints dmg, PlayerNumber owner)
{
    return damage_thing(thing,dmg,owner,DamageFixedSpell);
}

/* Internal acid bypasses armour, keeping immunities, truces and damage reporting. */
HitPoints apply_acid_damage(struct Thing *thing, HitPoints dmg, PlayerNumber dealing_plyr_idx)
{
    return damage_thing(thing, dmg, dealing_plyr_idx, DamageAcid);
}

HitPoints apply_unarmoured_damage_to_creature(struct Thing *thing, HitPoints dmg, PlayerNumber dealing_plyr_idx)
{
    return damage_thing(thing, dmg, dealing_plyr_idx, DamageAcid);
}

long calculate_damage_did_to_slab_with_single_hit(const struct Thing *diggertng, const struct SlabMap *slb)
{
    long dig_damage;
    if (slabmap_owner(slb) == diggertng->owner)
        dig_damage = game.conf.rules[diggertng->owner].workers.default_imp_dig_own_damage;
    else
        dig_damage = game.conf.rules[diggertng->owner].workers.default_imp_dig_damage;
    return world_misdeeds_dig_damage(diggertng, dig_damage); /* endless: a possessed Imp */
}

GoldAmount calculate_gold_digged_out_of_slab_with_single_hit(long damage_did_to_slab, const struct SlabMap *slb)
{
    struct SlabConfigStats *slabst = get_slab_stats(slb);
    GoldAmount gold_per_block = slabst->gold_held;
    GoldAmount gold = (damage_did_to_slab * gold_per_block) / game.block_health[slabst->block_health_index];
    if (slb->health == 0)
    // If the last hit deals the damage exactly, just drop a pile and the remainder.
    {
        gold += (gold_per_block % gold);
    }
    else if (slb->health < 0)
    // If the damage dealt is more than the remaining health, then health is not divisible by damage,
    // so this should return whatever is left, as this is less than the gold given for a full hit.
    {
        gold = gold_per_block - (game.block_health[slabst->block_health_index] / damage_did_to_slab) * gold;
    // Subtract all of the "full hits" and return what's left.
    }
    if (gold < 1)
    {
        return 1;
    }
    return gold;
}

long compute_creature_weight(const struct Thing* creatng)
{
    struct CreatureControl* cctrl = creature_control_get_from_thing(creatng);
    if (!creature_control_invalid(cctrl))
    {
        struct CreatureModelConfig* crconf = creature_stats_get_from_thing(creatng);
        long eye_height = get_creature_eye_height(creatng);
        long weight = eye_height >> 2;
        weight += (crconf->hunger_fill + crconf->lair_size + 1) * cctrl->exp_level;
        if (creature_is_immune_to_spell_effect(creatng, CSAfF_Wind))
        {
            weight = weight * 3 / 2;
        }
        if ((get_creature_model_flags(creatng) & CMF_Trembling) != 0)
        {
            weight = weight * 3 / 2;
        }
        if ((get_creature_model_flags(creatng) & CMF_IsDiptera) != 0)
        {
            weight = weight / 2;
        }
        if (crconf->can_go_locked_doors == true)
        {
            weight = weight / 10;
        }
        return weight;
    }
    return 0;
}

const char *creature_statistic_text(const struct Thing *creatng, CreatureLiveStatId clstat_id)
{
    const char *text;
    struct CreatureControl* cctrl = creature_control_get_from_thing(creatng);
    long i;
    static char loc_text[16];
    switch (clstat_id)
    {
    case CrLStat_FirstName:
        text = creature_own_name(creatng);
        break;
    case CrLStat_BloodType:
        i = cctrl->blood_type;
        text = blood_types[i%BLOOD_TYPES_COUNT];
        break;
    case CrLStat_ExpLevel:
        i = cctrl->exp_level + 1;
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_Health:
        i = creatng->health;
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_MaxHealth:
        i = calculate_correct_creature_max_health(creatng);
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_Strength:
        i = calculate_correct_creature_strength(creatng);
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_Armour:
        i = calculate_correct_creature_armour(creatng);
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_Defence:
        i = calculate_correct_creature_defense(creatng);
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_Dexterity:
        i = calculate_correct_creature_dexterity(creatng);
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_Luck:
        i = compute_creature_max_luck(world_combat_stats(creatng).luck, cctrl->exp_level);
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_Speed:
        i = calculate_correct_creature_maxspeed(creatng);
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_Loyalty:
        i = calculate_correct_creature_loyalty(creatng);
        snprintf(loc_text, sizeof(loc_text), "%ld", i/256);
        text = loc_text;
        break;
    case CrLStat_AgeTime:
        i = (get_gameturn()-creatng->creation_turn) / 1200; // + cctrl->joining_age;
        if (i >= 999)
          i = 999;
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_Kills:
        i = cctrl->kills_num;
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_GoldHeld:
        i = creatng->creature.gold_carried;
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_GoldWage:
        i = calculate_correct_creature_pay(creatng);
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_Score:
        i = compute_creature_kind_score(creatng->model, cctrl->exp_level);
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_ResearchSkill:
        i = compute_creature_work_value_for_room_role(creatng, RoRoF_Research, ROOM_EFFICIENCY_MAX);
        snprintf(loc_text, sizeof(loc_text), "%ld", i/256);
        text = loc_text;
        break;
    case CrLStat_ManufactureSkill:
        i = compute_creature_work_value_for_room_role(creatng, RoRoF_CratesManufctr, ROOM_EFFICIENCY_MAX);
        snprintf(loc_text, sizeof(loc_text), "%ld", i/256);
        text = loc_text;
        break;
    case CrLStat_TrainingSkill:
        i = compute_creature_work_value_for_room_role(creatng, RoRoF_CrTrainExp, ROOM_EFFICIENCY_MAX);
        snprintf(loc_text, sizeof(loc_text), "%ld", i/256);
        text = loc_text;
        break;
    case CrLStat_ScavengeSkill:
        i = compute_creature_work_value_for_room_role(creatng, RoRoF_CrScavenge, ROOM_EFFICIENCY_MAX);
        snprintf(loc_text, sizeof(loc_text), "%ld", i/256);
        text = loc_text;
        break;
    case CrLStat_TrainingCost:
        i = calculate_correct_creature_training_cost(creatng);
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_ScavengeCost:
        i = calculate_correct_creature_scavenging_cost(creatng);
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_Weight:
        i = compute_creature_weight(creatng);
        snprintf(loc_text, sizeof(loc_text), "%ld", i);
        text = loc_text;
        break;
    case CrLStat_BestDamage:
        // TODO: (???) compute damage of best attack.
        text = "";
        break;
    default:
        ERRORLOG("Invalid statistic %d", (int)clstat_id);
        text = "";
        break;
    }
    return text;
}

/******************************************************************************/
#ifdef __cplusplus
}
#endif
