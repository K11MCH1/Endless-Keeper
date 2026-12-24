/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_boss_roles.c
 *     Endless world: combat roles of the creatures a keeper sends to a World Boss (2026-11-30).
 * @par Purpose:
 *     The user, 2026-11-30: "Players will be able to assign combat roles to their creatures on the Creature selection
 *     of the World Boss Events panel ... The roles will need logic that changes the behavior of the creatures."
 *     The role of each creature goes to the server with the Join packet (world_boss.c keeps it beside the creature's
 *     place in its team, BOS1 saves it). Here: what each role does to the game's own combat, for a creature of a
 *     team fighting the boss and for nothing else (every hook asks world_boss_role_of, which is none outside a fight,
 *     and the enemy must be the boss).
 *     - Close Combat: the game's own choice already goes in by hand when it can reach the enemy, but on the way in it
 *       casts its ranged attacks (melee_combat_move). A Close Combat creature doesn't: it closes the distance and
 *       fights by hand.
 *     - Ranged Combat: it fights in the game's ranged combat state whenever it has a ranged attack that reaches past
 *       a blow by hand (a breath that reaches no further, as the Hell Hound's, doesn't count), uses only such
 *       attacks, and keeps between WBR_NEAR and WBR_FAR (combat distance, sizes taken off) from the boss: it backs
 *       away when the boss comes nearer and closes in when it is further. Without such an attack it falls back to the
 *       game's own combat.
 *     - Tank (template): the plan is a new taunt ability (a spell of the Tank's own: for a few seconds the boss's
 *       hunt, wb_boss_hunt, goes for the creature that cast it, before the nearest; its cooldown; an icon). Until it
 *       exists a Tank fights as Close Combat.
 *     - Support (2026-11-30, the user: "whatever their default combat role is, they will prioritise Supporting while
 *       fighting"): a Support creature that has Armour, Heal or Speed casts them on its allies at the fight, at the
 *       power and for the time of its own level, whenever one is ready and somebody needs it; else it fights as the
 *       game would have it. Heal: not those at full health; itself first when below half its health (else never
 *       itself), then the lowest health. Armour: not those under Armour; the highest armour first. Speed: not those
 *       under Speed; the nearest to the boss first. Its own cooldowns, an ally within RANGED_HEAL's reach (5120) in
 *       any direction. In possession at the fight (any creature on a team) the three are made ready instead of cast at
 *       once: the left button casts at the ally the aim is on (yellow outline, its health bar over it), the right
 *       button on the creature itself, and F leaves the creature.
 *     The full note: docs/world-boss-roles.md.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "world_boss_roles.h"
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world_boss.h"
#include "world_consecrate.h"
#include "world_misdeeds.h"
#include "config_creature.h"
#include "config_crtrstates.h"
#include "creature_control.h"
#include "creature_instances.h"
#include "creature_states.h"
#include "creature_states_combt.h"
#include "thing_creature.h"
#include "game_legacy.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_stats.h"
#include "thing_effects.h"
#include "config_magic.h"
#include "creature_senses.h"
#include "power_hand.h"
#include "packets.h"
#include "player_data.h"
#include "bflib_video.h"
#include "bflib_sound.h"
#include "bflib_datetm.h"
#include "bflib_mouse.h"
#include "bflib_planar.h"
#include "front_simple.h"
#include "thing_navigate.h"
#include "engine_redraw.h"
#include "frontend.h"
#include "bflib_sprfnt.h"
#include "kfx/renderer/RendererManager.h"
#include "bflib_keybrd.h"
#include "gui_topmsg.h"
#include "local_possession.h"
#include "world_stream.h"
#include "world_side_panel.h"
#include "ui_safe_area.h"
#include "ui_paint.h"
#include "ui_molten.h"
#include "post_inc.h"

#define WBR_MELEE_REACH 284              /* a blow by hand reaches this far (SWING_WEAPON_*'s RangeMax) */
#define WBR_NEAR (5 * COORD_PER_STL)     /* a ranged fighter backs away from the boss nearer than this ... */
#define WBR_FAR (10 * COORD_PER_STL)     /* ... and closes in further than this (or than its attacks reach) */

static const char *const wbr_names[WBR_COUNT] = {"Default", "Close Combat", "Ranged Combat", "Tank", "Support", "Healer"};
/* the game's own pictures: the sword's swing, the Fireball (the arrow's thin picture read as a stick at a chip's size),
   Armour and Heal (their ability symbols) */
static const char *const wbr_icon_instance[WBR_COUNT] = {NULL, "SWING_WEAPON_SWORD", "FIREBALL", "ARMOUR", "SPEED", "HEAL"};

const char *world_boss_role_name(int role)
{
    return ((role >= 0) && (role < WBR_COUNT)) ? wbr_names[role] : wbr_names[0];
}

int world_boss_role_valid(int role)
{
    return ((role > WBR_None) && (role < WBR_COUNT)) ? role : WBR_None;
}

long world_boss_role_icon(int role)
{
    if ((role <= WBR_None) || (role >= WBR_COUNT) || (wbr_icon_instance[role] == NULL))
        return 0;
    for (int i = 1; i < game.conf.crtr_conf.instances_count; i++)
    {
        const char *name = creature_instance_code_name(i);
        if ((name != NULL) && (strcmp(name, wbr_icon_instance[role]) == 0))
            return creature_instance_info_get(i)->symbol_spridx;
    }
    return 0;
}

/** An ability that fights from afar: a ranged attack reaching past a blow by hand. */
static TbBool wbr_far_attack(CrInstance i)
{
    const struct InstanceInfo *inf = creature_instance_info_get(i);
    return (inf->range_min >= 0) && ((inf->instance_property_flags & InstPF_RangedAttack) != 0) &&
        (inf->range_max > WBR_MELEE_REACH);
}

/** Has the creature such an ability now (learned at its level)? Its longest reach in `reach` (may be NULL). */
static TbBool wbr_has_far_attack(const struct Thing *thing, long *reach)
{
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl))
        return false;
    TbBool any = false;
    long best = 0;
    for (CrInstance i = 1; i < game.conf.crtr_conf.instances_count; i++)
    {
        if (!wbr_far_attack(i) || !creature_instance_is_available(thing,i))
            continue;
        any = true;
        best = max(best, (long)world_misdeeds_inst_range(thing, i, creature_instance_info_get(i)->range_max));
    }
    if (reach != NULL)
        *reach = best;
    return any;
}

/** Test switch KFX_WORLD_BOSSROLE: the roles a join is made with, whoever picks (the Join window's start, the test
 *  join, computer keepers). close / ranged / tank / support: everyone; split: Close Combat and Ranged Combat in turn
 *  down each team's list; none: no role (the game's own combat, as before roles). Not set: by the creature. */
