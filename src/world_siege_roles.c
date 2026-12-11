/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_siege_roles.c
 *     Endless world: combat roles of a Siege's heroes (2026-12-09).
 * @par Purpose:
 *     The user, 2026-12-09: "implement the "Roles" system that we implemented for the World Boss Event, to the Siege's
 *     heroes. Each hero will receive a Role randomly, but on whom it fits.
 *       - "Close Combat" mainly to those that only have Melee attacks.
 *       - "Ranged Combat" to those who have Ranged and Spell damage attacks.
 *       - "Tank" is practically Close Combat, has no use yet.
 *       - "Support" to those who have "Speed", "Armour", "Rebound" Spells and should be able to cast it on fellow
 *         allies in a radius of 3 slabs. If they are a Ranged hero, they may stay in ranged distance to cast the
 *         supportive spells and also attack ranged.
 *       - "Healer" to those who have the Heal spell and should be able to cast it on fellow allies in a radius of 3
 *         slabs. They will also stay in ranged distance to attack their enemies.
 *     However, in exception to some: Avatar, Knight, Barbarian and Samurai will only be Close Combat."
 *
 *     When a Siege lands (dn_siege) each of its heroes gets one role, at random (the world's seed, the day, the keeper,
 *     the hero) among those it fits by what it can do at its level (Endless spreads abilities over levels 10, 20, 30 ...,
 *     so a Siege at higher levels has more roles to give):
 *       - Close Combat and Tank: a hero that fights by hand and has no attack reaching past a blow by hand;
 *       - Ranged Combat: a hero with an attack that reaches past a blow by hand (an arrow, a missile, a spell's harm);
 *       - Support: a hero that has Speed, Armour or Rebound;
 *       - Healer: a hero that has Heal;
 *       - the Avatar, Knight, Barbarian and Samurai: Close Combat only (a hero that fits nothing: Close Combat too).
 *     The role stays with the hero: in its camp, on the march, through chunk freezing and the world's save.
 *
 *     What the roles do (the game's own combat still decides whether a hero can reach its enemy or only see it):
 *       - Close Combat and Tank: as at a World Boss, the hero goes in by hand whatever its kind prefers and casts no
 *         ranged attack on the way in (an enemy it can't get to, across lava or water, it still fights from afar with
 *         what it has, as before: the Avatar's, Knight's or Samurai's spells).
 *       - Ranged Combat, and Support and Healer heroes that have a ranged attack: the ranged combat state with only their
 *         attacks that reach past a blow by hand, keeping WSR_NEAR to WSR_FAR from the enemy (as a World Boss team's
 *         Ranged Combat). Support and Healer heroes without one fight as the game would have them.
 *       - Support: every WSR_EVERY turns, when no other ability is under way, the first of Armour, Rebound and Speed that
 *         is ready and wanted goes on a fellow hero (any hero, itself too) within WSR_REACH (3 slabs) that is fighting
 *         and not under it already. Armour: the highest armour first; Rebound: the lowest health first; Speed: the one
 *         nearest its enemy first.
 *       - Healer: Heal, as a World Boss Support heals (the user, 2026-12-01): not those at full health; itself first
 *         when below half its health, else never itself; then the lowest health; any time (in a camp after a fight too).
 *       - The spells at the caster's level, landing on the ally directly (with the spell's beam and sound), as a World
 *         Boss Support's do; an ally a cast is on its way to isn't chosen for that spell again until it lands.
 *       - The game's own self-casting leaves a Support's three and a Healer's Heal to the rotation.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_siege_roles.h"
#include "world_intimidate.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world_stream.h"
#include "world_daynight.h"
#include "world_siegecamp.h"
#include "world_misdeeds.h"
#include "config_creature.h"
#include "config_magic.h"
#include "creature_control.h"
#include "creature_instances.h"
#include "creature_states.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_stats.h"
#include "thing_effects.h"
#include "thing_physics.h"
#include "engine_camera.h"
#include "player_instances.h"
#include "map_data.h"
#include "power_hand.h"
#include "game_legacy.h"
#include "post_inc.h"

#define WSR_MELEE_REACH 284                         /* a blow by hand reaches this far (as world_boss_roles.c) */
#define WSR_NEAR (5 * COORD_PER_STL)                /* a hero fighting from afar backs away nearer than this ... */
#define WSR_FAR (10 * COORD_PER_STL)                /* ... and closes in further than this (or than its attacks reach) */
#define WSR_REACH (3 * STL_PER_SLB * COORD_PER_STL) /* the user: "in a radius of 3 slabs" */
#define WSR_EVERY 4                                 /* a Support or Healer looks for someone to help this often (turns) */
#define WSR_SELF_HEAL_PERCENT 50                    /* a Healer heals itself only below this much of its health */
#define WSR_PENDING 64
#define WSR_PENDING_TURNS 40
#define WSR_WATCH_EVERY 16
#define WSR_LINES 40                                /* log lines about casts */

static const char *const wsr_names[WSR_COUNT] = {"none", "Close Combat", "Ranged Combat", "Tank", "Support", "Healer"};
static const char *const wsr_close_only_kinds[] = {"AVATAR", "KNIGHT", "BARBARIAN", "SAMURAI"};

/* the rotation's spells: Heal (a Healer's), Armour, Rebound, Speed (a Support's, in that order) */
enum { WSS_HEAL = 0, WSS_ARMOUR, WSS_REBOUND, WSS_SPEED, WSS_COUNT };
static const char *const wss_inst_names[WSS_COUNT] = {"HEAL", "ARMOUR", "REBOUND", "SPEED"};
static const char *const wss_spell_names[WSS_COUNT] = {"SPELL_HEAL", "SPELL_ARMOUR", "SPELL_REBOUND", "SPELL_SPEED"};

/* The roles, by thing index; a role belongs to the thing made at that turn (an index taken again isn't the hero). */
struct WsrEntry {
    int32_t made;
    uint8_t role;
};
static struct WsrEntry *wsr_tab;
static long wsr_tab_n;
static ThingIndex *wsr_live; /* the indices holding a role (checked as they are used) */
static long wsr_live_n, wsr_live_cap;
static struct WorldSiegeRoleStats wsr_stats;
static int wsr_lines;

struct WsrPending { ThingIndex target; int8_t spell; GameTurn until; };
static struct WsrPending wsr_pending[WSR_PENDING];

/* Enemy keepers' creatures have roles too (the user, 2026-12-11: "Implement the "Roles" system from the World Boss
   Event to the Enemy Keeper. Their creatures receive a random role where applicable, same way as the Sieges do"): a
   computer keeper's creature (not its Imps) gets one at random among those it fits, once, soon after it joins
   (wsr_keeper_scan); it keeps it while a computer keeper owns it (a creature the player takes loses it). */
#define WSR_KEEPER_SCAN 32 /* turns between looks for a keeper's creatures without a role */

static TbBool wsr_role_owner(PlayerNumber o)
{
    if (o == PLAYER_GOOD)
        return true;
    return world_mode_active() && (o >= 0) && (o < PLAYERS_COUNT) && !world_player_is_human(o) && world_player_is_keeper(o);
}

const char *world_siege_role_name(int role)
{
    return ((role >= 0) && (role < WSR_COUNT)) ? wsr_names[role] : wsr_names[0];
}

static TbBool wsr_table(void)
{
    if (wsr_tab != NULL)
        return true;
    wsr_tab_n = (long)THINGS_COUNT;
    wsr_tab = (struct WsrEntry *)calloc((size_t)wsr_tab_n, sizeof(*wsr_tab));
    return (wsr_tab != NULL);
}

static void wsr_set(const struct Thing *thing, int role)
{
    if ((thing == NULL) || (thing->index <= 0) || !wsr_table() || (thing->index >= wsr_tab_n))
        return;
    struct WsrEntry *e = &wsr_tab[thing->index];
    e->made = thing->creation_turn;
    e->role = (uint8_t)role;
    if (role == WSR_None)
        return;
    for (long k = 0; k < wsr_live_n; k++)
        if (wsr_live[k] == thing->index)
            return; /* (listed already: this thing, or a dead one its index was taken from) */
    if (wsr_live_n >= wsr_live_cap)
    {
        const long cap = (wsr_live_cap == 0) ? 256 : wsr_live_cap * 2;
        ThingIndex *nl = (ThingIndex *)realloc(wsr_live, (size_t)cap * sizeof(*nl));
        if (nl == NULL)
            return;
        wsr_live = nl;
        wsr_live_cap = cap;
    }
    wsr_live[wsr_live_n++] = thing->index;
}

int world_siege_role_of(const struct Thing *thing)
{
    if ((wsr_tab == NULL) || (thing == NULL) || (thing->class_id != TCls_Creature) || !wsr_role_owner(thing->owner) ||
        (thing->index <= 0) || (thing->index >= wsr_tab_n))
        return WSR_None;
    const struct WsrEntry *e = &wsr_tab[thing->index];
    return ((e->role != WSR_None) && (e->role < WSR_COUNT) && (e->made == thing->creation_turn)) ? e->role : WSR_None;
}

/******************************************************************************/
/* What a hero can do */

static CrInstance wsr_instance_named(const char *name)
{
    for (CrInstance i = 1; i < game.conf.crtr_conf.instances_count; i++)
    {
        const char *n = creature_instance_code_name(i);
        if ((n != NULL) && (strcmp(n, name) == 0))
            return i;
    }
    return CrInst_NULL;
}

/** The instance of a rotation spell (kept, and looked up again if the configs change). */
static CrInstance wss_instance(int s)
{
    static CrInstance cache[WSS_COUNT];
    const CrInstance c = cache[s];
    if ((c > 0) && (c < game.conf.crtr_conf.instances_count))
    {
        const char *name = creature_instance_code_name(c);
        if ((name != NULL) && (strcmp(name, wss_inst_names[s]) == 0))
            return c;
    }
    return cache[s] = wsr_instance_named(wss_inst_names[s]);
}

static int wss_kind(CrInstance inst)
{
    if (inst <= CrInst_NULL)
        return -1;
    for (int s = 0; s < WSS_COUNT; s++)
        if (inst == wss_instance(s))
            return s;
    return -1;
}

static TbBool wsr_has_spell(const struct Thing *thing, int s)
{
    const CrInstance inst = wss_instance(s);
    return (inst != CrInst_NULL) && creature_instance_is_available(thing, inst);
}

/** An attack that reaches past a blow by hand (as world_boss_roles.c's: an arrow, a missile, a harmful spell). */
static TbBool wsr_far_attack(CrInstance i)
{
    const struct InstanceInfo *inf = creature_instance_info_get(i);
    return (inf->range_min >= 0) && ((inf->instance_property_flags & InstPF_RangedAttack) != 0) &&
        (inf->range_max > WSR_MELEE_REACH);
}

/** Has the hero such an attack now? Its longest reach in `reach` (may be NULL). */
static TbBool wsr_has_far_attack(const struct Thing *thing, long *reach)
{
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl))
        return false;
    TbBool any = false;
    long best = 0;
    for (CrInstance i = 1; i < game.conf.crtr_conf.instances_count; i++)
    {
        if (!creature_instance_is_available(thing, i) || !wsr_far_attack(i))
            continue;
        any = true;
        best = max(best, (long)world_misdeeds_inst_range(thing, i, creature_instance_info_get(i)->range_max));
    }
    if (reach != NULL)
        *reach = best;
    return any;
}

