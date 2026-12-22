/** @file creature_shadow.c
 *     Endless Keeper: the Shadow's timed melee attacks and loss of one level.
 */
#include "pre_inc.h"
#include "creature_shadow.h"
#include <string.h>
#include "bflib_planar.h"
#include "config.h"
#include "config_creature.h"
#include "creature_control.h"
#include "creature_graphics.h"
#include "creature_instances.h"
#include "creature_senses.h"
#include "creature_states.h"
#include "creature_states_combt.h"
#include "engine_camera.h"
#include "game_legacy.h"
#include "game_merge.h"
#include "map_blocks.h"
#include "map_columns.h"
#include "map_data.h"
#include "player_data.h"
#include "power_hand.h"
#include "sound_manager.h"
#include "sounds.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "thing_stats.h"
#include "world_truce.h"
#include "post_inc.h"

enum { FadeTurns = 20, ReturnTurns = 8, MistFrames = 24 };

TbBool is_shadow(const struct Thing *t)
{
    return thing_is_creature(t) && strcmp(creature_code_name(t->model),"SHADOW") == 0;
}

static int return_turn(void)
{
    return FadeTurns + 3 * max(1,turns_per_second);
}

static int age(const struct CreatureControl *cc)
{
    return (GameTurnDelta)(get_gameturn() - cc->vanish_started);
}

TbBool shadow_hidden(const struct Thing *t)
{
    if (!thing_is_creature(t)) return false;
    const struct CreatureControl *cc = creature_control_get_from_thing(t);
    return !creature_control_invalid(cc) && cc->vanish_target && age(cc) >= FadeTurns && age(cc) < return_turn();
}

static TbBool enemy(const struct Thing *t, const struct Thing *victim)
{
    return thing_exists(victim) && thing_is_creature(victim) && victim->health > 0 &&
        !thing_is_picked_up(victim) && !creature_is_being_unconscious(victim) && !creature_is_dying(victim) &&
        players_are_enemies(t->owner,victim->owner) && !world_truce_area_spares(victim,t->owner) &&
        thing_is_shootable(victim,t->owner,HitTF_EnemyCreatures | HitTF_ArmourAffctdCreatrs);
}

/* A grant belongs to one specific follow-up, never to the creature's next
 * arbitrary collision. A failed return therefore cannot bank a free hit. */
TbBool creature_opportunity_attack(const struct Thing *attacker, CrInstance source)
{
    return source > 0 && thing_is_creature(attacker) &&
        (creature_instance_info_get(source)->instance_property_flags & InstPF_OpportunityAttack) != 0;
}

static void change_level(struct Thing *t, int delta)
{
    const struct CreatureControl *cc = creature_control_get_from_thing(t);
    const HitPoints old_max = cc->max_health, hp = t->health;
    remove_creature_score_from_owner(t);
    set_creature_level(t,cc->exp_level + delta);
    /* Round once rather than twice through permille. Preserve damage taken
     * during the drain and keep a living creature alive at one hit point. */
    if (old_max > 0 && hp > 0)
        t->health = max(1,((int64_t)hp * cc->max_health + old_max/2) / old_max);
    t->creature.health_bar_turns = 30;
}

void shadow_drain(struct Thing *victim)
{
    struct CreatureControl *cc = creature_control_get_from_thing(victim);
    if (victim->health <= 0 || (!cc->drain_until && !cc->exp_level)) return;
    if (!cc->drain_until) change_level(victim,-1);
    cc->drain_until = get_gameturn() + 10 * max(1,turns_per_second);
    if (!cc->drain_until) cc->drain_until = 1;
}

void shadow_restore(struct Thing *victim)
{
    struct CreatureControl *cc = creature_control_get_from_thing(victim);
    cc->drain_until = 0;
    if (victim->health >= 0) change_level(victim,1);
}

CrInstance shadow_weapon(const struct Thing *t, long distance)
{
    if (!is_shadow(t)) return 0;
    const struct CreatureControl *cc = creature_control_get_from_thing(t);
    struct Thing *victim = thing_get(cc->combat.battle_enemy_idx);
    if (!enemy(t,victim)) return 0;
    const struct CreatureControl *other = creature_control_get_from_thing(victim);
    const struct CreatureModelConfig *cfg = creature_stats_get_from_thing(t);
    for (int i=1; i<=2; ++i)
    {
        const CrInstance id = cfg->learned_instance_id[i];
        if (id <= 0 || !creature_instance_is_available(t,id) || !creature_instance_has_reset(t,id)) continue;
        const struct InstanceInfo *info = creature_instance_info_get(id);
        if (distance > info->range_max) continue;
        if (creature_instances_func_list[info->func_idx] != draining_swipe &&
            creature_instances_func_list[info->func_idx] != shadow_vanish) continue;
        if (creature_instances_func_list[info->func_idx] == draining_swipe && (!other->exp_level || other->drain_until)) continue;
        return id;
    }
    return 0;
}