static int wbr_test_mode(void)
{
    static int mode = -2;
    if (mode == -2)
    {
        mode = -1;
        const char *v = getenv("KFX_WORLD_BOSSROLE");
        if (v != NULL)
        {
            static const char *const words[] = {"none", "close", "ranged", "tank", "support", "split", "healers", "helpers"};
            for (int i = 0; i < (int)(sizeof(words) / sizeof(words[0])); i++)
                if (strcmp(v, words[i]) == 0)
                    mode = i;
            SYNCLOG("World boss test: roles \"%s\" (%s)", v, (mode >= 0) ? "taken" : "not known: by the creature");
        }
    }
    return mode;
}

static CrInstance wbs_instance(int s);
int world_boss_role_default(const struct Thing *thing, int k)
{
    const int mode = wbr_test_mode();
    if (mode == 5)
        return ((k & 1) == 0) ? WBR_Close : WBR_Ranged;
    if ((mode == 6) && thing_exists(thing) && (thing->class_id == TCls_Creature) && (wbs_instance(0) != CrInst_NULL) &&
        creature_instance_is_available(thing, wbs_instance(0)))
        return WBR_Healer; /* (test "healers": every creature that can heal; the rest by the creature) */
    if ((mode == 7) && thing_exists(thing) && (thing->class_id == TCls_Creature))
    {
        /* (test "helpers", 2026-12-13: every creature that can heal a Healer, one with Armour or Speed a Support, the
           rest by the creature) */
        if ((wbs_instance(0) != CrInst_NULL) && creature_instance_is_available(thing, wbs_instance(0)))
            return WBR_Healer;
        for (int s = 1; s <= 2; s++)
            if ((wbs_instance(s) != CrInst_NULL) && creature_instance_is_available(thing, wbs_instance(s)))
                return WBR_Support;
    }
    if ((mode >= 0) && (mode != 6) && (mode != 7))
        return mode;
    if (!thing_exists(thing) || (thing->class_id != TCls_Creature))
        return WBR_Close;
    return wbr_has_far_attack(thing, NULL) ? WBR_Ranged : WBR_Close;
}

/* how Healers and Support act while fighters are left: back at a Ranged creature's distance, no attacks */
#define WBR_STAND_BACK 100

/** Healers and Support standing back now (the user, 2026-12-13: "Healers should also stand back, same distance as
 *  Ranged attackers and just heal the creatures that are losing Health. Not attacking. Supporters should do the same
 *  and cast their Support spells from a distance."). Their spells come from world_boss_support_turn. */
static TbBool wbr_stands_back(const struct Thing *fighter)
{
    const int role = world_boss_role_of(fighter);
    return ((role == WBR_Support) || (role == WBR_Healer)) && !world_consecrate_silenced(fighter) && world_boss_fighters_left();
}

/** The role the fighter acts on against this enemy: none unless it is on a team at the fight and the enemy is the
 *  boss. Tank acts as Close Combat until its own ability exists; Healers and Support stand back while a Close Combat,
 *  Tank or Ranged Combat creature is left at the fight, and go in by hand once none is. */
static int wbr_acting(const struct Thing *fighter, const struct Thing *enemy)
{
    if ((enemy == NULL) || !world_boss_takes_all(enemy))
        return WBR_None;
    const int role=world_boss_role_of(fighter);
    if ((role==WBR_Support || role==WBR_Healer || role==WBR_Ranged) && world_consecrate_silenced(fighter))
        return wbr_has_far_attack(fighter,NULL) ? WBR_Ranged : WBR_Close;
    switch (role)
    {
    case WBR_Close: case WBR_Tank: return WBR_Close;
    case WBR_Ranged: return WBR_Ranged;
    case WBR_Support: case WBR_Healer: return world_boss_fighters_left() ? WBR_STAND_BACK : WBR_Close;
    default: return WBR_None;
    }
}

TbBool world_boss_role_fights_ranged(const struct Thing *fighter, const struct Thing *enemy)
{
    const int acting = wbr_acting(fighter, enemy);
    /* (standing back is a ranged fight without its attacks: world_boss_role_weapon gives none) */
    return ((acting == WBR_Ranged) && wbr_has_far_attack(fighter, NULL)) || (acting == WBR_STAND_BACK);
}

TbBool world_boss_role_melee_only(const struct Thing *fighter, const struct Thing *enemy)
{
    return (wbr_acting(fighter, enemy) == WBR_Close);
}

CrInstance world_boss_role_weapon(const struct Thing *fighter, long dist)
{
    /* (as get_best_combat_weapon_instance_to_use: the first one ready and in reach; else, as a negative number, the
       first one it has, waiting for its cooldown) */
    CrInstance waiting = CrInst_NULL;
    if (wbr_stands_back(fighter))
        return -1; /* (a Healer or Support standing back attacks nothing: as if waiting on a cooldown, it keeps its
                      distance and casts its spells) */
    for (CrInstance i = 1; i < game.conf.crtr_conf.instances_count; i++)
    {
        if (!wbr_far_attack(i) || !creature_instance_is_available(fighter, i))
            continue;
        const struct InstanceInfo *inf = creature_instance_info_get(i);
        if (creature_instance_has_reset(fighter, i) && (inf->range_min <= dist) &&
            (creature_instances_func_list[inf->func_idx] == earth_shatter
                ? (dist <= inf->range_max && earth_shatter_in_range(fighter))
                : world_misdeeds_inst_range(fighter, i, inf->range_max) >= dist))
            return i;
        if (waiting == CrInst_NULL)
            waiting = -i;
    }
    return waiting;
}

void world_boss_role_distance(const struct Thing *fighter, const struct Thing *enemy, MapCoordDelta *near_dist,
    MapCoordDelta *far_dist)
{
    long reach = 0;
    if (wbr_acting(fighter, enemy) == WBR_STAND_BACK)
    {
        *near_dist = WBR_NEAR; /* (a Healer or Support standing back: where a Ranged creature stands) */
        *far_dist = WBR_FAR;
        return;
    }
    if ((wbr_acting(fighter, enemy) != WBR_Ranged) || !wbr_has_far_attack(fighter, &reach))
        return;
    /* (its attacks' reach bounds it: Lightning reaches 20 tiles, Drain too; most reach any distance) */
    const MapCoordDelta far_d = (MapCoordDelta)max((long)WBR_NEAR + 2 * COORD_PER_STL, min((long)WBR_FAR, reach - COORD_PER_STL));
    *near_dist = WBR_NEAR;
    *far_dist = far_d;
}