static TbBool wsr_close_only(const struct Thing *thing)
{
    const char *name = creature_code_name(thing->model); /* ("AVATAR": thing_model_name says "creature AVATAR") */
    for (int i = 0; (name != NULL) && (i < (int)(sizeof(wsr_close_only_kinds) / sizeof(wsr_close_only_kinds[0]))); i++)
        if (strcmp(name, wsr_close_only_kinds[i]) == 0)
            return true;
    return false;
}

/** The roles a hero fits, as bits (1 << role). */
static unsigned wsr_fits(const struct Thing *thing)
{
    if (wsr_close_only(thing))
        return 1u << WSR_Close;
    unsigned fits = 0;
    const TbBool far = wsr_has_far_attack(thing, NULL);
    if (creature_has_melee_attack(thing) && !far)
        fits |= (1u << WSR_Close) | (1u << WSR_Tank);
    if (world_intimidate_kind(thing))
        fits |= 1u << WSR_Tank; /* Intimidation is the Tank's (world_intimidate.c, 2026-12-11) */
    if (far)
        fits |= 1u << WSR_Ranged;
    if (wsr_has_spell(thing, WSS_SPEED) || wsr_has_spell(thing, WSS_ARMOUR) || wsr_has_spell(thing, WSS_REBOUND))
        fits |= 1u << WSR_Support;
    if (wsr_has_spell(thing, WSS_HEAL))
        fits |= 1u << WSR_Healer;
    return (fits != 0) ? fits : (1u << WSR_Close);
}