static struct Thing *cast_target(struct Thing *t, struct CreatureControl *cc)
{
    struct Thing *v = thing_get(cc->targtng_idx);
    if (!enemy(t,v) || v->creation_turn != cc->shadow_target_birth ||
        get_combat_distance(t,v) > creature_instance_info_get(cc->instance_id)->range_max ||
        !line_of_sight_2d(&t->mappos,&v->mappos)) return NULL;
    return v;
}

long draining_swipe(struct Thing *t, int32_t *params)
{
    struct CreatureControl *cc = creature_control_get_from_thing(t);
    struct Thing *victim = cast_target(t,cc);
    cc->instance_use_turn[cc->instance_id] = get_gameturn();
    if (victim) creature_ability_strike(t,victim,cc->instance_id);
    return 0;
}

long shadow_vanish(struct Thing *t, int32_t *params)
{
    struct CreatureControl *cc = creature_control_get_from_thing(t);
    struct Thing *victim = cast_target(t,cc);
    if (!victim) return 0;
    cc->vanish_target = victim->index;
    cc->vanish_started = get_gameturn();
    const SoundSmplTblID wind = sound_manager_get_id("SHADOW_VANISH_WIND");
    if (wind > 0)
        thing_play_sample(t,wind,NORMAL_PITCH,0,3,0,4,FULL_LOUDNESS);
    cc->instance_use_turn[cc->instance_id] = get_gameturn();
    t->move_angle_xy = get_angle_xy_to(&t->mappos,&victim->mappos);
    clear_thing_acceleration(t);
    cc->move_speed = cc->orthogn_speed = 0;
    return 0;
}

static TbBool step_to(struct Thing *t, const struct Thing *origin, int angle, int distance)
{
    struct Coord3d pos = origin->mappos;
    pos.x.val += distance_with_angle_to_coord_x(distance,angle);
    pos.y.val += distance_with_angle_to_coord_y(distance,angle);
    if (map_block_invalid(get_map_block_at(pos.x.stl.num,pos.y.stl.num))) return false;
    pos.z.val = get_floor_height_at(&pos) + NORMAL_FLYING_ALTITUDE;
    if (thing_in_wall_at(t,&pos) || !line_of_sight_2d(&origin->mappos,&pos)) return false;
    move_thing_in_map(t,&pos);
    return true;
}

static TbBool behind(struct Thing *t, const struct Thing *victim)
{
    /* Try the rear arc from the centre outward. Never land across a wall. */
    static const int offsets[] = {0,128,-128,256,-256,384,-384};
    int radius = (t->clipbox_size_xy + victim->clipbox_size_xy)/2 + 32;
    for (unsigned i=0; i<sizeof(offsets)/sizeof(offsets[0]); ++i)
    {
        int angle = (victim->move_angle_xy + DEGREES_180 + offsets[i]) & ANGLE_MASK;
        if (step_to(t,victim,angle,radius))
        {
            t->move_angle_xy = get_angle_xy_to(&t->mappos,&victim->mappos);
            return true;
        }
    }
    return false;
}

/* Server creature update, before ordinary combat can turn or retarget us. */
TbBool shadow_turn(struct Thing *t, struct CreatureControl *cc)
{
    const int elapsed = age(cc);
    const int back = return_turn();
    if (elapsed >= back + ReturnTurns || creature_is_being_unconscious(t) ||
        thing_is_picked_up(t) || creature_under_spell_effect(t,CSAfF_Chicken))
    {
        cc->vanish_target = 0;
        return false;
    }
    if (elapsed < FadeTurns)
        step_to(t,t,(t->move_angle_xy + DEGREES_180) & ANGLE_MASK,16);
    if (elapsed == back)
    {
        struct Thing *v = thing_get(cc->vanish_target);
        if (enemy(t,v) && v->creation_turn == cc->shadow_target_birth && behind(t,v))
            creature_ability_strike(t,v,get_id(instance_desc,"VANISH"));
    }
    set_creature_graphic(t);
    return true;
}

TbBool shadow_animation(struct Thing *t, const struct CreatureControl *cc)
{
    int frame,action;
    if (cc->vanish_target)
    {
        int elapsed = age(cc);
        action = elapsed < return_turn() ? CGI_CastSpell : CGI_Attack;
        frame = action == CGI_Attack ? 3 + (elapsed-return_turn())*5/ReturnTurns : min(11,elapsed*12/FadeTurns);
    }
    else if (cc->instance_id && creature_instances_func_list[creature_instance_info_get(cc->instance_id)->func_idx] == draining_swipe)
    {
        action = CGI_RangedAttack;
        frame = cc->inst_turn;
    }
    else return false;
    update_creature_anim(t,0,action);
    t->current_frame = clamp(frame,0,max(0,(int)t->max_frames-1));
    t->anim_time = (int32_t)t->current_frame << 8;
    return true;
}

int shadow_mist_frame(const struct Thing *t)
{
    const struct CreatureControl *cc = creature_control_get_from_thing(t);
    if (!cc->vanish_target) return ((get_gameturn()/2) + t->index) % MistFrames;
    int elapsed = age(cc);
    if (elapsed >= return_turn()) return (elapsed-return_turn()) % MistFrames;
    if (elapsed >= FadeTurns) return -1;
    return MistFrames + elapsed*12/FadeTurns;
}