TbBool world_boss_role_stands_off(const struct Thing *thing, const struct Thing *boss)
{
    MapCoordDelta near_d = 0, far_d = 0;
    world_boss_role_distance(thing, boss, &near_d, &far_d);
    return (far_d > 0) && (get_combat_distance(thing, boss) <= far_d);
}

/******************************************************************************/
/* Support (2026-11-30): Armour, Heal and Speed on allies at the fight. */
enum { WBS_HEAL = 0, WBS_ARMOUR, WBS_SPEED, WBS_COUNT };
static const char *const wbs_inst_names[WBS_COUNT] = {"HEAL", "ARMOUR", "SPEED"};
static const char *const wbs_spell_names[WBS_COUNT] = {"SPELL_HEAL", "SPELL_ARMOUR", "SPELL_SPEED"};
#define WBS_REACH 5120               /* an ally within this, in any direction (RANGED_HEAL's reach, 20 subtiles) */
#define WBS_SELF_HEAL_PERCENT 50     /* a Support heals itself only below this much of its health (the user, 2026-12-01) */
#define WBS_EVERY 4                  /* a Support creature looks for someone to help this often (turns) */
#define WBS_AIM_ANGLE 39             /* the aim is on an ally within this of it (possession's own target search) */
#define WBS_LINES 24                 /* watch lines about casts, a fight */

static long wbs_casts[WBS_COUNT];    /* the watch: support spells cast this fight */
static int wbs_lines;

/* Casts on their way: a spell lands some turns after its cast begins, and two Support creatures chose the same ally in
   that time (two Armours on one Skeleton in a test). An ally being cast at is not chosen for that spell again until it
   has landed. Simulation state, not saved (after a load at most one cast is doubled). */
#define WBS_PENDING 32
#define WBS_PENDING_TURNS 40
struct WbsPending { ThingIndex target; int8_t spell; GameTurn until; };
static struct WbsPending wbs_pending[WBS_PENDING];

static TbBool wbs_is_pending(ThingIndex target, int s)
{
    for (int i = 0; i < WBS_PENDING; i++)
        if ((wbs_pending[i].target == target) && (wbs_pending[i].spell == s) &&
            ((GameTurnDelta)(wbs_pending[i].until - game.play_gameturn) > 0))
            return true;
    return false;
}

static void wbs_add_pending(ThingIndex target, int s)
{
    int slot = 0;
    for (int i = 0; i < WBS_PENDING; i++)
        if ((GameTurnDelta)(wbs_pending[i].until - game.play_gameturn) <= 0)
        {
            slot = i;
            break;
        } else if ((GameTurnDelta)(wbs_pending[i].until - wbs_pending[slot].until) < 0)
            slot = i; /* (all in use: the one ending soonest) */
    wbs_pending[slot].target = target;
    wbs_pending[slot].spell = (int8_t)s;
    wbs_pending[slot].until = game.play_gameturn + WBS_PENDING_TURNS;
}

/** The spell has landed on the ally (or the cast ended): it may be chosen again. */
static void wbs_drop_pending(ThingIndex target, int s)
{
    for (int i = 0; i < WBS_PENDING; i++)
        if ((wbs_pending[i].target == target) && (wbs_pending[i].spell == s))
            wbs_pending[i].until = game.play_gameturn;
}

/** The instance of a support spell, by its name in creature.cfg (kept, and looked up again if the configs change). */
static CrInstance wbs_instance(int s)
{
    static CrInstance cache[WBS_COUNT];
    const CrInstance c = cache[s];
    if ((c > 0) && (c < game.conf.crtr_conf.instances_count))
    {
        const char *name = creature_instance_code_name(c);
        if ((name != NULL) && (strcmp(name, wbs_inst_names[s]) == 0))
            return c;
    }
    for (CrInstance i = 1; i < game.conf.crtr_conf.instances_count; i++)
    {
        const char *name = creature_instance_code_name(i);
        if ((name != NULL) && (strcmp(name, wbs_inst_names[s]) == 0))
            return cache[s] = i;
    }
    return CrInst_NULL;
}

/** Which support spell an instance is (-1: none). */
static int wbs_kind(CrInstance inst)
{
    if (inst <= CrInst_NULL)
        return -1;
    for (int s = 0; s < WBS_COUNT; s++)
        if (inst == wbs_instance(s))
            return s;
    return -1;
}

/** A creature on a team at the fight, told from what every machine has (a joined machine has no teams): the fight is
 *  on, its keeper is at it, it stands in the world apart, it is not the boss, and it can be helped. */
static TbBool wbs_at_fight(const struct Thing *thing)
{
    if (!world_mode_active() || (game.world_boss_phase != WBP_Fight) || (thing == NULL) || !thing_exists(thing) ||
        (thing->class_id != TCls_Creature) || ((game.world_boss_thing != 0) && (thing->index == game.world_boss_thing)))
        return false;
    const PlayerNumber p = thing->owner;
    return (p >= 0) && (p < PLAYERS_MAX) && (game.world_boss_joined[p] == 1) && world_apart_thing(thing) &&
        !creature_is_dying(thing) && !creature_is_being_unconscious(thing) && !thing_is_picked_up(thing);
}

/** How much a creature wants this support spell from this caster (higher first; < 0: not at all). */
static long wbs_want(const struct Thing *caster, const struct Thing *t, const struct Thing *boss, int s)
{
    const struct CreatureControl *tctrl = creature_control_get_from_thing(t);
    if (creature_control_invalid(tctrl) || wbs_is_pending(t->index, s))
        return -1; /* (another Support's cast of this spell is on its way to it) */
    switch (s)
    {
    case WBS_HEAL:
        /* (not those at full health; the caster itself first when it is below half its health, else not at all (the
           user, 2026-12-01: it had come first at any scratch, and Dragons never healed their buddies); then the lowest
           health) */
        if (t->health >= tctrl->max_health)
            return -1;
        if (t->index == caster->index)
            return ((long)t->health * 100 < (long)tctrl->max_health * WBS_SELF_HEAL_PERCENT) ? 2000000L : -1;
        return 1000000L - (long)t->health * 1000 / max(1L, (long)tctrl->max_health);
    case WBS_ARMOUR:
        /* (not those under Armour already; the highest armour first) */
        if (creature_under_spell_effect(t, CSAfF_Armour))
            return -1;
        return calculate_correct_creature_armour(t) + 1;
    case WBS_SPEED:
        /* (not those under Speed already; the nearest to the boss first) */
        if (creature_under_spell_effect(t, CSAfF_Speed))
            return -1;
        return (boss != NULL) ? max(0L, 1000000L - (long)get_2d_distance(&t->mappos, &boss->mappos)) : 1;
    default:
        return -1;
    }
}

