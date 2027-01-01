/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file thing_shots.c
 *     Shots support functions.
 * @par Purpose:
 *     Functions to support shot things.
 * @par Comment:
 *     None.
 * @author   Tomasz Lis
 * @date     17 Jun 2010 - 07 Jul 2010
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "config_magic.h"
#include "thing_shots.h"

#include "globals.h"
#include "engine_camera.h"
#include "player_data.h"
#include "creature_shadow.h"
#include "creature_instances.h"
#include "world_boss.h"
#include "world_ice.h"
#include "bflib_basics.h"
#include "bflib_math.h"
#include "bflib_planar.h"
#include "bflib_sound.h"
#include "config_sounds.h"
#include "bflib_inputctrl.h"
#include "bflib_joyst.h"
#include "creature_states.h"
#include "creature_states_combt.h"
#include "creature_states_mood.h"
#include "thing_data.h"
#include "thing_factory.h"
#include "thing_effects.h"
#include "thing_physics.h"
#include "thing_navigate.h"
#include "thing_objects.h"
#include "front_simple.h"
#include "thing_stats.h"
#include "creature_cube.h"
#include "map_blocks.h"
#include "magic_powers.h"
#include "room_garden.h"
#include "config_creature.h"
#include "config_terrain.h"
#include "power_process.h"
#include "lua_cfg_funcs.h"
#include "lua_triggers.h"
#include "gui_topmsg.h"
#include "gui_soundmsgs.h"
#include "creature_states.h"
#include "creature_groups.h"
#include "game_legacy.h"
#include "engine_lenses.h"
#include "room_util.h"
#include "player_instances.h"
#include "local_camera.h"

#include "keeperfx.hpp"
#include "world_truce.h"
#include "world_progress.h"
#include "world_stream.h"
#include "world_misdeeds.h"
#include "world_sword.h"
#include "world_pentagram_hooks.h"
#include "world_game_rules.h"
#include "world_champion.h"
#include "world_keepsake.h"
#include "world_intimidate.h"
#include "world_outpost.h"
#include "world_vault.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
/******************************************************************************/
TbBool thing_is_shot(const struct Thing *thing)
{
    if (thing_is_invalid(thing))
        return false;
    if (thing->class_id != TCls_Shot)
        return false;
    return true;
}

TbBool shot_is_slappable_by_player(const struct Thing *thing, PlayerNumber plyr_idx)
{
    if (thing->owner == plyr_idx)
    {
        // Normally, thing models 15 and 20 are slappable. But this is up to config file.
        struct ShotConfigStats* shotst = get_shot_model_stats(thing->model);
        return ((shotst->model_flags & ShMF_Slappable) != 0);
    }
    return false;
}

TbBool shot_model_is_navigable(long tngmodel)
{
    // Normally, only shot model 6 is navigable
    struct ShotConfigStats* shotst = get_shot_model_stats(tngmodel);
    return ((shotst->model_flags & ShMF_Navigable) != 0);
}

TbBool shot_is_boulder(const struct Thing *shotng)
{
    struct ShotConfigStats* shotst = get_shot_model_stats(shotng->model);
    return ((shotst->model_flags & ShMF_Boulder) != 0);
}

TbBool detonate_shot(struct Thing *shotng, TbBool destroy)
{
    struct ShotConfigStats* shotst = get_shot_model_stats(shotng->model);
    SYNCDBG(8,"Starting for %s index %d owner %d",thing_model_name(shotng),(int)shotng->index,(int)shotng->owner);
    struct Thing* castng = get_parent_thing(shotng);
    TRACE_THING(castng);
    KeepPwrLevel power_level;
    long damage;
    // If the shot has area_range, then make area damage
    if (shotst->area_range != 0) {
        unsigned char luck = 0;
        CrtrExpLevel exp_level = 0;
        if (thing_is_creature(castng))
        {
            //TODO SPELLS Spell level should be taken from within the shot, not from caster creature
            // Caster may have leveled up, or even may be already dead
            // But currently shot do not store its level, so we don't really have a choice
            struct CreatureControl* cctrl = creature_control_get_from_thing(castng);
            luck = world_combat_stats(castng).luck;
            exp_level = cctrl->exp_level;
        }
        long dist = compute_creature_attack_range(shotst->area_range * COORD_PER_STL, luck, exp_level);
        if (thing_exists(castng) && (castng->class_id == TCls_Trap)) /* endless: a trap's level may widen its blast */
            dist = dist * (100 + world_trap_bonus(castng->owner, castng->model, WTB_AreaPercent)) / 100;
        if (flag_is_set(shotst->model_flags, ShMF_StrengthBased))
        {
            if (shotst->area_damage == 0)
            {
                damage = shotng->shot.damage;
            }
            else
            {
                damage = (shotst->area_damage * shotng->shot.damage) / 100;
            }
        }
        else
        {
            damage = compute_creature_attack_spell_damage(shotst->area_damage, luck, exp_level, shotng->owner);
            damage = damage * world_boss_damage_percent(castng) / 100 * world_sh_bonus(castng,ShStat_Ranged) / 100;
            if (shotng->flags & TAF_CreatureSpell)
                damage = world_keeper_spell_damage(shotng->owner, damage);
        }
        if (thing_exists(castng) && (castng->class_id == TCls_Trap)) /* endless: a trap's level adds to its blast (2026-12-01) */
            damage = damage * (100 + world_trap_bonus(castng->owner, castng->model, WTB_DamagePercent)) / 100;
        if ((shotng->model == ShM_WordOfPower) && thing_exists(castng) && world_boss_takes_all(castng))
            damage = 0; /* endless: a World Boss's Word of Power throws back and harms nobody (the user, 2026-11-29 and
                           2026-12-13): its spell's own blast still harmed (402 at level 22) - the push stays */
        /* Creature Meteor keeps its direct hit. Avoid a level-100 explosion
           spanning 41 subtiles in every direction, including its knockback. */
        if ((shotng->flags & TAF_CreatureSpell) && shotng->model == ShM_Firebomb)
        {
            dist = min(dist, 6 * COORD_PER_STL);
            if (damage > 0)
                damage = max(1L, damage * 60 / 100);
        }
        HitTargetFlags hit_targets = hit_type_to_hit_targets(shotst->area_hit_type);
        explosion_affecting_area(shotng, &shotng->mappos, dist, damage, shotst->area_blow, hit_targets);
    }
    create_used_effect_or_element(&shotng->mappos, shotst->explode.effect1_model, shotng->owner, shotng->index);
    create_used_effect_or_element(&shotng->mappos, shotst->explode.effect2_model, shotng->owner, shotng->index);
    if (shotst->explode.around_effect1_model != 0)
    {
        create_effect_around_thing(shotng, shotst->explode.around_effect1_model);
    }
    if (shotst->explode.around_effect2_model != 0)
    {
        create_effect_around_thing(shotng, shotst->explode.around_effect2_model);
    }
    //TODO CONFIG shot model dependency, make config option instead
    switch (shotng->model)
    {
    case ShM_Lightning:
    case ShM_GodLightning:
    case ShM_GodLightBall:
        /* (this machine's palette put back: local_ui.c) */
        break;
    case ShM_TrapTNT:
        power_level = shotng->shot.damage;
        if (power_level > SPELL_MAX_LEVEL)
        {
            power_level = SPELL_MAX_LEVEL;
        }
        magic_use_power_direct(shotng->owner, PwrK_DESTRWALLS, power_level, shotng->mappos.x.stl.num, shotng->mappos.y.stl.num,INVALID_THING, PwMod_CastForFree);
        break;
    default:
        break;
    }
    if (destroy)
    {
        delete_thing_structure(shotng, 0);
    }
    return true;
}

TbBool give_gold_to_creature_or_drop_on_map_when_digging(struct Thing *creatng, MapSubtlCoord stl_x, MapSubtlCoord stl_y, long damage)
{
    struct CreatureModelConfig* crconf = creature_stats_get_from_thing(creatng);
    struct Dungeon* dungeon = get_dungeon(creatng->owner);
    struct SlabMap* slb = get_slabmap_for_subtile(stl_x, stl_y);
    long gold = calculate_gold_digged_out_of_slab_with_single_hit(damage, slb);
    gold = world_rules_gold(creatng->owner, gold); /* endless: the world's Game Rules' Gold gains */
    creatng->creature.gold_carried += gold;
    if (!dungeon_invalid(dungeon)) {
        dungeon->lvstats.gold_mined += gold;
    }
    world_imp_mined_gold_swing(creatng); /* endless worlds: a possessed imp learns from mining too (its dig is a shot) */
    if (crconf->gold_hold <= creatng->creature.gold_carried)
    {
        struct Thing* gldtng = drop_gold_pile(creatng->creature.gold_carried, &creatng->mappos);
        creatng->creature.gold_carried = 0;
        struct Room* room;
        room = get_room_thing_is_on(creatng);
        if (!room_is_invalid(room))
        {
            if (room_role_matches(room->kind, RoRoF_GoldStorage))
            {
                if (room->owner == creatng->owner)
                {
                    gold_being_dropped_at_treasury(gldtng, room);
                }
            }
        }
    }
    return true;
}