TbBool world_siege_role_fits(const struct Thing *thing, int role)
{
    return (role > WSR_None) && (role < WSR_COUNT) && ((wsr_fits(thing) & (1u << role)) != 0);
}

static uint64_t wsr_mix(uint64_t z)
{
    z += 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

void world_siege_roles_assign(PlayerNumber plyr_idx, long day)
{
    if (!wsr_table())
        return;
    int n = 0, by_role[WSR_COUNT] = {0};
    char list[600] = "";
    size_t len = 0;
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = slist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if ((t->creation_turn != (int32_t)game.play_gameturn) || !world_raid_hero(t) ||
            (world_raid_hero_target(t) != plyr_idx) || (world_siege_role_of(t) != WSR_None))
            continue;
        const unsigned fits = wsr_fits(t);
        int choices[WSR_COUNT], nc = 0;
        for (int r = WSR_Close; r < WSR_COUNT; r++)
            if ((fits & (1u << r)) != 0)
                choices[nc++] = r;
        const uint64_t z = wsr_mix(world_seed() ^ ((uint64_t)day << 20) ^ ((uint64_t)(plyr_idx + 1) << 40) ^
            (uint64_t)t->index ^ 0x5E6E201E5ULL);
        const int role = choices[z % (uint64_t)nc];
        wsr_set(t, role);
        wsr_stats.given[role]++;
        by_role[role]++;
        n++;
        if (len + 48 < sizeof(list))
            len += (size_t)snprintf(list + len, sizeof(list) - len, "%s%s %s", (len > 0) ? ", " : "",
                creature_code_name(t->model), wsr_names[role]);
    }
    if (n > 0)
        SYNCLOG("World: day %ld: the Siege on player %d: roles for its %d heroes: Close Combat %d, Ranged Combat %d, Tank %d,"
            " Support %d, Healer %d (%s)", day, (int)plyr_idx, n, by_role[WSR_Close], by_role[WSR_Ranged], by_role[WSR_Tank],
            by_role[WSR_Support], by_role[WSR_Healer], list);
}