/** The ally (the caster too) within reach that wants this support spell most; NULL: nobody. In map order: the same on
 *  every machine. */
static struct Thing *wbs_best(struct Thing *caster, const struct Thing *boss, int s)
{
    const MapSubtlCoord r = WBS_REACH / COORD_PER_STL;
    const MapSubtlCoord x0 = max(caster->mappos.x.stl.num - r, 0), x1 = min(caster->mappos.x.stl.num + r, game.map_subtiles_x);
    const MapSubtlCoord y0 = max(caster->mappos.y.stl.num - r, 0), y1 = min(caster->mappos.y.stl.num + r, game.map_subtiles_y);
    struct Thing *best = NULL;
    long best_want = -1;
    for (MapSubtlCoord sy = y0; sy <= y1; sy++)
        for (MapSubtlCoord sx = x0; sx <= x1; sx++)
        {
            struct Map *mapblk = get_map_block_at(sx, sy);
            long guard = 0;
            for (struct Thing *t = thing_get(get_mapwho_thing_index(mapblk)); !thing_is_invalid(t) && (guard++ < THINGS_COUNT);
                 t = thing_get(t->next_on_mapblk))
            {
                if ((t->class_id != TCls_Creature) || !wbs_at_fight(t) ||
                    (get_2d_distance(&caster->mappos, &t->mappos) > WBS_REACH))
                    continue;
                const long want = wbs_want(caster, t, boss, s);
                if (want > best_want)
                {
                    best_want = want;
                    best = t;
                }
            }
        }
    return best;
}

static TbBool wbs_watching(void);
static int wbs_test_on(void);

void world_boss_support_turn(struct Thing *thing, const struct Thing *boss)
{
    const int role = world_boss_role_of(thing);
    if (((role != WBR_Support) && (role != WBR_Healer)) || ((thing->alloc_flags & TAlF_IsControlled) != 0) ||
        (((game.play_gameturn + thing->index) % WBS_EVERY) != 0))
        return;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl) || (cctrl->instance_id != CrInst_NULL) || !wbs_at_fight(thing) || world_consecrate_silenced(thing) ||
        creature_under_spell_effect(thing, CSAfF_Chicken) || creature_under_spell_effect(thing, CSAfF_Freeze))
        return;
    /* (Heal first, then Armour, then Speed: the first that is ready and wanted; none, and it fights as it would) */
    for (int s = 0; s < WBS_COUNT; s++)
    {
        if ((role == WBR_Healer) != (s == WBS_HEAL))
            continue; /* (2026-12-12: a Healer casts Heal, a Support Armour and Speed) */
        const CrInstance inst = wbs_instance(s);
        if ((inst == CrInst_NULL) || !creature_instance_is_available(thing, inst) || !creature_instance_has_reset(thing, inst))
            continue;
        struct Thing *target = wbs_best(thing, boss, s);
        if (target == NULL)
            continue;
        set_creature_instance(thing, inst, target->index, NULL);
        wbs_add_pending(target->index, s);
        wbs_casts[s]++;
        if (wbs_watching() && (wbs_lines < WBS_LINES))
        {
            wbs_lines++;
            const struct CreatureControl *tctrl = creature_control_get_from_thing(target);
            const long apart = (long)get_2d_distance(&thing->mappos, &target->mappos);
            const TbBool behind = (target != thing) &&
                (get_angle_difference(get_angle_xy_to(&thing->mappos, &target->mappos), thing->move_angle_xy) > DEGREES_90);
            SYNCLOG("World boss support: %s (index %d, level %d) casts %s on %s (index %d, %ld from it%s): health %ld of %ld, "
                "armour %ld, %ld from the boss%s%s", thing_model_name(thing), (int)thing->index, (int)cctrl->exp_level + 1, wbs_inst_names[s],
                (target == thing) ? "itself" : thing_model_name(target), (int)target->index, apart, behind ? ", behind it" : "",
                (long)target->health,
                creature_control_invalid(tctrl) ? 0L : (long)tctrl->max_health, calculate_correct_creature_armour(target),
                (boss != NULL) ? (long)get_2d_distance(&target->mappos, &boss->mappos) : -1L,
                creature_under_spell_effect(target, CSAfF_Armour) ? ", under Armour" : "",
                creature_under_spell_effect(target, CSAfF_Speed) ? ", under Speed" : "");
        }
        return;
    }
}

TbBool world_boss_support_skips_self(const struct Thing *thing, CrInstance inst)
{
    return (wbs_kind(inst) >= 0) && ((world_boss_role_of(thing) == WBR_Support) || (world_boss_role_of(thing) == WBR_Healer));
}

TbBool world_boss_support_cast(struct Thing *caster, ThingIndex target_idx, SpellKind spl_idx)
{
    if ((target_idx == 0) || (target_idx == caster->index))
        return false;
    struct Thing *target = thing_get(target_idx);
    const char *name = spell_code_name(spl_idx);
    int s = -1;
    for (int i = 0; (i < WBS_COUNT) && (name != NULL); i++)
        if (strcmp(name, wbs_spell_names[i]) == 0)
            s = i;
    if ((s < 0) || !wbs_at_fight(caster) || !wbs_at_fight(target))
        return false;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(caster);
    struct SpellConfig *spconf = get_spell_config(spl_idx);
    if (creature_control_invalid(cctrl) || spell_config_is_invalid(spconf))
        return false;
    /* the spell's own beam from the caster to the ally and its sound, as its ranged version has them; the spell on the
       ally at the caster's level (its power and its time) */
    if (spconf->shot_model > 0)
    {
        const struct ShotConfigStats *shotst = get_shot_model_stats(spconf->shot_model);
        struct Coord3d from = caster->mappos, to = target->mappos;
        from.z.val += caster->clipbox_size_z * 2 / 3;
        to.z.val += target->clipbox_size_z / 2;
        if ((shotst != NULL) && (shotst->effect_id != 0))
            draw_lightning(&from, &to, shotst->effect_spacing, shotst->effect_id);
        play_shot_firing_sound(caster, spconf->shot_model);
    }
    const long health_before = (long)target->health;
    apply_spell_effect_to_thing(target, spl_idx, cctrl->exp_level, caster->owner);
    wbs_drop_pending(target_idx, s);
    world_boss_note_support(caster->owner, (s == WBS_HEAL) ? max(1L, (long)target->health - health_before) : 0L);
    return true;
}

TbBool world_boss_support_armed(const struct Thing *thing, CrInstance inst)
{
    return (wbs_kind(inst) >= 0) && ((thing->alloc_flags & TAlF_IsControlled) != 0) && wbs_at_fight(thing);
}