SubtlCodedCoords process_dig_shot_hit_wall(struct Thing *thing, long blocked_flags, HitPoints *health)
{
    MapSubtlCoord stl_x;
    MapSubtlCoord stl_y;
    unsigned short k;
    struct Thing* diggertng = get_parent_thing(thing);
    if (!thing_exists(diggertng))
    {
        ERRORLOG("Digging shot hit wall, but there's no digger creature index %d.",thing->parent_idx);
        return 0;
    }
    TbBool can_dig;
    switch ( blocked_flags )
    {
        case SlbBloF_WalledX:
        {
            k = thing->move_angle_xy & 0xFC00;
            if (k != 0)
            {
              stl_x = thing->mappos.x.stl.num - 1;
              stl_y = thing->mappos.y.stl.num;
            }
            else
            {
              stl_x = thing->mappos.x.stl.num + 1;
              stl_y = thing->mappos.y.stl.num;
            }
            can_dig = true;
            break;
        }
        case SlbBloF_WalledY:
        {
            k = thing->move_angle_xy & 0xFE00;
            if ((k != ANGLE_NORTH) && (k != ANGLE_WEST))
            {
              stl_x = thing->mappos.x.stl.num;
              stl_y = thing->mappos.y.stl.num + 1;
            }
            else
            {
              stl_x = thing->mappos.x.stl.num;
              stl_y = thing->mappos.y.stl.num - 1;
            }
            can_dig = true;
            break;
        }
        case SlbBloF_WalledX|SlbBloF_WalledY:
        case SlbBloF_WalledX|SlbBloF_WalledY|SlbBloF_WalledZ:
        {
            k = (thing->move_angle_xy & DEGREES_315) | DEGREES_45;
            switch(k)
            {
                case ANGLE_NORTHEAST:
                {
                    stl_x = thing->mappos.x.stl.num + 1;
                    stl_y = thing->mappos.y.stl.num - 1;
                    break;
                }
                case ANGLE_SOUTHEAST:
                {
                    stl_x = thing->mappos.x.stl.num + 1;
                    stl_y = thing->mappos.y.stl.num + 1;
                    break;
                }
                case ANGLE_SOUTHWEST:
                {
                    stl_x = thing->mappos.x.stl.num - 1;
                    stl_y = thing->mappos.y.stl.num + 1;
                    break;
                }
                case ANGLE_NORTHWEST:
                {
                    stl_x = thing->mappos.x.stl.num - 1;
                    stl_y = thing->mappos.y.stl.num - 1;
                    break;
                }
                default:
                {
                    ERRORLOG("Tried to dig from subtile (%d, %d) diagonally, but angle was not diagonal: thing move angle was %d, and got a digging angle of %d.", thing->mappos.x.stl.num, thing->mappos.y.stl.num, thing->move_angle_xy, k);
                    stl_x = thing->mappos.x.stl.num;
                    stl_y = thing->mappos.y.stl.num;
                    break;
                }
            }
            can_dig = subtile_is_diggable_at_diagonal_angle(thing, k, stl_x, stl_y);
            break;
        }
        default:
        {
            stl_x = thing->mappos.x.stl.num;
            stl_y = thing->mappos.y.stl.num;
            can_dig = true;
            break;
        }
    }
    SubtlCodedCoords result = get_subtile_number(stl_x, stl_y);
    struct SlabMap* slb = get_slabmap_for_subtile(stl_x, stl_y);
    *health = slb->health;
    // You can only dig your own tiles or non-fortified neutral ground (dirt/gold)
    // If you're not the tile owner, unless the classic bug mode is enabled.
    if (!(game.conf.rules[diggertng->owner].gameplay.classic_bugs_flags & ClscBug_BreakNeutralWalls))
    {
        if (slabmap_owner(slb) != diggertng->owner)
        {
            struct SlabConfigStats* slabst = get_slab_stats(slb);
            // and if it's fortified
            if (slabst->category == SlbAtCtg_FortifiedWall)
            {
                // digging not allowed
                return result;
            }
        }
    }
    else
    {
        if ((slabmap_owner(slb) != game.neutral_player_num) && (slabmap_owner(slb) != diggertng->owner))
        {
            return result;
        }
    }

    struct Map* mapblk = get_map_block_at(stl_x, stl_y);
    if ((mapblk->flags & SlbAtFlg_IsRoom) != 0)
    {
        if (diggertng->creature.gold_carried > 0)
        {
            struct Thing* gldtng;
            struct Room* room;
            room = get_room_xy(stl_x, stl_y);
            if (!room_is_invalid(room))
            {
                if (room_role_matches(room->kind, RoRoF_GoldStorage))
                {
                    if (room->owner == diggertng->owner)
                    {
                        gldtng = drop_gold_pile(diggertng->creature.gold_carried, &diggertng->mappos);
                        diggertng->creature.gold_carried = 0;
                        gold_being_dropped_at_treasury(gldtng, room);
                    }
                }
            }
        }
        // Room pillars cannot be dug
        return result;
    }

    // Doors cannot be dug
    if ((mapblk->flags & SlbAtFlg_IsDoor) != 0)
    {
        return result;
    }
    if ((mapblk->flags & SlbAtFlg_Blocking) == 0)
    {
        return result;
    }
    if (can_dig)
    {
        int damage = thing->shot.damage;
        if ((damage >= slb->health) && !slab_kind_is_indestructible(slb->kind))
        {
            if ((mapblk->flags & SlbAtFlg_Valuable) != 0)
            { // Valuables require counting gold
                if (!slab_kind_is_indestructible(slb->kind))
                {
                    slb->health -= damage; // otherwise, we won't get the final lot of gold
                }
                give_gold_to_creature_or_drop_on_map_when_digging(diggertng, stl_x, stl_y, damage);
                mine_out_block(stl_x, stl_y, diggertng->owner);
                thing_play_sample(diggertng, snd_dig_impact + SOUND_RANDOM(snd_dig_impact_count), NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
            } else
            if ((mapblk->flags & SlbAtFlg_IsDoor) == 0)
            { // All non-gold and non-door slabs are just destroyed
                dig_out_block(stl_x, stl_y, diggertng->owner);
                thing_play_sample(diggertng, snd_dig_impact + SOUND_RANDOM(snd_dig_impact_count), NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
            }
            check_map_explored(diggertng, stl_x, stl_y);
        } else
        {
            if (!slab_kind_is_indestructible(slb->kind))
            {
                slb->health -= damage;
            }
            if ((mapblk->flags & SlbAtFlg_Valuable) != 0)
            {
                give_gold_to_creature_or_drop_on_map_when_digging(diggertng, stl_x, stl_y, damage);
            }
        }
    }
    return result;
}

struct Thing *create_shot_hit_effect(struct Coord3d *effpos, long effowner, EffectOrEffElModel eff_kind, long snd_idx, long snd_range, ThingIndex parent_idx)
{
    struct Thing* efftng = INVALID_THING;
    if (eff_kind != 0) {
        efftng = create_used_effect_or_element(effpos, eff_kind, effowner, parent_idx);
        TRACE_THING(efftng);
    }
    if (snd_idx > 0)
    {
        if (!thing_is_invalid(efftng))
        {
            long i = snd_idx;
            if (snd_range > 1)
                i += SOUND_RANDOM(snd_range);
            thing_play_sample(efftng, i, NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
        }
    }
    return efftng;
}

short lua_process_shot_hit(struct Thing *shotng, struct Thing *target, MapSubtlCoord next_stl_x, MapSubtlCoord next_stl_y, struct ShotConfigStats *shotst)
{
    if (thing_exists(target) && target->health < 0) {
        return 1;
    }
    struct Thing *shooter = get_parent_thing(shotng);
    short lua_ret_val = luafunc_shot_hit_thing_func(shotst->hit_thing_lua_func_idx, shotng, shooter, target, next_stl_x, next_stl_y);
    if (lua_ret_val >= 0)
    {
        bool rebound_hit = thing_is_creature(target) && creature_under_spell_effect(target, CSAfF_Rebound) && !flag_is_set(shotst->model_flags, ShMF_ReboundImmune);
        lua_on_shot_hit(shotng, shooter, target, next_stl_x, next_stl_y, rebound_hit);
    }

    return lua_ret_val;
}

/**
 * Processes hitting a wall by given shot.
 *
 * @param thing The thing to be moved into wall.
 * @param pos Next position of the thing.
 * @return Gives true if the shot hit a wall and was destroyed.
 *     If the shot wasn't detonated, then the function returns false.
 * @note This function may delete the thing given in parameter.
 */
TbBool shot_hit_wall_at(struct Thing *shotng, struct Coord3d *pos)
{
    struct Thing *doortng;
    long i;
    SYNCDBG(8,"Starting for %s index %d",thing_model_name(shotng),(int)shotng->index);

    struct Thing* efftng = INVALID_THING;
    TbBool destroy_shot = 0;
    struct ShotConfigStats* shotst = get_shot_model_stats(shotng->model);
    long blocked_flags = get_thing_blocked_flags_at(shotng, pos);
    TbBool digging = (shotst->model_flags & ShMF_Digging);
    HitPoints old_health = 0;
    EffectOrEffElModel eff_kind;
    short smpl_idx;
    unsigned char range;
    struct SlabMap* slb;
    MapSubtlCoord hit_stl_x, hit_stl_y;
    if (digging)
    {
        SubtlCodedCoords hit_stl_num = process_dig_shot_hit_wall(shotng, blocked_flags, &old_health);
        hit_stl_x = stl_num_decode_x(hit_stl_num);
        hit_stl_y = stl_num_decode_y(hit_stl_num);
    }
    else
    {
        unsigned short angle;
        switch ( blocked_flags )
        {
            case SlbBloF_WalledX:
            {
                angle = shotng->move_angle_xy & 0xFC00;
                if (angle != 0)
                {
                  hit_stl_x = pos->x.stl.num - 1;
                  hit_stl_y = pos->y.stl.num;
                }
                else
                {
                  hit_stl_x = pos->x.stl.num + 1;
                  hit_stl_y = pos->y.stl.num;
                }
                break;
            }
            case SlbBloF_WalledY:
            {
                angle = shotng->move_angle_xy & 0xFE00;
                if ((angle != ANGLE_NORTH) && (angle != ANGLE_WEST))
                {
                  hit_stl_x = pos->x.stl.num;
                  hit_stl_y = pos->y.stl.num + 1;
                }
                else
                {
                  hit_stl_x = pos->x.stl.num;
                  hit_stl_y = pos->y.stl.num - 1;
                }
                break;
            }
            case SlbBloF_WalledX|SlbBloF_WalledY:
            case SlbBloF_WalledX|SlbBloF_WalledY|SlbBloF_WalledZ:
            {
                angle = (shotng->move_angle_xy & DEGREES_315) | DEGREES_45;
                switch(angle)
                {
                    case ANGLE_NORTHEAST:
                    {
                        hit_stl_x = pos->x.stl.num + 1;
                        hit_stl_y = pos->y.stl.num - 1;
                        break;
                    }
                    case ANGLE_SOUTHEAST:
                    {
                        hit_stl_x = pos->x.stl.num + 1;
                        hit_stl_y = pos->y.stl.num + 1;
                        break;
                    }
                    case ANGLE_SOUTHWEST:
                    {
                        hit_stl_x = pos->x.stl.num - 1;
                        hit_stl_y = pos->y.stl.num + 1;
                        break;
                    }
                    case ANGLE_NORTHWEST:
                    {
                        hit_stl_x = pos->x.stl.num - 1;
                        hit_stl_y = pos->y.stl.num - 1;
                        break;
                    }
                    default:
                    {
                        ERRORLOG("Hit from subtile (%u, %u) diagonally, but angle was not diagonal: thing move angle was %d, and got a digging angle of %u.",
                            shotng->mappos.x.stl.num, shotng->mappos.y.stl.num, shotng->move_angle_xy, angle);
                        hit_stl_x = shotng->mappos.x.stl.num;
                        hit_stl_y = shotng->mappos.y.stl.num;
                        break;
                    }
                }
                break;
            }
            default:
            {
                hit_stl_x = shotng->mappos.x.stl.num;
                hit_stl_y = shotng->mappos.y.stl.num;
                break;
            }
        }
    }

    doortng = get_door_for_position(hit_stl_x, hit_stl_y);
    short lua_ret_val = lua_process_shot_hit(shotng, doortng, hit_stl_x, hit_stl_y, shotst);
    if (lua_ret_val < 1)
    {
        return lua_ret_val != 0;
    }
    // If blocked by a higher wall
    if ((blocked_flags & SlbBloF_WalledZ) != 0)
    {
        long cube_id = get_top_cube_at(pos->x.stl.num, pos->y.stl.num, NULL);
        if (!thing_is_invalid(doortng))
        {
            efftng = create_shot_hit_effect(&shotng->mappos, shotng->owner, shotst->hit_door.effect_model, shotst->hit_door.sndsample_idx, shotst->hit_door.sndsample_range, shotng->index);
            if (!shotst->hit_door.withstand)
              destroy_shot = 1;
            i = calculate_shot_real_damage_to_door(doortng, shotng);
            i = world_pentagram_door_damage(doortng, shotng, i); /* endless: the Pentagram */
            apply_damage_to_thing(doortng, i, -1);
            reveal_secret_door_to_player(doortng,shotng->owner);
        } else
        if (cube_is_water(cube_id))
        {
            efftng = create_shot_hit_effect(&shotng->mappos, shotng->owner, shotst->hit_water.effect_model, shotst->hit_water.sndsample_idx, shotst->hit_water.sndsample_range, shotng->index);
            if (!shotst->hit_water.withstand) {
                destroy_shot = 1;
            }
        } else
        if (cube_is_lava(cube_id))
        {
            efftng = create_shot_hit_effect(&shotng->mappos, shotng->owner, shotst->hit_lava.effect_model, shotst->hit_lava.sndsample_idx, shotst->hit_lava.sndsample_range, shotng->index);
            if (!shotst->hit_lava.withstand) {
                destroy_shot = 1;
            }
        } else
        {
            eff_kind = shotst->hit_generic.effect_model;
            smpl_idx = shotst->hit_generic.sndsample_idx;
            range = shotst->hit_generic.sndsample_range;
            if (digging)
            {
                slb = get_slabmap_for_subtile(hit_stl_x, hit_stl_y);
                if ((old_health > slb->health) || (slb->kind == SlbT_GEMS))
                {
                    smpl_idx = shotst->dig.sndsample_idx;
                    range = shotst->dig.sndsample_range;
                    eff_kind = shotst->dig.effect_model;
                }
            }
            efftng = create_shot_hit_effect(&shotng->mappos, shotng->owner, eff_kind, smpl_idx, range, shotng->index);
            if (!shotst->hit_generic.withstand) {
                destroy_shot = 1;
            }
            world_ice_fire_hit(shotng, pos);
        }
    }

    if ( !destroy_shot )
    {
        if ((blocked_flags & (SlbBloF_WalledX|SlbBloF_WalledY)) != 0)
        {
            if (shotng->model == ShM_Lizard)
            {
                if (shotng->shot_lizard.range >= THING_RANDOM(shotng, 90))
                {
                    struct Coord3d target_pos;
                    target_pos.x.val = shotng->shot_lizard.x;
                    target_pos.y.val = shotng->shot_lizard.posint * game.conf.crtr_conf.sprite_size;
                    target_pos.z.val = pos->z.val;
                    const MapCoordDelta dist = get_2d_distance(pos, &target_pos);
                    if (dist <= 800) return detonate_shot(shotng, true);
                }
            }
            if (!thing_is_invalid(doortng))
            {
                efftng = create_shot_hit_effect(&shotng->mappos, shotng->owner, shotst->hit_door.effect_model, shotst->hit_door.sndsample_idx, shotst->hit_door.sndsample_range, shotng->index);
                if (!shotst->hit_door.withstand)
                    destroy_shot = 1;
                i = calculate_shot_real_damage_to_door(doortng, shotng);
                i = world_pentagram_door_damage(doortng, shotng, i); /* endless: the Pentagram */
                apply_damage_to_thing(doortng, i, -1);
                reveal_secret_door_to_player(doortng,shotng->owner);
            } else
            {
                eff_kind = shotst->hit_generic.effect_model;
                smpl_idx = shotst->hit_generic.sndsample_idx;
                range = shotst->hit_generic.sndsample_range;
                if (digging)
                {
                    slb = get_slabmap_for_subtile(hit_stl_x, hit_stl_y);
                    if ((old_health > slb->health) || (slb->kind == SlbT_GEMS))
                    {
                        smpl_idx = shotst->dig.sndsample_idx;
                        range = shotst->dig.sndsample_range;
                        eff_kind = shotst->dig.effect_model;
                    }
                }
                efftng = create_shot_hit_effect(&shotng->mappos, shotng->owner, eff_kind, smpl_idx, range, shotng->index);

                if (!shotst->hit_generic.withstand) {
                    destroy_shot = 1;
                }
            }
        }
    }
    if (!thing_is_invalid(efftng)) {
        efftng->shot_effect.hit_type = shotst->area_hit_type;
        efftng->shot_effect.parent_class_id = TCls_Shot;
        efftng->shot_effect.parent_model = shotng->model;
    }
    if ( destroy_shot )
    {
        return detonate_shot(shotng, true);
    }
    if (!flag_is_set(shotst->model_flags,ShMF_WallPierce))
    {
        if (shotng->bounce_angle <= 0)
        {
            slide_thing_against_wall_at(shotng, pos, blocked_flags);
        }
        else
        {
            bounce_thing_off_wall_at(shotng, pos, blocked_flags);
        }
    }
    return false;
}

/**
 * Processes hitting a door by given shot.
 *
 * @param thing The thing to be moved.
 * @param pos Next position of the thing.
 * @return Gives true if the shot hit a door and was destroyed.
 *     If the shot wasn't detonated, then the function returns false.
 * @note This function may delete the thing given in parameter.
 */
long shot_hit_door_at(struct Thing *shotng, struct Coord3d *pos)
{
    SYNCDBG(18,"Starting for %s index %d",thing_model_name(shotng),(int)shotng->index);
    TbBool shot_explodes = false;
    struct ShotConfigStats* shotst = get_shot_model_stats(shotng->model);
    struct Thing* efftng = INVALID_THING;
    long blocked_flags = get_thing_blocked_flags_at(shotng, pos);
    if (blocked_flags != 0)
    {
        struct Thing* doortng = get_door_for_position(pos->x.stl.num, pos->y.stl.num);
        // If we did found a door to hit
        if (!thing_is_invalid(doortng))
        {
            short lua_ret_val = lua_process_shot_hit(shotng, doortng, pos->x.stl.num, pos->y.stl.num, shotst);
            if (lua_ret_val < 1)
            {
                return lua_ret_val != 0;
            }
            // If the shot hit is supposed to create effect thing
            if (shotst->hit_door.effect_model != 0)
            {
                efftng = create_used_effect_or_element(&shotng->mappos, shotst->hit_door.effect_model, shotng->owner, shotng->index);
            }
            // If the shot hit is supposed to create sound
            int n = shotst->hit_door.sndsample_idx;
            int i;
            if (n > 0)
            {
                if (!thing_is_invalid(efftng))
                {
                    i = shotst->hit_door.sndsample_range;
                    thing_play_sample(efftng, n + SOUND_RANDOM(i), NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
                }
            }
            // Shall the shot be destroyed on impact
            if (!shotst->hit_door.withstand)
            {
                shot_explodes = true;
            }
            // Apply damage to the door
            i = calculate_shot_real_damage_to_door(doortng, shotng);
            i = world_pentagram_door_damage(doortng, shotng, i); /* endless: the Pentagram */
            apply_damage_to_thing(doortng, i, -1);
            reveal_secret_door_to_player(doortng,shotng->owner);
      }
    }
    if (!thing_is_invalid(efftng)) {
        efftng->shot_effect.hit_type = shotst->area_hit_type;
        efftng->shot_effect.parent_class_id = TCls_Shot;
        efftng->shot_effect.parent_model = shotng->model;
    }
    if ( shot_explodes )
    {
        return detonate_shot(shotng, true);
    }
    if (!(shotst->model_flags & ShMF_Penetrating))
    {
        if (shotng->bounce_angle <= 0)
        {
            slide_thing_against_wall_at(shotng, pos, blocked_flags);
        }
        else
        {
            bounce_thing_off_wall_at(shotng, pos, blocked_flags);
        }
    }
    return false;
}

TbBool apply_shot_experience(struct Thing *shooter, long exp_factor, CrtrExpLevel exp_level, long shot_model)
{
    if (!creature_can_gain_experience(shooter))
        return false;
    struct CreatureControl* shcctrl = creature_control_get_from_thing(shooter);
    struct ShotConfigStats* shotst = get_shot_model_stats(shot_model);
    long exp_mag = shotst->experience_given_to_shooter;
    long exp_gained = (exp_mag * (exp_factor + game.conf.crtr_conf.exp.exp_on_hitting_increase_on_exp * exp_factor * (long)exp_level / 100) << 8) / 256;
    shcctrl->prev_exp_points = shcctrl->exp_points;
    shcctrl->exp_points += exp_gained * (1+world_keepsake_curse(shooter,WksC_Greed));
    if ( check_experience_upgrade(shooter) ) {
        external_set_thing_state(shooter, CrSt_CreatureBeHappy);
    }
    return true;
}

// originally was apply_shot_experience()
TbBool apply_shot_experience_from_hitting_creature(struct Thing *shooter, struct Thing *target, long shot_model)
{
    struct CreatureControl* tgcctrl = creature_control_get_from_thing(target);
    struct CreatureModelConfig* tgcrconf = creature_stats_get_from_thing(target);
    long exp_factor = tgcrconf->exp_for_hitting;
    if (world_sword_driven(target) && (shooter->owner == tgcctrl->party.target_plyr_idx))
        exp_factor *= 2; /* endless worlds: the hero a guest drives is worth twice (Take Up the Sword) */
    exp_factor = world_pentagram_combat_xp(shooter, target, exp_factor); /* endless: the Pentagram */
    return apply_shot_experience(shooter, exp_factor, tgcctrl->exp_level, shot_model);
}

long shot_kill_object(struct Thing *shotng, struct Thing *target)
{
    if (thing_is_dungeon_heart(target))
    {
        target->active_state = ObSt_BeingDestroyed;
        target->health = -1;
        { /* mp: D36 */
            struct PlayerInfo* player = get_player(target->owner);
            if (is_active_keeper(player) && (shotng->owner != target->owner))
            {
                output_player_message(shotng->owner, SMsg_DefeatedKeeper, 0);
            }
        }
        struct Dungeon* dungeon = get_players_num_dungeon(shotng->owner);
        if (!dungeon_invalid(dungeon)) {
            dungeon->lvstats.keepers_destroyed++;
            dungeon->lvstats.keeper_destroyed[ALL_PLAYERS]++;
            dungeon->lvstats.keeper_destroyed[target->owner]++;
        }
        return 1;
    }
    else
    if (object_is_mature_food(target) || object_is_growing_food(target))
    {
        destroy_food(target);
    } else
    {
        WARNLOG("Killing %s by %s is not supported",thing_model_name(target),thing_model_name(shotng));
    }
    return 0;
}

void give_shooter_drained_health(struct Thing *shooter, HitPoints health_delta)
{
    struct CreatureControl *cctrl;
    HitPoints max_health;
    HitPoints health;
    if ( !thing_exists(shooter) )
        return;
    cctrl = creature_control_get_from_thing(shooter);
    max_health = cctrl->max_health;
    health = shooter->health + health_delta;
    if (health < max_health) {
        shooter->health = health;
    } else {
        shooter->health = max_health;
    }
}

static TbBool shot_hit_trap_at(struct Thing* shotng, struct Thing* target, struct Coord3d* pos)
{
    struct ShotConfigStats* shotst = get_shot_model_stats(shotng->model);
    if (target->class_id != TCls_Trap) {
        return false;
    }
    if (shotst->model_flags & ShMF_NoHit) {
        return false;
    }
    if (target->health < 0) {
        return false;
    }
    struct Thing* shootertng = INVALID_THING;
    if (shotng->parent_idx != shotng->index) {
        shootertng = thing_get(shotng->parent_idx);
    }
    int i = shotst->hit_generic.sndsample_idx;
    if (i > 0) {
        thing_play_sample(target, i, NORMAL_PITCH, 0, 3, 0, 3, FULL_LOUDNESS);
    }
    HitPoints damage_done = 0;
    if (shotng->shot.damage)
    {

        if ((thing_is_destructible_trap(target) > 0) || ((thing_is_destructible_trap(target) > -1) && (shotst->model_flags & ShMF_Disarming)))
        {
            damage_done = apply_damage_to_thing(target, shotng->shot.damage, -1);

            // Drain allows caster to regain half of damage
            if ((shotst->model_flags & ShMF_LifeDrain) && thing_is_creature(shootertng))
            {
                give_shooter_drained_health(shootertng, damage_done / 2);
            }
        }
    }
    create_relevant_effect_for_shot_hitting_thing(shotng, target);
    if (target->health < 0)
    {
        struct TrapConfigStats* trapst = get_trap_model_stats(target->model);
        if (trapst->destroyed_effect != 0)
        {
            create_used_effect_or_element(&target->mappos, trapst->destroyed_effect, target->owner, shotng->index);
        }
        if (((trapst->unstable == 1) && !(shotst->model_flags & ShMF_Disarming)) || trapst->unstable == 2)
        {
            activate_trap(target, target);
            struct Dungeon* dungeon = get_dungeon(target->owner);
            if (!dungeon_invalid(dungeon))
            {
                dungeon->trap_info.activated[target->trap.flag_number]++;
                if (target->trap.flag_number > 0)
                {
                    memcpy(&dungeon->last_trap_event_location, &target->mappos, sizeof(struct Coord3d));
                }
            }
            process_trap_charge(target);
        }
    }
    if (shotst->destroy_on_first_hit) {
        delete_thing_structure(shotng, 0);
        // If thing was deleted something was hit
        // To test this use zero damage shots
        return true;
    }
    return damage_done > 0;
}

static TbBool shot_hit_object_at(struct Thing *shotng, struct Thing *target, struct Coord3d *pos)
{
    struct ShotConfigStats* shotst = get_shot_model_stats(shotng->model);
    if (!thing_is_object(target)) {
        return false;
    }
    if (shotst->model_flags & ShMF_NoHit) {
        return false;
    }
    if (target->health < 0) {
        return false;
    }
    struct Thing* shootertng = get_parent_thing(shotng);
    if (thing_is_dungeon_heart(target))
    {
        // Collision uses the parent, which can disappear before the shot arrives.
        if (world_truce_spares_shot(target, shotng->owner))
            return false;
        if (shotst->hit_heart.effect_model != 0)
        {
            create_used_effect_or_element(&shotng->mappos, shotst->hit_heart.effect_model, shotng->owner, shotng->index);
        }
        if (shotst->hit_heart.sndsample_idx > 0)
        {
            thing_play_sample(target, shotst->hit_heart.sndsample_idx + SOUND_RANDOM(shotst->hit_heart.sndsample_range), NORMAL_PITCH, 0, 3, 0, 3, FULL_LOUDNESS);
        }
        if (shotng->owner != target->owner)
        {
            event_create_event_or_update_nearby_existing_event(shootertng->mappos.x.val, shootertng->mappos.y.val, EvKind_HeartAttacked, target->owner, shootertng->index);
            output_player_message(target->owner, SMsg_HeartUnderAttack, 400); /* mp: D36 */
            player_ui_rumble(target->owner); /* the pad (local_ui.c) */
        }
    } else
    {
        int i = shotst->hit_generic.sndsample_idx;
        if (i > 0) {
            thing_play_sample(target, i, NORMAL_PITCH, 0, 3, 0, 3, FULL_LOUDNESS);
        }
    }

    HitPoints damage_done = 0;
    if (shotng->shot.damage)
    {
        if (object_can_be_damaged(target)) // do not damage objects that cannot be destroyed
        {
            if (thing_is_dungeon_heart(target))
                world_heart_hit(target, shotng->owner); /* endless worlds: who destroys it gets XP */
            damage_done = apply_damage_to_thing(target, thing_is_dungeon_heart(target) ?
                world_pentagram_heart_damage(target, shotng, shotng->shot.damage) : shotng->shot.damage, -1); /* endless: the Pentagram */

            // Drain allows caster to regain half of damage
            if ((shotst->model_flags & ShMF_LifeDrain) && thing_is_creature(shootertng))
            {
                give_shooter_drained_health(shootertng, damage_done / 2);
            }
        }
    }
    create_relevant_effect_for_shot_hitting_thing(shotng, target);
    /* world_sh_damage has already completed a destroyed objective and
       marked it for the next object update. Only stock objects need the
       generic kill handler here. Shot detonation still runs in both cases. */
    if (target->health < 0 && !(target->flags & TAF_ShObjective)) {
        shot_kill_object(shotng, target);
    }
    if (shotst->area_range != 0)
    {
        return detonate_shot(shotng, shotst->destroy_on_first_hit);
    }
    if (shotst->destroy_on_first_hit) {
        delete_thing_structure(shotng, 0);
        // If thing was deleted something was hit
        // To test this use zero damage shots
        return true;
    }
    return damage_done > 0;
}

long get_damage_of_melee_shot(struct Thing *shotng, const struct Thing *target, TbBool NeverBlock)
{
    if (NeverBlock)
        return shotng->shot.damage;
    const long boss_chance = world_boss_blow_chance(target); /* endless: blows on a World Boss (one roll, as below) */
    if (boss_chance >= 0)
        return (THING_RANDOM(shotng, 256) < boss_chance) ? shotng->shot.damage : -1;
    long crdefense = calculate_correct_creature_defense(target);
    crdefense = world_keepsake_target_defence(get_parent_thing(shotng), crdefense); /* endless: Keepsakes' Armour-piercing */
    long hitchance = ((long)shotng->shot.dexterity - crdefense) / 2;
    if (hitchance < -96)
    {
        hitchance = -96;
    } else
    if (hitchance > 96)
    {
        hitchance = 96;
    }
    // Endless: a World Boss's blows land less often (the same chance for any other creature's)
    if (THING_RANDOM(shotng, 256) < (128 + hitchance) * world_boss_hit_percent(shotng) / 100)
    {
        return shotng->shot.damage;
    }
    /* endless: Dodge Bypass (2026-12-13): a dodged blow lands anyway this often (a World Boss: 60%; nobody else rolls) */
    const long bypass = world_dodge_bypass_percent(get_parent_thing(shotng));
    if ((bypass > 0) && (THING_RANDOM(shotng, 100) < bypass))
        return shotng->shot.damage;
    return -1;
}

void create_relevant_effect_for_shot_hitting_thing(struct Thing *shotng, struct Thing *target)
{
    struct ShotConfigStats* shotst = get_shot_model_stats(shotng->model);
    if (target->class_id == TCls_Creature)
    {
        thing_play_sample(target, shotst->hit_creature.sndsample_idx, NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
        if (shotst->hit_creature.effect_model != 0) {
            create_used_effect_or_element(&shotng->mappos, shotst->hit_creature.effect_model, shotng->owner, shotng->index);
        }
        if (creature_under_spell_effect(target, CSAfF_Freeze))
        {
            if (shotst->effect_frozen != 0) {
                create_used_effect_or_element(&shotng->mappos, shotst->effect_frozen, shotng->owner, shotng->index);
            }
        } else
        if (creature_model_bleeds(target->model))
        {
            if (shotst->effect_bleeding != 0) {
                create_used_effect_or_element(&shotng->mappos, shotst->effect_bleeding, shotng->owner, shotng->index);
            }
        }
    }
    if (target->class_id == TCls_Trap)
    {
        // TODO for a later PR: introduces trap/object hit, for now it uses the on hit creature sound and effect.
        thing_play_sample(target, shotst->hit_creature.sndsample_idx, NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
        if (shotst->hit_creature.effect_model != 0) {
            create_used_effect_or_element(&shotng->mappos, shotst->hit_creature.effect_model, shotng->owner, shotng->index);
        }
    }
}

long check_hit_when_attacking_door(struct Thing *thing)
{
    if (!thing_is_creature(thing))
    {
        ERRORLOG("The %s in invalid for this check", thing_model_name(thing));
        return 0;
    }
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    if ((cctrl->combat_flags & CmbtF_DoorFight) != 0)
    {
        CrtrStateId crstate = get_creature_state_besides_move(thing);
        if (crstate != CrSt_CreatureCombatFlee)
        {
            set_start_state(thing);
            return 1;
        }
    }
    return 1;
}

/**
 * Kills a creature with given shot.
 * @param shotng The shot which is killing the victim creature.
 * @param creatng The victim creature thing.
 * @note sometimes named shot_kills_creature().
 */
void shot_kill_creature(struct Thing *shotng, struct Thing *creatng)
{
    struct ShotConfigStats* shotst = get_shot_model_stats(shotng->model);
    creatng->health = -1;
    struct CreatureControl* cctrl = creature_control_get_from_thing(creatng);
    cctrl->shot_model = shotng->model;
    struct Thing *killertng;
    CrDeathFlags dieflags;
    if (shotng->index == shotng->parent_idx) {
        killertng = INVALID_THING;
        dieflags = CrDed_DiedInBattle;
    } else {
        killertng = thing_get(shotng->parent_idx);
        dieflags = CrDed_DiedInBattle | ((shotst->model_flags & ShMF_NoStun)?CrDed_NoUnconscious:0) | ((shotst->model_flags & ShMF_BlocksRebirth)? CrDed_NoRebirth : 0);
    }
    // Friendly fire should kill the creature, not knock out
    if (players_creatures_tolerate_each_other(shotng->owner,creatng->owner) &! (game.conf.rules[shotng->owner].gameplay.classic_bugs_flags & ClscBug_FriendlyFaint))
    {
        dieflags |= CrDed_NoUnconscious;
    }
    kill_creature(creatng, killertng, shotng->owner, dieflags);
}

/*
 * Calculate the adjusted push strength based on the weight of the creature.
 * @param weight The weight of the creature.
 * @param push_strength The original push strength.
 * @return The adjusted push strength.
 */
int weight_calculated_push_strenght(int weight, int push_strength)
{
    const int min_weight = 6; // Minimum weight threshold for the creature.
    const int max_weight = game.conf.rules[0].magic.weight_calculate_push; // Maximum weight threshold for the creature.
    const int percent_factor = 1000; // Factor used to scale the weight factor to a percentage.

    // Ensure that the weight is within the valid range of min_weight to max_weight.
    if (weight < min_weight) {
        weight = min_weight;
    } else if (weight > max_weight) {
        weight = max_weight;
    }

    // Calculate the weight factor based on the creature's weight.
    int weight_factor = percent_factor - ((weight - min_weight) * percent_factor / (max_weight - min_weight));

    // Ensure the weight factor is within the valid range of 0 to @percent_factor.
    if (weight_factor < 0) {
        weight_factor = 0;
    } else if (weight_factor > percent_factor) {
        weight_factor = percent_factor;
    }

    // Calculate the adjusted push strength based on the weight factor.
    int adjusted_push_strength = (push_strength * weight_factor) / percent_factor;

    return adjusted_push_strength;
}

static long melee_shot_hit_creature_at(struct Thing *shotng, struct Thing *trgtng, struct Coord3d *pos, CrInstance source)
{
    struct ShotConfigStats* shotst = get_shot_model_stats(shotng->model);
    long throw_strength = shotst->push_on_hit;
    int adjusted_throw_strength;
    if (trgtng->health < 0)
        return 0;
    struct Thing* shooter = get_parent_thing(shotng);
    struct CreatureControl* tgcctrl = creature_control_get_from_thing(trgtng);
    const TbBool opportunity = creature_opportunity_attack(shooter,source);
    if (!opportunity && world_keepsake_dodges(trgtng, shooter))
    {
        /* endless: a Keepsake's Displacement - the blow misses (the shot goes as after a hit) */
        if (shotst->destroy_on_first_hit)
            delete_thing_structure(shotng, 0);
        return 1;
    }
    struct Thing *cleaved[3];
    const int ncleaved = world_boss_cleave(shooter, shotng, trgtng, cleaved, 3); /* endless: the Avatar's Cleave */
    for (int c = 0; c < ncleaved; c++)
    {
        /* endless (2026-12-11): the Cleave's blow strikes them too, as it does its target */
        struct Thing *othtng = cleaved[c];
        long odmg = get_damage_of_melee_shot(shotng, othtng, flag_is_set(shotst->model_flags, ShMF_NeverBlock));
        odmg = world_misdeeds_adjust_damage(othtng, shooter, odmg);
        odmg = world_pentagram_adjust_damage(othtng, shooter, odmg);
        odmg = world_champion_adjust_damage(othtng, shooter, odmg);
        if (odmg > 0)
        {
            create_relevant_effect_for_shot_hitting_thing(shotng, othtng);
            apply_damage_to_thing_and_display_health(othtng, odmg, thing_exists(shooter) ? shooter->owner : shotng->owner);
        }
    }
    long damage = get_damage_of_melee_shot(shotng, trgtng, opportunity || flag_is_set(shotst->model_flags, ShMF_NeverBlock));
    damage = world_misdeeds_adjust_damage(trgtng, shooter, damage); /* endless: the vices */
    damage = world_misdeeds_shot_damage(shotng, shooter, trgtng, damage); /* endless: Lessons, Breeds */
    damage = world_pentagram_adjust_damage(trgtng, shooter, damage); /* endless: the Pentagram */
    damage = world_champion_adjust_damage(trgtng, shooter, damage); /* endless: the Keeper's Champion */
    if (flag_is_set(shotst->model_flags, ShMF_Fire))
        damage = creature_fire_adjust_damage(trgtng, damage);
    if (damage > 0)
    {
        // Endless Keeper: remember a real hit before the victim can die and free its control.
        // The same per-projectile list as Wind is streamed, saved and freed with the shot.
        if (flag_is_set(shotst->model_flags, ShMF_PiercingArrow) && !wind_list_add(shotng, tgcctrl->index))
        {
            delete_thing_structure(shotng, 0);
            return 1;
        }
        if (shotst->hit_creature.sndsample_idx > 0)
        {
            play_creature_sound(trgtng, CrSnd_Hit, 3, 0);
        }
        create_relevant_effect_for_shot_hitting_thing(shotng, trgtng);
        damage = world_keepsake_hit_damage(shooter,trgtng,damage,false);
        damage = apply_damage_to_thing_and_display_health(trgtng, damage, thing_exists(shooter) ? shooter->owner : shotng->owner);
        if (shotst->model_flags & ShMF_LifeDrain)
        {
            give_shooter_drained_health(shooter, damage / 2);
        }
        if (damage > 0 && source > 0 && creature_instances_func_list[creature_instance_info_get(source)->func_idx] == draining_swipe)
            shadow_drain(trgtng);
        world_intimidate_hurt(trgtng, shooter, damage); /* endless: the hate list (Threat) */
        world_keepsake_melee_hit(shooter, trgtng, damage); /* endless: Keepsakes' Lifesteal, Knockback, Rupture, Destruction, Hate */
        if (shotst->cast_spell_kind != 0)
        {
            struct CreatureControl* scctrl = creature_control_get_from_thing(shooter);
            CrtrExpLevel spell_level = 0;
            if (!creature_control_invalid(scctrl))
            {
                spell_level = scctrl->exp_level;
            }
            apply_spell_effect_to_thing(trgtng, shotst->cast_spell_kind, spell_level, shotng->owner);
            struct SpellConfig *spconf = get_spell_config(shotst->cast_spell_kind);
            if (flag_is_set(spconf->spell_flags, CSAfF_Disease))
            {
                tgcctrl->disease_caster_plyridx = shotng->owner;
            }
        }
        if (shotst->model_flags & ShMF_GroupUp)
        {
            if (thing_is_creature(shooter))
            {
                if (get_no_creatures_in_group(shooter) < GROUP_MEMBERS_COUNT)
                {
                    add_creature_to_group(trgtng, shooter);
                }
            }
            else
            {
                WARNDBG(8, "The %s index %d owner %d cannot group; invalid parent", thing_model_name(shotng), (int)shotng->index, (int)shotng->owner);
            }
        }
        if (shotst->target_hitstop_turns != 0 && !world_boss_resists_flinch(trgtng) &&
            !creature_is_immune_to_spell_effect(trgtng, CSAfF_Paralysis))
        {
            tgcctrl->frozen_on_hit = shotst->target_hitstop_turns;
            if (damage > 0 && shotng->model == get_id(shot_desc,"SHOT_GHOUL_TOUCH"))
                tgcctrl->ghoul_touch_until = get_gameturn() + 80;
        }

        adjusted_throw_strength = throw_strength;


        if (game.conf.rules[trgtng->owner].magic.weight_calculate_push > 0)
        {
            int weight = compute_creature_weight(trgtng);
            adjusted_throw_strength = weight_calculated_push_strenght(weight, throw_strength);
        }
        if (!world_boss_resists_flinch(trgtng) && (shotst->push_on_hit || creature_is_being_unconscious(trgtng)))
        {
            if (creature_is_being_unconscious(trgtng))
            {
                if (adjusted_throw_strength == 0)
                {
                    adjusted_throw_strength++;
                }
                adjusted_throw_strength *= 10;
            }
            trgtng->veloc_push_add.x.val += (adjusted_throw_strength * (long)shotng->velocity.x.val) / 16;
            trgtng->veloc_push_add.y.val += (adjusted_throw_strength * (long)shotng->velocity.y.val) / 16;
            trgtng->state_flags |= TF1_PushAdd;
        }
        if (trgtng->health >= 0)
        {
            if (trgtng->owner != shotng->owner) {
                check_hit_when_attacking_door(trgtng);
            }
        } else
        {
            shot_kill_creature(shotng,trgtng);
        }
        if (shotst->area_range != 0)
        {
            detonate_shot(shotng, shotst->destroy_on_first_hit);
        }
    }
    if (shotst->destroy_on_first_hit)
    {
        delete_thing_structure(shotng, 0);
    }
    return 1;
}

/* An ability already in contact resolves against its designated victim. Do
 * not send a projectile through a crowd or give another swing the benefit. */
void creature_ability_strike(struct Thing *attacker, struct Thing *target, CrInstance source)
{
    const ThingModel fist = get_instance_shot_model(CrInst_SWING_WEAPON_FIST);
    const struct ShotConfigStats *stats = get_shot_model_stats(fist);
    if (!fist || cube_ignores_shot(target,stats)) return;
    struct Thing *shot = create_shot(&target->mappos,fist,attacker->owner);
    if (!thing_exists(shot)) return;
    shot->parent_idx = attacker->index;
    shot->shot.dexterity = calculate_correct_creature_dexterity(attacker);
    long damage = calculate_melee_damage(attacker,stats->damage);
    damage = creature_pack_adjust_damage(attacker,damage);
    damage = creature_frenzy_adjust_damage(attacker,damage);
    shot->shot.damage = world_keepsake_shot_damage(attacker,fist,damage);
    apply_shot_experience_from_hitting_creature(attacker,target,fist);
    melee_shot_hit_creature_at(shot,target,&target->mappos,source);
    if (!stats->destroy_on_first_hit && thing_exists(shot)) delete_thing_structure(shot,0);
}

void set_thing_acceleration_angles(struct Thing *thing, long angle_xy, long angle_yz)
{
    thing->move_angle_xy = angle_xy;
    thing->move_angle_z = angle_yz;
    struct ComponentVector cvect;
    angles_to_vector(thing->move_angle_xy, thing->move_angle_z, 256, &cvect);
    thing->veloc_base.x.val = cvect.x;
    thing->veloc_base.y.val = cvect.y;
    thing->veloc_base.z.val = cvect.z;
}

TbBool shot_model_makes_flesh_explosion(long shot_model)
{
    struct ShotConfigStats* shotst = get_shot_model_stats(shot_model);
    return ((shotst->model_flags & ShMF_Exploding) != 0);
}

long shot_hit_creature_at(struct Thing *shotng, struct Thing *trgtng, struct Coord3d *pos)
{
    long i;
    long n;
    int adjusted_push_strength;
    struct ShotConfigStats* shotst = get_shot_model_stats(shotng->model);
    long push_strength = shotst->push_on_hit;
    struct Thing* shooter = get_parent_thing(shotng);

    if (((shotst->model_flags & ShMF_NoHit) != 0) || (trgtng->health < 0)) {
        return 0;
    }
    /* Ignore weapon impacts before hit procs, knockback and experience. */
    if (cube_ignores_shot(trgtng, shotst))
        return 0;
    if ((shotst->update_logic == ShUL_WispShock || shotst->update_logic == ShUL_WispBolt
        || shotst->update_logic == ShUL_Lightning || shotst->update_logic == ShUL_GodLightning
        || shotst->update_logic == ShUL_GodLightBall || shotst->update_logic == ShUL_TrapLightning)
        && creature_is_immune_to_spell_effect(trgtng, CSAfF_Electricity))
        return 1;
    // Two fighting creatures gives experience
    if (thing_is_creature(shooter) && thing_is_creature(trgtng))
    {
        apply_shot_experience_from_hitting_creature(shooter, trgtng, shotng->model);
    }
    if (thing_is_deployed_trap(shooter) && thing_is_creature(trgtng))
    {
        creature_start_combat_with_trap_if_available(trgtng, shooter);
    }
    if (creature_under_spell_effect(trgtng, CSAfF_Rebound) && !flag_is_set(shotst->model_flags, ShMF_ReboundImmune))
    {
        struct Thing* killertng = get_parent_thing(shotng);
        if (!thing_is_invalid(killertng))
        {
            if (shot_model_is_navigable(shotng->model))
            {
                shotng->shot.target_idx = 0;
            }
            struct Coord3d pos2;
            pos2.x.val = killertng->mappos.x.val;
            pos2.y.val = killertng->mappos.y.val;
            if(thing_is_deployed_trap(killertng))
            {
                pos2.z.val = killertng->mappos.z.val;
                pos2.z.val += (killertng->clipbox_size_z >> 1);
                if (thing_is_destructible_trap(killertng))
                {
                    shotng->shot.hit_type = THit_CrtrsNObjctsNotOwn;
                }
            }
            else
            {
                struct CreatureControl* cctrl = creature_control_get_from_thing(killertng);
                short target_center = (killertng->solid_size_z + ((killertng->solid_size_z * game.conf.crtr_conf.exp.size_increase_on_exp * cctrl->exp_level) / 100)) / 2;
                pos2.z.val = target_center + killertng->mappos.z.val;
            }
            clear_thing_acceleration(shotng);
            set_thing_acceleration_angles(shotng, get_angle_xy_to(&shotng->mappos, &pos2), get_angle_yz_to(&shotng->mappos, &pos2));
            shotng->parent_idx = trgtng->parent_idx;
            shotng->owner = trgtng->owner;
        } else
        {
            clear_thing_acceleration(shotng);
            i = (shotng->move_angle_xy + DEGREES_180) & ANGLE_MASK;
            n = (shotng->move_angle_z + DEGREES_180) & ANGLE_MASK;
            set_thing_acceleration_angles(shotng, i, n);
            if (trgtng->class_id == TCls_Creature)
            {
                shotng->parent_idx = trgtng->parent_idx;
            }
        }
        return 1;
    }
    if (shotst->update_logic != ShUL_ThrownRock && flag_is_set(shotst->model_flags,ShMF_StrengthBased))
    {
        return melee_shot_hit_creature_at(shotng, trgtng, pos, CrInst_NULL);
    }
    world_ice_fire_hit(shotng, pos);

    if (world_keepsake_dodges(trgtng, shooter))
    {
        /* endless: a Keepsake's Displacement - the shot misses (and goes as after a hit) */
        if (shotst->destroy_on_first_hit != 0)
            delete_thing_structure(shotng, 0);
        return 1;
    }
    // Immunity to boulders
    if (shot_is_boulder(shotng))
    {
        if ((get_creature_model_flags(trgtng) & CMF_ImmuneToBoulder) != 0)
        {
            create_effect(&trgtng->mappos, shotst->hit_lava.effect_model, trgtng->owner);
            shotng->health = -1;
            return 1;
        }
    }
    if (shotng->shot.damage != 0)
    {
        HitPoints damage_done;
        if ((shotst->model_flags & ShMF_FixedDamage) && (shotst->update_logic == ShUL_ThrownRock || shotng->model == get_id(shot_desc,"SHOT_NECROTIC_BLAST")))
        {
            damage_done = apply_fixed_spell_damage(trgtng, shotng->shot.damage, shotng->owner);
            if (damage_done > 0)
                trgtng->creature.health_bar_turns = 8;
        }
        else
        {
            HitPoints vice_damage = world_misdeeds_adjust_damage(trgtng, shooter, shotng->shot.damage); /* endless: the vices */
            vice_damage = world_misdeeds_shot_damage(shotng, shooter, trgtng, vice_damage); /* endless: Lessons, Breeds */
            vice_damage = world_pentagram_adjust_damage(trgtng, shooter, vice_damage); /* endless: the Pentagram */
            vice_damage = world_champion_adjust_damage(trgtng, shooter, vice_damage); /* endless: the Keeper's Champion */
            if (flag_is_set(shotst->model_flags, ShMF_Fire))
                vice_damage = creature_fire_adjust_damage(trgtng, vice_damage);
            vice_damage = world_keepsake_hit_damage(shooter,trgtng,vice_damage,world_is_spell_shot(shotng->model));
            vice_damage = world_keepsake_resist_shot(trgtng, shotng->model, vice_damage); /* endless: Keepsakes' resistances */
            damage_done = apply_spell_damage_and_display_health(trgtng, vice_damage, thing_exists(shooter) ? shooter->owner : shotng->owner);
        }
        if (thing_exists(shooter))
            cube_spell_hit(trgtng, shooter, damage_done);
        if (shotst->model_flags & ShMF_LifeDrain)
        {
            give_shooter_drained_health(shooter, damage_done / 2);
        }
        if (thing_exists(shooter))
        {
            world_intimidate_hurt(trgtng, shooter, damage_done); /* endless: the hate list (Threat) */
            world_keepsake_shot_hit(shooter, trgtng, damage_done, world_is_spell_shot(shotng->model)); /* endless: Keepsakes' Destruction */
        }
    }
    struct CreatureControl* cctrl = creature_control_get_from_thing(trgtng);
    if (shotst->target_hitstop_turns != 0 && !world_boss_resists_flinch(trgtng) &&
        !creature_is_immune_to_spell_effect(trgtng, CSAfF_Paralysis))
    {
        if (cctrl->frozen_on_hit == 0) {
            cctrl->frozen_on_hit = ((shotng->flags & TAF_CreatureSpell) && shotng->model == ShM_Lightning)
                ? min(2, shotst->target_hitstop_turns) : shotst->target_hitstop_turns;
        }
    }
    if (shotst->cast_spell_kind != 0)
    {
        struct CreatureControl* scctrl = creature_control_get_from_thing(shooter);
        CrtrExpLevel spell_level = 0;
        if (!creature_control_invalid(scctrl))
        {
            spell_level = scctrl->exp_level;
        }
        const HitPoints before_spell = trgtng->health;
        apply_spell_effect_to_thing(trgtng, shotst->cast_spell_kind, spell_level, shotng->owner);
        cube_spell_hit(trgtng,shooter,before_spell - trgtng->health);
        struct SpellConfig *spconf = get_spell_config(shotst->cast_spell_kind);
        if (flag_is_set(spconf->spell_flags, CSAfF_Disease))
        {
            cctrl->disease_caster_plyridx = shotng->owner;
        }
    }
    if (shotst->model_flags & ShMF_GroupUp)
    {
        if (thing_is_creature(shooter))
        {
            if (get_no_creatures_in_group(shooter) < GROUP_MEMBERS_COUNT) {
                add_creature_to_group(trgtng, shooter);
            }
        } else
        {
            WARNDBG(8,"The %s index %d owner %d cannot group; invalid parent",thing_model_name(shotng),(int)shotng->index,(int)shotng->owner);
        }
    }

    adjusted_push_strength = push_strength;
    if (game.conf.rules[trgtng->owner].magic.weight_calculate_push > 0)
    {
        int weight = compute_creature_weight(trgtng);
        adjusted_push_strength = weight_calculated_push_strenght(weight, push_strength);
    }

    if (push_strength != 0 && !world_boss_resists_flinch(trgtng))
    {
        i = adjusted_push_strength * shotng->velocity.x.val;
        trgtng->veloc_push_add.x.val += i / 16;
        i = adjusted_push_strength * shotng->velocity.y.val;
        trgtng->veloc_push_add.y.val += i / 16;
        trgtng->state_flags |= TF1_PushAdd;
        trgtng->pushed_by_player = shotng->owner;
        trgtng->last_turn_pushed = get_gameturn();
    }

    if (creature_is_being_unconscious(trgtng))
    {
        if (push_strength == 0)
            push_strength++;
        if (game.conf.rules[trgtng->owner].gameplay.classic_bugs_flags & ClscBug_FaintedImmuneToBoulder)
        {
        push_strength *= 5;
        int move_x = push_strength * shotng->velocity.x.val / 16.0;
        int move_y = push_strength * shotng->velocity.y.val / 16.0;

            trgtng->veloc_push_add.x.val += move_x;
            trgtng->veloc_push_add.y.val += move_y;
            trgtng->state_flags |= TF1_PushAdd;
            if (shotst->hit_creature.sndsample_idx != 0)
            {
                play_creature_sound(trgtng, CrSnd_Hit, 1, 0);
                thing_play_sample(trgtng, shotst->hit_creature.sndsample_idx, NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
            }
        }
        else
        {
            if (shotst->model_flags & ShMF_Boulder) //Boulders move units slightly but without purpose
            {
                if (abs(shotng->velocity.x.val) >= abs(shotng->velocity.y.val))
                {
                    i = push_strength * shotng->velocity.x.val;
                    trgtng->veloc_push_add.x.val += i / 64;
                    i = push_strength * shotng->velocity.x.val * (THING_RANDOM(shotng, 3) - 1);
                    trgtng->veloc_push_add.y.val += i / 64;
                }
                else
                {
                    i = push_strength * shotng->velocity.y.val;
                    trgtng->veloc_push_add.y.val += i / 64;
                    i = push_strength * shotng->velocity.y.val * (THING_RANDOM(shotng, 3) - 1);
                    trgtng->veloc_push_add.x.val += i / 64;
                }
                trgtng->state_flags |= TF1_PushAdd;
            }
            else // Normal shots blast unconscious units out of the way
            {
                push_strength *= 5;
                i = push_strength * shotng->velocity.x.val;
                trgtng->veloc_push_add.x.val += i / 16;
                i = push_strength * shotng->velocity.y.val;
                trgtng->veloc_push_add.y.val += i / 16;
                trgtng->state_flags |= TF1_PushAdd;
            }
        }
    }
    else // not for unconscious units
    {
        if (shotst->hit_creature.sndsample_idx != 0)
        {
            play_creature_sound(trgtng, CrSnd_Hit, 1, 0);
            thing_play_sample(trgtng, shotst->hit_creature.sndsample_idx, NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
        }
    }

    create_relevant_effect_for_shot_hitting_thing(shotng, trgtng);
    if (shotst->model_flags & ShMF_Boulder)
    {
        if (creature_is_being_unconscious(trgtng)  && !(game.conf.rules[trgtng->owner].gameplay.classic_bugs_flags & ClscBug_FaintedImmuneToBoulder)) //We're not actually hitting the unconscious units with a boulder
        {
            return 0;
        }
        else
        {
            struct CreatureModelConfig* crconf = creature_stats_get_from_thing(trgtng);
            shotng->health -= crconf->damage_to_boulder;
        }

    }
    if (trgtng->health < 0)
    {
        shot_kill_creature(shotng, trgtng);
    } else
    {
        if (trgtng->owner != shotng->owner)
        {
            check_hit_when_attacking_door(trgtng);
        }
    }

    if (shotst->area_range != 0)
    {
        detonate_shot(shotng, shotst->destroy_on_first_hit);
    }


    if (shotst->destroy_on_first_hit != 0) {
        delete_thing_structure(shotng, 0);
    }
    return 1;
}

TbBool shot_hit_shootable_thing_at(struct Thing *shotng, struct Thing *target, struct Coord3d *pos)
{
    struct ShotConfigStats *shotst = get_shot_model_stats(shotng->model);


    if (!thing_exists(target)) {
        return false;
    }
    short lua_ret_val = lua_process_shot_hit(shotng, target, pos->x.stl.num, pos->y.stl.num, shotst);
    if (lua_ret_val < 1)
    {
        return lua_ret_val != 0;
    }
    if (target->class_id == TCls_Object) {
        return shot_hit_object_at(shotng, target, pos);
    }
    if (target->class_id == TCls_Creature) {
        return shot_hit_creature_at(shotng, target, pos);
    }
    if (target->class_id == TCls_Trap) {
        return shot_hit_trap_at(shotng, target, pos);
    }
    if (target->class_id == TCls_DeadCreature) {
        //TODO implement shooting dead bodies
    }
    if (target->class_id == TCls_Shot) {
        // On a shot for collision, both shots are destroyed
        //TODO maybe make both shots explode instead?
        shotng->health = -1;
        target->health = -1;
        return true;
    }
    return false;
}

HitTargetFlags collide_filter_thing_is_shootable(const struct Thing *thing, const struct Thing *parntng, HitTargetFlags hit_targets, long a4)
{
    PlayerNumber shot_owner = -1;
    if (thing_exists(parntng))
        shot_owner = parntng->owner;
    return thing_is_shootable(thing, shot_owner, hit_targets);
}

struct Thing *get_thing_collided_with_at_satisfying_filter_for_subtile(struct Thing *shotng, struct Coord3d *pos, Thing_Collide_Func filter, HitTargetFlags param1, long param2, MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    struct Thing* parntng = get_parent_thing(shotng);
    struct Map* mapblk = get_map_block_at(stl_x, stl_y);
    unsigned long k = 0;
    long i = get_mapwho_thing_index(mapblk);
    while (i != 0)
    {
        struct Thing* thing = thing_get(i);
        TRACE_THING(thing);
        if (thing_is_invalid(thing))
        {
            ERRORLOG("Jump to invalid thing detected");
            break;
        }
        i = thing->next_on_mapblk;
        // Per thing code start
        if (thing->index != shotng->index)
        {
            if (filter(thing, parntng, param1, param2))
            {
                if (things_collide_while_first_moves_to(shotng, pos, thing)) {
                    return thing;
                }
            }
        }
        // Per thing code end
        k++;
        if (k > THINGS_COUNT)
        {
            ERRORLOG("Infinite loop detected when sweeping things list");
            break_mapwho_infinite_chain(mapblk);
            break;
        }
    }
    return false;
}

struct Thing *get_thing_collided_with_at_satisfying_filter(struct Thing *shotng, struct Coord3d *pos, Thing_Collide_Func filter, HitTargetFlags hit_targets, long a5)
{
    MapSubtlCoord stl_x_min;
    MapSubtlCoord stl_y_min;
    MapSubtlCoord stl_x_max;
    MapSubtlCoord stl_y_max;
    {
        int radius = 384;
        stl_x_min = coord_subtile(pos->x.val - radius);
        if (stl_x_min < 0)
            stl_x_min = 0;
        stl_y_min = coord_subtile(pos->y.val - radius);
        if (stl_y_min < 0)
            stl_y_min = 0;
        stl_x_max = coord_subtile(pos->x.val + radius);
        if (stl_x_max > game.map_subtiles_x)
            stl_x_max = game.map_subtiles_x;
        stl_y_max = coord_subtile(pos->y.val + radius);
        if (stl_y_max > game.map_subtiles_y)
            stl_y_max = game.map_subtiles_y;
    }
    for (MapSubtlCoord stl_y = stl_y_min; stl_y <= stl_y_max; stl_y++)
    {
        for (MapSubtlCoord stl_x = stl_x_min; stl_x <= stl_x_max; stl_x++)
        {
            struct Thing* coltng = get_thing_collided_with_at_satisfying_filter_for_subtile(shotng, pos, filter, hit_targets, a5, stl_x, stl_y);
            if (!thing_is_invalid(coltng)) {
                return coltng;
            }
        }
    }
    return INVALID_THING;
}

// Endless Keeper: sample the path in travel order, including stacked creatures in narrow passages.
static HitTargetFlags piercing_target(const struct Thing *target, const struct Thing *shooter, HitTargetFlags flags, long idx)
{
    if (!thing_is_creature(target) || (target == shooter) || target->health < 0)
        return 0;
    const struct Thing *arrow = thing_get(idx);
    if (wind_list_has(arrow, creature_control_get_from_thing(target)->index))
        return 0;
    return collide_filter_thing_is_shootable(target, shooter, flags, 0);
}

static void arrow_wake(struct Thing *arrow, const struct Coord3d *end, const struct ShotConfigStats *stats)
{
    if (stats->visual.effect_model >= 0)
        return;
    const struct Coord3d *start = &arrow->mappos;
    const int n = 1 + get_chessboard_distance(start, end) / 52;
    // Include the very last contact point, without duplicating the joins between steps.
    for (int i = 0; i < n + (arrow->shot.wind_count >= 4); ++i)
    {
        struct Coord3d p = *start;
        p.x.val += (end->x.val - start->x.val) * i / n;
        p.y.val += (end->y.val - start->y.val) * i / n;
        p.z.val += (end->z.val - start->z.val) * i / n;
        struct Thing *glint = create_effect_element(&p, -stats->visual.effect_model, arrow->owner);
        if (thing_is_invalid(glint))
            break;
        glint->parent_idx = arrow->index;
        glint->shot_effect.parent_class_id = TCls_Shot;
        glint->shot_effect.parent_model = arrow->model;
        // The effect element does no damage. Use its hit-type byte for a staggered fade.
        glint->shot_effect.hit_type = 1 + min(16, (int)(get_gameturn() - arrow->creation_turn) / 2);
        glint->anim_speed = 0;
    }
}

static TbBool piercing_move(struct Thing *arrow, struct Coord3d *end, const struct ShotConfigStats *stats)
{
    const HitTargetFlags targets = hit_type_to_hit_targets(arrow->shot.hit_type);
    const struct Coord3d start = arrow->mappos;
    const int steps = 1 + get_chessboard_distance(&start, end) / 64;
    for (int s = 1; s <= steps; ++s)
    {
        struct Coord3d p = start;
        p.x.val += (end->x.val - start.x.val) * s / steps;
        p.y.val += (end->y.val - start.y.val) * s / steps;
        p.z.val += (end->z.val - start.z.val) * s / steps;
        if (thing_in_wall_at(arrow, &p))
        {
            *end = p;
            break;
        }
        for (;;)
        {
            struct Thing *victim = get_thing_collided_with_at_satisfying_filter(arrow, &p, piercing_target, targets, arrow->index);
            if (thing_is_invalid(victim))
                break;
            const int before = arrow->shot.wind_count;
            const struct Coord3d last = victim->mappos;
            shot_hit_creature_at(arrow, victim, &p);
            if (!thing_exists(arrow))
                return true;
            if (arrow->shot.wind_count >= 4)
            {
                p.x.val = last.x.val;
                p.y.val = last.y.val;
                arrow_wake(arrow, &p, stats);
                delete_thing_structure(arrow, 0);
                return true;
            }
            if (arrow->shot.wind_count == before)
            {
                // A dodge or reflection is not a hit. Never retry it in the same step.
                arrow_wake(arrow, end, stats);
                return false;
            }
        }
    }
    arrow_wake(arrow, end, stats);
    return false;
}

/**
 * Processes hitting another thing.
 *
 * @param shotng The thing to be moved.
 * @param nxpos Next position of the thing.
 * @return Gives true if the shot hit something and was destroyed.
 *     If the shot wasn't detonated, then the function returns false.
 * @note This function may delete the thing given in parameter.
 */
TbBool shot_hit_something_while_moving(struct Thing *shotng, struct Coord3d *nxpos)
{
    SYNCDBG(18,"Starting for %s index %d, hit type %d",thing_model_name(shotng),(int)shotng->index, (int)shotng->shot.hit_type);
    const struct ShotConfigStats *stats = get_shot_model_stats(shotng->model);
    if (flag_is_set(stats->model_flags, ShMF_PiercingArrow))
        return piercing_move(shotng, nxpos, stats);
    struct Thing* targetng = INVALID_THING;
    HitTargetFlags hit_targets = hit_type_to_hit_targets(shotng->shot.hit_type);
    /* A swing can start inside a flying opponent and leave its hitbox on
     * the first step. Test contact at the origin before tracing the swing. */
    if ((shotng->model == ShM_SwingSword || shotng->model == ShM_SwingFist) && shotng->shot.target_idx > 0)
    {
        struct Thing *aim = thing_get(shotng->shot.target_idx);
        if (thing_exists(aim) && thing_is_creature(aim) &&
            (!shotng->parent_idx || aim->parent_idx != shotng->parent_idx) &&
            thing_on_thing_at(shotng, &shotng->mappos, aim) &&
            collide_filter_thing_is_shootable(aim, get_parent_thing(shotng), hit_targets, 0))
        {
            struct Coord3d contact = shotng->mappos;
            return shot_hit_shootable_thing_at(shotng, aim, &contact);
        }
    }
    targetng = get_thing_collided_with_at_satisfying_filter(shotng, nxpos, collide_filter_thing_is_shootable, hit_targets, 0);
    if (thing_is_invalid(targetng)) {
        return false;
    }
    SYNCDBG(18,"The %s index %d, collided with %s index %d",thing_model_name(shotng),(int)shotng->index,thing_model_name(targetng),(int)targetng->index);
    return shot_hit_shootable_thing_at(shotng, targetng, nxpos);
}

TngUpdateRet move_shot(struct Thing *shotng)
{
    SYNCDBG(18,"Starting for %s index %d",thing_model_name(shotng),(int)shotng->index);
    TRACE_THING(shotng);

    struct Coord3d pos;
    TbBool move_allowed = get_thing_next_position(&pos, shotng);
    if (shotng->model == get_id(shot_desc,"SHOT_NECROTIC_BLAST"))
    {
        // Add the difference between consecutive helix offsets to the normal
        // step. Walls, targets and rebounds see exactly the rendered flight.
        const int step = get_shot_model_stats(shotng->model)->health - shotng->health - 1;
        const int phase = (step & 7) * 256;
        const int lateral = (72 * (LbSinL(phase+256) - LbSinL(phase))) / 65536;
        const int normal = shotng->move_angle_xy + DEGREES_90;
        pos.x.val += distance_with_angle_to_coord_x(lateral,normal);
        pos.y.val += distance_with_angle_to_coord_y(lateral,normal);
        pos.z.val += (72 * (LbCosL(phase) - LbCosL(phase+256))) / 65536;
    }
    if (world_boss_seal_at(&pos))
    {
        /* Absorb before hit scripts, blast splash or penetration. */
        create_effect(&shotng->mappos,TngEff_RoomSparkeMedium,shotng->owner);
        delete_thing_structure(shotng,0);
        return TUFRet_Deleted;
    }
    if (shotng->model==ShM_Fireball || shotng->model==ShM_Firebomb)
        vault_fire(thing_get(shotng->parent_idx),shotng->model,&shotng->mappos,&pos);
    struct ShotConfigStats* shotst = get_shot_model_stats(shotng->model);
    if (!(shotst->model_flags & ShMF_NoHit))
    {
        if (shot_hit_something_while_moving(shotng, &pos))
        {
            if ( (!flag_is_set(shotst->model_flags,ShMF_Penetrating)) || (!thing_exists(shotng)) ) // Shot may have been destroyed when it hit something
            {
                return TUFRet_Deleted;
            }
        }
    }
    if (flag_is_set(shotng->movement_flags,TMvF_GoThroughWalls))
    {
      if ((shotst->model_flags & ShMF_StrengthBased) && thing_in_wall_at(shotng, &pos)) {
          if (shot_hit_door_at(shotng, &pos)) {
              return TUFRet_Deleted;
          }
      }
    } else
    {
      if ((!move_allowed) || thing_in_wall_at(shotng, &pos)) {
          if (shot_hit_wall_at(shotng, &pos)) {
              return TUFRet_Deleted;
          }
      }
    }
    move_thing_in_map(shotng, &pos);
    return TUFRet_Modified;
}

static void affect_nearby_friends_with_alarm(struct Thing *traptng)
{
    SYNCDBG(8,"Starting");
    if (is_neutral_thing(traptng)) {
        return;
    }
    struct Dungeon *dungeon;
    unsigned long k;
    int i;
    dungeon = get_players_num_dungeon(traptng->owner);
    /* endless worlds: the heroes' alarms in their outposts and fortresses are at their strongest, calling heroes
       from three times as far (2026-11-08) */
    MapCoordDelta alarm_reach = (world_mode_active() && (traptng->owner == PLAYER_GOOD)) ? 3 * 4096 : 4096;
    alarm_reach = alarm_reach * (100 + world_alarm_reach_percent(traptng->owner)) / 100; /* endless: the Alarm Trap's level */
    k = 0;
    i = dungeon->creatr_list_start;
    while (i != 0)
    {
        struct CreatureControl *cctrl;
        struct Thing *thing;
        thing = thing_get(i);
        TRACE_THING(thing);
        cctrl = creature_control_get_from_thing(thing);
        if (creature_control_invalid(cctrl))
        {
            ERRORLOG("Jump to invalid creature detected");
            break;
        }
        i = cctrl->players_next_creature_idx;
        // Thing list loop body
        if (!thing_is_picked_up(thing) && !user_controls_thing(ANY_USER, thing, UCT_Direct | UCT_PossessionEntryZoom) &&
            !creature_is_being_unconscious(thing) && !creature_is_kept_in_custody(thing) &&
            (cctrl->combat_flags == 0) && !creature_is_dragging_something(thing) && !creature_is_dying(thing) && !creature_is_leaving_and_cannot_be_stopped(thing))
        {
            struct CreatureStateConfig *stati;
            stati = get_thing_state_info_num(get_creature_state_besides_interruptions(thing));
            if (stati->react_to_cta && (get_chessboard_distance(&traptng->mappos, &thing->mappos) < alarm_reach))
            {
                creature_mark_if_woken_up(thing);
                if (external_set_thing_state(thing, CrSt_ArriveAtAlarm))
                {
                    if (setup_person_move_to_position(thing, traptng->mappos.x.stl.num, traptng->mappos.y.stl.num, 0))
                    {
                        thing->continue_state = CrSt_ArriveAtAlarm;
                        cctrl->alarm_over_turn = get_gameturn() + 800;
                        cctrl->alarm_stl_x = traptng->mappos.x.stl.num;
                        cctrl->alarm_stl_y = traptng->mappos.y.stl.num;
                    }
                }
            }
        }
        // Thing list loop body ends
        k++;
        if (k > CREATURES_COUNT)
        {
            ERRORLOG("Infinite loop detected when sweeping creatures list");
            break;
        }
    }
}

// Interpolate toward the launch-time aim point. The extra vertical step gives
// z(t) = linear(t) + 4 * rise * t * (1-t), using only integer simulation math.
static TngUpdateRet update_thrown_rock(struct Thing *rock)
{
    const int n = max(1, rock->shot.dexterity);
    const int left = max(1, rock->health);
    const struct Coord3d start = rock->mappos;
    const struct Coord3d aim = rock->shot.originpos;
    const int dx = (aim.x.val - start.x.val) / left;
    const int dy = (aim.y.val - start.y.val) / left;
    const int dz = (aim.z.val - start.z.val) / left + 4 * min(360, 24*n) * (left-1) / (n*n);
    const int steps = 1 + max(max(abs(dx), abs(dy)), abs(dz)) / 64;
    const HitTargetFlags targets = hit_type_to_hit_targets(THit_CrtrsOnlyNotOwn);
    struct Coord3d pos = start;
    for (int s = 1; s <= steps; ++s)
    {
        struct Coord3d p = start;
        p.x.val += dx * s / steps;
        p.y.val += dy * s / steps;
        p.z.val += dz * s / steps;
        if (thing_in_wall_at(rock, &p))
            break;
        pos = p;
        struct Thing *victim = get_thing_collided_with_at_satisfying_filter(rock, &p,
            collide_filter_thing_is_shootable, targets, 0);
        if (!thing_is_invalid(victim) && thing_is_creature(victim) && victim->index != rock->parent_idx)
        {
            move_thing_in_map(rock, &pos);
            earth_rock_effect(&pos, rock->owner, NULL);
            if (!(get_creature_model_flags(victim) & CMF_ImmuneToBoulder))
                shot_hit_creature_at(rock, victim, &pos);
            if (thing_exists(rock))
                delete_thing_structure(rock, 0);
            return TUFRet_Deleted;
        }
        if (s == steps && --rock->health > 0)
        {
            move_thing_in_map(rock, &pos);
            return TUFRet_Modified;
        }
    }
    earth_rock_effect(&pos, rock->owner, NULL);
    delete_thing_structure(rock, 0);
    return TUFRet_Deleted;
}

/* Endless world: a spell cast at one slab measures centres. Combat distance
 * normally deducts both hitboxes, which lets a large opponent extend the spell. */
TbBool wisp_shock_reaches(const struct Thing *caster, const struct Thing *target)
{
    const long reach = STL_PER_SLB * COORD_PER_STL;
    return get_chessboard_distance(&caster->mappos,&target->mappos) <= reach &&
        get_2d_distance_squared(&caster->mappos,&target->mappos) <= reach*reach;
}

/* Each stationary effect carries one straight run. The renderer makes its
 * filaments locally, so dropping a visual never drops a hit. */
static void wisp_arc(const struct Thing *shot, const struct Coord3d *start, const struct Coord3d *end)
{
    int model = -get_shot_model_stats(shot->model)->effect_id;
    if (model <= 0)
        return;
    /* The bolt travels at target height. Lead its first stroke down from the
     * flying caster's core, including when the victim is right beside it. */
    struct Coord3d from = *start;
    if (start->x.val == shot->shot.originpos.x.val && start->y.val == shot->shot.originpos.y.val)
        from.z.val = shot->shot.originpos.z.val;
    struct Thing *arc = create_effect_element(&from,model,shot->owner);
    if (thing_exists(arc))
        arc->shot.originpos = *end;
}

static HitTargetFlags wisp_enemy(const struct Thing *t, const struct Thing *caster, HitTargetFlags flags, long idx)
{
    const struct Thing *shot = thing_get(idx);
    if (!thing_is_creature(t) || !players_are_enemies(shot->owner,t->owner) || world_boss_spares(t,shot->owner))
        return 0;
    if (get_shot_model_stats(shot->model)->update_logic == ShUL_WispShock &&
        !wisp_shock_reaches(shot,t))
        return 0;
    return piercing_target(t,caster,flags,idx);
}

/* Resolve Shock in one turn. The bolt sweeps short steps, reflecting at
 * walls and remembering every contact, including dodges and immunities. */
static TngUpdateRet update_wisp_shot(struct Thing *shot, const struct ShotConfigStats *st)
{
    const TbBool shock = st->update_logic == ShUL_WispShock;
    struct Thing *aim = thing_get(shot->shot.target_idx);
    const TbBool aimed = shock && thing_exists(aim) && aim->creation_turn <= shot->creation_turn;
    const HitTargetFlags flags = hit_type_to_hit_targets(shot->shot.hit_type);
    struct Coord3d start = shot->mappos;
    struct Coord3d pos = start;
    struct ComponentVector v;
    angles_to_vector(shot->move_angle_xy,shot->move_angle_z,st->speed,&v);
    if (aimed)
    {
        if (!wisp_shock_reaches(shot,aim))
            goto done;
        v.x = aim->mappos.x.val-start.x.val;
        v.y = aim->mappos.y.val-start.y.val;
        v.z = aim->mappos.z.val+aim->clipbox_size_z/2-start.z.val;
    }
    const int steps = max(1,(st->speed+47)/48);
    for (int i=1; i<=steps; ++i)
    {
        struct Coord3d next = pos;
        next.x.val += v.x*i/steps - v.x*(i-1)/steps;
        next.y.val += v.y*i/steps - v.y*(i-1)/steps;
        next.z.val += v.z*i/steps - v.z*(i-1)/steps;
        if (world_boss_seal_at(&next))
            break;
        if (thing_in_wall_at(shot,&next))
        {
            if (shock)
            {
                wisp_arc(shot,&start,&pos);
                shot_hit_door_at(shot,&next);
                goto done;
            }
            struct Coord3d side = pos;
            side.x = next.x;
            const TbBool block_x = thing_in_wall_at(shot,&side);
            side = pos;
            side.y = next.y;
            const TbBool block_y = thing_in_wall_at(shot,&side);
            if (!block_x && !block_y && v.z)
                break;
            wisp_arc(shot,&start,&pos);
            start = pos;
            move_thing_in_map(shot,&pos);
            if (block_x || !block_y) v.x = -v.x;
            if (block_y || !block_x) v.y = -v.y;
            shot->move_angle_xy = LbArcTanAngle(v.x,v.y) & ANGLE_MASK;
            continue;
        }
        pos = next;
        if (aimed)
        {
            if (i < steps)
                continue;
            wisp_arc(shot,&start,&pos);
            if (thing_is_creature(aim) ? wisp_enemy(aim,get_parent_thing(shot),flags,shot->index) :
                thing_is_shootable(aim,shot->owner,flags))
                shot_hit_shootable_thing_at(shot,aim,&pos);
            goto done;
        }
        for (;;)
        {
            struct Thing *victim = get_thing_collided_with_at_satisfying_filter(shot,&pos,wisp_enemy,flags,shot->index);
            if (thing_is_invalid(victim))
                break;
            if (shock)
            {
                pos = victim->mappos;
                pos.z.val += victim->clipbox_size_z/2;
                wisp_arc(shot,&start,&pos);
                shot_hit_creature_at(shot,victim,&pos);
                goto done;
            }
            if (!wind_list_add(shot,creature_control_get_from_thing(victim)->index))
                goto done;
            shot_hit_creature_at(shot,victim,&pos);
            if (!thing_exists(shot))
                return TUFRet_Deleted;
        }
        if (i == steps && !shock && --shot->health > 0)
        {
            wisp_arc(shot,&start,&pos);
            move_thing_in_map(shot,&pos);
            return TUFRet_Modified;
        }
    }
    wisp_arc(shot,&start,&pos);
done:
    if (thing_exists(shot))
        delete_thing_structure(shot,0);
    return TUFRet_Deleted;
}

TngUpdateRet update_shot(struct Thing *thing)
{
    struct Thing *target;
    struct Coord3d pos1;
    struct Coord3d pos2;
    struct CoordDelta3d dtpos;
    SYNCDBG(18,"Starting for index %d, model %d",(int)thing->index,(int)thing->model);
    TRACE_THING(thing);
    TbBool hit = false;
    struct ShotConfigStats* shotst = get_shot_model_stats(thing->model);
    if (shotst->update_logic == ShUL_WispShock || shotst->update_logic == ShUL_WispBolt)
        return update_wisp_shot(thing, shotst);
    if (shotst->update_logic == ShUL_ThrownRock)
        return update_thrown_rock(thing);
    if (thing->model == ShM_FlameBreathe)
        world_ice_fire_hit(thing, &thing->mappos);
    if (shotst->shot_sound != 0)
    {
        if (!S3DEmitterIsPlayingSample(thing->snd_emitter_id, shotst->shot_sound))
            thing_play_sample(thing, shotst->shot_sound, NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
    }
    if (!(shotst->model_flags & ShMF_NoAirDamage))
    {
        thing->health--;
    }
    if (thing->health < 0)
    {
        hit = true;
    } else
    {
        long i;
        if (shotst->model_flags & ShMF_Navigable) //Navigable shot property combines with other shots.
        {
            target = thing_get(thing->shot.target_idx);
            struct ComponentVector cvect;
            if ((thing_exists(target)) && (target->class_id == TCls_Creature) && !thing_is_picked_up(target) && !creature_is_being_unconscious(target))
            {
                pos2.x.val = target->mappos.x.val;
                pos2.y.val = target->mappos.y.val;
                pos2.z.val = target->mappos.z.val;
                pos2.z.val += (target->clipbox_size_z >> 1);
                thing->move_angle_xy = get_angle_xy_to(&thing->mappos, &pos2);
                thing->move_angle_z = get_angle_yz_to(&thing->mappos, &pos2);
                angles_to_vector(thing->move_angle_xy, thing->move_angle_z, shotst->speed, &cvect);
                dtpos.x.val = cvect.x - thing->veloc_base.x.val;
                dtpos.y.val = cvect.y - thing->veloc_base.y.val;
                dtpos.z.val = cvect.z - thing->veloc_base.z.val;
                cvect.x = dtpos.x.val;
                cvect.y = dtpos.y.val;
                cvect.z = dtpos.z.val;
                i = LbSqrL(dtpos.x.val*(long)dtpos.x.val + dtpos.y.val*(long)dtpos.y.val + dtpos.z.val*(long)dtpos.z.val);
                if (i > 128)
                {
                  dtpos.x.val = ((long)cvect.x << 7) / i;
                  dtpos.y.val = ((long)cvect.y << 7) / i;
                  dtpos.z.val = ((long)cvect.z << 7) / i;
                  cvect.x = dtpos.x.val;
                  cvect.y = dtpos.y.val;
                  cvect.z = dtpos.z.val;
                }
                thing->veloc_push_add.x.val += cvect.x;
                thing->veloc_push_add.y.val += cvect.y;
                thing->veloc_push_add.z.val += cvect.z;
                thing->state_flags |= TF1_PushAdd;
            }
        }
        if (shotst->model_flags & ShMF_AlarmsUnits)
        {
            affect_nearby_friends_with_alarm(thing);
        }
        if (shotst->model_flags & ShMF_Boulder)
        {
            if (apply_wallhug_force_to_boulder(thing))
                hit = true;
        }
        if (shotst->visual.effect_model != 0)
        {
            if ((shotst->visual.shot_health == 0) ||
                ((shotst->visual.shot_health > 0) && ((shotst->health - thing->health) <= shotst->visual.shot_health)) ||
                ((shotst->visual.shot_health < 0) && ((thing->health - shotst->health) <= shotst->visual.shot_health)))
            {
                for (i = shotst->visual.amount; i > 0; i--)
                {
                    pos1.x.val = thing->mappos.x.val - THING_RANDOM(thing, shotst->visual.random_range) + (shotst->visual.random_range / 2);
                    pos1.y.val = thing->mappos.y.val - THING_RANDOM(thing, shotst->visual.random_range) + (shotst->visual.random_range / 2);
                    pos1.z.val = thing->mappos.z.val - THING_RANDOM(thing, shotst->visual.random_range) + (shotst->visual.random_range / 2);
                    if (shotst->visual.effect_model != 0)
                    {
                        create_used_effect_or_element(&pos1, shotst->visual.effect_model, thing->owner, thing->index);
                    }
                }
            }
        }
        if (shotst->periodical > 0) {
            unsigned short frequency = shotst->periodical;
            if (((get_gameturn() + thing->index) % frequency) == 0) {
                detonate_shot(thing, false);
            }
        }
        switch (shotst->update_logic)
        {
            case ShUL_Lightning:
                /* (this machine's flash for its own creature's lightning: local_ui.c) */
                break;
            case ShUL_Wind:
                affect_nearby_enemy_creatures_with_wind(thing);
                break;
            case ShUL_Grenade:
                thing->move_angle_xy = (thing->move_angle_xy + DEGREES_20) & ANGLE_MASK;
                break;
            case ShUL_GodLightning:
                draw_god_lightning(thing);
                /* (this machine's palette: local_ui.c) */
                break;
            case ShUL_Lizard:
                thing->move_angle_xy = (thing->move_angle_xy + DEGREES_20) & ANGLE_MASK;
                int skill = thing->shot_lizard.range;
                target = thing_get(thing->shot_lizard.target_idx);
                if (thing_is_invalid(target)) break;
                MapCoordDelta dist;
                if (skill <= 35)
                {
                    dist = get_2d_distance(&thing->mappos, &target->mappos);
                    if (dist <= 260) hit = true;
                }
                else
                {
                    struct Coord3d target_pos;
                    target_pos.x.val = thing->shot_lizard.x;
                    target_pos.y.val = thing->shot_lizard.posint * game.conf.crtr_conf.sprite_size;
                    target_pos.z.val = target->mappos.z.val;
                    dist = get_2d_distance(&thing->mappos, &target_pos);
                    if (dist <= 260) hit = true;
                }
                break;
            case ShUL_GodLightBall:
                update_god_lightning_ball(thing);
                break;
            case ShUL_TrapTNT:
                thing->mappos.z.val = 0;
                break;
            case ShUL_TrapLightning:
                if (((get_gameturn() - thing->creation_turn) % 16) == 0)
                {
                  god_lightning_choose_next_creature(thing);
                  target = thing_get(thing->shot.target_idx);
                  if (thing_exists(target))
                  {
                      shotst = get_shot_model_stats(ShM_GodLightBall);
                      draw_lightning(&thing->mappos,&target->mappos, shotst->effect_spacing, shotst->effect_id);
                      /* endless: the trap's level: a second bolt, a chain */
                      world_trap_lightning_extras(thing, target, shotst->damage, get_shot_model_stats(thing->model)->max_range,
                          shotst->effect_spacing, shotst->effect_id);
                      /* (endless: Keepsakes' electric resistance) */
                      apply_spell_damage_and_display_health(target,
                          world_keepsake_resist(target, WksP_ElectricRes, shotst->damage), thing->owner);
                  }
                }
                break;
        default:
            if (shotst->update_logic < 0)
                luafunc_thing_update_func(shotst->update_logic, thing);

            // All shots that do not require special processing
            break;
        }
    }
    if (!thing_exists(thing)) {
        WARNLOG("Thing disappeared during update");
        return TUFRet_Deleted;
    }
    if (hit) {
        detonate_shot(thing, true);
        return TUFRet_Deleted;
    }
    return move_shot(thing);
}

struct Thing *create_shot(struct Coord3d *pos, ThingModel model, unsigned short owner)
{
    if ( !i_can_allocate_free_thing_structure(TCls_Shot) )
    {
        ERRORDBG(3,"Cannot create shot %d (%s) for player %d. There are too many things allocated.",(int)model,shot_code_name(model),(int)owner);
        erstat_inc(ESE_NoFreeThings);
        return INVALID_THING;
    }
    struct ShotConfigStats* shotst = get_shot_model_stats(model);
    struct Thing* thing = allocate_free_thing_structure(TCls_Shot);
    if (thing->index == 0) {
        ERRORDBG(3,"Should be able to allocate shot %d (%s) for player %d, but failed.",(int)model,shot_code_name(model),(int)owner);
        erstat_inc(ESE_NoFreeThings);
        return INVALID_THING;
    }
    thing->creation_turn = get_gameturn();
    thing->class_id = TCls_Shot;
    thing->model = model;
    memcpy(&thing->mappos,pos,sizeof(struct Coord3d));
    // save the origin of the shot
    memcpy(&thing->shot.originpos,pos,sizeof(struct Coord3d));
    thing->parent_idx = thing->index;
    thing->owner = owner;
    thing->bounce_angle = shotst->bounce_angle;
    thing->fall_acceleration = shotst->fall_acceleration;
    thing->inertia_floor = shotst->inertia_floor;
    thing->inertia_air = shotst->inertia_air;
    thing->movement_flags ^= (thing->movement_flags ^ TMvF_ZeroVerticalVelocity * shotst->soft_landing) & TMvF_ZeroVerticalVelocity;
    set_thing_draw(thing, shotst->sprite_anim_idx, 256, shotst->sprite_size_max, 0, -1, ODC_Default);
    thing->rendering_flags ^= (thing->rendering_flags ^ TRF_Unshaded * shotst->unshaded) & TRF_Unshaded;
    thing->rendering_flags ^= thing->rendering_flags ^ ((thing->rendering_flags ^ TRF_Transpar_8 * shotst->animation_transparency) & (TRF_Transpar_Flags));
    thing->rendering_flags ^= (thing->rendering_flags ^ ((shotst->model_flags & ShMF_HiddenProjectile) != 0)) & TRF_Invisible;
    thing->clipbox_size_xy = shotst->size_xy;
    thing->clipbox_size_z = shotst->size_z;
    thing->solid_size_xy = shotst->size_xy;
    thing->solid_size_z = shotst->size_z;
    thing->shot.damage = shotst->damage;
    thing->shot.dexterity = 255;
    thing->health = shotst->health;
    if (shotst->light_radius)
    {
        struct InitLight ilght;
        memset(&ilght, 0, sizeof(struct InitLight));
        memcpy(&ilght.mappos,&thing->mappos,sizeof(struct Coord3d));
        ilght.radius = shotst->light_radius;
        ilght.intensity = shotst->light_intensity;
        ilght.is_dynamic = 1;
        ilght.flags = shotst->light_flags;
        thing->light_id = light_create_light(&ilght);
        if (thing->light_id == 0) {
            // Being out of free lights is quite common - so info instead of warning here
            SYNCDBG(8,"Cannot allocate dynamic light to %s.",thing_model_name(thing));
        }
    }
    place_thing_in_mapwho(thing);
    add_thing_to_its_class_list(thing);
    return thing;
}

static TngUpdateRet affect_thing_by_wind(struct Thing *thing, ModTngFilterParam param)
{
    SYNCDBG(18,"Starting for %s index %d",thing_model_name(thing),(int)thing->index);
    if (thing->index == param->secondary_number) {
        return TUFRet_Unchanged;
    }
    struct Thing *shotng = (struct Thing *)param->tertiary_pointer;
    struct ShotConfigStats *shotst = get_shot_model_stats(shotng->model);
    if ((thing->index == shotng->index) || (thing->index == shotng->parent_idx)) {
        return TUFRet_Unchanged;
    }
    // param->primary_number = 2048 from affect_nearby_enemy_creatures_with_wind
    long blow_distance = param->primary_number;
    // calculate max distance
    int maxdistance = shotst->health * shotst->speed;
    MapCoordDelta creature_distance = INT32_MAX;
    TbBool apply_velocity = false;
    switch (thing->class_id)
    {
        case TCls_Creature:
        {
            if (!thing_is_picked_up(thing) && !creature_is_being_unconscious(thing))
            {
                struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
                TbBool creatureAlreadyAffected = false;

                // distance between creature and actual position of the projectile
                creature_distance = get_chessboard_distance(&shotng->mappos, &thing->mappos) + 1;

                // if weight-affect-push-rule is on
                if (game.conf.rules[thing->owner].magic.weight_calculate_push > 0)
                {
                    long weight = compute_creature_weight(thing);
                    //max push distance
                    blow_distance = maxdistance - (maxdistance - weight_calculated_push_strenght(weight, maxdistance));
                    // distance between startposition and actual position of the projectile
                    int origin_distance = get_chessboard_distance(&shotng->shot.originpos, &thing->mappos) + 1;
                    creature_distance = origin_distance;

                    // Check the the spell instance for already affected creatures
                    if (wind_list_has(shotng, cctrl->index))
                    {
                        creatureAlreadyAffected = true;
                        set_flag(cctrl->spell_flags, CSAfF_Wind);
                    }
                }
                if ((creature_distance < blow_distance) && !creature_is_immune_to_spell_effect(thing, CSAfF_Wind) && !creatureAlreadyAffected)
                {
                    set_start_state(thing);
                    cctrl->idle.start_gameturn = get_gameturn();
                    apply_velocity = true;
                    set_flag(cctrl->spell_flags, CSAfF_Wind);
                } // If weight_affect_push_rule is on.
                else if (game.conf.rules[thing->owner].magic.weight_calculate_push > 0 && creature_distance >= blow_distance && !creatureAlreadyAffected)
                {
                    // Add creature index to the shot's list of wind affected creatures (until it is full).
                    wind_list_add(shotng, cctrl->index);
                }
            }
            break;
        }
        case TCls_EffectElem:
        {
            if (!thing_is_picked_up(thing))
            {
                struct EffectElementConfigStats *eestat = get_effect_element_model_stats(thing->model);
                creature_distance = get_chessboard_distance(&shotng->mappos, &thing->mappos) + 1;
                if ((creature_distance < blow_distance) && eestat->affected_by_wind)
                {
                    apply_velocity = true;
                }
            }
            break;
        }
        case TCls_Shot:
        {
            if (!thing_is_picked_up(thing))
            {
                struct ShotConfigStats *thingshotst = get_shot_model_stats(shotng->model);
                creature_distance = get_chessboard_distance(&shotng->mappos, &thing->mappos) + 1;
                if ((creature_distance < blow_distance) && !(thingshotst->model_flags & ShMF_WindImmune))
                {
                    apply_velocity = true;
                }
            }
            break;
        }
        case TCls_Effect:
        {
            if (!thing_is_picked_up(thing))
            {
                struct EffectConfigStats *effcst = get_effect_model_stats(thing->model);
                creature_distance = get_chessboard_distance(&shotng->mappos, &thing->mappos) + 1;
                if ((creature_distance < blow_distance) && effcst->affected_by_wind)
                {
                    apply_velocity = true;
                }
            }
            break;
        }
    }
    if (apply_velocity)
    {
        struct ComponentVector wind_push;
        wind_push.x = (shotng->veloc_base.x.val * blow_distance) / creature_distance;
        wind_push.y = (shotng->veloc_base.y.val * blow_distance) / creature_distance;
        wind_push.z = (shotng->veloc_base.z.val * blow_distance) / creature_distance;
        SYNCDBG(8,"Applying (%d,%d,%d) to %s index %d",(int)wind_push.x,(int)wind_push.y,(int)wind_push.z,thing_model_name(thing),(int)thing->index);
        apply_transitive_velocity_to_thing(thing, &wind_push);
        thing->pushed_by_player = shotng->owner;
        thing->last_turn_pushed = get_gameturn();
        return TUFRet_Modified;
    }
    return TUFRet_Unchanged;
}

void affect_nearby_enemy_creatures_with_wind(struct Thing *shotng)
{
    Thing_Modifier_Func do_cb;
    struct CompoundTngFilterParam param;
    param.plyr_idx = -1;
    param.class_id = 0;
    param.model_id = 0;
    param.primary_number = 2048;
    param.secondary_number = shotng->parent_idx;
    param.tertiary_pointer = shotng;
    do_cb = affect_thing_by_wind;
    do_to_things_with_param_spiral_near_map_block(&shotng->mappos, param.primary_number-COORD_PER_STL, do_cb, &param);
}

struct Thing* script_process_new_shot(ThingModel tngmodel, TbMapLocation location, PlayerNumber owner, ThingIndex target, int hittype)
{
    struct Coord3d pos;
    if (!get_coords_at_location(&pos, location, false))
    {
        ERRORLOG("Couldn't find location %d to create %s", (int)location, thing_class_and_model_name(TCls_Shot, tngmodel));
        return INVALID_THING;
    }
    struct Thing* thing = create_shot(&pos, tngmodel, owner);
    if (thing_is_invalid(thing))
    {
        ERRORLOG("Couldn't create shot at %d %s", (int)location, thing_class_and_model_name(TCls_Shot, tngmodel));
        return INVALID_THING;
    }
    thing->shot.hit_type = hittype;
    thing->shot.target_idx = target;

    // Try to move thing out of the solid wall if it's inside one
    if (thing_in_wall_at(thing, &thing->mappos))
    {
        if (!move_creature_to_nearest_valid_position(thing)) {
            ERRORLOG("The %s was created in wall, removing", thing_model_name(thing));
            delete_thing_structure(thing, 0);
            return INVALID_THING;
        }
    }
    return thing;
}

long apply_wallhug_force_to_boulder(struct Thing *thing)
{
  unsigned short angle;
  int collide;
  unsigned short new_angle;
  struct Coord3d pos2;
  struct Coord3d pos;
  struct ShotConfigStats *shotst = get_shot_model_stats(thing->model);
  short speed = shotst->speed;
  pos.x.val = move_coord_with_angle_x(thing->mappos.x.val,speed,thing->move_angle_xy);
  pos.y.val = move_coord_with_angle_y(thing->mappos.y.val,speed,thing->move_angle_xy);
  pos.z.val = thing->mappos.z.val;
  if ( (GAME_RANDOM(8) == 0) && (!thing->velocity.z.val ) )
  {
    if ( thing_touching_floor(thing) )
    {
      if (!(subtile_has_lava_on_top(thing->mappos.x.stl.num, thing->mappos.y.stl.num) ||
            subtile_has_water_on_top(thing->mappos.x.stl.num, thing->mappos.y.stl.num) ||
            subtile_has_abyss_on_top(thing->mappos.x.stl.num, thing->mappos.y.stl.num)))
      {
        thing->veloc_push_add.z.val += 48;
        thing->state_flags |= TF1_PushAdd;
      }
    }
  }
  if ( thing_in_wall_at(thing, &pos) )
  {
    long blocked_flags = get_thing_blocked_flags_at(thing, &pos);
    if ( blocked_flags & SlbBloF_WalledX )
    {
      angle = thing->move_angle_xy;
      if ( (angle) && (angle <= ANGLE_SOUTH) )
        collide = process_boulder_collision(thing, &pos, 1, 0);
      else
        collide = process_boulder_collision(thing, &pos, -1, 0);
    }
    else if ( blocked_flags & SlbBloF_WalledY )
    {
      angle = thing->move_angle_xy;
      if ( (angle <= ANGLE_EAST) || (angle > ANGLE_WEST) )
        collide = process_boulder_collision(thing, &pos, 0, -1);
      else
        collide = process_boulder_collision(thing, &pos, 0, 1);
    }
    else
    {
      collide = 0;
    }
    if ( collide != 1 )
    {
      if ( (thing->model != ShM_SolidBoulder) && (collide == 0) )
      {
        thing->health -= game.conf.rules[thing->owner].gameplay.boulder_reduce_health_wall;
      }
      slide_thing_against_wall_at(thing, &pos, blocked_flags);
      if ( blocked_flags & SlbBloF_WalledX )
      {
        angle = thing->move_angle_xy;
        if ( (angle) && ( (angle <= ANGLE_EAST) || (angle > ANGLE_WEST) ) )
        {
          MapCoord y = thing->mappos.y.val;
          pos2.x.val = thing->mappos.x.val;
          pos2.z.val = 0;
          pos2.y.val = y - STL_PER_SLB * speed;
          pos2.z.val = get_thing_height_at(thing, &pos2);
          new_angle = (thing_in_wall_at(thing, &pos2) < 1) ? ANGLE_NORTH : ANGLE_SOUTH;
        }
        else
        {
          pos2.x.val = thing->mappos.x.val;
          pos2.z.val = 0;
          pos2.y.val = thing->mappos.y.val + STL_PER_SLB * speed;
          pos2.z.val = get_thing_height_at(thing, &pos2);
          new_angle = (thing_in_wall_at(thing, &pos2) < 1) ? ANGLE_SOUTH : ANGLE_NORTH;
        }
      }
      else if ( blocked_flags & SlbBloF_WalledY )
      {
        angle = thing->move_angle_xy;
        if ( (angle) && (angle <= ANGLE_SOUTH) )
        {
          pos2.z.val = 0;
          pos2.y.val = thing->mappos.y.val;
          pos2.x.val = thing->mappos.x.val + STL_PER_SLB * speed;
          pos2.z.val = get_thing_height_at(thing, &pos2);
          new_angle = (thing_in_wall_at(thing, &pos2) < 1) ? ANGLE_EAST : ANGLE_WEST;
        }
        else
        {
          MapCoord x = thing->mappos.x.val;
          pos2.z.val = 0;
          pos2.y.val = thing->mappos.y.val;
          pos2.x.val = x - STL_PER_SLB * speed;
          pos2.z.val = get_thing_height_at(thing, &pos2);
          new_angle = (thing_in_wall_at(thing, &pos2) < 1) ? ANGLE_WEST : ANGLE_EAST;
        }
      }
      else
      {
        ERRORLOG("Cannot find boulder wall hug angle!");
        new_angle = 0;
      }
      thing->move_angle_xy = new_angle;
    }
  }
  angle = thing->move_angle_xy;
  thing->velocity.x.val = distance_with_angle_to_coord_x(shotst->speed,angle);
  thing->velocity.y.val = distance_with_angle_to_coord_y(shotst->speed,angle);
  return 0;
}

int process_boulder_collision(struct Thing *boulder, struct Coord3d *pos, int direction_x, int direction_y)
{
    unsigned short boulder_radius = (boulder->clipbox_size_xy >> 1);
    MapSubtlCoord pos_x = (pos->x.val + boulder_radius * direction_x) >> 8;
    MapSubtlCoord pos_y = (pos->y.val + boulder_radius * direction_y) >> 8;
    MapSubtlCoord stl_x = stl_slab_center_subtile(pos_x);
    MapSubtlCoord stl_y = stl_slab_center_subtile(pos_y);

    struct Room *room = subtile_room_get(stl_x, stl_y);
    if (room_exists(room))
    {
        if (flag_is_set(get_room_kind_stats(room->kind)->flags, RoCFlg_BoulderDestroys)) // Collide with Guardposts
        {
            if (room->owner != game.neutral_player_num)
            {
                struct Dungeon *dungeon = get_dungeon(room->owner);
                if (!dungeon_invalid(dungeon))
                {
                    dungeon->rooms_destroyed++; // add to player stats
                }
            }
            delete_room_slab_by(subtile_slab(stl_x), subtile_slab(stl_y), 0, boulder->owner); // destroy guardpost
            for (int16_t k = 0; k < AROUND_TILES_COUNT; k++)
            {
                create_dirt_rubble_for_dug_block(stl_x + around[k].delta_x, stl_y + around[k].delta_y, 4, room->owner);
            }
            if (boulder->model != ShM_SolidBoulder) // Solid Boulder (shot20) takes no damage when destroying guardposts
            {
                boulder->health -= game.conf.rules[boulder->owner].gameplay.boulder_reduce_health_room; // decrease boulder health
            }
            return 1; // guardpost destroyed
        }
    }
    else
    {
        if (subtile_has_door_thing_on(stl_x, stl_y)) // Collide with Doors
        {
            struct Thing *doortng = get_door_for_position(stl_x, stl_y);
            if (collide_door_and_boulder(doortng, boulder) <= 0)
            {
                return 2; // door destroyed
            }
        }
    }
    return 0; // Default: No collision OR boulder destroyed on door
}
/******************************************************************************/
#ifdef __cplusplus
}
#endif