/******************************************************************************/
/* Combat */

TbBool world_siege_role_ranged(const struct Thing *fighter)
{
    const int role = world_siege_role_of(fighter);
    return ((role == WSR_Ranged) || (role == WSR_Support) || (role == WSR_Healer)) && wsr_has_far_attack(fighter, NULL);
}

TbBool world_siege_role_melee_only(const struct Thing *fighter)
{
    const int role = world_siege_role_of(fighter);
    return (role == WSR_Close) || (role == WSR_Tank);
}

void world_siege_role_distance(const struct Thing *fighter, MapCoordDelta *near_dist, MapCoordDelta *far_dist)
{
    const int role = world_siege_role_of(fighter);
    long reach = 0;
    if (((role != WSR_Ranged) && (role != WSR_Support) && (role != WSR_Healer)) || !wsr_has_far_attack(fighter, &reach))
        return;
    *near_dist = WSR_NEAR;
    *far_dist = (MapCoordDelta)max((long)WSR_NEAR + 2 * COORD_PER_STL, min((long)WSR_FAR, reach - COORD_PER_STL));
}

TbBool world_siege_role_skips_self(const struct Thing *thing, CrInstance inst)
{
    const int s = wss_kind(inst);
    if (s < 0)
        return false;
    const int role = world_siege_role_of(thing);
    return ((role == WSR_Healer) && (s == WSS_HEAL)) || ((role == WSR_Support) && (s != WSS_HEAL));
}