/** An ally a possessed creature may cast at: on a team at the fight, within reach, not itself. */
static TbBool wbs_ally_for(const struct Thing *caster, const struct Thing *t)
{
    return (t != NULL) && (t->index != caster->index) && wbs_at_fight(t) &&
        (get_2d_distance(&caster->mappos, &t->mappos) <= WBS_REACH);
}

ThingIndex world_boss_support_target(const struct Thing *thing, CrInstance inst, const struct Packet *pckt)
{
    if (pckt == NULL)
        return 0;
    ThingIndex idx = 0;
    if ((pckt->control_flags & PCtr_RBtnRelease) != 0)
        idx = thing->index; /* (the right button: on itself) */
    else if (!packet_get_possession_target(pckt, &idx) || (idx == 0) || !wbs_ally_for(thing, thing_get(idx)))
        idx = 0;
    if (wbs_watching())
        SYNCLOG("World boss support: possessed %s (index %d) casts %s: %s", thing_model_name(thing), (int)thing->index,
            creature_instance_code_name(inst), (idx == thing->index) ? "on itself (right button)" : (idx != 0) ?
            "at the aimed ally" : "no ally aimed at: refused");
    return idx;
}

ThingIndex world_boss_support_aim(struct Thing *view, int32_t yaw)
{
    if ((view == NULL) || !wbs_at_fight(view))
        return 0;
    const MapSubtlCoord r = WBS_REACH / COORD_PER_STL;
    const MapSubtlCoord x0 = max(view->mappos.x.stl.num - r, 0), x1 = min(view->mappos.x.stl.num + r, game.map_subtiles_x);
    const MapSubtlCoord y0 = max(view->mappos.y.stl.num - r, 0), y1 = min(view->mappos.y.stl.num + r, game.map_subtiles_y);
    ThingIndex best = 0;
    int32_t best_diff = WBS_AIM_ANGLE;
    for (MapSubtlCoord sy = y0; sy <= y1; sy++)
        for (MapSubtlCoord sx = x0; sx <= x1; sx++)
        {
            struct Map *mapblk = get_map_block_at(sx, sy);
            long guard = 0;
            for (struct Thing *t = thing_get(get_mapwho_thing_index(mapblk)); !thing_is_invalid(t) && (guard++ < THINGS_COUNT);
                 t = thing_get(t->next_on_mapblk))
            {
                if ((t->class_id != TCls_Creature) || !wbs_ally_for(view, t))
                    continue;
                /* (test KFX_WORLD_BOSSCAST: the nearest, whatever the direction) */
                const int32_t diff = wbs_test_on() ? (int32_t)min((long)WBS_AIM_ANGLE - 1,
                    (long)get_2d_distance(&view->mappos, &t->mappos) * (WBS_AIM_ANGLE - 1) / (WBS_REACH + 1)) :
                    get_angle_difference(get_angle_xy_to(&view->mappos, &t->mappos), yaw);
                if ((diff < best_diff) && creature_can_see_thing(view, t))
                {
                    best_diff = diff;
                    best = t->index;
                }
            }
        }
    return best;
}

/* This machine's possession at the fight: the ally its aim is on (found once a frame, drawn the next), where its head
   was on the screen this frame, and the note about F. */
static ThingIndex wbs_aimed;
static long wbs_head_x, wbs_head_y;
static unsigned long wbs_head_frame, wbs_frame;
static ThingIndex wbs_noted_thing;

static struct Thing *wbs_my_creature(void)
{
    const unsigned char view = get_user_view_type(get_my_user());
    if (view != PVT_CreatureContrl)
        return NULL;
    struct Thing *thing = thing_get(get_local_user_state()->controlled_thing_idx);
    return wbs_at_fight(thing) ? thing : NULL;
}

TbBool world_boss_possession_at_fight(void)
{
    return wbs_my_creature() != NULL;
}

TbBool world_boss_support_outlined(const struct Thing *thing)
{
    return (wbs_aimed != 0) && (thing != NULL) && (thing->index == wbs_aimed) && (wbs_my_creature() != NULL);
}

const unsigned char *world_boss_support_outline_remap(void)
{
    /* (every colour to the palette's nearest to a bright yellow; made again when the palette changes) */
    static unsigned char table[256];
    static unsigned char made_for[768];
    static TbBool made = false;
    if (!made || (memcmp(made_for, engine_palette, sizeof(made_for)) != 0))
    {
        memcpy(made_for, engine_palette, sizeof(made_for));
        const TbPixel yellow = LbPaletteFindColour(engine_palette, 63, 58, 8);
        memset(table, yellow, sizeof(table));
        made = true;
    }
    return table;
}

void world_boss_support_status_at(const struct Thing *thing, long scr_x, long scr_y)
{
    if (!world_boss_support_outlined(thing))
        return;
    wbs_head_x = scr_x;
    wbs_head_y = scr_y;
    wbs_head_frame = wbs_frame;
}

/* The ally's health bar over its head, in the Molten look (as the boss's bar at the top of the screen: dark glass in a
   gold edge, the health in molten red; the palette's version in software), its name over the bar. */
static struct UmHost wbs_bar_host;

static void wbs_draw_bar(const struct Thing *t, long hx, long hy)
{
    const struct CreatureControl *tctrl = creature_control_get_from_thing(t);
    if (creature_control_invalid(tctrl))
        return;
    const float u = world_side_hud_unit();
    const TbBool flat = um_host_flat();
    const int bar_w = (int)(150.0f * u);
    const int m = flat ? (int)ceilf(4.0f * u) : (int)ceilf(12.0f * u);
    const float name_h = 18.0f * u, gap = 2.0f * u, bar_h = max(5.0f, floorf(9.0f * u + 0.5f));
    const int cw = bar_w + 2 * m, ch = (int)ceilf(name_h + gap + bar_h) + 2 * m;
    const float bx0 = (float)m, bx1 = (float)(m + bar_w), by0 = (float)m + name_h + gap, by1 = by0 + bar_h;
    const float inset = max(1.0f, floorf(1.5f * u + 0.5f));
    const float ix0 = bx0 + inset, iy0 = by0 + inset, ix1 = bx1 - inset, iy1 = by1 - inset;
    const float ri = flat ? 0.0f : (iy1 - iy0) * 0.5f, r = flat ? 0.0f : bar_h * 0.5f;
    const long full = max(1L, (long)tctrl->max_health), hp = max(0L, min((long)t->health, full));
    const int fill_px = (int)((ix1 - ix0) * (float)hp / (float)full);
    const struct CreatureModelConfig *crconf = creature_stats_get(t->model);
    const char *kind = ((crconf != NULL) && (get_string(crconf->namestr_idx) != NULL)) ? get_string(crconf->namestr_idx) :
        thing_model_name(t);
    char title[80], num[32], key[200];
    snprintf(title, sizeof(title), "%s", kind);
    snprintf(num, sizeof(num), "%ld / %ld", hp, full);
    snprintf(key, sizeof(key), "%s|%s|%d %.4f %d", title, num, fill_px, (double)u, (int)flat);
    wbs_bar_host.name = "ally_bar";
    wbs_bar_host.slot = UmSl_AllyBar;
    if (um_host_begin(&wbs_bar_host, cw, ch, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &wbs_bar_host.canvas;
        ui_canvas_clear(c);
        if (flat)
        {
            ui_fill_rrect(c, bx0, by0, bx1, by1, 0.0f, UIC(20, 14, 11, 255), UIC(20, 14, 11, 255), false);
            ui_fill_rrect(c, ix0, iy0, ix1, iy1, 0.0f, UIC(44, 8, 5, 255), UIC(44, 8, 5, 255), false);
            ui_stroke_rrect(c, bx0, by0, bx1, by1, 0.0f, 1.0f, UM_GOLD);
        } else
        {
            ui_shadow_rrect(c, bx0, by0, bx1, by1, r, 8.0f * u, 2.0f * u, UIC(0, 0, 0, 160));
            ui_fill_rrect(c, bx0, by0, bx1, by1, r, UIC(36, 22, 16, 236), UIC(12, 8, 7, 244), false);
            ui_fill_rrect(c, ix0, iy0, ix1, iy1, ri, UIC(48, 8, 5, 255), UIC(24, 4, 3, 255), false);
            ui_stroke_rrect(c, bx0, by0, bx1, by1, r, max(1.0f, 1.1f * u), UIC(222, 178, 88, 220));
        }
        if (fill_px > 0)
        {
            const float fx = ix0 + (float)fill_px, fr = min(ri, (float)fill_px * 0.5f);
            if (flat)
                ui_fill_rrect(c, ix0, iy0, fx, iy1, 0.0f, UIC(200, 40, 18, 255), UIC(200, 40, 18, 255), false);
            else
            {
                ui_glow_rrect(c, ix0, iy0, fx, iy1, fr, 5.0f * u, UIC(255, 70, 24, 60));
                ui_fill_rrect(c, ix0, iy0, fx, iy1, fr, UIC(238, 64, 26, 255), UIC(118, 14, 8, 255), false);
            }
        }
        /* its name over the bar's left end, its health over the right */
        ui_text_box(c, UiF_Head, 13.0f * u, bx0 + 1.0f * u, (float)m, (float)bar_w * 0.62f, name_h, 0, UM_BRIGHT, 0.5f * u, !flat,
            title);
        ui_text_box(c, UiF_Num, 12.0f * u, bx0, (float)m, (float)bar_w - 1.0f * u, name_h, 2, UM_EMBER, 0.0f, !flat, num);
        um_host_painted(&wbs_bar_host, t0);
    }
    /* over its head, kept on the screen */
    const int x = max(0, min((int)hx - cw / 2, (int)MyScreenWidth - cw));
    const int y = max(0, min((int)hy - ch + m, (int)MyScreenHeight - ch));
    um_host_show(&wbs_bar_host, x, y);
}

/* The note at the top of the view: white letters with a soft shadow, centred over the view (true colour on
   OpenGL/Vulkan, the palette's version in software; the game's own on-screen messages are red, and its text window
   did not centre this font). */
static struct UmHost wbs_note_host;

static void wbs_draw_note(const char *text)
{
    const float u = world_side_hud_unit();
    const TbBool flat = um_host_flat();
    const float px = 20.0f * u;
    const int m = (int)ceilf(8.0f * u);
    const int tw = (int)ceilf(ui_text_width(UiF_Head, px, 0.6f * u, text));
    const int cw = tw + 2 * m, ch = (int)ceilf(px * 1.6f) + 2 * m;
    char key[160];
    snprintf(key, sizeof(key), "%s|%.4f", text, (double)u);
    wbs_note_host.name = "possession_note";
    wbs_note_host.slot = UmSl_Note;
    if (um_host_begin(&wbs_note_host, cw, ch, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &wbs_note_host.canvas;
        ui_text_box(c, UiF_Head, px, (float)m, (float)m, (float)tw, px * 1.6f, 1, UIC(255, 255, 255, 255), 0.6f * u, !flat, text);
        um_host_painted(&wbs_note_host, t0);
    }
    const int view_x = engine_window_reserved_left(), view_w = max(64, (int)MyScreenWidth - view_x);
    um_host_show(&wbs_note_host, view_x + max(0, (view_w - cw) / 2), ui_safe_top + (int)(6.0f * u));
}

void world_boss_support_draw(void)
{
    wbs_frame++;
    static TbClockMSec noted_at;
    struct Thing *me = wbs_my_creature();
    if (me == NULL)
    {
        wbs_aimed = 0;
        wbs_noted_thing = 0;
        return;
    }
    if (wbs_noted_thing != me->index)
    {
        /* (the user, 2026-11-30: the right button casts on the creature itself at the fight, so "F" leaves it; the note
           shows for five seconds from taking the creature over) */
        wbs_noted_thing = me->index;
        noted_at = LbTimerClock();
        SYNCLOG("World boss support: this player takes over %s at the fight: \"F\" to exit possession", thing_model_name(me));
    }
    if (LbTimerClock() - noted_at < 5000)
        wbs_draw_note(world_text("\"F\" to exit possession"));
    /* the bar over the ally aimed at last frame, where its head was drawn this frame (only when that is on the screen:
       a creature beside or behind the view has its head's place off it) */
    const struct Thing *aimed = thing_get(wbs_aimed);
    if ((wbs_aimed != 0) && (wbs_head_frame + 1 >= wbs_frame) && wbs_at_fight(aimed) &&
        (wbs_head_x >= engine_window_reserved_left()) && (wbs_head_x < (long)MyScreenWidth) && (wbs_head_y > 0) &&
        (wbs_head_y < (long)MyScreenHeight))
        wbs_draw_bar(aimed, wbs_head_x, wbs_head_y);
    /* the aim now, for the next frame's drawing (the creature as this machine sees it) */
    struct Thing *view = get_local_possession_view(me);
    wbs_aimed = world_boss_support_aim((view != NULL) ? view : me, ((view != NULL) ? view : me)->move_angle_xy);
}

static TbBool wbs_watching(void)
{
    return (wbr_test_mode() >= 0) || (getenv("KFX_WORLD_BOSSWATCH") != NULL);
}

/** Test switch KFX_WORLD_BOSSCAST="H,L,A,R,S,L,F" (single player, with KFX_WORLD_BOSSPOSSESS): from 60 turns after this
 *  machine takes over a creature at the fight, one step every 40 turns, through the game's own packets and mouse and key
 *  feed: H, A, S make Heal, Armour or Speed ready (the panel button's packet); L and R click the left or right button;
 *  F presses F; W waits. 20 turns after each step a line says what the creature, its ready ability and the ally it aims
 *  at are like. While it is set the aim takes the nearest ally it can see in reach, whatever the direction (nobody at
 *  the mouse to turn the view). */
static int wbs_test_on(void)
{
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_WORLD_BOSSCAST") != NULL) ? 1 : 0;
    return on;
}

void world_boss_support_test_turn(void)
{
    if (!wbs_test_on())
        return;
    static GameTurn since = 0;
    struct Thing *me = wbs_my_creature(); /* (the steps go on after F: the lines say the creature was left) */
    if ((me != NULL) && (since == 0))
        since = game.play_gameturn;
    if (since == 0)
        return;
    const long t = (long)(GameTurnDelta)(game.play_gameturn - since) - 60;
    if (t < 0)
        return;
    const char *steps = getenv("KFX_WORLD_BOSSCAST");
    const char *sp = steps;
    for (long i = 0; (i < t / 40) && (sp != NULL); i++)
    {
        sp = strchr(sp, ',');
        if (sp != NULL)
            sp++;
    }
    if ((sp == NULL) || (*sp == 0))
        return;
    const char what = *sp;
    struct TbPoint none = {0, 0};
    const long at = t % 40;
    if (at == 0)
    {
        const int s = (what == 'H') ? WBS_HEAL : (what == 'A') ? WBS_ARMOUR : (what == 'S') ? WBS_SPEED : -1;
        if ((s >= 0) && (me != NULL))
            set_players_packet_action(get_my_player(), PckA_CtrlCrtrSetInstnc, wbs_instance(s), 0, 0, 0);
        else if (what == 'L')
            mouseControl(MActn_LBUTTONDOWN, &none);
        else if (what == 'R')
            mouseControl(MActn_RBUTTONDOWN, &none);
        else if (what == 'F')
            lbKeyOn[KC_F] = 1;
        else if ((what == 'M') && (me != NULL))
        {
            /* (M: the possessed creature is put five subtiles behind the nearest ally along its own facing, the ally in view - the aim
               is on it only through the test's nearest-ally rule; single player, nobody at the mouse to walk it there) */
            struct Thing *near_t = thing_get(world_boss_support_aim(me, me->move_angle_xy));
            if (near_t == NULL)
            {
                /* (none in reach yet: the nearest ally anywhere in the arena) */
                const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
                long best = LONG_MAX, guard = 0;
                for (ThingIndex i = slist->index; (i != 0) && (guard++ < THINGS_COUNT);)
                {
                    struct Thing *ct = thing_get(i);
                    i = ct->next_of_class;
                    if ((ct != me) && wbs_at_fight(ct) && (get_2d_distance(&me->mappos, &ct->mappos) < best))
                    {
                        best = get_2d_distance(&me->mappos, &ct->mappos);
                        near_t = ct;
                    }
                }
            }
            if (near_t != NULL)
            {
                struct Coord3d pos = near_t->mappos;
                pos.x.val -= distance_with_angle_to_coord_x(5 * COORD_PER_STL, me->move_angle_xy); /* (behind it, facing it) */
                pos.y.val -= distance_with_angle_to_coord_y(5 * COORD_PER_STL, me->move_angle_xy);
                move_thing_in_map(me, &pos);
            }
        }
        SYNCLOG("World boss support test: step %c (aim on %d)", what, (int)wbs_aimed);
    }
    if (at == 3)
    {
        if (what == 'L')
            mouseControl(MActn_LBUTTONUP, &none);
        else if (what == 'R')
            mouseControl(MActn_RBUTTONUP, &none);
        else if (what == 'F')
            lbKeyOn[KC_F] = 0;
    }
    if (at == 20)
    {
        struct Thing *ctl = thing_get(get_local_user_state()->controlled_thing_idx);
        const struct CreatureControl *cctrl = thing_is_creature(ctl) ? creature_control_get_from_thing(ctl) : NULL;
        const struct Thing *ally = thing_get(wbs_aimed);
        const struct CreatureControl *actrl = thing_is_creature(ally) ? creature_control_get_from_thing(ally) : NULL;
        const CrInstance act = (cctrl != NULL) ? cctrl->active_instance_id : CrInst_NULL;
        SYNCLOG("World boss support test: after %c: possessing %d (%s, health %ld of %ld, Armour %d, Speed %d), ready ability %s "
            "(armed %d), view %d; aimed ally %d (%s, health %ld of %ld, Armour %d, Speed %d)", what, (int)(thing_is_creature(ctl) ?
            ctl->index : 0), thing_is_creature(ctl) ? thing_model_name(ctl) : "-", thing_is_creature(ctl) ? (long)ctl->health : 0L,
            (cctrl != NULL) ? (long)cctrl->max_health : 0L, thing_is_creature(ctl) ? (int)creature_under_spell_effect(ctl, CSAfF_Armour) : 0,
            thing_is_creature(ctl) ? (int)creature_under_spell_effect(ctl, CSAfF_Speed) : 0,
            (act > 0) ? creature_instance_code_name(act) : "none", thing_is_creature(ctl) ? (int)world_boss_support_armed(ctl, act) : 0,
            (int)get_user_view_type(get_my_user()), (int)wbs_aimed, thing_is_creature(ally) ? thing_model_name(ally) : "-",
            thing_is_creature(ally) ? (long)ally->health : 0L, (actrl != NULL) ? (long)actrl->max_health : 0L,
            thing_is_creature(ally) ? (int)creature_under_spell_effect(ally, CSAfF_Armour) : 0,
            thing_is_creature(ally) ? (int)creature_under_spell_effect(ally, CSAfF_Speed) : 0);
    }
}

/******************************************************************************/
/* The watch: for each role, the creatures seen, their mean combat distance from the boss and the attacks they began
   (by hand, from afar, others: buffs and the like), since the last line. */
#define WBR_SLOTS (PLAYERS_MAX * 256)
/* (the roles, then Ranged Combat and Support creatures without a ranged attack: the game's own combat, apart) */
#define WBR_STATS (WBR_COUNT + 2)
static CrInstance wbr_last_inst[WBR_SLOTS];
static long wbr_seen[WBR_STATS], wbr_dist_n[WBR_STATS];
static int64_t wbr_dist_sum[WBR_STATS];
static long wbr_melee[WBR_STATS], wbr_far[WBR_STATS], wbr_other[WBR_STATS], wbr_retreats[WBR_STATS];
static int wbr_odd_lines;           /* lines about attacks against the role, so far this fight (a few only) */
static long wbr_total_melee[WBR_STATS], wbr_total_far[WBR_STATS], wbr_total_other[WBR_STATS];

static TbBool wbr_watch_on(TbBool watching)
{
    return watching || (wbr_test_mode() >= 0);
}

static const char *wbr_stat_name(int s)
{
    if (s == WBR_COUNT)
        return "Ranged Combat without a ranged attack (default combat)";
    if (s == WBR_COUNT + 1)
        return "Support or Healer without a ranged attack (default combat)";
    return world_boss_role_name(s);
}

void world_boss_roles_watch_reset(void)
{
    memset(wbr_last_inst, 0, sizeof(wbr_last_inst));
    memset(wbr_seen, 0, sizeof(wbr_seen));
    memset(wbr_dist_n, 0, sizeof(wbr_dist_n));
    memset(wbr_dist_sum, 0, sizeof(wbr_dist_sum));
    memset(wbr_melee, 0, sizeof(wbr_melee));
    memset(wbr_far, 0, sizeof(wbr_far));
    memset(wbr_other, 0, sizeof(wbr_other));
    memset(wbr_retreats, 0, sizeof(wbr_retreats));
    wbr_odd_lines = 0;
    memset(wbs_casts, 0, sizeof(wbs_casts));
    memset(wbs_pending, 0, sizeof(wbs_pending));
    wbs_lines = 0;
    memset(wbr_total_melee, 0, sizeof(wbr_total_melee));
    memset(wbr_total_far, 0, sizeof(wbr_total_far));
    memset(wbr_total_other, 0, sizeof(wbr_total_other));
}

void world_boss_roles_watch(int slot, const struct Thing *thing, const struct Thing *boss, int role, TbBool watching)
{
    if (!wbr_watch_on(watching) || (slot < 0) || (slot >= WBR_SLOTS) || (role < 0) || (role >= WBR_COUNT))
        return;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl))
        return;
    const CrInstance inst = cctrl->instance_id;
    const TbBool has_far = wbr_has_far_attack(thing, NULL);
    const TbBool helper = (role == WBR_Support) || (role == WBR_Healer);
    const int s = (((role == WBR_Ranged) || helper) && !has_far) ? WBR_COUNT + (helper ? 1 : 0) : role;
    if ((inst != CrInst_NULL) && (inst != wbr_last_inst[slot]))
    {
        /* an attack begun (the instance changed from none or another) */
        const struct InstanceInfo *inf = creature_instance_info_get(inst);
        const TbBool far_a = wbr_far_attack(inst), melee_a = !far_a && ((inf->instance_property_flags & InstPF_MeleeAttack) != 0);
        if (far_a)
            wbr_far[s]++, wbr_total_far[s]++;
        else if (melee_a)
            wbr_melee[s]++, wbr_total_melee[s]++;
        else
            wbr_other[s]++, wbr_total_other[s]++;
        /* (an attack against the role: from afar by a close fighter, by hand by a ranged fighter that has a ranged attack;
           a few lines a fight say who, what and where) */
        const int acting = (role == WBR_Tank) ? WBR_Close : helper ? WBR_Ranged : role;
        if ((wbr_odd_lines < 12) && (((acting == WBR_Close) && far_a) ||
            ((acting == WBR_Ranged) && melee_a && has_far)))
        {
            wbr_odd_lines++;
            SYNCLOG("World boss roles: a %s fighter, %s (index %d), begins %s %s at distance %ld; its state %s, combat state %d, "
                "attack type %d", world_boss_role_name(role), thing_model_name(thing), (int)thing->index,
                far_a ? "the ranged attack" : "the blow", creature_instance_code_name(inst), (long)get_combat_distance(thing, boss),
                creature_state_code_name(thing->active_state), (int)cctrl->combat.state_id, (int)cctrl->combat.attack_type);
        }
    }
    wbr_last_inst[slot] = inst;
    if ((game.play_gameturn % 20) == 0)
    {
        wbr_seen[s]++;
        if ((thing->active_state == CrSt_CreatureInCombat) || (thing->continue_state == CrSt_CreatureInCombat))
        {
            wbr_dist_n[s]++;
            wbr_dist_sum[s] += get_combat_distance(thing, boss);
        }
        if (thing->active_state == CrSt_MoveBackwardsToPosition)
            wbr_retreats[s]++;
    }
}