/******************************************************************************/
/* Support and Healer: the rotation */

static TbBool wsr_is_pending(ThingIndex target, int s)
{
    for (int i = 0; i < WSR_PENDING; i++)
        if ((wsr_pending[i].target == target) && (wsr_pending[i].spell == s) &&
            ((GameTurnDelta)(wsr_pending[i].until - game.play_gameturn) > 0))
            return true;
    return false;
}

static void wsr_add_pending(ThingIndex target, int s)
{
    int slot = 0;
    for (int i = 0; i < WSR_PENDING; i++)
        if ((GameTurnDelta)(wsr_pending[i].until - game.play_gameturn) <= 0)
        {
            slot = i;
            break;
        } else if ((GameTurnDelta)(wsr_pending[i].until - wsr_pending[slot].until) < 0)
            slot = i;
    wsr_pending[slot].target = target;
    wsr_pending[slot].spell = (int8_t)s;
    wsr_pending[slot].until = game.play_gameturn + WSR_PENDING_TURNS;
}

static void wsr_drop_pending(ThingIndex target, int s)
{
    for (int i = 0; i < WSR_PENDING; i++)
        if ((wsr_pending[i].target == target) && (wsr_pending[i].spell == s))
            wsr_pending[i].until = game.play_gameturn;
}

/** A fellow hero that can be helped: the caster's side, alive, awake, not in a hand. */
static TbBool wsr_ally(const struct Thing *caster, const struct Thing *t)
{
    return (t != NULL) && thing_exists(t) && (t->class_id == TCls_Creature) && (t->owner == caster->owner) &&
        !creature_is_dying(t) && !creature_is_being_unconscious(t) && !thing_is_picked_up(t) &&
        !creature_is_kept_in_prison(t);
}

static TbBool wsr_fighting(const struct Thing *t)
{
    const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
    return !creature_control_invalid(cctrl) && ((cctrl->combat_flags & (CmbtF_Melee | CmbtF_Ranged)) != 0);
}

/** How much a fellow hero wants this spell from this caster (higher first; < 0: not at all). */
static long wsr_want(const struct Thing *caster, const struct Thing *t, int s)
{
    const struct CreatureControl *tctrl = creature_control_get_from_thing(t);
    if (creature_control_invalid(tctrl) || wsr_is_pending(t->index, s))
        return -1;
    const long frac = (long)t->health * 1000 / max(1L, (long)tctrl->max_health);
    switch (s)
    {
    case WSS_HEAL:
        if (t->health >= tctrl->max_health)
            return -1;
        if (t->index == caster->index)
            return ((long)t->health * 100 < (long)tctrl->max_health * WSR_SELF_HEAL_PERCENT) ? 2000000L : -1;
        return 1000000L - frac;
    case WSS_ARMOUR:
        if (!wsr_fighting(t) || creature_under_spell_effect(t, CSAfF_Armour))
            return -1;
        return calculate_correct_creature_armour(t) + 1;
    case WSS_REBOUND:
        if (!wsr_fighting(t) || creature_under_spell_effect(t, CSAfF_Rebound))
            return -1;
        return 1000000L - frac;
    case WSS_SPEED:
    {
        if (!wsr_fighting(t) || creature_under_spell_effect(t, CSAfF_Speed))
            return -1;
        const struct Thing *enemy = thing_get(tctrl->combat.battle_enemy_idx);
        const long d = (thing_exists(enemy) && (enemy->class_id == TCls_Creature)) ?
            (long)get_2d_distance(&t->mappos, &enemy->mappos) : 999999L;
        return max(1L, 1000000L - d);
    }
    default:
        return -1;
    }
}