void world_boss_roles_watch_log(long age, TbBool watching)
{
    if (!wbr_watch_on(watching))
        return;
    for (int r = 0; r < WBR_STATS; r++)
    {
        if (age < 0)
        {
            if (wbr_total_melee[r] + wbr_total_far[r] + wbr_total_other[r] > 0)
                SYNCLOG("World boss roles: the fight's end: %s began %ld attacks by hand, %ld from afar, %ld others",
                    wbr_stat_name(r), wbr_total_melee[r], wbr_total_far[r], wbr_total_other[r]);
            continue;
        }
        if (wbr_seen[r] == 0)
            continue;
        const long mean = (wbr_dist_n[r] > 0) ? (long)(wbr_dist_sum[r] / wbr_dist_n[r]) : -1;
        SYNCLOG("World boss roles: %ld s: %s: %ld creature-seconds, in combat %ld, mean distance %ld (%ld.%ld tiles), backing "
            "off %ld; attacks by hand %ld, from afar %ld, others %ld", age / 20, wbr_stat_name(r), wbr_seen[r], wbr_dist_n[r], mean,
            (mean >= 0) ? mean / (3 * COORD_PER_STL) : -1L,
            (mean >= 0) ? (mean % (3 * COORD_PER_STL)) * 10 / (3 * COORD_PER_STL) : 0L, wbr_retreats[r], wbr_melee[r],
            wbr_far[r], wbr_other[r]);
        wbr_seen[r] = wbr_dist_n[r] = wbr_retreats[r] = 0;
        wbr_dist_sum[r] = 0;
        wbr_melee[r] = wbr_far[r] = wbr_other[r] = 0;
    }
    if (wbs_casts[WBS_HEAL] + wbs_casts[WBS_ARMOUR] + wbs_casts[WBS_SPEED] > 0)
        SYNCLOG("World boss support: %s%ld s: Heal cast %ld times, Armour %ld, Speed %ld (on allies or themselves, by Support "
            "creatures)", (age < 0) ? "the fight's end, " : "", (age < 0) ? 0L : age / 20, wbs_casts[WBS_HEAL],
            wbs_casts[WBS_ARMOUR], wbs_casts[WBS_SPEED]);
    if (age < 0)
        world_boss_roles_watch_reset();
}