/** The fellow hero (the caster too) within reach that wants this spell most; NULL: nobody (in map order). */
static struct Thing *wsr_best(struct Thing *caster, int s)
{
    const MapSubtlCoord r = WSR_REACH / COORD_PER_STL;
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
                if ((t->class_id != TCls_Creature) || !wsr_ally(caster, t) ||
                    (get_2d_distance(&caster->mappos, &t->mappos) > WSR_REACH))
                    continue;
                const long want = wsr_want(caster, t, s);
                if (want > best_want)
                {
                    best_want = want;
                    best = t;
                }
            }
        }
    return best;
}

static void wsr_rotation(struct Thing *thing, int role)
{
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl) || (cctrl->instance_id != CrInst_NULL) || !wsr_ally(thing, thing) ||
        ((thing->alloc_flags & TAlF_IsControlled) != 0) || creature_under_spell_effect(thing, CSAfF_Chicken) ||
        creature_under_spell_effect(thing, CSAfF_Freeze))
        return;
    const int first = (role == WSR_Healer) ? WSS_HEAL : WSS_ARMOUR, last = (role == WSR_Healer) ? WSS_HEAL : WSS_SPEED;
    for (int s = first; s <= last; s++)
    {
        const CrInstance inst = wss_instance(s);
        if ((inst == CrInst_NULL) || !creature_instance_is_available(thing, inst) || !creature_instance_has_reset(thing, inst))
            continue;
        struct Thing *target = wsr_best(thing, s);
        if (target == NULL)
            continue;
        const long apart = (long)get_2d_distance(&thing->mappos, &target->mappos);
        const struct CreatureControl *tctrl = creature_control_get_from_thing(target);
        /* the watch: what the choice was */
        wsr_stats.casts[s]++;
        if (target != thing)
            wsr_stats.casts_on_other++;
        if (apart > WSR_REACH)
            wsr_stats.casts_out_of_reach++;
        wsr_stats.max_cast_dist = max(wsr_stats.max_cast_dist, apart);
        if ((s == WSS_HEAL) && !creature_control_invalid(tctrl))
        {
            if (target->health >= tctrl->max_health)
                wsr_stats.heal_full++;
            if ((target == thing) && ((long)target->health * 100 >= (long)tctrl->max_health * WSR_SELF_HEAL_PERCENT))
                wsr_stats.heal_self_high++;
        }
        if ((s != WSS_HEAL) && !wsr_fighting(target))
            wsr_stats.buff_not_fighting++;
        if (wsr_lines < WSR_LINES)
        {
            wsr_lines++;
            SYNCLOG("World: Siege %s %s (index %d, level %d) casts %s on %s (index %d, %ld from it): health %ld of %ld%s",
                wsr_names[role], creature_code_name(thing->model), (int)thing->index, (int)cctrl->exp_level + 1, wss_inst_names[s],
                (target == thing) ? "itself" : creature_code_name(target->model), (int)target->index, apart, (long)target->health,
                creature_control_invalid(tctrl) ? 0L : (long)tctrl->max_health, wsr_fighting(target) ? ", fighting" : "");
        }
        set_creature_instance(thing, inst, target->index, NULL);
        wsr_add_pending(target->index, s);
        return;
    }
}

TbBool world_siege_role_cast(struct Thing *caster, ThingIndex target_idx, SpellKind spl_idx)
{
    if ((target_idx == 0) || (target_idx == caster->index))
        return false;
    const int role = world_siege_role_of(caster);
    if ((role != WSR_Support) && (role != WSR_Healer))
        return false;
    const char *name = spell_code_name(spl_idx);
    int s = -1;
    for (int i = 0; (i < WSS_COUNT) && (name != NULL); i++)
        if (strcmp(name, wss_spell_names[i]) == 0)
            s = i;
    if ((s < 0) || ((role == WSR_Healer) != (s == WSS_HEAL)))
        return false;
    struct Thing *target = thing_get(target_idx);
    if (!wsr_ally(caster, target) || (get_2d_distance(&caster->mappos, &target->mappos) > WSR_REACH * 3 / 2))
        return false; /* (gone, or walked off since the cast began: the game's own cast) */
    const struct CreatureControl *cctrl = creature_control_get_from_thing(caster);
    struct SpellConfig *spconf = get_spell_config(spl_idx);
    if (creature_control_invalid(cctrl) || spell_config_is_invalid(spconf))
        return false;
    /* the spell's own beam from the caster to the ally and its sound; the spell at the caster's level */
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
    apply_spell_effect_to_thing(target, spl_idx, cctrl->exp_level, caster->owner);
    wsr_drop_pending(target_idx, s);
    return true;
}

/** A computer keeper's creatures without a role get one (as a Siege's heroes). */
static void wsr_keeper_scan(void)
{
    if (!wsr_table())
        return;
    int n = 0, by_role[WSR_COUNT] = {0};
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = slist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if ((t->owner == PLAYER_GOOD) || !wsr_role_owner(t->owner) || thing_is_creature_digger(t) ||
            creature_is_dying(t) || creature_is_kept_in_custody(t) || (world_siege_role_of(t) != WSR_None))
            continue;
        const unsigned fits = wsr_fits(t);
        int choices[WSR_COUNT], nc = 0;
        for (int r = WSR_Close; r < WSR_COUNT; r++)
            if ((fits & (1u << r)) != 0)
                choices[nc++] = r;
        const uint64_t z = wsr_mix(world_seed() ^ ((uint64_t)(uint32_t)t->creation_turn << 20) ^
            ((uint64_t)(t->owner + 1) << 52) ^ (uint64_t)t->index ^ 0x4B52201EULL);
        const int role = choices[z % (uint64_t)nc];
        wsr_set(t, role);
        wsr_stats.given[role]++;
        by_role[role]++;
        n++;
    }
    static int said;
    if ((n > 0) && (said < 200))
    {
        said++;
        SYNCLOG("World: roles for %d of the computer keepers' creatures: Close Combat %d, Ranged Combat %d, Tank %d,"
            " Support %d, Healer %d", n, by_role[WSR_Close], by_role[WSR_Ranged], by_role[WSR_Tank], by_role[WSR_Support],
            by_role[WSR_Healer]);
    }
}

void world_siege_roles_turn(void)
{
    if (world_mode_active() && ((game.play_gameturn % WSR_KEEPER_SCAN) == 7))
        wsr_keeper_scan();
    if ((wsr_tab == NULL) || (wsr_live_n == 0) || !world_mode_active())
        return;
    const GameTurn now = game.play_gameturn;
    for (long k = 0; k < wsr_live_n;)
    {
        struct Thing *t = thing_get(wsr_live[k]);
        const int role = thing_is_invalid(t) ? WSR_None : world_siege_role_of(t);
        if ((role == WSR_None) || !thing_exists(t))
        {
            wsr_live[k] = wsr_live[--wsr_live_n]; /* (dead, or its index taken by another thing) */
            continue;
        }
        k++;
        if ((role == WSR_Support) || (role == WSR_Healer))
        {
            if (((now + t->index) % WSR_EVERY) == 0)
                wsr_rotation(t, role);
        }
        /* the watch: by hand or from afar, by role */
        if ((((now + t->index) % WSR_WATCH_EVERY) == 0) && wsr_fighting(t))
        {
            const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
            const TbBool ranged_family = (role == WSR_Ranged) || (role == WSR_Support) || (role == WSR_Healer);
            if (!ranged_family || wsr_has_far_attack(t, NULL))
                wsr_stats.combat[role][(cctrl->combat_flags & CmbtF_Ranged) ? 1 : 0]++;
        }
    }
}

/******************************************************************************/
/* Freezing, the save */

uint8_t world_siege_role_freeze(const struct Thing *thing)
{
    return (uint8_t)world_siege_role_of(thing);
}

void world_siege_role_thaw(struct Thing *thing, uint8_t role)
{
    if ((role > WSR_None) && (role < WSR_COUNT) && (thing != NULL) && wsr_role_owner(thing->owner))
        wsr_set(thing, role);
}

#define WSR_SAVE_ENTRY 9 /* the thing's index (4), the turn it was made (4), the role (1) */

static long wsr_saved_count(void)
{
    long n = 0;
    for (long k = 0; k < wsr_live_n; k++)
    {
        const struct Thing *t = thing_get(wsr_live[k]);
        if (!thing_is_invalid(t) && thing_exists(t) && (world_siege_role_of(t) != WSR_None))
            n++;
    }
    return n;
}

size_t world_siege_roles_save_size(void)
{
    const long n = wsr_saved_count();
    return (n == 0) ? 0 : 4 + (size_t)n * WSR_SAVE_ENTRY;
}

void world_siege_roles_save(uint8_t *buf)
{
    const uint32_t n = (uint32_t)wsr_saved_count();
    memcpy(buf, &n, 4);
    uint8_t *p = buf + 4;
    for (long k = 0; k < wsr_live_n; k++)
    {
        const struct Thing *t = thing_get(wsr_live[k]);
        if (thing_is_invalid(t) || !thing_exists(t))
            continue;
        const int role = world_siege_role_of(t);
        if (role == WSR_None)
            continue;
        const uint32_t idx = (uint32_t)t->index;
        const int32_t made = t->creation_turn;
        memcpy(p, &idx, 4);
        memcpy(p + 4, &made, 4);
        p[8] = (uint8_t)role;
        p += WSR_SAVE_ENTRY;
    }
}

TbBool world_siege_roles_load(const uint8_t *buf, size_t len)
{
    world_siege_roles_reset();
    world_intimidate_reset();
    if (len < 4)
        return (len == 0);
    uint32_t n;
    memcpy(&n, buf, 4);
    if ((size_t)n * WSR_SAVE_ENTRY + 4 > len)
        return false;
    if (!wsr_table())
        return false;
    for (uint32_t i = 0; i < n; i++)
    {
        const uint8_t *p = buf + 4 + (size_t)i * WSR_SAVE_ENTRY;
        uint32_t idx;
        int32_t made;
        memcpy(&idx, p, 4);
        memcpy(&made, p + 4, 4);
        const uint8_t role = p[8];
        if ((idx == 0) || ((long)idx >= wsr_tab_n) || (role == WSR_None) || (role >= WSR_COUNT))
            continue;
        /* (as wsr_set, by index: the things may come after this record) */
        struct WsrEntry *e = &wsr_tab[idx];
        e->made = made;
        e->role = role;
        if (wsr_live_n >= wsr_live_cap)
        {
            const long cap = (wsr_live_cap == 0) ? 256 : wsr_live_cap * 2;
            ThingIndex *nl = (ThingIndex *)realloc(wsr_live, (size_t)cap * sizeof(*nl));
            if (nl == NULL)
                return false;
            wsr_live = nl;
            wsr_live_cap = cap;
        }
        wsr_live[wsr_live_n++] = (ThingIndex)idx;
    }
    SYNCLOG("World: %lu roles loaded (Siege heroes, computer keepers' creatures)", (unsigned long)n);
    return true;
}

void world_siege_roles_reset(void)
{
    if (wsr_tab != NULL)
        memset(wsr_tab, 0, (size_t)wsr_tab_n * sizeof(*wsr_tab));
    wsr_live_n = 0;
    memset(wsr_pending, 0, sizeof(wsr_pending));
}

void world_siege_roles_stats(struct WorldSiegeRoleStats *out)
{
    *out = wsr_stats;
}
