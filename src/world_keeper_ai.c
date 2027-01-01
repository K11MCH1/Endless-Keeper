/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_keeper_ai.c
 *     Endless worlds: the enemy keepers' brain over KeeperFX's computer player (2026-11-23).
 * @par Purpose:
 *     The user, 2026-11-23: enemy keepers were "too simplistic": they had trouble growing their dungeon, nurturing their
 *     creatures, exploring for points of interest, attacking heroes, capturing and converting them; "Encountering
 *     Players shouldn't always be met with an instant assault, they should know how to bully the player, know when to
 *     retreat, know when to be defensive, know when to be aggressive. They should be able to know when they are dealing
 *     with too much and be able to cut themselves off [...] Basically smart ai that can have multiple personalities."
 *
 *     KeeperFX's computer player stays the keeper's hands (digging, building rooms, dropping creatures, its traps,
 *     doors and prison tendency). This brain thinks for each awake keeper every few seconds and steers those hands:
 *     - it measures its own army (world_threat.c), the enemies inside its home and near it, its wounded;
 *     - it takes a stance: Calm (nurture and explore), Probe (a small party tests a neighbour), Bully (hunting a weaker
 *       neighbour's Imps), Assault (KeeperFX's attack plans are let loose on that neighbour, and its creatures are
 *       carried to the fight), Retreat (an assault that cost too much: creatures carried home), Defend (intruders at
 *       home: Call to Arms, creatures dropped on them) and Turtle (too many intruders: it also cuts its tunnels with the
 *       Cave-In fill and turns the cut into a trap place, for the stock trap check to fill with its best trap);
 *     - KeeperFX's attack plans only run when the brain says Assault (computer_check_attack_with_filter asks);
 *     - Calm: it chooses what its Library levels (the player's rules: room levels by time, the Training Room's creature
 *       level cap), sends creatures to train, carries prisoners to torture, digs towards portals, neutral creatures and
 *       hero outposts, and raids an outpost when strong enough.
 *     A personality, the same for a keeper in every load of the world (from its record), weighs all of this: the
 *     Warlord, the Bully, the Turtle, the Collector, the Torturer, the Opportunist and the Diplomat.
 *     When a keeper wakes after being left alone it has grown: gold mined by its Imps (world_keeper_ai_woke).
 *
 *     Game state: it runs on the simulating machine (lockstep machines alike: no randomness of its own, only the game's
 *     state), and is saved (the world extra KAI1).
 *
 * Test hooks: KFX_WORLD_KAILOG=1 logs every thought; KFX_WORLD_KAIPERSONA=n gives every keeper personality n (0-6).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_keeper_ai.h"
#include "world_assist.h"
#include "world_wallbreak.h"
#include "world_workshop.h"
#include "thing_traps.h"
#include "world_champion.h"
#include "world_boss.h"
#include "net_state.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "bflib_basics.h"
#include "bflib_math.h"
#include "config.h"
#include "config_creature.h"
#include "config_magic.h"
#include "config_terrain.h"
#include "creature_control.h"
#include "creature_states.h"
#include "creature_jobs.h"
#include "creature_states_train.h"
#include "creature_states_rsrch.h"
#include "dungeon_data.h"
#include "game_legacy.h"
#include "map_data.h"
#include "map_events.h"
#include "player_computer.h"
#include "player_data.h"
#include "player_instances.h"
#include "player_utils.h"
#include "power_hand.h"
#include "power_specials.h"
#include "room_data.h"
#include "room_util.h"
#include "config_trapdoor.h"
#include "slab_data.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_objects.h"
#include "world_daynight.h"
#include "world_siegecamp.h"
#include "world_alarm.h"
#include "world_fill.h"
#include "world_gen.h"
#include "world_outpost.h"
#include "world_progress.h"
#include "world_pentagram.h"
#include "world_layout.h"
#include "world_captives.h"
#include "world_caretaker.h"
#include "config_compp.h"
#include "world_rivals.h"
#include "world_stream.h"
#include "world_threat.h"
#include "world_truce.h"
#include "thing_navigate.h"
#include "bflib_planar.h"
#include "map_blocks.h"
#include "creature_states_combt.h"
#include "game_merge.h"
#include "world_vault.h"
#include "world_ice.h"
#include "world_circles.h"
#include "spdigger_stack.h"
#include "tasks_list.h"
#include "creature_states_gardn.h"
#include "creature_states_lair.h"
#include "creature_states_mood.h"
#include "config_crtrstates.h"
#include "thing_stats.h"
#include "thing_doors.h"
#include "magic_powers.h"
#include "packets.h"
#include "world_pentagram_hooks.h"
#include "keeperfx.hpp"
#include "world_undead.h"
#include "world_game_rules.h"
#include "world_dm_arena.h"
#include "world_deathmatch.h"
#include "world_crowns.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
#define KAI_THINK 64                 /* turns between a keeper's thoughts */
#define KAI_HOME_R 20                /* slabs from its heart: home */
#define KAI_CONTACT_R 70             /* slabs from its heart: neighbours it reacts to */
#define KAI_REACH_R 120              /* slabs: hearts it may march on */
#define KAI_WX_R 150 /* slabs: how far round it the endless explorer and its hero raids look (+5 a way out reached) */
#define KAI_EXPLORE_R 90             /* slabs: points of interest it digs to */
#define KAI_PROBE_GAP (20 * 120)     /* turns between two probes or bullying runs */
#define KAI_EXPLORE_GAP (20 * 150)
#define KAI_CUT_GAP (20 * 60)
#define KAI_RETREAT_TURNS (20 * 90)  /* a retreat lasts at least this */
#define KAI_TRAIN_GAP (20 * 120)
#define KAI_REGROUP_TURNS (20 * 180) /* after a retreat, no assault on the same keeper this long */
#define KAI_IDLE_ASSAULT (20 * 60)   /* an assault with nothing to march on ends after this */
#define KAI_FORTIFY_GAP (20 * 120)   /* turns between two looks at its defences (the Turtle: a third of it) */
#define KAI_OUTPOST_GAP (20 * 300)   /* turns between two looks for a far portal to build beside */
#define KAI_OUTPOST_FAR 25           /* slabs from its heart: a portal this far gets a Lair beside it */
#define KAI_KEEP_OUT 12
#define KAI_CTA_TURNS (20 * 25) /* how long a party's Call To Arms stays up */
#define KAI_MIN_FIGHTERS 3 /* fewer able creatures than this: no party goes out (no bullying, probing or assault) */              /* slabs: it claims nothing this near another keeper's ground (not assaulting) */
#define KAI_DANGER_R 1               /* slabs: its Imps take no job on or this near a foe's ground (the economy, 2026-11-30) */
#define KAI_CATCH_UP_MAX 8           /* rooms built or grown at most when it wakes */
#define KAI_XP_KEEPERS 256           /* world keepers on record (world_stream.c WORLD_MAX_KEEPERS) */
#define KAI_SLEEP_XP_DAY 500         /* Pentagram XP a world day alone (2026-12-01) ... */
#define KAI_SLEEP_XP_DAYS 30         /* ... for at most this many days */

enum KaiPersonality { KaiP_Warlord = 0, KaiP_Bully, KaiP_Turtle, KaiP_Collector, KaiP_Torturer, KaiP_Opportunist,
    KaiP_Diplomat, KaiP_COUNT };

struct KaiTraits {
    const char *name;
    int assault;      /* % of a neighbour's army its own must be to march on it */
    int bully;        /* % (of the neighbour's army) at which it hunts its Imps; 0: never */
    int probe;        /* 0-100: how readily it tests a neighbour with a small party */
    int retreat;      /* % of its army an assault may cost before it falls back */
    int turtle;       /* intruders' power, % of its own, at which it cuts its tunnels */
    int explore;      /* 0-100: how much it digs towards points of interest */
    int outpost;      /* % of an outpost's guess it needs to raid one; 0: never */
    int needs_busy;   /* 1: only marches on a neighbour busy fighting someone else */
    int provoked;     /* 1: only marches on a neighbour that came into its home first */
    const int8_t *focus; /* what its Library levels first (Amenity Mastery entries), -1 ends */
};

/* entries: 0 Lair, 1 Hatchery, 2 Library, 3 Training Room, 4-10 spells (4 Create Imp, 8 Heal, 9 Lightning, 10 Protect),
   11 Treasury, 12 Workshop, 13 Prison, 14 Torture, 15 Barracks, 16 Graveyard */
static const int8_t kai_focus_war[] = {3, 9, 10, 0, 1, -1};
static const int8_t kai_focus_bully[] = {3, 6, 9, 1, -1};
static const int8_t kai_focus_turtle[] = {12, 3, 10, 8, 0, -1};
static const int8_t kai_focus_collect[] = {2, 3, 11, 4, -1};
static const int8_t kai_focus_torture[] = {13, 14, 3, 16, -1};
static const int8_t kai_focus_opport[] = {3, 9, 6, 2, -1};
static const int8_t kai_focus_diplo[] = {11, 2, 3, 8, -1};

static const struct KaiTraits kai_traits[KaiP_COUNT] = {
    /* name           assault bully probe retreat turtle explore outpost busy provoked focus */
    {"the Warlord",      100,   0,   60,     70,    250,     30,    90,    0,   0, kai_focus_war},
    {"the Bully",        160,  80,   80,     30,    150,     30,     0,    0,   0, kai_focus_bully},
    {"the Turtle",       260,   0,   10,     25,     80,     20,     0,    0,   0, kai_focus_turtle},
    {"the Collector",    300,   0,   20,     30,    100,     90,   120,    0,   0, kai_focus_collect},
    {"the Torturer",     140,   0,   40,     40,    140,     40,   110,    0,   0, kai_focus_torture},
    {"the Opportunist",  110,  90,   50,     35,    130,     50,   150,    1,   0, kai_focus_opport},
    {"the Diplomat",     130,   0,    0,     25,    120,     50,     0,    0,   1, kai_focus_diplo},
};

enum KaiStance { KaiS_Calm = 0, KaiS_Probe, KaiS_Bully, KaiS_Assault, KaiS_Retreat, KaiS_Defend, KaiS_Turtle, KaiS_War,
    KaiS_COUNT };
static const char *const kai_stance_names[KaiS_COUNT] = {"calm", "probing", "bullying", "assaulting", "retreating",
    "defending", "turtling", "warring"};

#pragma pack(1)
struct KaiState {
    uint8_t used;
    uint8_t stance;
    uint8_t personality;
    int8_t target;            /* the neighbour of its stance (-1 none) */
    uint32_t since;           /* the turn its stance began */
    uint32_t last_probe;
    uint32_t last_explore;
    uint32_t last_cut;
    uint32_t last_train;
    uint32_t last_outpost;
    uint32_t last_retreat;    /* no new assault on its last target for a while after falling back */
    float assault_power;      /* its army's power when its assault began */
    PlayerBitFlags provoked_by; /* neighbours that came into its home */
    uint32_t last_fortify;    /* doors and trap places towards its foes */
    uint32_t last_outpost_build; /* a Lair beside a far portal */
};
#pragma pack()

static struct KaiState kai[PLAYERS_MAX];
static int kai_log = -1;
static int kai_forced_persona = -2;

/******************************************************************************/
static TbBool kai_logging(void)
{
    if (kai_log < 0)
        kai_log = (getenv("KFX_WORLD_KAILOG") != NULL) ? 1 : 0;
    return kai_log > 0;
}

/* Test switch KFX_KAI_CLASSIC=1 (2026-11-23, the user's play-test on a small fixed map): the brain also runs the computer
   keepers of a normal level (not an Endless world). The world's own parts stay off there: the portals and structures the
   world knows, hero outposts, the Cave-In fill and growth while asleep. Without the switch normal levels are stock. */
static TbBool kai_classic(void)
{
    static int on = -1;
    if (on < 0)
    {
        const char *v = getenv("KFX_KAI_CLASSIC");
        on = ((v != NULL) && (atoi(v) != 0)) ? 1 : 0;
    }
    return (on > 0) && !world_mode_active();
}

/** A keeper the brain leaves alone: a human's (in an Endless world, a dropped human's seat too). */
static TbBool kai_is_human(PlayerNumber p)
{
    if (world_mode_active())
        return world_player_is_human(p);
    const struct PlayerInfo *player = get_player(p);
    return player_exists(player) && ((player->allocflags & PlaF_CompCtrl) == 0);
}

static int kai_personality_of(uint32_t id_hash)
{
    if (kai_forced_persona == -2)
    {
        const char *v = getenv("KFX_WORLD_KAIPERSONA");
        kai_forced_persona = (v != NULL) ? max(0, min(atoi(v), KaiP_COUNT - 1)) : -1;
    }
    if (kai_forced_persona >= 0)
        return kai_forced_persona;
    return (int)(((uint64_t)id_hash * KaiP_COUNT) >> 32); /* (the hash's high bits: an even spread) */
}

const char *world_keeper_ai_personality_name(PlayerNumber plyr_idx)
{
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX) || !kai[plyr_idx].used)
        return "";
    return kai_traits[kai[plyr_idx].personality].name;
}

/** Squared subtile distance, at most LONG_MAX. In 64 bits (audit 2026-11-28): `long` is 32-bit on Windows, and from about
 *  15,450 slabs apart (the World Boss arena is 400,000 out) the square wrapped, often negative: a creature in the arena
 *  counted as an intruder at home, and the keeper turtled, called to arms and filled its own corridors. */
static long kai_dist2(const struct Coord3d *a, const struct Coord3d *b)
{
    const int64_t dx = (int64_t)a->x.stl.num - b->x.stl.num, dy = (int64_t)a->y.stl.num - b->y.stl.num;
    const int64_t d2 = dx * dx + dy * dy;
    return (d2 > (int64_t)LONG_MAX) ? LONG_MAX : (long)d2;
}

#define KAI_SLABS2(s) ((long)(s) * STL_PER_SLB * (long)(s) * STL_PER_SLB)

static TbBool kai_enemy(PlayerNumber p, PlayerNumber o)
{
    if ((o == p) || (o < 0) || (o >= PLAYERS_COUNT) || (o == game.neutral_player_num))
        return false;
    if (world_truce_allied(p, o))
        return false;
    return (o == PLAYER_GOOD) || players_are_enemies(p, o);
}

/** What a keeper sees in one look round. */
struct KaiView {
    struct WorldArmy army;
    int own, wounded, away;              /* its creatures, those under 40% health, those far from home */
    double home_power[PLAYERS_MAX];      /* enemies inside its home */
    double near_power[PLAYERS_MAX];      /* enemies near it */
    double march_power[PLAYERS_MAX];     /* those of them off their own keeper's ground: a force on the march */
    struct Coord3d march_pos[PLAYERS_MAX]; /* the nearest of each neighbour's marching creatures */
    struct Coord3d home_pos;             /* the intruder nearest its heart */
    long home_d2;
    struct Coord3d near_pos[PLAYERS_MAX];  /* the nearest creature of each neighbour */
    long near_d2[PLAYERS_MAX];
    struct Coord3d imp_pos[PLAYERS_MAX];   /* the nearest Imp of each neighbour */
    long imp_d2[PLAYERS_MAX];
    struct Coord3d neutral_pos;          /* the nearest neutral creature (to claim) */
    long neutral_d2;
    TbBool fighting[PLAYERS_MAX];        /* a neighbour's creatures are fighting someone */
};

const struct Thing *world_keeper_ai_known_heart(PlayerNumber observer, PlayerNumber owner)
{
    const struct Thing *heart = find_players_dungeon_heart(owner);
    if (observer != owner && dm_classic_active() && thing_exists(heart) && !thing_revealed(heart, observer))
        return INVALID_THING;
    return heart;
}

static void kai_look(PlayerNumber p, const struct Coord3d *heart, struct KaiView *v)
{
    memset(v, 0, sizeof(*v));
    const TbBool use_fog = world_keeper_ai_is_assistant(p) || dm_classic_active();
    world_threat_army(p, &v->army);
    v->home_d2 = LONG_MAX;
    v->neutral_d2 = LONG_MAX;
    for (int i = 0; i < PLAYERS_MAX; i++)
        v->near_d2[i] = v->imp_d2[i] = LONG_MAX;
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = slist->index; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if (thing_is_picked_up(t) || creature_is_dying(t))
            continue;
        if (world_apart_thing(t))
            continue; /* (the World Boss arena is no keeper's neighbourhood: pitfall of 2026-11-14, audit 2026-11-28) */
        const PlayerNumber o = t->owner;
        const long d2 = kai_dist2(&t->mappos, heart);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if (creature_control_invalid(cctrl))
            continue;
        if (o == p)
        {
            if (thing_is_creature_digger(t))
                continue;
            v->own++;
            if ((cctrl->max_health > 0) && (t->health * 100 < cctrl->max_health * 40))
                v->wounded++;
            if (d2 > KAI_SLABS2(KAI_HOME_R))
                v->away++;
            continue;
        }
        if (use_fog && (creature_is_invisible(t) || !thing_revealed(t, p)))
            continue;
        if (o == game.neutral_player_num)
        {
            if ((d2 < v->neutral_d2) && (d2 <= KAI_SLABS2(KAI_EXPLORE_R)))
            {
                v->neutral_d2 = d2;
                v->neutral_pos = t->mappos;
            }
            continue;
        }
        if (!kai_enemy(p, o) || (o >= PLAYERS_MAX) || (d2 > KAI_SLABS2(KAI_CONTACT_R)))
            continue;
        if (creature_is_kept_in_prison(t) || creature_is_being_tortured(t))
            continue;
        if (thing_is_creature_digger(t))
        {
            if (d2 < v->imp_d2[o])
            {
                v->imp_d2[o] = d2;
                v->imp_pos[o] = t->mappos;
            }
            continue;
        }
        const double pw = world_threat_power(t->model, (int)cctrl->exp_level + 1);
        v->near_power[o] += pw;
        if (d2 < v->near_d2[o])
        {
            v->near_d2[o] = d2;
            v->near_pos[o] = t->mappos;
        }
        {
            /* on the march: off its own keeper's ground (the user's play 2026-12-09: a neighbour's creatures that never
               left their own dungeon, 43 slabs off, kept a keeper turtling 89% of the time, and it dug no gold) */
            const struct SlabMap *under = get_slabmap_for_subtile(t->mappos.x.stl.num, t->mappos.y.stl.num);
            const TbBool at_home = !slabmap_block_invalid(under) && (slabmap_owner(under) == o) &&
                ((under->kind == SlbT_CLAIMED) || (under->room_index > 0) || slab_kind_is_door(under->kind));
            if (!at_home)
            {
                if ((v->march_power[o] <= 0.0) || (d2 < kai_dist2(&v->march_pos[o], heart)))
                    v->march_pos[o] = t->mappos;
                v->march_power[o] += pw;
            }
        }
        if (cctrl->combat_flags != 0)
            v->fighting[o] = true;
        if (d2 <= KAI_SLABS2(KAI_HOME_R))
        {
            v->home_power[o] += pw;
            if (d2 < v->home_d2)
            {
                v->home_d2 = d2;
                v->home_pos = t->mappos;
            }
        }
    }
}

/******************************************************************************/
/* Its hands (KeeperFX's computer player) */

static int kai_free_fighters(const struct KaiView *v, int share)
{
    return max(1, min(12, (v->own - v->wounded) * share / 100));
}

static TbBool kai_edge_toward(PlayerNumber p, const struct Coord3d *heart, const struct Coord3d *target, struct Coord3d *out);

static void kai_defend(struct Computer2 *comp, struct KaiState *ks, const struct KaiView *v, PlayerNumber p)
{
    struct Coord3d pos = v->home_pos;
    /* the drop: on the intruders when the Hand may put creatures there, else on its own ground nearest them (a raid's
       heroes stand in their own tunnel: the drop there failed, "Could not dump", play-test round 2026-11-25) */
    struct Coord3d drop = pos;
    const struct Thing *heartng = find_players_dungeon_heart(p);
    if (!can_drop_thing_here_as(pos.x.stl.num, pos.y.stl.num, p, 0, true) && thing_exists(heartng))
        kai_edge_toward(p, &heartng->mappos, &pos, &drop);
    if (!is_task_in_progress(comp, CTT_MoveCreaturesToDefend))
        create_task_move_creatures_to_defend(comp, &drop, kai_free_fighters(v, 70), 0);
    if (!is_task_in_progress(comp, CTT_MagicCallToArms) && computer_able_to_use_power(comp, PwrK_CALL2ARMS, 0, 1))
        create_task_magic_battle_call_to_arms(comp, &pos, 20 * 30, kai_free_fighters(v, 60));
    (void)ks;
    (void)p;
}

/** Cuts the tunnel the intruders came by: the first claimed corridor slab of its own on the line from the intruder to
 *  its heart that nothing stands on is filled (the Cave-In fill, if it has it), and becomes a trap place either way. */
static TbBool kai_cut_off(struct Computer2 *comp, PlayerNumber p, const struct Coord3d *heart, const struct Coord3d *from)
{
    const MapSlabCoord hx = subtile_slab(heart->x.stl.num), hy = subtile_slab(heart->y.stl.num);
    const MapSlabCoord fx = subtile_slab(from->x.stl.num), fy = subtile_slab(from->y.stl.num);
    const int steps = max(abs(fx - hx), abs(fy - hy));
    for (int s = 0; s <= steps; s++)
    {
        const MapSlabCoord x = fx + (MapSlabCoord)((int64_t)(hx - fx) * s / max(steps, 1)); /* (64 bits: audit 2026-11-28) */
        const MapSlabCoord y = fy + (MapSlabCoord)((int64_t)(hy - fy) * s / max(steps, 1));
        if ((abs(x - hx) <= 3) && (abs(y - hy) <= 3))
            break; /* (never at the heart itself) */
        const struct SlabMap *slb = get_slabmap_block(x, y);
        if (slabmap_block_invalid(slb) || (slb->kind != SlbT_CLAIMED) || (slabmap_owner(slb) != p) || (slb->room_index > 0))
            continue;
        /* a corridor: at most two open sides */
        int open = 0;
        static const int dx4[4] = {1, -1, 0, 0}, dy4[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; k++)
        {
            const struct SlabMap *n = get_slabmap_block(x + dx4[k], y + dy4[k]);
            if (!slabmap_block_invalid(n) && ((n->kind == SlbT_CLAIMED) || slab_kind_is_unowned_floor(n->kind) || (n->room_index > 0)))
                open++;
        }
        if (open > 2)
            continue;
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(x));
        pos.y.val = subtile_coord_center(slab_subtile_center(y));
        pos.z.val = 0;
        if (world_mode_active() && world_fill_can_mark(p, x, y) && world_fill_place(-1, p, x, y))
        {
            SYNCLOG("Keeper AI: player %d cuts its tunnel at engine slab (%d,%d) with the Cave-In fill", (int)p, (int)x, (int)y);
            return true;
        }
        add_to_trap_locations(comp, &pos);
        SYNCLOG("Keeper AI: player %d makes engine slab (%d,%d) a trap place against intruders", (int)p, (int)x, (int)y);
        return true;
    }
    return false;
}

static void kai_bring_home(struct Computer2 *comp, const struct KaiView *v, const struct Coord3d *heart)
{
    struct Coord3d pos = *heart;
    if ((v->away > 0) && !is_task_in_progress(comp, CTT_MoveCreaturesToDefend))
        create_task_move_creatures_to_defend(comp, &pos, min(v->away, 12), 0);
}

/** The keeper's own ground nearest the target on the line from its heart (a keeper drops creatures on its own ground
 *  only); false when it has none that way. */
static TbBool kai_edge_toward(PlayerNumber p, const struct Coord3d *heart, const struct Coord3d *target, struct Coord3d *out)
{
    const MapSlabCoord hx = subtile_slab(heart->x.stl.num), hy = subtile_slab(heart->y.stl.num);
    const MapSlabCoord tx = subtile_slab(target->x.stl.num), ty = subtile_slab(target->y.stl.num);
    const int steps = max(abs(tx - hx), abs(ty - hy));
    TbBool found = false;
    for (int s = 0; s <= steps; s++)
    {
        const MapSlabCoord x = hx + (MapSlabCoord)((int64_t)(tx - hx) * s / max(steps, 1)); /* (64 bits: audit 2026-11-28) */
        const MapSlabCoord y = hy + (MapSlabCoord)((int64_t)(ty - hy) * s / max(steps, 1));
        const struct SlabMap *slb = get_slabmap_block(x, y);
        if (slabmap_block_invalid(slb) || (slabmap_owner(slb) != p) || ((slb->kind != SlbT_CLAIMED) && (slb->room_index <= 0)))
            continue;
        out->x.val = subtile_coord_center(slab_subtile_center(x));
        out->y.val = subtile_coord_center(slab_subtile_center(y));
        out->z.val = 0;
        out->z.val = get_floor_height_at(out);
        found = true;
    }
    return found;
}

/** Marks the whole tunnel from its own ground to the target for its Imps at once (as a keeper's drag does: they dig it
 *  side by side, not a slab at a time), up to KAI_TUNNEL slabs; returns how many slabs were marked. */
#define KAI_TUNNEL 90
static TbBool kai_undiggable(const struct SlabMap *slb)
{
    /* (water is waded through, not dug: it is no wall; lava is, as is what can't be dug) */
    return slabmap_block_invalid(slb) || (slb->kind == SlbT_ROCK) || (slb->kind == SlbT_LAVA) || (slb->kind == SlbT_GEMS);
}

static TbBool kai_eco_keeper(PlayerNumber p);
static TbBool kai_eco_foe_ground(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, int r, TbBool dig);
static TbBool kai_eco_attack_ok(PlayerNumber p);
static void kai_eco_think(PlayerNumber p, struct Computer2 *comp, const struct Coord3d *heart, TbBool act);
static void kai_eco_scan_foes(PlayerNumber p, const struct Coord3d *heart);
static void kai_eco_rescue(PlayerNumber p, struct Computer2 *comp, const struct Coord3d *heart);

/* The assistant's marks (the user, 2026-12-02: "we do need a "Cleaner" for assist. Sometimes Computer Assist highlights
   slabs that aren't connected to tunnels, so they remain highlighted forever. So let's say if an imp hasn't reached it
   within 3 minutes, clear it."): each mark the brain makes for a player's assistant is remembered (world slab, turn); 3
   minutes on, one still marked with no open ground beside it (no Imp could have got to it) is taken off. Not saved. */
#define KAI_AMARKS 512
#define KAI_AMARK_TURNS (20 * 60 * 3)
struct KaiAMark { int64_t wx, wy; GameTurn t; };
static struct KaiAMark kai_amark[PLAYERS_MAX][KAI_AMARKS];
static uint16_t kai_amark_w[PLAYERS_MAX];
static int kai_assist_mode(PlayerNumber p);

/** A dig mark the brain makes (on ground not loaded it is held till it loads: world_stream.c). */
static TbBool kai_tag(PlayerNumber p, MapSlabCoord x, MapSlabCoord y)
{
    if (world_keeper_ai_is_assistant(p) && (world_slab_loaded(x,y) ?
        find_from_task_list(p, get_subtile_number(slab_subtile_center(x), slab_subtile_center(y))) >= 0 :
        world_dig_mark_held(x,y,p)))
        return false;
    if (!tag_blocks_for_digging_in_area(slab_subtile(x, 0), slab_subtile(y, 0), p))
        return false;
    /* (KeeperFX says so even when the player's MAPTASKS_COUNT marks are all taken and nothing was added: the user's
       play 2026-12-09, every mark the brain made was lost that way) */
    if (world_slab_loaded(x, y) && (find_from_task_list(p, get_subtile_number(slab_subtile_center(x), slab_subtile_center(y))) < 0))
        return false;
    if ((p >= 0) && (p < PLAYERS_MAX) && (kai_assist_mode(p) >= 0))
    {
        struct KaiAMark *m = &kai_amark[p][kai_amark_w[p]++ % KAI_AMARKS];
        world_slab_to_world(x, y, &m->wx, &m->wy);
        m->t = max((GameTurn)1, (GameTurn)game.play_gameturn);
    }
    return true;
}

/* Re-tagging a dig by hand transfers ownership. Drop the matching
 * timeout as well as the route reservation, even after a mode change. */
void world_assist_unmark(PlayerNumber p, MapSlabCoord x, MapSlabCoord y)
{
    if (p<0 || p>=PLAYERS_MAX) return;
    int64_t wx,wy;
    world_slab_to_world(x,y,&wx,&wy);
    world_assist_release_mark(p,wx,wy);
    for (int i=0; i<KAI_AMARKS; ++i)
    {
        struct KaiAMark *m=&kai_amark[p][i];
        if (m->t && m->wx==wx && m->wy==wy) m->t=0;
    }
}

/** Open ground beside the slab (four ways): an Imp could stand there. */
static TbBool kai_open_beside(MapSlabCoord x, MapSlabCoord y)
{
    static const int dx4[4] = {1, -1, 0, 0}, dy4[4] = {0, 0, 1, -1};
    for (int k = 0; k < 4; k++)
    {
        if (!world_slab_loaded(x + dx4[k], y + dy4[k]))
            continue;
        const struct SlabMap *slb = get_slabmap_block(x + dx4[k], y + dy4[k]);
        if (!slabmap_block_invalid(slb) && ((slb->kind == SlbT_PATH) || (slb->kind == SlbT_CLAIMED) || (slb->kind == SlbT_WATER) ||
            (slb->room_index > 0)))
            return true;
    }
    return false;
}

void world_assist_clean(PlayerNumber p,TbBool stop)
{
    if ((p < 0) || (p >= PLAYERS_MAX))
        return;
    const GameTurn now = game.play_gameturn;
    int cleared = 0;
    for (int i = 0; i < KAI_AMARKS; i++)
    {
        struct KaiAMark *m = &kai_amark[p][i];
        if (!m->t || (!stop && (now<m->t || (GameTurnDelta)(now-m->t)<KAI_AMARK_TURNS)))
            continue;
        m->t = 0;
        MapSlabCoord ex, ey;
        if (world_engine_slab(m->wx, m->wy, &ex, &ey))
        {
            if ((find_from_task_list(p, get_subtile_number(slab_subtile_center(ex), slab_subtile_center(ey))) < 0) ||
                (!stop && kai_open_beside(ex, ey)))
                continue; /* (dug, taken off, or an Imp can get to it) */
        } else
        {
            if (!world_engine_slab_unloaded(m->wx,m->wy,&ex,&ey) || !world_dig_mark_held(ex, ey, p))
                continue;
        }
        untag_blocks_for_digging_in_area(slab_subtile(ex, 0), slab_subtile(ey, 0), p);
        cleared++;
    }
    if (cleared > 0 && !stop)
        SYNCLOG("Keeper AI: player %d's assistant clears %d dig mark%s nothing reached in 3 minutes", (int)p, cleared,
            (cleared == 1) ? "" : "s");
}

/* why kai_mark_tunnel's last walk ended: 'r' at the target, 'l' its steps used up, '!' a foe's ground, 'w' walled in */
static char kai_tunnel_stop;
/* short of gold and none within reach its Imps may dig (kai_prospect): it explores below its reserve */
static TbBool kai_prospect_dry[PLAYERS_MAX];

static int kai_mark_tunnel(PlayerNumber p, const struct Coord3d *from, const struct Coord3d *to)
{
    MapSlabCoord x = subtile_slab(from->x.stl.num), y = subtile_slab(from->y.stl.num);
    const MapSlabCoord tx = subtile_slab(to->x.stl.num), ty = subtile_slab(to->y.stl.num);
    /* a step at a time towards the target, round what can't be dug (four ways only: a creature can't squeeze between
       two corners), never back onto the last few slabs it went by */
    MapSlabCoord seen_x[24], seen_y[24];
    int seen_n = 0, seen_w = 0, marked = 0;
    char trail[KAI_TUNNEL + 1];
    const TbBool assistant = world_keeper_ai_is_assistant(p);
    int tn = 0, front_left = 12;
    kai_tunnel_stop = 'l';
    static const int dx4[4] = {1, -1, 0, 0}, dy4[4] = {0, 0, 1, -1};
    for (int step = 0; (step < KAI_TUNNEL) && ((x != tx) || (y != ty)); step++)
    {
        int best = -1;
        long best_d = LONG_MAX;
        for (int k = 0; k < 4; k++)
        {
            const MapSlabCoord nx = x + dx4[k], ny = y + dy4[k];
            if (world_slab_loaded(nx, ny) && (!assistant || subtile_revealed(slab_subtile_center(nx), slab_subtile_center(ny), p)) &&
                kai_undiggable(get_slabmap_block(nx, ny)))
                continue; /* (ground not loaded: marked anyway, kept if it can be dug when it loads: 2026-12-02) */
            TbBool been = false;
            for (int j = 0; (j < seen_n) && !been; j++)
                been = (seen_x[j] == nx) && (seen_y[j] == ny);
            if (been)
                continue;
            const long d = (long)(tx - nx) * (tx - nx) + (long)(ty - ny) * (ty - ny);
            if (d < best_d)
            {
                best_d = d;
                best = k;
            }
        }
        if (best < 0)
        {
            kai_tunnel_stop = 'w';
            break; /* (walled in by rock and its own trail: give up for now) */
        }
        seen_x[seen_w] = x;
        seen_y[seen_w] = y;
        seen_w = (seen_w + 1) % 24;
        seen_n = min(seen_n + 1, 24);
        x += dx4[best];
        y += dy4[best];
        if (assistant && !front_left) break;
        const struct SlabMap *ns = get_slabmap_block(x, y);
        const TbBool unloaded = !world_slab_loaded(x, y);
        const TbBool blind = assistant && (unloaded || !subtile_revealed(slab_subtile_center(x), slab_subtile_center(y), p));
        if (assistant && !blind && (slab_kind_is_fortified_wall(ns->kind) ||
            (slabmap_owner(ns) != p && slabmap_owner(ns) != game.neutral_player_num)))
            break;
        /* only the front: the next dozen slabs still to dig (its Imps dig there together, not all along the way) */
        const TbBool solid = blind || unloaded || (!slab_kind_is_unowned_floor(ns->kind) && (ns->kind != SlbT_CLAIMED) && (ns->kind != SlbT_WATER) &&
            (ns->room_index <= 0));
        TbBool tagged = false;
        if (solid && !unloaded && (front_left > 0) && kai_eco_keeper(p) && kai_eco_foe_ground(p, x, y, KAI_DANGER_R, true))
        {
            /* (the economy's rules: its Imps dig nothing beside a foe's ground it is not at war with) */
            if (tn < KAI_TUNNEL)
                trail[tn++] = '!';
            kai_tunnel_stop = '!';
            break;
        }
        if (solid && (front_left > 0))
        {
            front_left--;
            tagged = unloaded ? (world_dig_mark_held(x, y, p) ? false : kai_tag(p, x, y)) : kai_tag(p, x, y);
        }
        if (tagged)
            marked++;
        if (tn < KAI_TUNNEL)
            trail[tn++] = tagged ? (unloaded ? 'u' : '+') : unloaded ? 'U' : (ns->kind == SlbT_PATH) ? 'p' : (ns->kind == SlbT_CLAIMED) ? 'c' :
                (ns->kind == SlbT_EARTH) ? 'e' : (ns->room_index > 0) ? 'r' : 'o';
    }
    trail[tn] = 0;
    if ((x == tx) && (y == ty))
        kai_tunnel_stop = 'r';
    if (kai_logging())
        SYNCLOG("Keeper AI: player %d tunnel: %s, ends %d,%d slabs from the target", (int)p, trail, (int)(tx - x), (int)(ty - y));
    return marked;
}

/** A party (a probe, a hunt for Imps, a raid) goes out by a player's means only (the user, play-test 2026-11-23: creatures
 *  walked to the player's dungeon with no Call To Arms up): the tunnel there is marked from its own ground nearest the
 *  target, then a Call To Arms is cast at the target (KeeperFX's own task: the banner, its gold) when the keeper has the
 *  power and the gold for it; otherwise its Hand drops them on its own ground nearest the target, and from there they go
 *  for what they see as any creature does. */
static void kai_send_party(struct Computer2 *comp, PlayerNumber p, const struct Coord3d *heart, const struct Coord3d *where,
    int count)
{
    struct Coord3d edge;
    const TbBool has_edge = kai_edge_toward(p, heart, where, &edge);
    const int marked = has_edge ? kai_mark_tunnel(p, &edge, where) : 0;
    if ((marked > 0) && !is_task_in_progress(comp, CTT_SlapDiggers))
        create_task_slap_imps(comp, 2, false); /* (as the stock AI hurries them) */
    const char *how = "waits: a Call To Arms or a drop is under way";
    const TbBool under_way = is_task_in_progress(comp, CTT_MagicCallToArms) || is_task_in_progress(comp, CTT_MoveCreaturesToDefend);
    if (under_way)
    {
        /* (the one going out now carries on: KeeperFX's computer runs one Call To Arms at a time) */
    } else if (computer_able_to_use_power(comp, PwrK_CALL2ARMS, 0, 1))
    {
        struct Coord3d pos = *where;
        if (create_task_magic_battle_call_to_arms(comp, &pos, KAI_CTA_TURNS, count))
            how = "goes under a Call To Arms";
    } else if (has_edge)
    {
        if (create_task_move_creatures_to_defend(comp, &edge, count, 0))
            how = "is dropped by the Hand on its own ground nearest the target";
    } else
        how = "stays home: no Call To Arms and none of its ground that way";
    SYNCLOG("Keeper AI: player %d party of %d for engine slab (%d,%d) %s; %d tunnel slabs marked", (int)p, count,
            (int)subtile_slab(where->x.stl.num), (int)subtile_slab(where->y.stl.num), how, marked);
}

/** An assault: KeeperFX's own attack (a tunnel dug from its nearest room to the target, then its creatures sent along
 *  it), through the keeper's first attack process. */
static TbBool kai_start_attack(struct Computer2 *comp, PlayerNumber victim, const struct Coord3d *where)
{
    if (is_there_an_attack_task(comp))
        return false;
    for (int i = 0; i <= COMPUTER_PROCESSES_COUNT; i++)
    {
        struct ComputerProcess *cproc = &comp->processes[i];
        if (cproc->func_complete == 14) /* completed_attack1: an attack process */
        {
            struct Coord3d pos = *where;
            return setup_computer_attack(comp, cproc, &pos, victim) == 1;
        }
        if (flag_is_set(cproc->flags, ComProc_ListEnd))
            break;
    }
    return false;
}

static TbBool kai_may_claim(PlayerNumber p, const struct Coord3d *c);
static int kai_claim_r(const struct KaiTraits *tr);

/* The parts of kai_nurture the player's assistant uses (its mode's): all of them for an enemy keeper. */
enum KaiNurture { KaiN_Focus = 0x01, KaiN_Train = 0x02, KaiN_Torture = 0x04, KaiN_Explore = 0x08, KaiN_Outpost = 0x10,
    KaiN_Revealed = 0x20, KaiN_All = 0x1F,
    /* an enemy keeper digs no tunnels of its own to points of interest: KeeperFX's own digging only (2026-12-02) */
    KaiN_Enemy = KaiN_All & ~KaiN_Explore };
static int kai_nurture_mask = KaiN_Enemy;
static int kai_nurture_explore = 0; /* (non-zero: the liking for exploring instead of its personality's) */

static void kai_train_one(struct Computer2 *comp, PlayerNumber p);
static void kai_build_more(struct Computer2 *comp, PlayerNumber p, RoomKind kind, int slot, const char *what,
    const char *why);

/* The generator returns the total match count even if only the first
 * capacity entries fit. Its query must run only once, outside min(). */
static int kai_structures_near(struct WgWorld *gen, int64_t x, int64_t y, int radius, unsigned mask,
    struct WgStructRef *refs, int capacity)
{
    if (!gen) return 0;
    const int count = wg_structures_in(gen, x - radius, y - radius, x + radius, y + radius, mask, refs, capacity);
    return min(count, capacity);
}

/** Calm: what its Library levels (the player's rules), training, prisoners to torture, points of interest. */
static void kai_nurture(struct Computer2 *comp, struct KaiState *ks, const struct KaiView *v, PlayerNumber p,
    const struct Coord3d *heart)
{
    const struct KaiTraits *tr = &kai_traits[ks->personality];
    struct Dungeon *dungeon = comp->dungeon;
    /* what the Library levels: the first of its choices that can still grow */
    for (int i = 0; (kai_nurture_mask & KaiN_Focus) && (tr->focus[i] >= 0); i++)
        if (world_level_set_focus(p, tr->focus[i]))
            break;
    /* training, while there is gold for it (under the economy's rules: kai_train_one, every thought) */
    const RoomKind train = (RoomKind)get_id(room_desc, "TRAINING");
    if ((kai_nurture_mask & KaiN_Train) && !kai_eco_keeper(p) && (train > 0) && (dungeon->room_list_start[train] > 0) && (dungeon->total_money_owned > 3000) &&
        ((GameTurnDelta)(game.play_gameturn - ks->last_train) > KAI_TRAIN_GAP) && !is_task_in_progress(comp, CTT_MoveCreatureToRoom))
    {
        if (create_task_move_creatures_to_room(comp, dungeon->room_list_start[train], max(1, min(4, v->own / 3))))
            ks->last_train = game.play_gameturn;
    }
    /* (prisoners: the captive ledger, world_captives.c, every thought) */
    /* capturing: imprison what it beats, once it has a Prison (the stock check sets it too; the Torturer always) */
    const RoomKind prison = (RoomKind)get_id(room_desc, "PRISON");
    if ((prison > 0) && (dungeon->room_list_start[prison] > 0) && (ks->personality == KaiP_Torturer))
        set_creature_tendencies(get_player(p), CrTend_Imprison, true);
    /* exploring: a neutral creature, a portal nobody holds, an outpost (by its liking) */
    const int explore = (kai_nurture_explore > 0) ? kai_nurture_explore : tr->explore;
    if ((kai_nurture_mask & KaiN_Explore) && (explore > 0) && ((ks->last_explore == 0) ||
        ((GameTurnDelta)(game.play_gameturn - ks->last_explore) > KAI_EXPLORE_GAP * 100 / max(explore, 10))) &&
        !is_task_in_progress(comp, CTT_DigToNeutral))
    {
        struct Coord3d to;
        TbBool found = false;
        if ((v->neutral_d2 != LONG_MAX) && (v->neutral_d2 <= KAI_SLABS2(kai_claim_r(tr))) && kai_may_claim(p, &v->neutral_pos))
        {
            to = v->neutral_pos;
            found = true;
        }
        if (!found && world_mode_active())
        {
            static int64_t px[256], py[256];
            static int po[256];
            const int n = world_portals_list(px, py, po, 256);
            long best = LONG_MAX;
            for (int k = 0; k < n; k++)
            {
                if (po[k] == p)
                    continue;
                MapSlabCoord ex, ey;
                if (!world_engine_slab(px[k], py[k], &ex, &ey))
                    continue;
                struct Coord3d c;
                c.x.val = subtile_coord_center(slab_subtile_center(ex));
                c.y.val = subtile_coord_center(slab_subtile_center(ey));
                c.z.val = 0;
                const long d2 = kai_dist2(&c, heart);
                if ((d2 < best) && (d2 <= KAI_SLABS2(kai_claim_r(tr))) && kai_may_claim(p, &c))
                {
                    best = d2;
                    to = c;
                    found = true;
                }
            }
        }
        if (!found && world_mode_active())
        {
            /* what the world holds (it knows its own ground): portals and reward caves on loaded ground near it */
            struct WgWorld *gen = world_generator();
            static struct WgStructRef refs[24];
            int64_t hwx, hwy;
            world_slab_to_world(subtile_slab(heart->x.stl.num), subtile_slab(heart->y.stl.num), &hwx, &hwy);
            const int n = kai_structures_near(gen, hwx, hwy, KAI_EXPLORE_R, (1u << WgT_Portal) | (1u << WgT_Reward),
                refs, sizeof(refs) / sizeof(refs[0]));
            long best = LONG_MAX;
            for (int k = 0; k < n; k++)
            {
                const int64_t sx = (refs[k].id.type == WgT_Portal) ? refs[k].portal_x : (refs[k].bbox_x1 + refs[k].bbox_x2) / 2;
                const int64_t sy = (refs[k].id.type == WgT_Portal) ? refs[k].portal_y : (refs[k].bbox_y1 + refs[k].bbox_y2) / 2;
                MapSlabCoord ex, ey;
                if (!world_engine_slab(sx, sy, &ex, &ey))
                    continue;
                const struct SlabMap *slb = get_slabmap_block(ex, ey);
                if (slabmap_block_invalid(slb) || (slabmap_owner(slb) == p))
                    continue; /* (its own already) */
                struct Coord3d c;
                c.x.val = subtile_coord_center(slab_subtile_center(ex));
                c.y.val = subtile_coord_center(slab_subtile_center(ey));
                c.z.val = 0;
                const long d2 = kai_dist2(&c, heart);
                if ((kai_nurture_mask & KaiN_Revealed) && !subtile_revealed(c.x.stl.num, c.y.stl.num, p))
                    continue; /* (the player's assistant: only what its player has seen) */
                if ((d2 < best) && (d2 <= KAI_SLABS2(kai_claim_r(tr))) && kai_may_claim(p, &c))
                {
                    best = d2;
                    to = c;
                    found = true;
                }
            }
        }
        if (!found && kai_logging())
            SYNCLOG("Keeper AI: player %d (%s) finds nothing to dig to within %d slabs", (int)p, tr->name, kai_claim_r(tr));
        if (found)
        {
            struct Coord3d from = *heart;
            if (create_task_dig_to_neutral(comp, from, to))
                SYNCLOG("Keeper AI: player %d (%s) digs towards engine slab (%d,%d)", (int)p, tr->name,
                    (int)subtile_slab(to.x.stl.num), (int)subtile_slab(to.y.stl.num));
        }
        ks->last_explore = game.play_gameturn;
    }
    /* an outpost: raided when its army is strong enough for the guess of what guards it; since 2026-12-02 (the user: "find
       outposts, fortresses to fight Heroes") every personality, one that has no liking for it only at twice the guess, as
       far as it explores (KAI_WX_R), and a hero fortress (the guess doubled) when no outpost is in reach */
    const int hero_liking = (tr->outpost > 0) ? tr->outpost : 200;
    if ((kai_nurture_mask & KaiN_Outpost) && world_mode_active() && (hero_liking > 0) && ((ks->last_outpost == 0) || ((GameTurnDelta)(game.play_gameturn - ks->last_outpost) > KAI_EXPLORE_GAP * 2)))
    {
        TbBool raided = false;
        ks->last_outpost = game.play_gameturn;
        int64_t wx, wy;
        world_slab_to_world(subtile_slab(heart->x.stl.num), subtile_slab(heart->y.stl.num), &wx, &wy);
        int64_t x0, y0, exw, eyw;
        TbBool opened = false;
        /* (beaten outposts are left alone; three raids that never broke its door: it gives up on that one) */
        static int64_t raid_x0[PLAYERS_MAX], raid_y0[PLAYERS_MAX];
        static uint8_t raid_n[PLAYERS_MAX];
        const TbBool have_outpost = world_outpost_nearest_unbeaten(wx, wy, &x0, &y0, &exw, &eyw, &opened);
        if (have_outpost)
        {
            if ((raid_x0[p] != x0) || (raid_y0[p] != y0) || opened)
            {
                raid_x0[p] = x0;
                raid_y0[p] = y0;
                raid_n[p] = 0;
            }
        }
        if ((raid_n[p] >= 3) && kai_logging())
            SYNCLOG("Keeper AI: player %d leaves the outpost at world slab (%ld,%ld) alone: three raids did not break in", (int)p,
                (long)raid_x0[p], (long)raid_y0[p]);
        if (have_outpost && (raid_n[p] < 3))
        {
            MapSlabCoord ex, ey;
            const long dx = (long)(exw - wx), dy = (long)(eyw - wy);
            /* the guess of what guards it: six Barbarians at the level of its own army's upper quarter */
            const ThingModel guard_kind = (ThingModel)max(1L, (long)get_id(creature_desc, "BARBARIAN"));
            const double guess = 6.0 * world_threat_power(guard_kind, v->army.upper);
            if ((dx * dx + dy * dy <= (long)KAI_WX_R * KAI_WX_R) && world_engine_slab(exw, eyw, &ex, &ey) &&
                (v->army.power * 100.0 >= guess * hero_liking) && kai_eco_attack_ok(p))
            {
                struct Coord3d to;
                to.x.val = subtile_coord_center(slab_subtile_center(ex));
                to.y.val = subtile_coord_center(slab_subtile_center(ey));
                to.z.val = 0;
                kai_send_party(comp, p, heart, &to, kai_free_fighters(v, 50));
                if (!opened)
                    raid_n[p]++;
                SYNCLOG("Keeper AI: player %d (%s) raids the hero outpost at world slab (%ld,%ld)%s", (int)p, tr->name,
                    (long)exw, (long)eyw, opened ? " (its door is broken)" : "");
                raided = true;
            }
        }
        struct WgWorld *gen = world_generator();
        if (!raided && (gen != NULL) && kai_eco_attack_ok(p))
        {
            /* the nearest fortress gate on loaded ground it has seen */
            static struct WgStructRef frefs[8];
            const int fn = kai_structures_near(gen, wx, wy, KAI_WX_R, 1u << WgT_Fortress,
                frefs, sizeof(frefs) / sizeof(frefs[0]));
            long best = LONG_MAX;
            struct Coord3d to;
            int64_t bgx = 0, bgy = 0;
            for (int k = 0; k < fn; k++)
            {
                MapSlabCoord ex, ey;
                if (!world_engine_slab(frefs[k].gate_x, frefs[k].gate_y, &ex, &ey) ||
                    !subtile_revealed(slab_subtile_center(ex), slab_subtile_center(ey), p))
                    continue;
                const long dx = (long)(frefs[k].gate_x - wx), dy = (long)(frefs[k].gate_y - wy);
                if (dx * dx + dy * dy < best)
                {
                    best = dx * dx + dy * dy;
                    to.x.val = subtile_coord_center(slab_subtile_center(ex));
                    to.y.val = subtile_coord_center(slab_subtile_center(ey));
                    to.z.val = 0;
                    bgx = frefs[k].gate_x;
                    bgy = frefs[k].gate_y;
                }
            }
            const ThingModel guard_kind = (ThingModel)max(1L, (long)get_id(creature_desc, "BARBARIAN"));
            const double guess = 12.0 * world_threat_power(guard_kind, v->army.upper);
            if ((best != LONG_MAX) && (v->army.power * 100.0 >= guess * hero_liking))
            {
                kai_send_party(comp, p, heart, &to, kai_free_fighters(v, 60));
                SYNCLOG("Keeper AI: player %d (%s) attacks the hero fortress at world slab (%ld,%ld)", (int)p, tr->name,
                    (long)bgx, (long)bgy);
            }
        }
    }
}


/******************************************************************************/
/* Building: what each personality builds first and how big (KeeperFX's own room processes do the building; the brain
   sets their priorities and sizes), doors and trap places towards its foes, a Lair beside a far portal, and the rooms
   it built while it slept. */

extern Comp_Process_Func computer_process_func_list[];
long computer_check_any_room(struct Computer2 *comp, struct ComputerProcess *cproc);

enum KaiRoom { KaiR_Treasury = 0, KaiR_Lair, KaiR_Hatchery, KaiR_Library, KaiR_Training, KaiR_Workshop, KaiR_Prison,
    KaiR_Torture, KaiR_Barracks, KaiR_Graveyard, KaiR_Temple, KaiR_COUNT };
static const char *const kai_room_names[KaiR_COUNT] = {"TREASURE", "LAIR", "GARDEN", "RESEARCH", "TRAINING", "WORKSHOP",
    "PRISON", "TORTURE", "BARRACKS", "GRAVEYARD", "TEMPLE"};

static RoomKind kai_room_kind(int r)
{
    static RoomKind kinds[KaiR_COUNT];
    static TbBool known = false;
    if (!known)
    {
        for (int k = 0; k < KaiR_COUNT; k++)
            kinds[k] = (RoomKind)max(0L, (long)get_id(room_desc, kai_room_names[k]));
        known = true;
    }
    return kinds[r];
}

static int kai_room_of_kind(RoomKind rkind)
{
    for (int r = 0; r < KaiR_COUNT; r++)
        if ((kai_room_kind(r) > 0) && (kai_room_kind(r) == rkind))
            return r;
    return -1;
}

/* A rival pair's keeper builds at the endgame's size (the user, 2026-11-25, after watching a war: "they're always stuck
   with the 3x4 training room. Make sure that if they need bigger rooms, any room, that they build another one in the
   standard of endgame"): its main rooms 7x7, the others 5x5, every new room of a kind, the stock "room nearly full"
   ones too; kai_rival_rooms builds another such room of every kind it has whose rooms are smaller than that. */
static const int8_t kai_endgame_side[KaiR_COUNT] = {
    /* Tres Lair Hatc Libr Trai Work Pris Tort Barr Grav Temp */
        7,   7,   7,   7,   7,   7,   5,   5,   5,   5,   5};

/* the sizes it last gave each process (a process that found no room for them makes them smaller itself; they are
   set again only when the need changes) */
static uint8_t kai_set_side[PLAYERS_MAX][COMPUTER_PROCESSES_COUNT + 1];

/* A rival pair's keeper: the endgame's sizes set on KeeperFX's own room processes (their priorities stay the model's).
   Every other keeper builds with its computer model's own processes, as the campaign's keepers do (the user, 2026-12-02:
   "the same building behavior as the KeeperFX endgame campaign"; the personalities' plans, the plots, the economy's
   room rules and the rooms built while asleep are gone). */
static void kai_build_plan(struct Computer2 *comp, PlayerNumber p)
{
    if (!world_mode_active() || !world_rivals_is_rival(p))
        return;
    for (int i = 0; i <= COMPUTER_PROCESSES_COUNT; i++)
    {
        struct ComputerProcess *cproc = &comp->processes[i];
        if (flag_is_set(cproc->flags, ComProc_ListEnd))
            break;
        if (computer_process_func_list[cproc->func_check] != computer_check_any_room)
            continue;
        const int r = kai_room_of_kind((RoomKind)cproc->process_configuration_value_4);
        if (r < 0)
            continue;
        const int side = kai_endgame_side[r];
        if (kai_set_side[p][i] != side)
        {
            kai_set_side[p][i] = (uint8_t)side;
            cproc->process_configuration_value_2 = side;
            cproc->process_configuration_value_3 = side;
            if (kai_logging())
                SYNCLOG("Keeper AI: rival player %d plans its next %s at %dx%d", (int)p, kai_room_names[r], side, side);
        }
    }
}

/** A world saved before 2026-12-02 may hold its Training Room shut by the old treasury lock: its doors there unlocked. */
static void kai_unlock_training(PlayerNumber p)
{
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    const RoomKind train = kai_room_kind(KaiR_Training);
    if (dungeon_invalid(dungeon) || (train <= 0))
        return;
    static const int dx4[4] = {1, -1, 0, 0}, dy4[4] = {0, 0, 1, -1};
    int opened = 0;
    long g1 = 0;
    for (long ri = dungeon->room_list_start[train]; (ri != 0) && (g1++ < ROOMS_COUNT);)
    {
        const struct Room *room = room_get(ri);
        if (room_is_invalid(room))
            break;
        ri = room->next_of_owner;
        long guard = 0;
        for (SlabCodedCoords si = room->slabs_list; (si > 0) && (guard++ < 1024); si = get_next_slab_number_in_room(si))
            for (int k = 0; k < 4; k++)
            {
                struct Thing *dt = get_door_for_position(slab_subtile_center(slb_num_decode_x(si) + dx4[k]),
                    slab_subtile_center(slb_num_decode_y(si) + dy4[k]));
                if (thing_exists(dt) && (dt->owner == p) && dt->door.is_locked)
                {
                    unlock_door(dt);
                    opened++;
                }
            }
    }
    if (opened > 0)
        SYNCLOG("Keeper AI: player %d unlocks its Training Room's %d doors (the treasury lock is gone)", (int)p, opened);
}

/* The room and gold processes as its computer model's config has them, once a game: a world saved before 2026-12-02
   holds the priorities and sizes the brain gave them (the personalities' plans, the economy's gold first). */
static uint8_t kai_procs_stock[PLAYERS_MAX];
static void kai_stock_processes(struct Computer2 *comp, PlayerNumber p)
{
    if (kai_procs_stock[p])
        return;
    kai_procs_stock[p] = 1;
    memset(kai_set_side[p], 0, sizeof(kai_set_side[p]));
    for (int i = 0; i <= COMPUTER_PROCESSES_COUNT; i++)
    {
        struct ComputerProcess *cproc = &comp->processes[i];
        if (flag_is_set(cproc->flags, ComProc_ListEnd))
            break;
        if ((cproc->parent == 0) || (cproc->parent >= COMPUTER_PROCESS_TYPES_COUNT))
            continue;
        const struct ComputerProcess *conf = &comp_player_conf.process_types[cproc->parent];
        if (computer_process_func_list[cproc->func_check] == computer_check_any_room)
        {
            cproc->priority = conf->priority;
            cproc->process_configuration_value_2 = conf->process_configuration_value_2;
            cproc->process_configuration_value_3 = conf->process_configuration_value_3;
        } else if (cproc->func_check == cpfl_computer_check_dig_to_gold)
            cproc->priority = conf->priority;
    }
    kai_unlock_training(p);
}

static int kai_assist_mode(PlayerNumber p);
static void kai_assist_think(PlayerNumber p, int mode);
TbBool world_keeper_ai_is_assistant(PlayerNumber plyr_idx)
{
    /* (the player's computer assistant in an endless world: its Imps kept alive, its gold digs given up in time) */
    if (!world_mode_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX) || !kai_is_human(plyr_idx))
        return false;
    return kai_assist_mode(plyr_idx) >= 0;
}

/** Is another keeper's ground (not an ally's, not the heroes') within r slabs of the slab? */
static TbBool kai_foreign_near(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, int r)
{
    for (int dy = -r; dy <= r; dy += 2)
        for (int dx = -r; dx <= r; dx += 2)
        {
            const struct SlabMap *slb = get_slabmap_block(x + dx, y + dy);
            if (slabmap_block_invalid(slb))
                continue;
            const PlayerNumber o = slabmap_owner(slb);
            if ((o == p) || (o == game.neutral_player_num) || (o == PLAYER_GOOD) || (o < 0) || (o >= PLAYERS_COUNT))
                continue;
            if ((slb->kind == SlbT_CLAIMED) || (slb->room_index > 0) || (slb->kind >= SlbT_WALLDRAPE && slb->kind <= SlbT_WALLPAIRSHR))
                if (!world_truce_allied(p, o))
                    return true;
        }
    return false;
}

/** May it dig to and claim this place (its expansion rules): not near another keeper's ground unless it is assaulting. */
static TbBool kai_may_claim(PlayerNumber p, const struct Coord3d *c)
{
    if (world_mode_active() && !world_rivals_site_ok(p, subtile_slab(c->x.stl.num), subtile_slab(c->y.stl.num)))
        return false; /* (a rival pair's keeper: never towards its rival) */
    if (kai[p].stance == KaiS_Assault)
        return true;
    return !kai_foreign_near(p, subtile_slab(c->x.stl.num), subtile_slab(c->y.stl.num), KAI_KEEP_OUT);
}

/** The slabs it claims at most this far from its heart (its liking for exploring). */
static int kai_claim_r(const struct KaiTraits *tr)
{
    return min(KAI_EXPLORE_R, 40 + tr->explore / 2);
}

/** A rival pair's keeper: KeeperFX's own digging (gold, entrances) stays off its rival's side (the rival rules). */
static void kai_keep_out(struct Computer2 *comp, PlayerNumber p)
{
    long ti = comp->task_idx;
    for (int k = 0; (ti != 0) && (k < COMPUTER_TASKS_COUNT); k++)
    {
        struct ComputerTask *ctask = get_computer_task(ti);
        if (computer_task_invalid(ctask))
            break;
        ti = ctask->next_task;
        if ((ctask->ttype != CTT_DigToGold) && (ctask->ttype != CTT_DigToEntrance))
            continue;
        const MapSlabCoord x = subtile_slab(ctask->dig.pos_dest.x.stl.num), y = subtile_slab(ctask->dig.pos_dest.y.stl.num);
        if (world_rivals_site_ok(p, x, y))
            continue;
        SYNCLOG("Keeper AI: player %d drops its digging to engine slab (%d,%d): its rival's side", (int)p, (int)x, (int)y);
        remove_task(comp, ctask);
    }
}

/* Only the player's assistant uses these candidates. Cover the inner
 * entrances first. A dead end matters only if the world's wall rules
 * let a Tunneller make a way through it. Do not stack paid plans. */
static int kai_lane_cost(PlayerNumber p,int x,int y,int hx,int hy,int fx,int fy,TbBool *straight)
{
    const struct SlabMap *slb=get_slabmap_block(x,y);
    if (slabmap_block_invalid(slb) || slb->kind!=SlbT_CLAIMED || slabmap_owner(slb)!=p || slb->room_index ||
        !world_slab_loaded(x,y) || !subtile_revealed(slab_subtile_center(x),slab_subtile_center(y),p) ||
        find_from_task_list_by_slab(p,x,y)>=0 || slab_has_trap_on(x,y)) return INT_MAX;
    static const int dx[4]={1,-1,0,0},dy[4]={0,0,1,-1};
    TbBool open[4]={0},room=false,soft=false;
    int n=0;
    for (int i=0;i<4;++i)
    {
        const int nx=x+dx[i],ny=y+dy[i];
        if (!world_slab_loaded(nx,ny) ||
            !subtile_revealed(slab_subtile_center(nx),slab_subtile_center(ny),p)) continue;
        const struct SlabMap *s=get_slabmap_block(nx,ny);
        if (slabmap_owner(s)==p)
        {
            if (slab_kind_is_door(s->kind)) return INT_MAX;
            if (s->room_index) room=true;
            if (world_wallbreak_raids() && world_wallbreak_can(nx,ny)) soft=true;
        }
        open[i]=s->kind==SlbT_CLAIMED || slab_kind_is_unowned_floor(s->kind) ||
            s->kind==SlbT_BRIDGE || s->room_index || slab_kind_is_door(s->kind);
        n+=open[i];
    }
    if (!n || n>2 || (n<2 && !soft)) return INT_MAX;
    *straight=(open[0] && open[1]) || (open[2] && open[3]);
    const int ax=x-hx,ay=y-hy,tx=fx-hx,ty=fy-hy;
    const int span=max(1,max(abs(tx),abs(ty)));
    const int side=abs(ax*ty-ay*tx)/span;
    const int dist=max(abs(ax),abs(ay));
    int cost=5*side+abs(dist-8)*3+max(0,dist-14)*4;
    if (ax*tx+ay*ty<=0) cost+=55;
    if (room) cost-=12;
    if (soft) cost-=7;
    if (*straight) cost-=8;
    for (int i=0;i<4;++i)
    {
        const int nx=x+dx[i]*2,ny=y+dy[i]*2;
        if (!world_slab_loaded(nx,ny) || slabmap_owner(get_slabmap_block(nx,ny))!=p) continue;
        if (slab_kind_is_door(get_slabmap_block(nx,ny)->kind) || slab_has_trap_on(nx,ny)) return INT_MAX;
    }
    for (int i=0;i<4;++i)
        if (open[i] && slab_has_trap_on(x+dx[i],y+dy[i])) return INT_MAX;
    return cost;
}

/* Use the normal paid plans in Endless, and the vanilla trap queue
 * when a world uses stock Workshop crates. Imps still deliver the boxes. */
static void kai_fortify(struct Computer2 *comp, struct KaiState *ks, PlayerNumber p, const struct Coord3d *heart,
    const struct Coord3d *foe, TbBool urgent)
{
    const GameTurnDelta gap = urgent ? 256 : (ks->personality == KaiP_Turtle) ? KAI_FORTIFY_GAP / 3 : KAI_FORTIFY_GAP;
    if ((ks->last_fortify != 0) && ((GameTurnDelta)(game.play_gameturn - ks->last_fortify) < gap))
        return;
    ks->last_fortify = game.play_gameturn;
    ThingModel door = 0;
    const TbBool paid=world_workshop_rules(p);
    int best_door=-1;
    for (ThingModel k=1;k<game.conf.trapdoor_conf.door_types_count;++k)
    {
        if (!is_door_placeable(p,k) || !world_assist_can_place(p,TCls_Door,k)) continue;
        const struct DoorConfigStats *cfg=get_door_model_stats(k);
        const int score=cfg->health-(paid ? world_trapdoor_price(p,TCls_Door,k)/50 : 0);
        if (score>best_door) { best_door=score; door=k; }
    }
    if (paid && !door && !world_assist_pick_trap(p)) return;
    const int traps = (ks->personality == KaiP_Turtle) ? 3 : 1;
    /* Keep the best approaches near the Heart, in stable order. */
    enum { KAI_FORT_N = 12 };
    MapSlabCoord cx[KAI_FORT_N], cy[KAI_FORT_N];
    long cd[KAI_FORT_N];
    TbBool cs[KAI_FORT_N];
    int n = 0;
    const MapSlabCoord hx = subtile_slab(heart->x.stl.num), hy = subtile_slab(heart->y.stl.num);
    const MapSlabCoord fx = subtile_slab(foe->x.stl.num), fy = subtile_slab(foe->y.stl.num);
    const int r = KAI_HOME_R * 2;
    for (MapSlabCoord y = hy - r; y <= hy + r; y++)
        for (MapSlabCoord x = hx - r; x <= hx + r; x++)
        {
            if ((abs(x - hx) <= 3) && (abs(y - hy) <= 3))
                continue; /* (never at the heart itself) */
            TbBool straight = false;
            const long d=kai_lane_cost(p,x,y,hx,hy,fx,fy,&straight);
            if (d==INT_MAX) continue;
            if ((n == KAI_FORT_N) && (d >= cd[n - 1]))
                continue;
            int at = (n < KAI_FORT_N) ? n++ : n - 1;
            while ((at > 0) && (cd[at - 1] > d))
            {
                cx[at] = cx[at - 1];
                cy[at] = cy[at - 1];
                cd[at] = cd[at - 1];
                cs[at] = cs[at - 1];
                at--;
            }
            cx[at] = x;
            cy[at] = y;
            cd[at] = d;
            cs[at] = straight;
        }
    TbBool door_done = (door == 0);
    int placed = 0, used_n = 0;
    MapSlabCoord ux[KAI_FORT_N], uy[KAI_FORT_N];
    for (int k = 0; (k < n) && (!door_done || (placed < traps)); k++)
    {
        TbBool close = false;
        for (int u = 0; u < used_n; u++)
            close |= (abs(cx[k] - ux[u]) <= 2) && (abs(cy[k] - uy[u]) <= 2);
        if (close)
            continue;
        if (!door_done && cs[k] &&
            (try_game_action(comp, p, GA_PlaceDoor, 0, slab_subtile_center(cx[k]), slab_subtile_center(cy[k]), door, 0) > Lb_OK))
        {
            SYNCLOG("Keeper AI: player %d (%s) puts a door at engine slab (%d,%d) towards its foe", (int)p,
                kai_traits[ks->personality].name, (int)cx[k], (int)cy[k]);
            door_done = true;
            ux[used_n] = cx[k];
            uy[used_n++] = cy[k];
            continue;
        }
        if (placed < traps)
        {
            struct Coord3d pos;
            pos.x.val = subtile_coord_center(slab_subtile_center(cx[k]));
            pos.y.val = subtile_coord_center(slab_subtile_center(cy[k]));
            pos.z.val = 0;
            const ThingModel trap=paid ? world_assist_pick_trap(p) : 0;
            if (paid ? trap && try_game_action(comp,p,GA_PlaceTrap,0,pos.x.stl.num,pos.y.stl.num,trap,0)>Lb_OK :
                add_to_trap_locations(comp,&pos))
            {
                placed++;
                ux[used_n] = cx[k];
                uy[used_n++] = cy[k];
                SYNCLOG("Keeper AI: player %d (%s) makes engine slab (%d,%d) a trap place towards its foe", (int)p,
                    kai_traits[ks->personality].name, (int)cx[k], (int)cy[k]);
            }
        }
    }
}

/******************************************************************************/
/* The economy and the Imps (the user, 2026-11-30: "Enemy Keepers are constantly sending their Imps into their deaths by
   letting them cross over to the Player's claimed areas, and then run out of gold preventing them to summon more Imps").
   Above the rest of the brain, and first:
   - its Imps live: they take no job on or near a foe's ground (converting it, claiming the path beside it, picking things
     up there, digging there) nor near a foe's fighter, unless it is assaulting that foe (a rival pair's keeper: at war with
     its rival); its digging marks there are taken back; an Imp in danger is carried home by its Hand; none is sacrificed.
     (KeeperFX's Imps convert any enemy floor that touches their own: once its ground touched the player's, they walked
     slab by slab into the player's dungeon and died there - the 12-slab keep-out only steered the brain's own digging);
   - its Imps dig for gold: the gold-digging process goes first while its treasury is short;
   - its Imp count is held at its cap: Create Imp whenever it is short of the cap and can pay;
   - short of an Imp it cannot pay for, it sells (one a thought, two thoughts in a row short) its Prison, Torture Chamber,
     Graveyard, Temple and Barracks, the user's order, and builds no room of a kind it sold until its treasury is healthy;
     while it cannot pay for an Imp it builds no room at all (a Treasury if it has none);
   - its treasury is assessed: under a reserve (a payday's wages and an Imp) its Training Room closes (nobody takes the
     job, trainees leave, nobody is angry for being untrained: creature_can_be_trained asks), and once empty its ways in
     get doors from its stock, locked; it opens at twice the reserve with its Imps at their cap. Attacks (assault,
     bullying, probes, outpost raids, KeeperFX's quick attack, a rival's hunt on a safe day) wait for half again the
     reserve, its Imps at their cap (one short at most) and its Training Room open;
   - it looks after its creatures' needs and forces none to work: nobody is carried to a room to work or train (KeeperFX's
     own moves are off for it, and its old training runs), hungry creatures without a Hatchery and creatures without a Lair
     put those rooms first, an angry creature is carried to its Temple. Its parties (attacks, defence) go as before.
   KFX_KAI_ECO=0 turns all of this off (the brain as it was, for comparison tests). Not saved: worked out again within a
   thought of a load. */
#define KAI_IMP_WATCH 32    /* turns between two looks at its Imps' safety */
#define KAI_FOE_R 6         /* slabs: ... nor this near a foe's fighter */
#define KAI_RESCUE_R 4      /* slabs: an Imp this near a foe's fighter (or on a foe's ground) is carried home */
#define KAI_FOES_MAX 64
#define KAI_SELL_AFTER 2    /* thoughts in a row short of an Imp it can't pay for, before it sells a room */
#define KAI_RESERVE_MIN 500
#define KAI_ECO_LOG_GAP 512 /* turns between two economy lines in the log (KFX_WORLD_KAILOG, KFX_KAI_ECOTEST) */
#define KAI_DOORS_MAX 12
#define KAI_FLOOD_R 48

struct KaiEco {
    GameTurn looked;          /* its last look at its economy (0: none since the level or the load) */
    GameTurn logged;
    int imps, cap;
    long gold, wages, imp_price, reserve;
    int own, trainees, hungry, angry, unpaid, no_lair, sleeping, eating, praying;
    int starved_n;
    TbBool closed, locked, attack_ok, healthy, door_note, sell_note;
    uint16_t sold;            /* KaiRoom kinds sold for Imps: not built again until it is healthy */
    int lost, made, sold_n, rescued, untagged;
    long refused_foe, refused_ground; /* Imps' jobs refused: beside a foe's fighter, on or beside a foe's ground */
    long sold_gold, imp_gold;
    int foe_n;
    MapSubtlCoord foe_x[KAI_FOES_MAX], foe_y[KAI_FOES_MAX];
    long foe_d2[KAI_FOES_MAX];
    GameTurnDelta pay_progress;
    int paydays;
};
static struct KaiEco kai_eco[PLAYERS_MAX];

static TbBool kai_eco_on(void)
{
    static int on = -1;
    if (on < 0)
    {
        const char *v = getenv("KFX_KAI_ECO");
        on = ((v != NULL) && (atoi(v) == 0)) ? 0 : 1;
    }
    return on > 0;
}

static TbBool kai_ecotest_on(void)
{
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_KAI_ECOTEST") != NULL) ? 1 : 0;
    return on > 0;
}

static TbBool kai_eco_logging(void)
{
    return kai_logging() || kai_ecotest_on();
}

/** A keeper the brain runs, under the economy's rules. */
static TbBool kai_eco_keeper(PlayerNumber p)
{
    if (!kai_eco_on() || (p < 0) || (p >= PLAYERS_MAX) || !kai[p].used)
        return false;
    if (!world_mode_active() && !kai_classic())
        return false;
    return !kai_is_human(p);
}

/** Is it at war with o now (its Imps may go onto o's ground)? */
static TbBool kai_eco_at_war(PlayerNumber p, PlayerNumber o)
{
    const struct KaiState *ks = &kai[p];
    if (ks->stance == KaiS_Assault)
        return (ks->target < 0) || (ks->target == o);
    if (ks->stance == KaiS_War)
        return (ks->target == o);
    return false;
}

/** Is it sending creatures at o now (probing, bullying, assaulting, at war): its tunnels may be dug up to o's ground? */
static TbBool kai_eco_attacking(PlayerNumber p, PlayerNumber o)
{
    const struct KaiState *ks = &kai[p];
    if ((ks->stance != KaiS_Probe) && (ks->stance != KaiS_Bully) && (ks->stance != KaiS_Assault) && (ks->stance != KaiS_War))
        return false;
    return (ks->target < 0) || (ks->target == o);
}

/** A foe's ground (claimed floor, a room or a door of a keeper or the heroes) within r slabs, that its Imps may not go to:
 *  converted or claimed beside only when it is at war with its owner, dug up to (dig) when it is attacking it. */
static TbBool kai_eco_foe_ground(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, int r, TbBool dig)
{
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++)
        {
            const struct SlabMap *slb = get_slabmap_block(x + dx, y + dy);
            if (slabmap_block_invalid(slb))
                continue;
            const PlayerNumber o = slabmap_owner(slb);
            if ((o == p) || (o == game.neutral_player_num) || (o < 0) || (o >= PLAYERS_COUNT))
                continue;
            if ((slb->kind != SlbT_CLAIMED) && (slb->room_index <= 0) && !slab_kind_is_door(slb->kind))
                continue;
            if (world_keeper_ai_is_assistant(p) &&
                !subtile_revealed(slab_subtile_center(x + dx), slab_subtile_center(y + dy), p))
                continue;
            if (!kai_enemy(p, o) || (dig ? kai_eco_attacking(p, o) : kai_eco_at_war(p, o)))
                continue;
            return true;
        }
    return false;
}

/** A foe's fighter within r slabs of the subtile (from its last look round)? */
static TbBool kai_eco_foe_near(PlayerNumber p, MapSubtlCoord sx, MapSubtlCoord sy, int r_slabs)
{
    const struct KaiEco *e = &kai_eco[p];
    const long r = (long)r_slabs * STL_PER_SLB;
    for (int i = 0; i < e->foe_n; i++)
        if ((labs((long)e->foe_x[i] - (long)sx) <= r) && (labs((long)e->foe_y[i] - (long)sy) <= r))
            return true;
    return false;
}

/** Its foes' fighters near it (not Imps, prisoners or the knocked out), the nearest KAI_FOES_MAX. */
static void kai_eco_scan_foes(PlayerNumber p, const struct Coord3d *heart)
{
    const TbBool assistant = world_keeper_ai_is_assistant(p);
    const TbBool use_fog = assistant || dm_classic_active();
    struct KaiEco *e = &kai_eco[p];
    e->foe_n = 0;
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = slist->index; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        const struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        const PlayerNumber o = t->owner;
        if ((o == p) || (o == game.neutral_player_num) || thing_is_picked_up(t) || creature_is_dying(t) || world_apart_thing(t))
            continue;
        /* The parchment dot is enough to avoid a job. Store only its
         * position. This applies to the Tunneller as well as its escort,
         * even though the ordinary worker filter excludes diggers. */
        const TbBool marker = assistant && o == PLAYER_GOOD &&
            ((world_raid_hero_target(t) == p && !world_raid_hero_retreating(t)) ||
             (world_siegecamp_hero(t) && !world_siegecamp_hidden(t) &&
              creature_control_get_from_thing(t)->party.target_plyr_idx == p));
        if (use_fog && !marker && (creature_is_invisible(t) || !thing_revealed(t, p))) continue;
        if (!kai_enemy(p, o) || (!marker && thing_is_creature_digger(t) && !(assistant && world_alarm_hero(t))) ||
            creature_is_kept_in_prison(t) ||
            creature_is_being_tortured(t) || creature_is_being_unconscious(t))
            continue;
        const long d2 = kai_dist2(&t->mappos, heart);
        if (!assistant && d2 > KAI_SLABS2(KAI_CONTACT_R + KAI_FOE_R))
            continue;
        int at = e->foe_n;
        if (e->foe_n == KAI_FOES_MAX)
        {
            at = 0;
            for (int k = 1; k < KAI_FOES_MAX; k++)
                if (e->foe_d2[k] > e->foe_d2[at])
                    at = k;
            if (e->foe_d2[at] <= d2)
                continue;
        } else
            e->foe_n++;
        e->foe_x[at] = t->mappos.x.stl.num;
        e->foe_y[at] = t->mappos.y.stl.num;
        e->foe_d2[at] = d2;
    }
}

TbBool world_keeper_ai_imp_job_ok(PlayerNumber plyr_idx, MapSubtlCoord stl_x, MapSubtlCoord stl_y, int task_type)
{
    if (!kai_eco_keeper(plyr_idx))
    {
        /* Avoid assigning idle Imps to an enemy's feet. Leave rescue
         * work, paid Expeditions and direct player commands intact. */
        if (!world_keeper_ai_is_assistant(plyr_idx) || world_assist_mode(plyr_idx)==KaiA_Move ||
            task_type==DigTsk_SaveUnconscious || task_type==DigTsk_None) return true;
        if ((task_type==DigTsk_ConvertDungeon || task_type==DigTsk_ImproveDungeon ||
             task_type==DigTsk_DigOrMine || task_type==DigTsk_ReinforceWall ||
             task_type==DigTsk_PicksUpGoldPile) &&
            world_assist_unsafe_claim(plyr_idx,subtile_slab(stl_x),subtile_slab(stl_y))) return false;
        return !kai_eco_foe_near(plyr_idx,stl_x,stl_y,task_type==DigTsk_ReinforceWall ? KAI_RESCUE_R : KAI_FOE_R);
    }
    if (task_type == DigTsk_ReinforceWall)
        return !kai_eco_foe_near(plyr_idx, stl_x, stl_y, KAI_DANGER_R); /* (its own wall: it stands on its own side) */
    /* (an attack's tunnel is dug with its foes about) */
    const TbBool attack_dig = (task_type == DigTsk_DigOrMine) &&
        ((kai[plyr_idx].stance == KaiS_Assault) || (kai[plyr_idx].stance == KaiS_War));
    if (!attack_dig && kai_eco_foe_near(plyr_idx, stl_x, stl_y, KAI_FOE_R))
    {
        kai_eco[plyr_idx].refused_foe++;
        return false;
    }
    if (world_crown_colour(plyr_idx) && (task_type == DigTsk_ConvertDungeon || task_type == DigTsk_ImproveDungeon))
        return world_crown_ground(plyr_idx, subtile_slab(stl_x), subtile_slab(stl_y), false);
    if (kai_eco_foe_ground(plyr_idx, subtile_slab(stl_x), subtile_slab(stl_y), KAI_DANGER_R, task_type == DigTsk_DigOrMine))
    {
        kai_eco[plyr_idx].refused_ground++;
        static GameTurn told[PLAYERS_MAX];
        if (kai_logging() && ((GameTurnDelta)(game.play_gameturn - told[plyr_idx]) >= 256))
        {
            told[plyr_idx] = game.play_gameturn;
            SYNCLOG("Keeper AI: player %d's Imps leave job %d at engine slab (%d,%d): beside a foe's ground (%ld so far)", (int)plyr_idx,
                task_type, (int)subtile_slab(stl_x), (int)subtile_slab(stl_y), kai_eco[plyr_idx].refused_ground);
        }
        return false;
    }
    return true;
}

TbBool world_keeper_ai_may_take_slab(PlayerNumber plyr_idx, MapSlabCoord slb_x, MapSlabCoord slb_y)
{
    if (!kai_eco_keeper(plyr_idx))
    {
        if (!world_keeper_ai_is_assistant(plyr_idx) || world_assist_mode(plyr_idx)==KaiA_Move) return true;
        return !kai_eco_foe_near(plyr_idx,slab_subtile_center(slb_x),slab_subtile_center(slb_y),5) &&
            !world_assist_unsafe_claim(plyr_idx,slb_x,slb_y);
    }
    if (!world_crown_colour(plyr_idx) && kai_eco_foe_ground(plyr_idx, slb_x, slb_y, KAI_DANGER_R, false))
        return false;
    return !kai_eco_foe_near(plyr_idx, slab_subtile_center(slb_x), slab_subtile_center(slb_y), KAI_FOE_R);
}

TbBool world_keeper_ai_lets_creatures_be(PlayerNumber plyr_idx)
{
    return kai_eco_keeper(plyr_idx);
}

TbBool world_keeper_ai_economy_allows_attack(PlayerNumber plyr_idx)
{
    if (!kai_eco_keeper(plyr_idx) || (kai_eco[plyr_idx].looked == 0))
        return true;
    return kai_eco[plyr_idx].attack_ok;
}

static TbBool kai_eco_attack_ok(PlayerNumber p)
{
    return world_keeper_ai_economy_allows_attack(p);
}

void world_keeper_ai_creature_died(const struct Thing *creatng, const struct Thing *killertng, PlayerNumber killer_plyr_idx)
{
    if (!thing_exists(creatng) || !thing_is_creature_digger(creatng))
        return;
    const PlayerNumber p = creatng->owner;
    if (world_keeper_ai_is_assistant(p)) world_assist_lost_worker(creatng);
    if (!kai_eco_keeper(p) && !(kai_logging() && world_keeper_ai_is_assistant(p)) &&
        !((p >= 0) && (p < PLAYERS_MAX) && kai[p].used && kai_ecotest_on()))
        return; /* (the test switch counts them with the rules off too: the comparison run) */
    struct KaiEco *e = &kai_eco[p];
    e->lost++;
    const MapSlabCoord x = subtile_slab(creatng->mappos.x.stl.num), y = subtile_slab(creatng->mappos.y.stl.num);
    const struct SlabMap *slb = get_slabmap_block(x, y);
    const PlayerNumber o = slabmap_block_invalid(slb) ? -1 : slabmap_owner(slb);
    const struct Thing *heart = find_players_dungeon_heart(p);
    const long d = thing_exists(heart) ? (long)(LbDiagonalLength(abs(creatng->mappos.x.stl.num - heart->mappos.x.stl.num),
        abs(creatng->mappos.y.stl.num - heart->mappos.y.stl.num)) / STL_PER_SLB) : -1;
    const char *ground = (o == p) ? "its own" : (o == game.neutral_player_num) ? "nobody's" : "a foe's";
    char by[64] = "no creature";
    if (thing_exists(killertng))
        snprintf(by, sizeof(by), "%s of player %d", thing_model_name(killertng), (int)killertng->owner);
    else if (killer_plyr_idx >= 0)
        snprintf(by, sizeof(by), "player %d", (int)killer_plyr_idx);
    SYNCLOG("Keeper AI: player %d's Imp died at engine slab (%d,%d) on %s ground (owner %d, slab kind %d), %ld slabs from its "
        "heart, doing %s, killed by %s (%d Imps lost)", (int)p, (int)x, (int)y, ground, (int)o,
        slabmap_block_invalid(slb) ? -1 : (int)slb->kind, d, creature_state_code_name(get_creature_state_besides_interruptions(creatng)),
        by, e->lost);
}

/** Its Imps in danger (a foe's fighter beside them, or on a foe's ground) are carried home by its Hand, one at a time. */
/** Its own claimed floor (no room on it) nearest (x, y) within r slabs: where a creature is put down. */
static TbBool kai_floor_near(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, int r, struct Coord3d *out)
{
    long best = LONG_MAX;
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++)
        {
            const struct SlabMap *slb = get_slabmap_block(x + dx, y + dy);
            if (slabmap_block_invalid(slb) || (slb->kind != SlbT_CLAIMED) || (slb->room_index > 0) || (slabmap_owner(slb) != p))
                continue;
            const long d = (long)dx * dx + (long)dy * dy;
            if (d < best)
            {
                best = d;
                out->x.val = subtile_coord_center(slab_subtile_center(x + dx));
                out->y.val = subtile_coord_center(slab_subtile_center(y + dy));
                out->z.val = 0;
            }
        }
    return (best != LONG_MAX);
}

void world_keeper_ai_drop_spot(PlayerNumber plyr_idx, struct Coord3d *pos)
{
    /* any task's drop of its own creature (the stock dig tasks put an Imp down in its Barracks beside the dig, 2026-12-02):
       a spot in its own Prison, Torture Chamber or Barracks moves to its floor within 6 slabs (left as it is if none) */
    if (!world_mode_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX) || world_player_is_human(plyr_idx))
        return;
    const MapSlabCoord x = subtile_slab(pos->x.stl.num), y = subtile_slab(pos->y.stl.num);
    const struct Room *room = slab_room_get(x, y);
    if (room_is_invalid(room) || (room->owner != plyr_idx) || !(room_role_matches(room->kind, RoRoF_Prison) ||
        room_role_matches(room->kind, RoRoF_Torture) || room_role_matches(room->kind, RoRoF_CrMakeGroup)))
        return;
    struct Coord3d floor = *pos;
    if (kai_floor_near(plyr_idx, x, y, 6, &floor))
    {
        pos->x.val = floor.x.val;
        pos->y.val = floor.y.val;
    }
}

TbBool world_keeper_ai_defend_spot(PlayerNumber plyr_idx, struct Coord3d *pos)
{
    /* the user, 2026-12-02: "Enemy Keepers should stop dropping its own creatures into prisons ... into barracks": a fight
       in its own Prison or Torture Chamber is its prisoners' (its jailers see to them): no fighters dropped there (the
       stock defend task dropped the same creatures there every 16 turns); a fight in its Barracks: dropped on the floor
       beside it */
    if (!world_mode_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX) || world_player_is_human(plyr_idx))
        return true;
    const MapSlabCoord x = subtile_slab(pos->x.stl.num), y = subtile_slab(pos->y.stl.num);
    const struct Room *room = slab_room_get(x, y);
    if (room_is_invalid(room) || (room->owner != plyr_idx))
        return true;
    if (room_role_matches(room->kind, RoRoF_Prison) || room_role_matches(room->kind, RoRoF_Torture))
        return false;
    if (room_role_matches(room->kind, RoRoF_CrMakeGroup))
        return kai_floor_near(plyr_idx, x, y, 6, pos);
    return true;
}

/* The Heart itself can be the front line. Find an actual patch of
 * claimed ground clear of every known approach before lifting an Imp. */
static TbBool kai_imp_shelter(PlayerNumber p,const struct Coord3d *heart,struct Coord3d *home)
{
    const MapSlabCoord hx=subtile_slab(heart->x.stl.num),hy=subtile_slab(heart->y.stl.num);
    int best=INT_MAX;
    for (int dy=-14;dy<=14;++dy)
        for (int dx=-14;dx<=14;++dx)
        {
            const int d=dx*dx+dy*dy;
            if (d>=best) continue;
            const int x=hx+dx,y=hy+dy;
            if (!world_slab_loaded(x,y)) continue;
            const struct SlabMap *s=get_slabmap_block(x,y);
            if (s->kind!=SlbT_CLAIMED || s->room_index || slabmap_owner(s)!=p) continue;
            const MapSubtlCoord sx=slab_subtile_center(x),sy=slab_subtile_center(y);
            if (!subtile_revealed(sx,sy,p) || kai_eco_foe_near(p,sx,sy,KAI_FOE_R) ||
                world_assist_unsafe_claim(p,x,y) || !can_drop_thing_here_as(sx,sy,p,0,true) ||
                is_dangerous_drop_subtile(sx,sy)) continue;
            /* Leave room for the party to move between the last sighting
             * and the drop. Use a closer site only if space is scarce. */
            const int score=d+(kai_eco_foe_near(p,sx,sy,KAI_FOE_R+2) ? 400 : 0);
            if (score>=best) continue;
            home->x.val=subtile_coord_center(sx);
            home->y.val=subtile_coord_center(sy);
            home->z.val=0;
            best=score;
        }
    return best!=INT_MAX;
}

static void kai_eco_rescue(PlayerNumber p, struct Computer2 *comp, const struct Coord3d *heart)
{
    struct KaiEco *e = &kai_eco[p];
    struct Dungeon *dungeon = comp->dungeon;
    const TbBool assistant = world_keeper_ai_is_assistant(p);
    if (is_task_in_progress_using_hand(comp))
        return;
    long guard = 0;
    for (ThingIndex i = dungeon->digger_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        struct Thing *t = thing_get(i);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if (thing_is_picked_up(t) || creature_is_being_dropped(t) || creature_is_dying(t) || creature_is_being_unconscious(t) ||
            creature_is_kept_in_prison(t) || world_apart_thing(t) || (get_creature_state_besides_interruptions(t) == CrSt_ImpOnExpedition))
            continue;
        if ((assistant && ((t->alloc_flags & TAlF_IsControlled) || world_assist_locked(t))) ||
            (!assistant && kai_dist2(&t->mappos, heart) <= KAI_SLABS2(4)))
            continue;
        const MapSlabCoord x = subtile_slab(t->mappos.x.stl.num), y = subtile_slab(t->mappos.y.stl.num);
        /* An unguarded hero floor can be an ordinary conversion job.
         * Do not repeatedly carry the same Imp home from it. Keep
         * the evacuation on enemy Keeper land and near any fighter. */
        const TbBool on_foe = kai_eco_foe_ground(p, x, y, 0, false) &&
            (!assistant || slabmap_owner(get_slabmap_block(x,y))!=PLAYER_GOOD);
        const TbBool near = kai_eco_foe_near(p, t->mappos.x.stl.num, t->mappos.y.stl.num, KAI_RESCUE_R);
        const TbBool crossing=assistant && world_assist_worker_at_risk(t);
        if ((!on_foe && !near && !crossing) || !can_thing_be_picked_up_by_player(t, p))
            continue;
        /* (put down on its floor beside the Heart, not in a room: one landed in its Barracks, 2026-12-02) */
        struct Coord3d home = *heart;
        if (assistant)
        {
            if (!kai_imp_shelter(p,heart,&home)) return;
        }
        else kai_floor_near(p, subtile_slab(heart->x.stl.num), subtile_slab(heart->y.stl.num), 5, &home);
        if (create_task_move_creature_to_subtile(comp, t, home.x.stl.num, home.y.stl.num, CrSt_ImpDoingNothing))
        {
            e->rescued++;
            if (assistant) world_assist_delay_job(t);
            SYNCLOG("Keeper AI: player %d carries its Imp index %d home from engine slab (%d,%d): %s (%d carried home)", (int)p,
                (int)t->index, (int)x, (int)y, on_foe ? "on a foe's ground" :
                crossing ? "unsafe route to work" : "a foe's fighter beside it", e->rescued);
            return;
        }
    }
}

/** Training (the user, 2026-12-02: "Enemy Keepers need to be more active with training its creatures. I keep seeing half of
 *  them sleeping in their lair", and: "no forced work" met in the middle - "When creatures are hungry, sleepy, angry or its
 *  payday, let them sort it out. But creatures should be trained at all times when possible"): one creature a thought
 *  that is idle (not asleep or going to sleep, not eating, not angry, not owed or fetching pay, not working a room), at full
 *  health (after eating and sleep it goes back: the user, 2026-12-02)
 *  and able to train is dropped in a Training Room with a place, while its treasury stays above its reserve (training costs
 *  gold) and no foe is at home. The drop goes into that room only (KeeperFX's move-to-room task picks any room for a
 *  creature's job: a Prison or Barracks). */
/** Gold an enemy keeper needs at hand: three paydays and a minute of training for every creature that can still
 *  train (training costs more at higher levels: calculate_correct_creature_training_cost). */
long world_keeper_ai_gold_need(PlayerNumber p)
{
    const struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (dungeon_invalid(dungeon))
        return 0;
    long train = 0;
    long guard = 0;
    for (ThingIndex i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        struct Thing *t = thing_get(i);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if (!thing_is_creature_digger(t) && creature_can_be_trained(t))
            train += (long)calculate_correct_creature_training_cost(t);
    }
    return 3L * (long)dungeon->creatures_total_pay + 20L * train;
}

/** The user, 2026-12-02 (a keeper that found gems "kept building treasuries forever ... Maybe we should cap the treasuries
 *  for enemy keeper per level. It only needs more once it can't keep up with Pay days and paying higher level creature's
 *  training"): an enemy keeper's Treasuries stop growing at 25 slabs + 5 a level (its level follows the player's), unless
 *  what they hold is less than the gold it needs (world_keeper_ai_gold_need). KeeperFX's room building and expanding ask
 *  (player_compprocs.c, player_compchecks.c); its Treasury round gems is built regardless. */
TbBool world_keeper_ai_treasury_capped(PlayerNumber p)
{
    if (!world_mode_active() || (p < 0) || (p >= PLAYERS_MAX) || !kai_eco_keeper(p))
        return false;
    const struct Dungeon *dungeon = get_players_num_dungeon(p);
    const RoomKind treasury = (RoomKind)get_id(room_desc, "TREASURE");
    if (dungeon_invalid(dungeon) || (treasury <= 0))
        return false;
    long slabs = 0;
    long guard = 0;
    for (RoomIndex i = dungeon->room_list_start[treasury]; (i > 0) && (guard++ < ROOMS_COUNT);)
    {
        const struct Room *room = room_get(i);
        if (room_is_invalid(room))
            break;
        slabs += room->slabs_count;
        i = room->next_of_owner;
    }
    const long cap = min(400L, 25L + 5L * world_player_level(p));
    if (slabs < cap)
        return false;
    /* at its cap: more only while it can't keep the gold it needs (KeeperFX's own fullness test then decides) */
    return ((long)dungeon->total_money_owned >= world_keeper_ai_gold_need(p));
}

/** Gold enough: no gem mining (a gem never runs out, its mark never goes: its Imps did nothing else and it stopped
 *  building and exploring, play-test 2026-12-02). */
static TbBool kai_gold_ample(PlayerNumber p)
{
    const struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (dungeon_invalid(dungeon))
        return true;
    return ((long)dungeon->total_money_owned >= max(2L * world_keeper_ai_gold_need(p), 6000L));
}

static void kai_gem_mining(PlayerNumber p)
{
    static TbBool said_off[PLAYERS_MAX];
    if (!kai_gold_ample(p))
    {
        said_off[p] = false;
        return;
    }
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    MapSlabCoord ux[16], uy[16];
    int n = 0;
    const long tasks = min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT);
    for (long k = 0; (k < tasks) && (n < 16); k++)
    {
        const struct MapTask *mtask = &dungeon->task_list[k];
        if (mtask->kind != SDDigTask_MineGems)
            continue;
        ux[n] = subtile_slab(stl_num_decode_x(mtask->coords));
        uy[n++] = subtile_slab(stl_num_decode_y(mtask->coords));
    }
    for (int k = 0; k < n; k++)
        untag_blocks_for_digging_in_area(slab_subtile(ux[k], 0), slab_subtile(uy[k], 0), p);
    if ((n > 0) && !said_off[p])
    {
        said_off[p] = true;
        SYNCLOG("Keeper AI: player %d stops mining gems: %ld gold, it needs %ld", (int)p, (long)dungeon->total_money_owned,
            world_keeper_ai_gold_need(p));
    }
}

/** Its creatures' work (the user, 2026-12-10: "The priority should be Training as much as possible, Library research
 *  secondary if training room is full. Make sure it builds more Training rooms and Libraries if they're full."): a
 *  free creature (idle, or asleep at full health) that can still train goes to a Training Room with room for it (one
 *  researching is taken there too); one that can't train (at the level cap) or finds the Training Rooms full researches
 *  in a Library with room (a researcher a slab). One creature a thought (the Hand carries one). Creatures that wait for
 *  a full Training Room or Library get another one built (kai_build_more). */
static int kai_waits[PLAYERS_MAX][3]; /* (the report: waiting to train, to research; the last call's exit) */
static void kai_train_one(struct Computer2 *comp, PlayerNumber p)
{
    struct Dungeon *dungeon = comp->dungeon;
    kai_waits[p][2] = 1;
    const struct KaiEco *e = &kai_eco[p];
    if (dungeon_invalid(dungeon) || is_task_in_progress_using_hand(comp) ||
        (dungeon->total_money_owned < max(3000L, e->reserve * 3 / 2)))
        return;
    kai_waits[p][2] = 2;
    struct Room *troom = find_room_of_role_with_spare_capacity(p, RoRoF_CrTrainExp, 1);
    /* its Libraries: a researcher a slab */
    const RoomKind lib = kai_room_kind(KaiR_Library);
    struct Room *lroom = INVALID_ROOM;
    long lib_slabs = 0, researchers = 0;
    for (RoomIndex r = (lib > 0) ? dungeon->room_list_start[lib] : 0; r > 0;)
    {
        struct Room *room = room_get(r);
        if (room_is_invalid(room))
            break;
        r = room->next_of_owner;
        lib_slabs += room->slabs_count;
        if (room_is_invalid(lroom) || (room->slabs_count > lroom->slabs_count))
            lroom = room;
    }
    long guard = 0;
    for (ThingIndex i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        struct Thing *t = thing_get(i);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        const CrtrStateId rst = get_creature_state_besides_interruptions(t);
        if ((rst == CrSt_Researching) || (rst == CrSt_AtResearchRoom) || (thing_is_picked_up(t) && (cctrl->target_room_id > 0)))
            researchers++; /* (and those on their way there) */
    }
    const TbBool lib_room = !room_is_invalid(lroom) && (researchers < lib_slabs);
    int wait_train = 0, wait_lib = 0;
    guard = 0;
    for (ThingIndex i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        struct Thing *t = thing_get(i);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if (thing_is_creature_digger(t) || thing_is_picked_up(t) || creature_is_being_dropped(t) || creature_is_dying(t) ||
            creature_is_being_unconscious(t) || creature_is_kept_in_prison(t) || world_apart_thing(t) ||
            (cctrl->combat_flags != 0) || creature_is_called_to_arms(t) || !can_thing_be_picked_up_by_player(t, p))
            continue;
        const CrtrStateId st = get_creature_state_besides_interruptions(t);
        const TbBool researching = (st == CrSt_Researching);
        if ((st != CrSt_CreatureDoingNothing) && (st != CrSt_CreatureSleep) && (st != CrSt_CreatureGoingHomeToSleep) &&
            !researching)
            continue; /* (eating, paid, praying, working, training already: let it be) */
        if ((cctrl->max_health <= 0) || (t->health * 100 < cctrl->max_health * 95) || hunger_is_creature_hungry(t) ||
            anger_is_creature_angry(t) || (cctrl->paydays_owed > 0))
            continue; /* (a sleeper that is still healing sleeps on) */
        /* (the job check fails while every Training Room is full: then one that can be trained waits for another) */
        if (creature_can_be_trained(t) && (room_is_invalid(troom) || creature_can_do_job_for_player(t, p, Job_TRAIN, JobChk_None)))
        {
            struct Coord3d pos;
            if (!room_is_invalid(troom) && get_drop_position_for_creature_job_in_room(&pos, troom, Job_TRAIN, t))
            {
                if (create_task_move_creature_to_pos(comp, t, pos, CrSt_Training))
                    SYNCLOG("Keeper AI: player %d sends its %s %s index %d (level %d) to train", (int)p,
                        researching ? "researching" : "free", thing_model_name(t), (int)t->index, (int)cctrl->exp_level + 1);
                return;
            }
            wait_train++;
        }
        if (researching)
            continue;
        if (creature_can_do_research(t) && creature_can_do_job_for_player(t, p, Job_RESEARCH, JobChk_None))
        {
            struct Coord3d pos;
            if (lib_room && get_drop_position_for_creature_job_in_room(&pos, lroom, Job_RESEARCH, t))
            {
                if (create_task_move_creature_to_pos(comp, t, pos, CrSt_Researching))
                    SYNCLOG("Keeper AI: player %d sends its free %s index %d (level %d) to research: %s",
                        (int)p, thing_model_name(t), (int)t->index, (int)cctrl->exp_level + 1,
                        creature_can_be_trained(t) ? "its Training Rooms are full" : "it can't train now");
                return;
            }
            wait_lib++;
        }
    }
    kai_waits[p][0] = wait_train;
    kai_waits[p][1] = wait_lib;
    kai_waits[p][2] = 3;
    if (wait_train > 0)
        kai_build_more(comp, p, (RoomKind)get_id(room_desc, "TRAINING"), 1, "Training Room", "creatures wait to train");
    else if ((wait_lib > 0) && !room_is_invalid(lroom))
        kai_build_more(comp, p, lib, 0, "Library", "creatures wait to research");
}

/******************************************************************************/
/* Gems (the user, 2026-12-02: "if an Enemy Keeper can see Gem slabs in their vicinity, they must build a 10x10 treasury
   around it and start mining it. Expand the treasury as long as it does not deform their dungeon. If the slab is too close
   to a room, build a regular 5x5 treasury."): the nearest gem slab it has seen within KAI_GEM_R slabs of its Heart gets a
   square Treasury round it, the biggest from 10x10 down to 5x5 that keeps a slab clear of its other rooms and its Heart,
   holds no foe's ground and no rock, water or lava; its Imps dig the square and a way to it, the gem is marked for mining,
   and Treasury slabs are bought on what they claim (three a thought, gold above its reserve). Nothing is kept between
   thoughts: the square is worked out again each time from the map (a save or a load changes nothing). */
#define KAI_GEM_R 30
#define KAI_GEM_GAP (20 * 10)
static GameTurn kai_gem_look[PLAYERS_MAX];
static GameTurn kai_gem_dug_at[PLAYERS_MAX]; /* (when nothing was left to dig in its square) */
static TbBool kai_gem_placing[PLAYERS_MAX];
#define KAI_GEM_STALL (20 * 120)
#define KAI_GEM_PLACE 8
static int16_t kai_gem_said_x[PLAYERS_MAX], kai_gem_said_y[PLAYERS_MAX], kai_gem_said_s[PLAYERS_MAX];

/** Inside the square: a gem, its own Treasury, or what its Imps dig or claim (earth, gold, its walls, open or its floor). */
static TbBool kai_gem_inside_ok(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, RoomKind treasury)
{
    const struct SlabMap *slb = get_slabmap_block(x, y);
    if (slabmap_block_invalid(slb) || (x < 1) || (y < 1) || (x >= game.map_tiles_x - 1) || (y >= game.map_tiles_y - 1))
        return false;
    if (slb->kind == SlbT_GEMS)
        return true;
    if (slb->room_index > 0)
    {
        const struct Room *room = room_get(slb->room_index);
        return room_exists(room) && (room->owner == p) && (room->kind == treasury);
    }
    const PlayerNumber o = slabmap_owner(slb);
    if ((slb->kind == SlbT_EARTH) || (slb->kind == SlbT_TORCHDIRT) || (slb->kind == SlbT_GOLD) || (slb->kind == SlbT_PATH))
        return true;
    if ((slb->kind == SlbT_CLAIMED) || ((slb->kind >= SlbT_WALLDRAPE) && (slb->kind <= SlbT_DAMAGEDWALL)))
        return (o == p);
    return false; /* rock, water, lava, a door, a foe's floor */
}

/** Round the square (a slab out): none of its other rooms or its Heart, no foe's floor or room. */
static TbBool kai_gem_ring_ok(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, RoomKind treasury)
{
    const struct SlabMap *slb = get_slabmap_block(x, y);
    if (slabmap_block_invalid(slb))
        return true;
    if (slb->kind == SlbT_DUNGHEART)
        return false;
    const PlayerNumber o = slabmap_owner(slb);
    if (slb->room_index > 0)
    {
        const struct Room *room = room_get(slb->room_index);
        return room_exists(room) && (room->owner == p) && (room->kind == treasury);
    }
    if ((slb->kind == SlbT_CLAIMED) && (o != p) && (o >= 0) && (o < PLAYERS_COUNT) && (o != game.neutral_player_num))
        return false;
    return true;
}

static TbBool kai_gem_square_ok(PlayerNumber p, MapSlabCoord x0, MapSlabCoord y0, int side, RoomKind treasury)
{
    for (int dy = -1; dy <= side; dy++)
        for (int dx = -1; dx <= side; dx++)
        {
            const TbBool inside = (dx >= 0) && (dy >= 0) && (dx < side) && (dy < side);
            if (inside ? !kai_gem_inside_ok(p, x0 + dx, y0 + dy, treasury) : !kai_gem_ring_ok(p, x0 + dx, y0 + dy, treasury))
                return false;
        }
    return true;
}

/** The square for the gem at (gx, gy): the biggest side from 10 down to 5, the gem as near its middle as fits. */
static int kai_gem_square(PlayerNumber p, MapSlabCoord gx, MapSlabCoord gy, RoomKind treasury, MapSlabCoord *ox, MapSlabCoord *oy)
{
    for (int side = 10; side >= 5; side--)
    {
        /* the gem's place in the square: its middle first, then outwards */
        static const int order[] = {0, -1, 1, -2, 2, -3, 3};
        for (int a = 0; a < 7; a++)
            for (int b = 0; b < 7; b++)
            {
                const int ix = (side - 1) / 2 + order[a], iy = (side - 1) / 2 + order[b];
                if ((ix < 1) || (iy < 1) || (ix > side - 2) || (iy > side - 2))
                    continue; /* (the gem stays inside, a slab from the edge) */
                if (kai_gem_square_ok(p, gx - ix, gy - iy, side, treasury))
                {
                    *ox = gx - ix;
                    *oy = gy - iy;
                    return side;
                }
            }
    }
    return 0;
}

static TbBool kai_own_floor(PlayerNumber p, MapSlabCoord x, MapSlabCoord y)
{
    const struct SlabMap *slb = get_slabmap_block(x, y);
    return !slabmap_block_invalid(slb) && (slabmap_owner(slb) == p) && ((slb->kind == SlbT_CLAIMED) || (slb->room_index > 0));
}

/** Its own floor nearest a slab within r slabs, not beside a foe's ground: where a way to the slab starts (2026-12-10:
 *  the line from its Heart, kai_edge_toward, ran beside the player's ground and its way to its gem stopped there). */
static TbBool kai_floor_nearest(PlayerNumber p, MapSlabCoord tx, MapSlabCoord ty, int r, struct Coord3d *edge)
{
    long best = LONG_MAX;
    MapSlabCoord bx = 0, by = 0;
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++)
        {
            const long d = (long)dx * dx + (long)dy * dy;
            if ((d >= best) || !kai_own_floor(p, tx + dx, ty + dy) || kai_eco_foe_ground(p, tx + dx, ty + dy, KAI_DANGER_R, true))
                continue;
            best = d;
            bx = tx + dx;
            by = ty + dy;
        }
    if (best == LONG_MAX)
        return false;
    edge->x.val = subtile_coord_center(slab_subtile_center(bx));
    edge->y.val = subtile_coord_center(slab_subtile_center(by));
    edge->z.val = 0;
    return true;
}

/** A straight way (four ways) from (x, y) to (tx, ty): nothing beside a foe's ground, nothing that can't be dug. */
static TbBool kai_way_clear(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, MapSlabCoord tx, MapSlabCoord ty)
{
    for (int guard = 0; ((x != tx) || (y != ty)) && (guard < 64); guard++)
    {
        if (abs(tx - x) >= abs(ty - y))
            x += (tx > x) ? 1 : -1;
        else
            y += (ty > y) ? 1 : -1;
        if (kai_eco_foe_ground(p, x, y, KAI_DANGER_R, true))
            return false;
        if (((x != tx) || (y != ty)) && kai_undiggable(get_slabmap_block(x, y)))
            return false;
    }
    return true;
}

static void kai_gem_treasury(struct Computer2 *comp, PlayerNumber p, const struct Coord3d *heart)
{
    if ((kai_gem_look[p] != 0) && (game.play_gameturn >= kai_gem_look[p]) &&
        ((GameTurnDelta)(game.play_gameturn - kai_gem_look[p]) < KAI_GEM_GAP))
        return;
    kai_gem_look[p] = game.play_gameturn;
    struct Dungeon *dungeon = comp->dungeon;
    const RoomKind treasury = kai_room_kind(KaiR_Treasury);
    if ((treasury <= 0) || !is_room_available(p, treasury))
        return;
    const MapSlabCoord hx = subtile_slab(heart->x.stl.num), hy = subtile_slab(heart->y.stl.num);
    /* the gems it has seen, nearest first; the first with a square */
    MapSlabCoord gx = 0, gy = 0, x0 = 0, y0 = 0, ngx = 0, ngy = 0;
    int side = 0;
    long tried = LONG_MIN;
    for (int pass = 0; (pass < 6) && (side == 0); pass++)
    {
        long best = LONG_MAX;
        for (int dy = -KAI_GEM_R; dy <= KAI_GEM_R; dy++)
            for (int dx = -KAI_GEM_R; dx <= KAI_GEM_R; dx++)
            {
                const struct SlabMap *slb = get_slabmap_block(hx + dx, hy + dy);
                if (slabmap_block_invalid(slb) || (slb->kind != SlbT_GEMS) ||
                    !subtile_revealed(slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), p))
                    continue;
                const long d = (long)dx * dx + (long)dy * dy;
                if ((d > tried) && (d < best))
                {
                    best = d;
                    gx = hx + dx;
                    gy = hy + dy;
                }
            }
        if (best == LONG_MAX)
        {
            if (pass == 0)
                return;
            break;
        }
        if (pass == 0)
        {
            ngx = gx;
            ngy = gy;
        }
        tried = best;
        side = kai_gem_square(p, gx, gy, treasury, &x0, &y0);
    }
    if (side == 0)
    {
        if (kai_gem_said_s[p] != -1)
            SYNCLOG("Keeper AI: player %d sees gems at engine slab (%d,%d) but no Treasury square fits round them", (int)p,
                (int)gx, (int)gy);
        kai_gem_said_s[p] = -1;
        /* (no Treasury: its Imps mine the nearest still while it needs the gold, by a way dug to it: the user,
           2026-12-10, "make sure they target it") */
        if (!kai_gold_ample(p))
        {
            if (find_from_task_list(p, get_subtile_number(slab_subtile_center(ngx), slab_subtile_center(ngy))) < 0)
                kai_tag(p, ngx, ngy);
            TbBool open = false;
            static const int ox4[4] = {1, -1, 0, 0}, oy4[4] = {0, 0, 1, -1};
            for (int k = 0; (k < 4) && !open; k++)
            {
                const struct SlabMap *nb = get_slabmap_block(ngx + ox4[k], ngy + oy4[k]);
                open = !slabmap_block_invalid(nb) && (slab_kind_is_unowned_floor(nb->kind) || (nb->kind == SlbT_CLAIMED));
            }
            if (!open)
            {
                struct Coord3d to, edge;
                to.x.val = subtile_coord_center(slab_subtile_center(ngx));
                to.y.val = subtile_coord_center(slab_subtile_center(ngy));
                to.z.val = 0;
                if (kai_floor_nearest(p, ngx, ngy, 14, &edge) || kai_edge_toward(p, heart, &to, &edge))
                    kai_mark_tunnel(p, &edge, &to);
            }
        }
        return;
    }
    if ((kai_gem_said_x[p] != (int16_t)x0) || (kai_gem_said_y[p] != (int16_t)y0) || (kai_gem_said_s[p] != (int16_t)side))
    {
        kai_gem_said_x[p] = (int16_t)x0;
        kai_gem_said_y[p] = (int16_t)y0;
        kai_gem_said_s[p] = (int16_t)side;
        SYNCLOG("Keeper AI: player %d builds a %dx%d Treasury round the gems at engine slab (%d,%d), %ld slabs from its Heart", (int)p,
            side, side, (int)gx, (int)gy, (long)sqrt((double)((gx - hx) * (gx - hx) + (gy - hy) * (gy - hy))));
    }
    /* its Imps: the square dug, the gems marked, a way from its ground */
    int marked = 0;
    TbBool reached = false;
    for (int dy = 0; (dy < side) && !reached; dy++)
        for (int dx = 0; (dx < side) && !reached; dx++)
            reached = kai_own_floor(p, x0 + dx, y0 + dy);
    for (int dy = 0; dy < side; dy++)
        for (int dx = 0; dx < side; dx++)
        {
            const MapSlabCoord x = x0 + dx, y = y0 + dy;
            const struct SlabMap *slb = get_slabmap_block(x, y);
            if (slabmap_block_invalid(slb))
                continue;
            /* (before its way gets there: the gem and what an Imp can get to only, the rest once it has: a square of
               marks no Imp could reach took a third of its marks, 2026-12-10) */
            if (!reached && (slb->kind != SlbT_GEMS) && !kai_open_beside(x, y))
                continue;
            const TbBool dig = (slb->kind == SlbT_EARTH) || (slb->kind == SlbT_TORCHDIRT) || (slb->kind == SlbT_GOLD) ||
                ((slb->kind == SlbT_GEMS) && !kai_gold_ample(p)) || ((slb->kind >= SlbT_WALLDRAPE) && (slb->kind <= SlbT_DAMAGEDWALL) && (slabmap_owner(slb) == p));
            if (dig && (find_from_task_list(p, get_subtile_number(slab_subtile_center(x), slab_subtile_center(y))) < 0) &&
                kai_tag(p, x, y))
                marked++;
        }
    if (!reached)
    {
        struct Coord3d to, edge;
        to.x.val = subtile_coord_center(slab_subtile_center(x0 + side / 2));
        to.y.val = subtile_coord_center(slab_subtile_center(y0 + side / 2));
        to.z.val = 0;
        if (kai_floor_nearest(p, x0 + side / 2, y0 + side / 2, side / 2 + 12, &edge) || kai_edge_toward(p, heart, &to, &edge))
            marked += kai_mark_tunnel(p, &edge, &to);
    }
    /* Treasury slabs (the user, 2026-12-10: rooms placed fast, left to right, finished): once the whole square is
       claimed (or nothing is left to dig in it for KAI_GEM_STALL turns), row by row, left to right, KAI_GEM_PLACE a
       thought, started once its gold pays for all of it, then carried on to the end */
    const struct RoomConfigStats *roomst = get_room_kind_stats(treasury);
    const long keep = max(1000L, kai_eco[p].reserve);
    int todo = 0, waits = 0, undug = 0;
    for (int dy = 0; dy < side; dy++)
        for (int dx = 0; dx < side; dx++)
        {
            const struct SlabMap *slb = get_slabmap_block(x0 + dx, y0 + dy);
            if (slabmap_block_invalid(slb) || (slb->kind == SlbT_GEMS) || (slb->room_index > 0))
                continue;
            if ((slb->kind == SlbT_CLAIMED) && (slabmap_owner(slb) == p))
                todo++;
            else
                waits++;
            if ((slb->kind == SlbT_EARTH) || (slb->kind == SlbT_TORCHDIRT) || (slb->kind == SlbT_GOLD) ||
                ((slb->kind >= SlbT_WALLDRAPE) && (slb->kind <= SlbT_DAMAGEDWALL)))
                undug++;
        }
    if (undug > 0)
        kai_gem_dug_at[p] = 0;
    else if (kai_gem_dug_at[p] == 0)
        kai_gem_dug_at[p] = max((GameTurn)game.play_gameturn, (GameTurn)1);
    const TbBool ready = (waits == 0) ||
        ((kai_gem_dug_at[p] != 0) && ((GameTurnDelta)(game.play_gameturn - kai_gem_dug_at[p]) > KAI_GEM_STALL));
    if (!kai_gem_placing[p])
    {
        if (!ready || (todo == 0) || ((long)dungeon->total_money_owned - (long)roomst->cost * todo < keep))
            return;
        kai_gem_placing[p] = true;
        SYNCLOG("Keeper AI: player %d places its %dx%d Treasury: %d slabs (gold %ld)", (int)p, side, side, todo,
            (long)dungeon->total_money_owned);
    }
    int placed = 0;
    for (int dy = 0; (dy < side) && (placed < KAI_GEM_PLACE); dy++)
        for (int dx = 0; (dx < side) && (placed < KAI_GEM_PLACE); dx++)
        {
            const MapSlabCoord x = x0 + dx, y = y0 + dy;
            const struct SlabMap *slb = get_slabmap_block(x, y);
            if (slabmap_block_invalid(slb) || (slb->room_index > 0) || (slb->kind != SlbT_CLAIMED) || (slabmap_owner(slb) != p))
                continue;
            if (((long)dungeon->total_money_owned < roomst->cost) || !can_build_room_at_slab(p, treasury, x, y))
                continue;
            if (try_game_action(comp, p, GA_PlaceRoom, 0, slab_subtile_center(x), slab_subtile_center(y), 1, treasury) > Lb_OK)
                placed++;
        }
    if ((todo - placed <= 0) || ((placed == 0) && ((long)dungeon->total_money_owned < roomst->cost)))
        kai_gem_placing[p] = false; /* (done; or broke: it starts again once its gold pays for the rest) */
    else
        kai_gem_look[p] = 0; /* (the next thought carries on) */
    (void)marked;
}

/* From generator 16, only in Circle 4 and beyond. A gem for every eligible enemy keeper (the user, 2026-12-10: "give Enemy Keepers that generate in the world a single slab of
   Gems ... Place it within 20 slabs from their dungeon heart and make sure they target it"): a keeper with no gem
   within KAI_GEM_SEED_R slabs of its Heart gets one, in earth KAI_GEM_SEED_MIN slabs out or more, the nearest its own
   floor where a Treasury square fits round it, away from any other keeper's ground, and shown to it. kai_gem_treasury
   then digs to it, builds the Treasury round it, and its Imps mine it while it needs the gold (kai_gem_mining). Nothing
   saved: the map says whether it has one, once all its ground within reach has loaded. */
#define KAI_GEM_SEED_R 20
#define KAI_GEM_SEED_MIN 6
#define KAI_GEM_SEED_GAP (20 * 30)
#define KAI_GEM_SEED_PICK 24
static uint32_t kai_gem_seed_id[PLAYERS_MAX]; /* the keeper (id hash) the slot's flags are for */
static TbBool kai_gem_seed_ok[PLAYERS_MAX];
static TbBool kai_gem_seed_said[PLAYERS_MAX];
static GameTurn kai_gem_seed_look[PLAYERS_MAX];

/** Another keeper's (or the heroes') floor, room or door within r slabs? */
static TbBool kai_other_ground(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, int r)
{
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++)
        {
            const struct SlabMap *slb = get_slabmap_block(x + dx, y + dy);
            if (slabmap_block_invalid(slb))
                continue;
            const PlayerNumber o = slabmap_owner(slb);
            if ((o == p) || (o == game.neutral_player_num) || (o < 0) || (o >= PLAYERS_COUNT))
                continue;
            if ((slb->kind == SlbT_CLAIMED) || (slb->room_index > 0) || slab_kind_is_door(slb->kind))
                return true;
        }
    return false;
}

static void kai_gem_seed(PlayerNumber p, const struct Coord3d *heart, uint32_t id_hash)
{
    if (!world_mode_active() || (p < 0) || (p >= PLAYERS_MAX))
        return;
    if (kai_gem_seed_id[p] != id_hash)
    {
        kai_gem_seed_id[p] = id_hash;
        kai_gem_seed_ok[p] = false;
        kai_gem_seed_said[p] = false;
        kai_gem_seed_look[p] = 0;
    }
    if (kai_gem_seed_ok[p])
        return;
    const GameTurn now = game.play_gameturn;
    if ((kai_gem_seed_look[p] != 0) && (now >= kai_gem_seed_look[p]) && ((GameTurnDelta)(now - kai_gem_seed_look[p]) < KAI_GEM_SEED_GAP))
        return;
    kai_gem_seed_look[p] = max(now, (GameTurn)1);
    const RoomKind treasury = kai_room_kind(KaiR_Treasury);
    if (treasury <= 0)
        return;
    const MapSlabCoord hx = subtile_slab(heart->x.stl.num), hy = subtile_slab(heart->y.stl.num);
    const int r = KAI_GEM_SEED_R;
    const struct WgOptions *options = world_generation_options();
    const TbBool check_circle = world_endless_active() && world_gen_version() >= WG_GEM_CIRCLES_VERSION;
    if (check_circle)
    {
        int64_t wx, wy;
        world_slab_to_world(hx, hy, &wx, &wy);
        const double distance = world_circles_distance(wx, wy);
        const int first = wg_value(options, WoGemMode) ? wg_value(options, WoFirst) : 4;
        const int last = wg_value(options, WoGemMode) ? wg_value(options, WoLast) : 9;
        if (!wg_value(options, WoGems) || wg_circle(options, distance+r) < first || wg_circle(options, distance-r) > last)
            return;
    }
    /* its ground within reach: all of it loaded, a gem there already? */
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++)
        {
            if (dx * dx + dy * dy > r * r)
                continue;
            if (!world_slab_loaded(hx + dx, hy + dy))
                return; /* (later, once it has loaded) */
            const struct SlabMap *slb = get_slabmap_block(hx + dx, hy + dy);
            if (!slabmap_block_invalid(slb) && (slb->kind == SlbT_GEMS))
            {
                kai_gem_seed_ok[p] = true;
                return;
            }
        }
    /* earth KAI_GEM_SEED_MIN..r slabs out, nearest its own floor first (then its Heart) */
    MapSlabCoord cx[KAI_GEM_SEED_PICK], cy[KAI_GEM_SEED_PICK];
    long ck[KAI_GEM_SEED_PICK];
    int nc = 0;
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++)
        {
            const long d2 = (long)dx * dx + (long)dy * dy;
            if ((d2 > (long)r * r) || (d2 < (long)KAI_GEM_SEED_MIN * KAI_GEM_SEED_MIN))
                continue;
            const MapSlabCoord x = hx + dx, y = hy + dy;
            const struct SlabMap *slb = get_slabmap_block(x, y);
            if (slabmap_block_invalid(slb) || (slb->room_index > 0) || ((slb->kind != SlbT_EARTH) && (slb->kind != SlbT_TORCHDIRT)) ||
                (check_circle && !wg_gems_allowed(options, world_circle_at_engine_slab(x, y))) || kai_other_ground(p, x, y, 4))
                continue;
            long f2 = 99;
            for (int fy = -5; fy <= 5; fy++)
                for (int fx = -5; fx <= 5; fx++)
                    if ((fx * fx + fy * fy < f2) && kai_own_floor(p, x + fx, y + fy))
                        f2 = fx * fx + fy * fy;
            const long key = f2 * 1024 + d2;
            int at = nc;
            while ((at > 0) && (ck[at - 1] > key))
                at--;
            if (at >= KAI_GEM_SEED_PICK)
                continue;
            for (int k = min(nc, KAI_GEM_SEED_PICK - 1); k > at; k--)
            {
                cx[k] = cx[k - 1];
                cy[k] = cy[k - 1];
                ck[k] = ck[k - 1];
            }
            cx[at] = x;
            cy[at] = y;
            ck[at] = key;
            nc = min(nc + 1, KAI_GEM_SEED_PICK);
        }
    if (nc == 0)
    {
        if (!kai_gem_seed_said[p])
            SYNCLOG("Keeper AI: player %d has no gems within %d slabs of its Heart and no earth there for one", (int)p, r);
        kai_gem_seed_said[p] = true;
        return; /* (again in KAI_GEM_SEED_GAP) */
    }
    /* the first with a clear way from its floor that a Treasury square fits round, else the first with a clear way
       (its Imps mine it without a Treasury, kai_gem_treasury), else the first */
    MapSlabCoord gx = cx[0], gy = cy[0], x0 = 0, y0 = 0;
    int side = 0;
    TbBool way = false;
    for (int k = 0; (k < nc) && (side == 0); k++)
    {
        struct Coord3d e;
        if (!kai_floor_nearest(p, cx[k], cy[k], 8, &e) ||
            !kai_way_clear(p, subtile_slab(e.x.stl.num), subtile_slab(e.y.stl.num), cx[k], cy[k]))
            continue;
        if (!way)
        {
            way = true;
            gx = cx[k];
            gy = cy[k];
        }
        side = kai_gem_square(p, cx[k], cy[k], treasury, &x0, &y0);
        if (side > 0)
        {
            gx = cx[k];
            gy = cy[k];
        }
    }
    place_slab_type_on_map(SlbT_GEMS, slab_subtile_center(gx), slab_subtile_center(gy), game.neutral_player_num, 0);
    do_slab_efficiency_alteration(gx, gy);
    reveal_map_area(p, slab_subtile(gx, 0), slab_subtile(gx, 2), slab_subtile(gy, 0), slab_subtile(gy, 2));
    const struct SlabMap *gslb = get_slabmap_block(gx, gy);
    kai_gem_seed_ok[p] = !slabmap_block_invalid(gslb) && (gslb->kind == SlbT_GEMS);
    kai_gem_look[p] = 0; /* (its Treasury and its Imps at it now) */
    SYNCLOG("Keeper AI: player %d gets a gem slab at engine slab (%d,%d), %ld slabs from its Heart (%s)", (int)p, (int)gx, (int)gy,
        (long)sqrt((double)((gx - hx) * (gx - hx) + (gy - hy) * (gy - hy))),
        (side > 0) ? "a Treasury square fits round it" : way ? "no Treasury square fits: mined without one" :
        "no clear way from its floor: mined without a Treasury");
}

/** Its digging marks on or near a foe's ground are taken back (KeeperFX's gold and portal tunnels, a probe's tunnel). */
/* Its digging marks no Imp can get to (the user's play 2026-12-09: all its MAPTASKS_COUNT marks were taken, by
   KeeperFX's own digging and old tunnels, with 7 of them work its Imps could reach, and every new mark, the gold it
   needed and the way to its gem, was lost): with KAI_MARKS_HIGH or more, those with no open ground beside them go,
   the farthest from its Heart first, down to KAI_MARKS_LOW (KeeperFX's digging marks its way again as it goes). */
#define KAI_MARKS_HIGH 240
#define KAI_MARKS_LOW 180
static long kai_marks_count(PlayerNumber p)
{
    const struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (dungeon_invalid(dungeon))
        return 0;
    long n = 0;
    const long tasks = min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT);
    for (long k = 0; k < tasks; k++)
        if (dungeon->task_list[k].kind != SDDigTask_None)
            n++;
    return n;
}

static void kai_eco_clean(PlayerNumber p, const struct Coord3d *heart)
{
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (dungeon_invalid(dungeon))
        return;
    const long have = kai_marks_count(p);
    if (have < KAI_MARKS_HIGH)
        return;
    const MapSlabCoord hx = subtile_slab(heart->x.stl.num), hy = subtile_slab(heart->y.stl.num);
    static MapSlabCoord ux[MAPTASKS_COUNT], uy[MAPTASKS_COUNT];
    static long ud[MAPTASKS_COUNT];
    int n = 0;
    const long tasks = min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT);
    for (long k = 0; (k < tasks) && (n < MAPTASKS_COUNT); k++)
    {
        const struct MapTask *mtask = &dungeon->task_list[k];
        if (mtask->kind == SDDigTask_None)
            continue;
        const MapSlabCoord x = subtile_slab(stl_num_decode_x(mtask->coords)), y = subtile_slab(stl_num_decode_y(mtask->coords));
        if (!world_slab_loaded(x, y) || kai_open_beside(x, y))
            continue;
        ux[n] = x;
        uy[n] = y;
        ud[n++] = (long)(x - hx) * (x - hx) + (long)(y - hy) * (y - hy);
    }
    const long want = have - KAI_MARKS_LOW;
    int taken = 0;
    while ((taken < want) && (n > 0))
    {
        int far = 0;
        for (int k = 1; k < n; k++)
            if (ud[k] > ud[far])
                far = k;
        untag_blocks_for_digging_in_area(slab_subtile(ux[far], 0), slab_subtile(uy[far], 0), p);
        taken++;
        n--;
        ux[far] = ux[n];
        uy[far] = uy[n];
        ud[far] = ud[n];
    }
    if (taken > 0)
        SYNCLOG("Keeper AI: player %d takes off %d digging marks its Imps can't get to (it had %ld of %d)", (int)p, taken, have,
            (int)MAPTASKS_COUNT);
}

static void kai_eco_untag(PlayerNumber p)
{
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (dungeon_invalid(dungeon))
        return;
    MapSlabCoord ux[32], uy[32];
    int n = 0;
    const long tasks = min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT);
    for (long k = 0; (k < tasks) && (n < 32); k++)
    {
        const struct MapTask *mtask = &dungeon->task_list[k];
        if (mtask->kind == SDDigTask_None)
            continue;
        const MapSlabCoord x = subtile_slab(stl_num_decode_x(mtask->coords)), y = subtile_slab(stl_num_decode_y(mtask->coords));
        if (kai_eco_foe_ground(p, x, y, KAI_DANGER_R, true))
        {
            ux[n] = x;
            uy[n++] = y;
        }
    }
    for (int k = 0; k < n; k++)
        untag_blocks_for_digging_in_area(slab_subtile(ux[k], 0), slab_subtile(uy[k], 0), p);
    if (n > 0)
    {
        kai_eco[p].untagged += n;
        SYNCLOG("Keeper AI: player %d takes back %d digging marks beside a foe's ground (first at engine slab (%d,%d))", (int)p, n,
            (int)ux[0], (int)uy[0]);
    }
}

/** Its creatures' needs: an angry one is carried to its Temple (one a thought, not while it defends; the same one at most
 *  once in KAI_MOOD_AGAIN turns: a first run carried one Spider eight times). */
#define KAI_MOOD_AGAIN (20 * 120)
static GameTurn kai_mood_when[PLAYERS_MAX][4];
static ThingIndex kai_mood_who[PLAYERS_MAX][4]; /* (the creatures it carried to its Temple lately, kai_eco_mood) */

/** Its creatures happy again leave the Temple (the user, 2026-12-10: "make sure the creatures do not stay in the Temple
 *  forever. When they're completely happy, they should go back to do any of their jobs, training or other"): one praying
 *  with no anger of any kind left starts afresh (KeeperFX's own start: its jobs, its lair, food, training, and its
 *  keeper's training drops, kai_train_one); praying never ends by itself in KeeperFX. One that something keeps annoying
 *  (no lair, hunger) goes once it is no longer angry and has prayed KAI_PRAY_MAX turns, so none prays for ever. */
#define KAI_PRAY_MAX (20 * 60 * 3)
#define KAI_PRAYERS 48
/* (its own count of each one's prayer: KeeperFX's turns_at_job starts again every 170 turns, process_temple_visuals) */
static ThingIndex kai_pray_who[PLAYERS_MAX][KAI_PRAYERS];
static GameTurn kai_pray_since[PLAYERS_MAX][KAI_PRAYERS];
static uint8_t kai_pray_n[PLAYERS_MAX];
static void kai_temple_release(PlayerNumber p)
{
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (dungeon_invalid(dungeon))
        return;
    const GameTurn now = game.play_gameturn;
    ThingIndex who[KAI_PRAYERS];
    GameTurn since[KAI_PRAYERS];
    int n = 0;
    long guard = 0;
    for (ThingIndex i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        struct Thing *t = thing_get(i);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if ((t->active_state != CrSt_PrayingInTemple) || thing_is_picked_up(t))
            continue;
        GameTurn from = now;
        for (int k = 0; k < (int)kai_pray_n[p]; k++)
            if (kai_pray_who[p][k] == t->index)
                from = kai_pray_since[p][k];
        TbBool happy = true;
        for (int a = AngR_NotPaid; (a < AngR_ListEnd) && happy; a++)
            happy = (cctrl->annoyance_level[a] <= 0);
        const TbBool enough = !anger_is_creature_angry(t) && (now >= from) && ((GameTurnDelta)(now - from) >= KAI_PRAY_MAX);
        if (!happy && !enough)
        {
            if (n < KAI_PRAYERS)
            {
                who[n] = t->index;
                since[n++] = from;
            }
            continue;
        }
        set_start_state(t);
        /* (said for the ones it carried there; a creature with nothing to do goes to pray by itself now and then,
           KeeperFX's 1% when it finds no job, and is let go again each time) */
        TbBool carried = false;
        for (int k = 0; (k < 4) && !carried; k++)
            carried = (kai_mood_who[p][k] == t->index);
        if (carried || kai_logging())
            SYNCLOG("Keeper AI: player %d's %s index %d leaves the Temple: %s", (int)p, thing_model_name(t), (int)t->index,
                happy ? "happy again" : "no longer angry, after 3 minutes of prayer");
    }
    memcpy(kai_pray_who[p], who, sizeof(who[0]) * n);
    memcpy(kai_pray_since[p], since, sizeof(since[0]) * n);
    kai_pray_n[p] = (uint8_t)n;
}

static void kai_eco_mood(PlayerNumber p, struct Computer2 *comp)
{
    const struct KaiState *ks = &kai[p];
    struct Dungeon *dungeon = comp->dungeon;
    const RoomKind temple = kai_room_kind(KaiR_Temple);
    if ((temple <= 0) || (dungeon->room_list_start[temple] <= 0) || (ks->stance == KaiS_Defend) || (ks->stance == KaiS_Turtle) ||
        is_task_in_progress_using_hand(comp))
        return;
    /* a Temple with room to pray in (the user's play 2026-12-09: its carries went to the Temple's middle, the sacrifice
       spot, and failed: "Could not dump") */
    const struct Room *room = find_room_of_role_with_spare_capacity(p, RoRoF_CrHappyPray, 1);
    if (room_is_invalid(room))
        return;
    long guard = 0;
    for (ThingIndex i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        const struct Thing *t = thing_get(i);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if (!anger_is_creature_angry(t) || (cctrl->combat_flags != 0) || thing_is_picked_up(t) ||
            !can_thing_be_picked_up_by_player(t, p))
            continue;
        const CrtrStateId st = get_creature_state_besides_interruptions(t);
        if ((st == CrSt_AtTemple) || (st == CrSt_PrayingInTemple))
            continue;
        TbBool recent = false;
        for (int k = 0; (k < 4) && !recent; k++)
            recent = (kai_mood_who[p][k] == t->index) && ((GameTurnDelta)(game.play_gameturn - kai_mood_when[p][k]) < KAI_MOOD_AGAIN) &&
                (game.play_gameturn >= kai_mood_when[p][k]);
        if (recent)
            continue;
        struct Coord3d pos;
        if (!get_drop_position_for_creature_job_in_room(&pos, room, Job_TEMPLE_PRAY, (struct Thing *)t))
            return; /* (no spot on its border now: later) */
        if (create_task_move_creature_to_pos(comp, t, pos, CrSt_AtTemple))
        {
            int slot = 0;
            for (int k = 1; k < 4; k++)
                if (kai_mood_when[p][k] < kai_mood_when[p][slot])
                    slot = k;
            kai_mood_who[p][slot] = t->index;
            kai_mood_when[p][slot] = game.play_gameturn;
            SYNCLOG("Keeper AI: player %d carries its angry %s index %d to its Temple", (int)p, thing_model_name(t), (int)t->index);
            return;
        }
    }
}

/** Its treasury, its Imps and its creatures' needs, each thought (before its stance). act false: looked at and logged only
 *  (KFX_KAI_ECOTEST with KFX_KAI_ECO=0, the comparison run). */
static void kai_eco_think(PlayerNumber p, struct Computer2 *comp, const struct Coord3d *heart, TbBool act)
{
    struct KaiEco *e = &kai_eco[p];
    struct Dungeon *dungeon = comp->dungeon;
    const TbBool first = (e->looked == 0);
    e->looked = game.play_gameturn;
    e->cap = world_mode_active() ? world_pentagram_imp_cap(p, world_imp_cap_base(p)) : WORLD_MAX_IMPS;
    e->imps = (int)dungeon->num_active_diggers;
    e->imp_price = is_power_available(p, PwrK_MKDIGGER) ? compute_power_price(p, PwrK_MKDIGGER, 0) : 0;
    /* its Imps at their cap, as many as it can pay for (its first priority: before wages, rooms or training) */
    const TbBool crowns = world_crown_colour(p) != 0;
    const TbBool heart_fight = !crowns && kai_eco_foe_near(p, heart->x.stl.num, heart->y.stl.num, KAI_FOE_R);
    if (act && heart_fight && (e->imps < e->cap) && kai_eco_logging())
        SYNCLOG("Keeper AI: player %d makes no Imp: a foe's fighter by its heart (%d of %d Imps)", (int)p, e->imps, e->cap);
    for (int k = 0; act && !heart_fight && (k < (crowns ? e->cap : 3)) && (e->imps < e->cap) && (e->imp_price > 0) && (dungeon->total_money_owned >= e->imp_price); k++)
    {
        const long price = e->imp_price;
        if (!xy_walkable(heart->x.stl.num, heart->y.stl.num, p) ||
            (try_game_action(comp, p, GA_UseMkDigger, 0, heart->x.stl.num, heart->y.stl.num, 1, 1) <= Lb_OK))
            break;
        e->made++;
        e->imp_gold += price;
        e->imps = (int)dungeon->num_active_diggers;
        e->imp_price = compute_power_price(p, PwrK_MKDIGGER, 0);
        if (kai_eco_logging())
            SYNCLOG("Keeper AI: player %d makes an Imp for %ld gold: %d of %d (%d made, %d lost)", (int)p, price, e->imps, e->cap,
                e->made, e->lost);
    }
    /* its creatures: wages and needs */
    e->wages = 0;
    e->own = e->trainees = e->hungry = e->angry = e->unpaid = e->no_lair = e->sleeping = e->eating = e->praying = 0;
    long guard = 0;
    for (ThingIndex i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        const struct Thing *t = thing_get(i);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        const struct CreatureModelConfig *crconf = creature_stats_get_from_thing(t);
        if ((crconf == NULL) || ((crconf->model_flags & CMF_IsSpectator) != 0))
            continue;
        e->own++;
        if (crconf->pay > 0)
            e->wages += calculate_correct_creature_pay(t);
        e->trainees += creature_is_training(t) ? 1 : 0;
        e->hungry += hunger_is_creature_hungry(t) ? 1 : 0;
        e->angry += anger_is_creature_angry(t) ? 1 : 0;
        e->unpaid += (cctrl->paydays_owed > 0) ? 1 : 0;
        e->no_lair += ((crconf->lair_size > 0) && (cctrl->lair_room_id == 0)) ? 1 : 0;
        e->sleeping += creature_is_sleeping(t) ? 1 : 0;
        const CrtrStateId st = get_creature_state_besides_interruptions(t);
        e->eating += ((st == CrSt_CreatureEat) || (st == CrSt_CreatureEatingAtGarden) || (st == CrSt_CreatureToGarden) ||
            (st == CrSt_CreatureArrivedAtGarden)) ? 1 : 0;
        e->praying += ((st == CrSt_AtTemple) || (st == CrSt_PrayingInTemple)) ? 1 : 0;
    }
    e->gold = dungeon->total_money_owned;
    e->reserve = max((long)KAI_RESERVE_MIN, e->wages + e->imp_price);
    const TbBool starved = (e->imps < e->cap) && (e->imp_price > 0) && (e->gold < e->imp_price);
    e->starved_n = starved ? e->starved_n + 1 : 0;
    if (!starved)
        e->sell_note = false;
    e->healthy = (e->imps >= e->cap) && (e->gold >= 2 * e->reserve);
    /* (no Training Room lock, no rooms sold for Imps and no gold-first digging since 2026-12-02: the user wants the
       campaign's building back; its Training Room stays open) */
    const RoomKind train = kai_room_kind(KaiR_Training);
    const TbBool has_train = (train > 0) && (dungeon->room_list_start[train] > 0);
    /* attacks wait for its treasury */
    e->attack_ok = (e->imps >= e->cap - 1) && (e->gold >= e->reserve * 3 / 2);
    if (act)
    {
        kai_temple_release(p);
        kai_eco_mood(p, comp);
        kai_eco_untag(p);
        kai_eco_clean(p, heart);
    }
    /* paydays (for the log) */
    if (game.pay_day_progress[p] < e->pay_progress)
        e->paydays++;
    e->pay_progress = game.pay_day_progress[p];
    if (kai_eco_logging() && (first || ((GameTurnDelta)(game.play_gameturn - e->logged) >= KAI_ECO_LOG_GAP)))
    {
        e->logged = game.play_gameturn;
        char rooms[160] = "";
        for (int r = 0; r < KaiR_COUNT; r++)
        {
            const long n = (kai_room_kind(r) > 0) ? get_room_slabs_count(p, kai_room_kind(r)) : 0;
            if (n > 0)
                snprintf(rooms + strlen(rooms), sizeof(rooms) - strlen(rooms), " %.4s %ld", kai_room_names[r], n);
        }
        SYNCLOG("Keeper AI eco: player %d turn %ld: Imps %d of %d (made %d for %ld gold, lost %d, carried home %d), gold %ld, "
            "wages %ld, reserve %ld, Training Room %s%s (%d training), attacks %s; creatures %d: hungry %d, eating %d, asleep %d, "
            "no lair %d, angry %d, praying %d, unpaid %d; paydays %d; rooms sold %d (%ld gold), marks %ld of %d (taken back %d), Imp jobs refused "
            "%ld/%ld (foe/ground); slabs:%s", (int)p,
            (long)game.play_gameturn, e->imps, e->cap, e->made, e->imp_gold, e->lost, e->rescued, e->gold, e->wages, e->reserve,
            !has_train ? "none" : e->closed ? "closed" : "open", e->locked ? ", locked" : "", e->trainees,
            e->attack_ok ? "allowed" : "held", e->own, e->hungry, e->eating, e->sleeping, e->no_lair, e->angry, e->praying, e->unpaid,
            e->paydays, e->sold_n, e->sold_gold, kai_marks_count(p), (int)MAPTASKS_COUNT, e->untagged, e->refused_foe, e->refused_ground,
            rooms);
    }
}

/******************************************************************************/
/* Thinking */

static void kai_set_stance(struct KaiState *ks, int stance, int target, const struct KaiView *v, PlayerNumber p)
{
    if ((ks->stance == stance) && (ks->target == target))
        return;
    char who[24] = "";
    if (target >= 0)
        snprintf(who, sizeof(who), " player %d", target);
    SYNCLOG("Keeper AI: player %d (%s) %s -> %s%s (army %.0f, %d creatures, %d wounded)", (int)p,
        kai_traits[ks->personality].name, kai_stance_names[ks->stance], kai_stance_names[stance], who, v->army.power, v->own,
        v->wounded);
    ks->stance = (uint8_t)stance;
    ks->target = (int8_t)target;
    ks->since = game.play_gameturn;
    if (stance == KaiS_Assault)
        ks->assault_power = (float)v->army.power;
}

static void kai_init(PlayerNumber p, uint32_t id_hash)
{
    struct KaiState *ks = &kai[p];
    if (ks->used)
        return;
    memset(ks, 0, sizeof(*ks));
    ks->used = 1;
    ks->target = -1;
    ks->personality = (uint8_t)kai_personality_of(id_hash);
    if (dm_is_match(dm_live_profile()))
    {
        const int style = (dm_live_profile() - DmDuelTag) % DmProfiles;
        if (style == DmS_Aggressive) ks->personality = KaiP_Warlord;
        if (style == DmS_Defensive) ks->personality = KaiP_Turtle;
    }
    memset(kai_set_side[p], 0, sizeof(kai_set_side[p]));
    SYNCLOG("Keeper AI: player %d is %s", (int)p, kai_traits[ks->personality].name);
}

static void kai_think_stance(PlayerNumber p, struct Computer2 *comp, struct KaiState *ks, const struct Coord3d *heartp,
    struct KaiView *vp);
static void kai_rival_rooms(struct Computer2 *comp, PlayerNumber p);

static void kai_pent_spend(PlayerNumber p, uint32_t id_hash);
static void kai_assist_books(PlayerNumber p);
static void kai_assist_gold(PlayerNumber p, const struct Coord3d *heart, const struct Dungeon *dungeon);
static void kai_prospect(PlayerNumber p, const struct Coord3d *heart, const struct Dungeon *dungeon);
static void kai_library(struct Computer2 *comp, PlayerNumber p);
static void kai_world_explore(PlayerNumber p, struct Computer2 *comp, const struct KaiState *ks, const struct Coord3d *heart);
static void kai_wx_why(PlayerNumber p, const char *why);
static PlayerNumber kai_nearest_human(PlayerNumber p);

/** Test hook KFX_KAI_REPORT=<seconds> (debug: what an enemy keeper's creatures do, its Training Rooms and Libraries):
    one log line per keeper each <seconds> of game time. */
/** Debug: the computer room tasks log their steps in a world while KFX_KAI_REPORT is set. */
TbBool world_keeper_ai_trace(void)
{
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_KAI_REPORT") != NULL) ? 1 : 0;
    return (on > 0) && world_mode_active();
}

static void kai_report(PlayerNumber p, struct Computer2 *comp, const struct KaiView *v)
{
    static int every = -1;
    static GameTurn last[PLAYERS_MAX];
    if (every < 0)
    {
        const char *e = getenv("KFX_KAI_REPORT");
        every = (e != NULL) ? max(1, atoi(e)) * 20 : 0;
    }
    static TbBool lv_done[PLAYERS_MAX];
    if (!lv_done[p])
    {
        /* KFX_KAI_LEVELTIME=<seconds>: once, that much Library work on what it levels (its Training Room's levels) */
        lv_done[p] = true;
        const char *lt = getenv("KFX_KAI_LEVELTIME");
        if ((lt != NULL) && (atol(lt) > 0))
        {
            world_level_test_time(p, atol(lt));
            SYNCLOG("Keeper AI report: player %d gets %ld s of Library work: level cap %d", (int)p, atol(lt),
                world_creature_level_cap(p));
        }
    }
    static TbBool bt_done[PLAYERS_MAX];
    if (!bt_done[p] && (game.play_gameturn > 200))
    {
        /* KFX_KAI_BUILDTEST=<room>: once, another 5x5 room of that kind */
        const char *bt = getenv("KFX_KAI_BUILDTEST");
        if (bt != NULL)
        {
            bt_done[p] = true;
            const RoomKind k = (RoomKind)get_id(room_desc, bt);
            if (k > 0)
                kai_build_more(comp, p, k, 1, bt, "the build test");
        }
    }
    if ((every == 0) || ((last[p] != 0) && ((GameTurnDelta)(game.play_gameturn - last[p]) < every)))
        return;
    last[p] = max((GameTurn)game.play_gameturn, (GameTurn)1);
    struct Dungeon *dungeon = comp->dungeon;
    const RoomKind train = (RoomKind)get_id(room_desc, "TRAINING");
    const RoomKind lib = kai_room_kind(KaiR_Library);
    int32_t tt = 0, tu = 0, lt = 0, lu = 0;
    if (train > 0)
        get_room_kind_total_and_used_capacity(dungeon, train, &tt, &tu);
    if (lib > 0)
        get_room_kind_total_and_used_capacity(dungeon, lib, &lt, &lu);
    int nt = 0, nl = 0;
    for (RoomIndex r = (train > 0) ? dungeon->room_list_start[train] : 0; r > 0; r = room_get(r)->next_of_owner)
        nt++;
    for (RoomIndex r = (lib > 0) ? dungeon->room_list_start[lib] : 0; r > 0; r = room_get(r)->next_of_owner)
        nl++;
    const int cap = world_creature_level_cap(p);
    int lv[CREATURE_MAX_LEVEL_LIMIT + 1] = {0}, n = 0, at_cap = 0, trainable = 0, research = 0;
    long st_n[CrSt_ListEnd] = {0};
    long guard = 0;
    for (ThingIndex i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        struct Thing *t = thing_get(i);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if (thing_is_creature_digger(t))
            continue;
        n++;
        lv[min((int)cctrl->exp_level + 1, CREATURE_MAX_LEVEL_LIMIT)]++;
        if (cctrl->exp_level + 1 >= cap)
            at_cap++;
        if (creature_can_be_trained(t))
            trainable++;
        if (creature_can_do_job_for_player(t, p, Job_RESEARCH, JobChk_None))
            research++;
        const CrtrStateId st = get_creature_state_besides_interruptions(t);
        if ((long)st < (long)CrSt_ListEnd)
            st_n[st]++;
    }
    char lvs[160] = "", sts[600] = "";
    for (int k = 1; k <= CREATURE_MAX_LEVEL_LIMIT; k++)
        if (lv[k] > 0)
            snprintf(lvs + strlen(lvs), sizeof(lvs) - strlen(lvs), " L%d:%d", k, lv[k]);
    for (int k = 0; k < CrSt_ListEnd; k++)
        if (st_n[k] > 0)
            snprintf(sts + strlen(sts), sizeof(sts) - strlen(sts), " %s:%ld", creature_state_code_name(k), st_n[k]);
    SYNCLOG("Keeper AI report: player %d: gold %ld (reserve %ld), level cap %d, Library levels entry %d, %d Training "
        "Rooms %d/%d used, %d Libraries %d/%d used, creatures %d (at the cap %d, trainable %d, can research %d), levels%s, "
        "a foe near home %s, stance %d, waits %d/%d (%d), doing%s", (int)p, (long)dungeon->total_money_owned, (long)kai_eco[p].reserve, cap, world_level_focus(p), nt,
        (int)tu, (int)tt, nl, (int)lu, (int)lt, n, at_cap, trainable, research, lvs, (v->home_d2 == LONG_MAX) ? "no" : "yes",
        (int)kai[p].stance, kai_waits[p][0], kai_waits[p][1], kai_waits[p][2], sts);
}

static void kai_think(PlayerNumber p, const struct WorldKeeperInfo *wi)
{
    if (world_crown_colour(p) && !world_crown_awake(p)) return;
    kai_init(p, wi->id_hash);
    kai_pent_spend(p, wi->id_hash); /* its free Ability Points (the Pentagram, 2026-12-01) */
    struct KaiState *ks = &kai[p];
    struct Computer2 *comp = get_computer_player(p);
    struct Thing *heartng = find_players_dungeon_heart(p);
    if (computer_player_invalid(comp) || dungeon_invalid(comp->dungeon) || !thing_exists(heartng))
        return;
    const struct Coord3d heart = heartng->mappos;
    static struct KaiView v;
    kai_look(p, &heart, &v);
    kai_report(p, comp, &v); /* (debug: KFX_KAI_REPORT) */
    if (kai_eco_keeper(p))
    {
        /* the economy and its Imps first (2026-11-30) */
        kai_eco_scan_foes(p, &heart);
        kai_eco_think(p, comp, &heart, true);
        kai_eco_rescue(p, comp, &heart);
        if (v.home_d2 == LONG_MAX)
            kai_train_one(comp, p); /* (training at all times it can: the user, 2026-12-02) */
    } else if (kai_ecotest_on())
        kai_eco_think(p, comp, &heart, false); /* (the comparison run: its economy logged, nothing done) */
    const TbBool crowns = world_crown_colour(p) != 0;
    if (crowns)
    {
        struct Coord3d rally;
        const TbBool fight = world_crown_work(p, &rally);
        if (v.home_d2 != LONG_MAX)
            kai_defend(comp, ks, &v, p);
        else if (!fight)
            kai_bring_home(comp, &v, &heart);
        else if (!is_task_in_progress(comp, CTT_MagicCallToArms))
        {
            const int count = kai_free_fighters(&v, 60);
            if (count > 0)
                create_task_magic_battle_call_to_arms(comp, &rally, KAI_CTA_TURNS, count);
        }
    }
    else
        kai_think_stance(p, comp, ks, &heart, &v);
    /* its captives: each one's fate by what it is worth now (the user, 2026-12-01), Heal from gold above its reserve */
    {
        const TbBool threatened = (v.home_d2 != LONG_MAX) || (ks->stance == KaiS_Retreat) || (ks->stance == KaiS_Defend) ||
            (ks->stance == KaiS_Turtle) || (ks->stance == KaiS_War);
        const long keep = kai_eco_keeper(p) ? kai_eco[p].reserve : 3000;
        world_captives_think(comp, p, threatened, true, (long)comp->dungeon->total_money_owned - keep);
    }
    if (crowns)
        return; /* fixed forts: no prospecting, tunnelling or expansion */
    /* building: KeeperFX's own room processes as its computer model has them, the campaign's building (the user,
       2026-12-02: "Revert every dungeon building behavior for the Enemy Keepers"); a rival pair's keeper builds its
       endgame-size rooms through them and keeps its digging off its rival's side (the rival rules stay) */
    if (world_mode_active())
    {
        kai_stock_processes(comp, p);
        if (world_rivals_is_rival(p))
        {
            kai_build_plan(comp, p);
            kai_rival_rooms(comp, p);
            kai_keep_out(comp, p);
        }
        if (kai_eco_keeper(p))
        {
            kai_gem_seed(p, &heart, wi->id_hash); /* (a gem of its own near its Heart: the user, 2026-12-10) */
            kai_gem_treasury(comp, p, &heart); /* (a Treasury round gems it has seen: the user, 2026-12-02) */
            kai_gem_mining(p); /* (gems mined only while it needs the gold) */
        }
        if (kai_eco_keeper(p))
        {
            kai_assist_books(p); /* books its Hand can reach are read (the user, 2026-12-02: "they're game to unlock more") */
            kai_library(comp, p); /* (another Library when its research waits for room for a book: 2026-12-10) */
        }
        /* the endless world (the user, 2026-12-02: "explore endlessly, dig gold endlessly ... find outposts, fortresses to
           fight Heroes ... and capture portals"): gold it has seen and tunnels outwards, with its Imps' spare work, while
           nothing threatens its home (a rival pair's keeper explores by its own rules, kai_think_rival) */
        if (kai_eco_keeper(p) && !world_rivals_is_rival(p))
        {
            const TbBool clear = (v.home_d2 == LONG_MAX);
            const TbBool calm = clear &&
                ((ks->stance == KaiS_Calm) || (ks->stance == KaiS_Probe) || (ks->stance == KaiS_Bully));
            /* (a force on the march near it, none at home: its Imps dig gold still; the user's play 2026-12-09: turtling,
               it dug none and went broke) */
            const TbBool turtle = clear && (ks->stance == KaiS_Turtle);
            if (calm || turtle)
            {
                kai_assist_gold(p, &heart, comp->dungeon);
                kai_prospect(p, &heart, comp->dungeon);
            }
            if (calm || (turtle && kai_prospect_dry[p]))
                kai_world_explore(p, comp, ks, &heart);
            else
                kai_wx_why(p, !clear ? "a foe near its home" : "its stance");
        }
    }
}

/******************************************************************************/
/* A rival pair's keeper (world_rivals.c): its war with its rival, and the humans who come into its territory */
#define KAI_WAR_WAVE (20 * 40)   /* turns between two waves onto the battlefield (by its liking for probing) */
#define KAI_WAR_WAY (20 * 45)    /* turns between two marks of its Imps' way across */
#define KAI_HELP_GAP (20 * 15)   /* in a truce: turns between two parties sent to help its rival */
#define KAI_RIVAL_SIGHT 40       /* slabs from its heart: a human's creature it sees (and goes for) on a safe day's rest */
static GameTurn kai_war_wave[PLAYERS_MAX], kai_war_way[PLAYERS_MAX], kai_war_help[PLAYERS_MAX]; /* (not saved: timers) */
#define KAI_WAR_EXPLORE (20 * 30) /* turns between two marks of its exploring tunnel (its Imps' work between battles) */
#define KAI_WAR_EXPLORE_R 150     /* slabs: the world's structures it digs out to */
static GameTurn kai_war_explore[PLAYERS_MAX];
#define KAI_ROOM_GAP (20 * 20)    /* turns between two looks at its rooms' sizes */
static GameTurn kai_room_look[PLAYERS_MAX];
static long kai_room_gold[PLAYERS_MAX]; /* the gold the endgame room it wants still costs (world_rivals.c tops it up) */
#define KAI_ROOM_RETRY (20 * 180) /* turns before it looks again for a place for a kind that found none */
static GameTurn kai_room_fail[PLAYERS_MAX][KaiR_COUNT];

long count_no_room_build_tasks(const struct Computer2 *comp);

/** A place further out than KeeperFX's own search (that looks at most about 11 slabs from its rooms): a corridor of
 *  12 to 22 slabs from any of its rooms to a w x w room. */
static struct ComputerTask *kai_rival_room_far(struct Computer2 *comp, RoomKind rkind, int w)
{
    struct Dungeon *dungeon = comp->dungeon;
    for (long dist = 12; dist <= 22; dist += 2)
        for (long perfect = 1; perfect >= 0; perfect--)
            for (RoomKind look = 1; look < game.conf.slab_conf.room_types_count; look++)
            {
                long ri = dungeon->room_list_start[look];
                for (int guard = 0; (ri != 0) && (guard < ROOMS_COUNT); guard++)
                {
                    const struct Room *room = room_get(ri);
                    if (room_is_invalid(room))
                        break;
                    ri = room->next_of_owner;
                    struct Coord3d pos;
                    pos.x.val = subtile_coord_center(room->central_stl_x);
                    pos.y.val = subtile_coord_center(room->central_stl_y);
                    pos.z.val = subtile_coord(1, 0);
                    struct ComputerTask *ctask = able_to_build_room(comp, &pos, rkind, w, w, dist, perfect);
                    if (!computer_task_invalid(ctask))
                        return ctask;
                }
            }
    return INVALID_COMPUTER_TASK;
}

/** A rival pair's keeper's rooms (see kai_endgame_side): of every kind it has whose rooms together are smaller than
 *  one endgame room, it builds another at the endgame's size, one at a time, the Training Room first. Through KeeperFX's
 *  own room building (a site its Imps dig out beside its rooms; world_rivals_site_ok keeps it off the rival's side). */
static void kai_rival_rooms(struct Computer2 *comp, PlayerNumber p)
{
    static const int order[] = {KaiR_Training, KaiR_Lair, KaiR_Hatchery, KaiR_Treasury, KaiR_Library, KaiR_Workshop,
        KaiR_Barracks, KaiR_Temple, KaiR_Prison, KaiR_Torture, KaiR_Graveyard};
    const GameTurn now = game.play_gameturn;
    if ((kai_room_look[p] != 0) && ((GameTurnDelta)(now - kai_room_look[p]) >= 0) &&
        ((GameTurnDelta)(now - kai_room_look[p]) < KAI_ROOM_GAP))
        return;
    kai_room_look[p] = now;
    struct Dungeon *dungeon = comp->dungeon;
    if (count_no_room_build_tasks(comp) > 0)
        return; /* (one at a time: the gold it wants stays as it was) */
    kai_room_gold[p] = 0;
    for (int k = 0; k < (int)(sizeof(order) / sizeof(order[0])); k++)
    {
        const int r = order[k];
        const RoomKind rkind = kai_room_kind(r);
        if (kai_logging() && (rkind > 0))
            SYNCLOG("Keeper AI: rival player %d's %s: has %d, buildable %d, %ld slabs", (int)p, kai_room_names[r],
                (int)dungeon_has_room(dungeon, rkind), (int)is_room_available(p, rkind), get_room_slabs_count(p, rkind));
        if ((rkind <= 0) || !dungeon_has_room(dungeon, rkind) || !is_room_available(p, rkind))
            continue;
        const int side = kai_endgame_side[r];
        const long have = get_room_slabs_count(p, rkind);
        if (have >= side * side)
            continue;
        if ((kai_room_fail[p][r] != 0) && ((GameTurnDelta)(now - kai_room_fail[p][r]) >= 0) &&
            ((GameTurnDelta)(now - kai_room_fail[p][r]) < KAI_ROOM_RETRY))
            continue; /* (no place last time: later) */
        const struct RoomConfigStats *roomst = get_room_kind_stats(rkind);
        kai_room_gold[p] = (long)roomst->cost * side * side;
        /* (no place for the full size beside its rooms: further out, then one slab smaller each way, still a big room) */
        int got = side;
        struct ComputerTask *ctask = computer_setup_build_room(comp, rkind, side, side, -1);
        if (computer_task_invalid(ctask))
            ctask = kai_rival_room_far(comp, rkind, side);
        if (computer_task_invalid(ctask) && (side > 5))
        {
            got = side - 1;
            ctask = computer_setup_build_room(comp, rkind, got, got, -1);
            if (computer_task_invalid(ctask))
                ctask = kai_rival_room_far(comp, rkind, got);
        }
        if (computer_task_invalid(ctask))
        {
            kai_room_fail[p][r] = now;
            SYNCLOG("Keeper AI: rival player %d wants a %dx%d %s (its %s slabs: %ld), but finds no place", (int)p, side, side,
                kai_room_names[r], kai_room_names[r], have);
            continue; /* (the next kind) */
        }
        /* the task's process: the stock one of the kind (its completion wakes it), else none */
        int pi = COMPUTER_PROCESSES_COUNT;
        for (int i = 0; i < COMPUTER_PROCESSES_COUNT; i++)
        {
            const struct ComputerProcess *cproc = &comp->processes[i];
            if (flag_is_set(cproc->flags, ComProc_ListEnd))
                break;
            if ((computer_process_func_list[cproc->func_check] == computer_check_any_room) &&
                ((RoomKind)cproc->process_configuration_value_4 == rkind))
            {
                pi = i;
                break;
            }
        }
        ctask->cproc_idx = pi;
        SYNCLOG("Keeper AI: rival player %d builds another %s at the endgame's %dx%d%s (its %s slabs: %ld, gold %ld)", (int)p,
            kai_room_names[r], got, got, (got < side) ? " (no place for 7x7)" : "", kai_room_names[r], have,
            (long)dungeon->total_money_owned);
        return;
    }
}

/******************************************************************************/
/* A full Library (the user's play 2026-12-09: its 27-slab Library held 13 books, the Sight of Evil it researched waited
   for room for its book for ever, and the log said so every turn, 8,909 times): KeeperFX's research tells
   world_keeper_ai_research_waits; in a world the log line is said once in KAI_LIB_SAY_GAP turns, and an enemy keeper
   whose research waits builds another KAI_LIB_SIDE x KAI_LIB_SIDE Library through KeeperFX's own room building, once its
   gold above its reserve pays for it (one at a time, KAI_LIB_GAP turns apart). */
#define KAI_LIB_SAY_GAP (20 * 60 * 5)
#define KAI_LIB_GAP (20 * 60)
#define KAI_LIB_SIDE 5
static GameTurn kai_lib_wait[PLAYERS_MAX], kai_lib_said[PLAYERS_MAX];

TbBool world_keeper_ai_research_waits(PlayerNumber plyr_idx)
{
    if (!world_mode_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return true;
    const GameTurn now = max((GameTurn)game.play_gameturn, (GameTurn)1);
    kai_lib_wait[plyr_idx] = now;
    if ((kai_lib_said[plyr_idx] != 0) && (now >= kai_lib_said[plyr_idx]) && ((GameTurnDelta)(now - kai_lib_said[plyr_idx]) < KAI_LIB_SAY_GAP))
        return false;
    kai_lib_said[plyr_idx] = now;
    return true;
}

/* KeeperFX's dig to a portal (computer_finds_nearest_entrance2) plans from its rooms and from rooms it is building;
   from its rooms it takes only a portal of the owner it looks for that it has not found it can't reach (player_interested
   0x02, set when the way can't be worked out) or is not digging to already (0x01), from a room it is building any
   portal at all (the user's play 2026-12-09: a portal it could not reach was tried every ~150 turns, 43 times, "ComputerDig
   calls count (356) exceeds limit"; it can pick a portal of its own or the player's too). In a world the same test
   holds for both. */
TbBool world_keeper_ai_entrance_skip(PlayerNumber plyr_idx, const struct Room *entroom, PlayerNumber from_plyr_idx)
{
    if (!world_mode_active() || room_is_invalid(entroom) || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return false;
    return (entroom->owner != from_plyr_idx) || ((entroom->player_interested[plyr_idx] & 0x03) != 0);
}

static void kai_library(struct Computer2 *comp, PlayerNumber p)
{
    const GameTurn now = game.play_gameturn;
    if ((kai_lib_wait[p] == 0) || (now < kai_lib_wait[p]) || ((GameTurnDelta)(now - kai_lib_wait[p]) > 20 * 10))
        return; /* (its research waits for nothing) */
    kai_build_more(comp, p, kai_room_kind(KaiR_Library), 0, "Library", "its research waits for room for a book");
}

/** Another KAI_LIB_SIDE x KAI_LIB_SIDE room of a kind through KeeperFX's own room building, once its gold above its
 *  reserve pays for it (one at a time, KAI_LIB_GAP turns apart for each kind: slot 0 the Library, 1 the Training Room). */
static void kai_build_more(struct Computer2 *comp, PlayerNumber p, RoomKind kind, int slot, const char *what, const char *why)
{
    static GameTurn look[PLAYERS_MAX][2];
    const GameTurn now = game.play_gameturn;
    if ((slot < 0) || (slot > 1) || (p < 0) || (p >= PLAYERS_MAX))
        return;
    if ((look[p][slot] != 0) && (now >= look[p][slot]) && ((GameTurnDelta)(now - look[p][slot]) < KAI_LIB_GAP))
        return;
    look[p][slot] = max(now, (GameTurn)1);
    struct Dungeon *dungeon = comp->dungeon;
    if ((kind <= 0) || !is_room_available(p, kind))
        return;
    if (count_no_room_build_tasks(comp) > 0)
    {
        const char *bk = "?";
        int bt = -1;
        GameTurn bturn = 0;
        long guard = 0;
        for (long i = comp->task_idx; (i != 0) && (guard++ < COMPUTER_TASKS_COUNT);)
        {
            const struct ComputerTask *ctask = get_computer_task(i);
            if (computer_task_invalid(ctask))
                break;
            i = ctask->next_task;
            if (flag_is_set(ctask->flags, ComTsk_Unkn0001) && ((ctask->ttype == CTT_DigRoomPassage) ||
                (ctask->ttype == CTT_DigRoom) || (ctask->ttype == CTT_CheckRoomDug) || (ctask->ttype == CTT_PlaceRoom)))
            {
                bk = room_code_name(ctask->rkind);
                bt = ctask->ttype;
                bturn = ctask->created_turn;
                break;
            }
        }
        SYNCLOG("Keeper AI: player %d's %s: another %s waits for the room it is building (%s, task type %d, since turn %lu)",
            (int)p, why, what, bk, bt, (unsigned long)bturn);
        return;
    }
    const struct RoomConfigStats *roomst = get_room_kind_stats(kind);
    const long cost = (long)world_pentagram_room_cost(p, kind, roomst->cost) * KAI_LIB_SIDE * KAI_LIB_SIDE;
    if ((long)dungeon->total_money_owned < cost + kai_eco[p].reserve)
        return; /* (its gold first) */
    struct ComputerTask *ctask = computer_setup_build_room(comp, kind, KAI_LIB_SIDE, KAI_LIB_SIDE, -1);
    if (computer_task_invalid(ctask))
        ctask = kai_rival_room_far(comp, kind, KAI_LIB_SIDE);
    if (computer_task_invalid(ctask))
    {
        SYNCLOG("Keeper AI: player %d's %s, but it finds no place for another %s", (int)p, why, what);
        return;
    }
    /* the task's process: the stock one of the kind (its completion wakes it), else none */
    int pi = COMPUTER_PROCESSES_COUNT;
    for (int i = 0; i < COMPUTER_PROCESSES_COUNT; i++)
    {
        const struct ComputerProcess *cproc = &comp->processes[i];
        if (flag_is_set(cproc->flags, ComProc_ListEnd))
            break;
        if ((computer_process_func_list[cproc->func_check] == computer_check_any_room) &&
            ((RoomKind)cproc->process_configuration_value_4 == kind))
        {
            pi = i;
            break;
        }
    }
    ctask->cproc_idx = pi;
    SYNCLOG("Keeper AI: player %d builds another %dx%d %s: %s (gold %ld)", (int)p, KAI_LIB_SIDE, KAI_LIB_SIDE, what, why,
        (long)dungeon->total_money_owned);
}

long world_keeper_ai_room_gold(PlayerNumber plyr_idx)
{
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return 0;
    return kai_room_gold[plyr_idx];
}
static uint8_t kai_war_explore_dir[PLAYERS_MAX];
/* targets whose tunnel had nothing left to dig (reached, or no way on from its ground): the next is chosen instead (a
   play-test run: half the marks went to such a target, its Imps idle meanwhile) */
#define KAI_EXPLORE_DONE 24 /* (8 let a keeper with 9 unreachable targets cycle every think, play-test 2026-12-03) */
static int64_t kai_explore_done[PLAYERS_MAX][KAI_EXPLORE_DONE][2];
static uint8_t kai_explore_done_n[PLAYERS_MAX];

/** Exploring as a player does (the user, 2026-11-25: Imps "roaming around the battles. Give them something to do, even
 *  if their treasuries are full"; "They should explore outwards like Player to find procedurally generated
 *  structures"): the next stretch of a tunnel is marked for its Imps towards the nearest portal or reward cave of the
 *  world on its own side (away from its rival, and off other keepers' ground), else a hero fortress, else a way
 *  straight out from its rival in turn ahead, half left, half right. */
static void kai_rival_explore(PlayerNumber p, struct Computer2 *comp, const struct Coord3d *heart)
{
    struct WorldKeeperRival kr;
    struct WgWorld *gen = world_generator();
    if ((gen == NULL) || !world_keeper_rival(p, &kr))
        return;
    int64_t hwx, hwy;
    world_slab_to_world(subtile_slab(heart->x.stl.num), subtile_slab(heart->y.stl.num), &hwx, &hwy);
    double ux = (double)(hwx - kr.rival_heart_x), uy = (double)(hwy - kr.rival_heart_y);
    const double ul = sqrt(ux * ux + uy * uy);
    if (ul < 1.0)
        return;
    ux /= ul;
    uy /= ul;
    static struct WgStructRef refs[32];
    const int n = kai_structures_near(gen, hwx, hwy, KAI_WAR_EXPLORE_R,
        (1u << WgT_Portal) | (1u << WgT_Reward) | (1u << WgT_Fortress), refs, sizeof(refs) / sizeof(refs[0]));
    double best = 1e18;
    int64_t tx = 0, ty = 0;
    const char *what = NULL;
    for (int i = 0; i < n; i++)
    {
        const struct WgStructRef *r = &refs[i];
        const int64_t sx = (r->id.type == WgT_Portal) ? r->portal_x : (r->id.type == WgT_Fortress) ? r->gate_x : (r->bbox_x1 + r->bbox_x2) / 2;
        const int64_t sy = (r->id.type == WgT_Portal) ? r->portal_y : (r->id.type == WgT_Fortress) ? r->gate_y : (r->bbox_y1 + r->bbox_y2) / 2;
        const double dx = (double)(sx - hwx), dy = (double)(sy - hwy), d = sqrt(dx * dx + dy * dy);
        if ((d < 8.0) || (d > KAI_WAR_EXPLORE_R) || (dx * ux + dy * uy < -4.0))
            continue; /* (here already, too far, or towards its rival) */
        TbBool done = false;
        for (int k = 0; (k < KAI_EXPLORE_DONE) && !done; k++)
            done = (kai_explore_done[p][k][0] == sx) && (kai_explore_done[p][k][1] == sy);
        if (done)
            continue;
        MapSlabCoord ex, ey;
        if (world_engine_slab(sx, sy, &ex, &ey))
        {
            const struct SlabMap *slb = get_slabmap_block(ex, ey);
            if (slabmap_block_invalid(slb) || (slabmap_owner(slb) == p))
                continue; /* (reached: its own ground) */
            struct Coord3d c;
            c.x.val = subtile_coord_center(slab_subtile_center(ex));
            c.y.val = subtile_coord_center(slab_subtile_center(ey));
            c.z.val = 0;
            if ((r->id.type != WgT_Fortress) && !kai_may_claim(p, &c))
                continue; /* (another keeper's ground) */
        }
        const double score = d + ((r->id.type == WgT_Fortress) ? 60.0 : 0.0);
        if (score < best)
        {
            best = score;
            tx = sx;
            ty = sy;
            what = (r->id.type == WgT_Portal) ? "a portal" : (r->id.type == WgT_Fortress) ? "a hero fortress" : "a reward cave";
        }
    }
    if (what == NULL)
    {
        static const double turns[5] = {0.0, 0.785, -0.785, 1.571, -1.571};
        const double a = turns[kai_war_explore_dir[p]++ % 5];
        tx = hwx + (int64_t)lround(60.0 * (ux * cos(a) - uy * sin(a)));
        ty = hwy + (int64_t)lround(60.0 * (ux * sin(a) + uy * cos(a)));
        what = "the world away from its rival";
    }
    MapSlabCoord ex, ey;
    if (!world_engine_slab_unloaded(tx, ty, &ex, &ey))
        return;
    struct Coord3d to, edge;
    to.x.val = subtile_coord_center(slab_subtile_center(ex));
    to.y.val = subtile_coord_center(slab_subtile_center(ey));
    to.z.val = 0;
    if (!kai_edge_toward(p, heart, &to, &edge))
        return;
    const int marked = kai_mark_tunnel(p, &edge, &to);
    if ((marked > 0) && !is_task_in_progress(comp, CTT_SlapDiggers))
        create_task_slap_imps(comp, 1, false);
    if (marked == 0)
    {
        const int k = kai_explore_done_n[p]++ % KAI_EXPLORE_DONE;
        kai_explore_done[p][k][0] = tx;
        kai_explore_done[p][k][1] = ty;
        kai_war_explore[p] = game.play_gameturn - KAI_WAR_EXPLORE + 20 * 3; /* (the next target soon) */
    }
    SYNCLOG("Keeper AI: player %d explores towards %s at world slab (%ld,%ld): %d slabs marked for its Imps", (int)p, what,
        (long)tx, (long)ty, marked);
}

/** Exploring an endless world (the user, 2026-12-02: "Enemy Keepers to be aware that the map is endless and they can
 *  explore endlessly, dig gold endlessly. They should be able to find outposts, fortresses to fight Heroes ... and capture
 *  portals"): as a rival pair's keeper does (kai_rival_explore), the next stretch of a tunnel is marked for its Imps
 *  towards the best point of the world round it: a portal nobody holds (its Imps claim it when the tunnel gets there), a
 *  reward cave, a hero outpost's entrance, a fortress's gate (the outposts and fortresses are raided once it is strong
 *  enough: kai_nurture); with none left, a way straight out, a little further each time one is reached, so it goes on
 *  for ever. Only with its Imps' spare work (rooms first: KeeperFX's building is untouched), more often the more it
 *  likes exploring, and never towards a human keeper within 300 slabs (keepers and players stay apart). */
#define KAI_WX_GAP (20 * 20)
static uint8_t kai_wx_zero[PLAYERS_MAX]; /* tries in a row that marked nothing */
static GameTurn kai_wx_turn[PLAYERS_MAX];
static uint8_t kai_wx_ring[PLAYERS_MAX]; /* ways out reached: each puts the next 5 slabs further and the look 5 wider */
static uint8_t kai_wx_dir[PLAYERS_MAX];

/** Why it explores nothing now: a line every 2.5 minutes at most (play-test 2026-12-02: 6 marks in 210,000 turns). */
static void kai_wx_why(PlayerNumber p, const char *why)
{
    static GameTurn said[PLAYERS_MAX];
    if ((p < 0) || (p >= PLAYERS_MAX) || ((said[p] != 0) && (game.play_gameturn >= said[p]) &&
        ((GameTurnDelta)(game.play_gameturn - said[p]) < 20 * 150)))
        return;
    said[p] = game.play_gameturn;
    SYNCLOG("Keeper AI: player %d explores nothing now: %s", (int)p, why);
}

static void kai_world_explore(PlayerNumber p, struct Computer2 *comp, const struct KaiState *ks, const struct Coord3d *heart)
{
    const struct KaiTraits *tr = &kai_traits[ks->personality];
    const GameTurn now = game.play_gameturn;
    static int off = -1;
    if (off < 0)
        off = (getenv("KFX_KAI_NOEXPLORE") != NULL) ? 1 : 0; /* (test switch: the comparison run without it) */
    if (off)
        return;
    const long gap = (long)KAI_WX_GAP * 100L / max(tr->explore, 40);
    if ((kai_wx_turn[p] != 0) && (now >= kai_wx_turn[p]) && ((GameTurnDelta)(now - kai_wx_turn[p]) < gap))
        return;
    const struct Dungeon *dungeon = comp->dungeon;
    /* With gold enough, its gold marks are no work that holds it back (KeeperFX's own dig-to-gold piled 240+ of them and
       it explored twice in 40,000 turns, 2026-12-03): only marked earth counts then. */
    long earth = 0;
    for (long k = 0; k < min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT); k++)
        if (dungeon->task_list[k].kind == SDDigTask_DigEarth)
            earth++;
    const TbBool ample = kai_gold_ample(p);
    const TbBool busy = ample ? (earth > 2L * (long)dungeon->num_active_diggers) :
        (dungeon->digger_stack_length > (uint32_t)(4 + (int)dungeon->num_active_diggers));
    /* (no gold within reach its Imps may dig, kai_prospect: the world beyond is where gold is, below its reserve too: the
       user's play 2026-12-09, it waited for gold to explore and for exploring to get gold) */
    if (busy || (!kai_prospect_dry[p] && (dungeon->total_money_owned < max(3000L, kai_eco[p].reserve))))
    {
        char why[128];
        snprintf(why, sizeof(why), "Imps' work %u (%ld earth) for %d Imps, gold %ld (keeps %ld)", (unsigned)dungeon->digger_stack_length,
            earth, (int)dungeon->num_active_diggers, (long)dungeon->total_money_owned, max(3000L, kai_eco[p].reserve));
        kai_wx_why(p, why);
        return; /* (its Imps have work enough, or gold comes first: its rooms and treasury before the world; a run with
                   more marks built 13% fewer room slabs) */
    }
    kai_wx_turn[p] = now;
    struct WgWorld *gen = world_generator();
    if (gen == NULL)
        return;
    int64_t hwx, hwy;
    world_slab_to_world(subtile_slab(heart->x.stl.num), subtile_slab(heart->y.stl.num), &hwx, &hwy);
    const struct DmArena *arena = dm_current_arena();
    /* away from the nearest human keeper while one is within 300 slabs */
    double ux = 0.0, uy = 0.0;
    TbBool away = false;
    const PlayerNumber h = kai_nearest_human(p);
    const struct Thing *hh = (h >= 0) ? world_keeper_ai_known_heart(p, h) : NULL;
    if (thing_exists(hh))
    {
        int64_t hx, hy;
        world_slab_to_world(subtile_slab(hh->mappos.x.stl.num), subtile_slab(hh->mappos.y.stl.num), &hx, &hy);
        const double dx = (double)(hwx - hx), dy = (double)(hwy - hy), d = sqrt(dx * dx + dy * dy);
        if ((d >= 1.0) && (d < 300.0))
        {
            ux = dx / d;
            uy = dy / d;
            away = true;
        }
    }
    const int R = KAI_WX_R + 5 * (int)kai_wx_ring[p];
    static struct WgStructRef refs[48];
    const int n = kai_structures_near(gen, hwx, hwy, R,
        (1u << WgT_Portal) | (1u << WgT_Reward) | (1u << WgT_Fortress), refs, sizeof(refs) / sizeof(refs[0]));
    double best = 1e18;
    int64_t tx = 0, ty = 0;
    const char *what = NULL;
    for (int i = 0; i <= n; i++)
    {
        int64_t sx, sy;
        double extra;
        int kind;
        if (i < n)
        {
            const struct WgStructRef *r = &refs[i];
            kind = r->id.type;
            sx = (kind == WgT_Portal) ? r->portal_x : (kind == WgT_Fortress) ? r->gate_x : (r->bbox_x1 + r->bbox_x2) / 2;
            sy = (kind == WgT_Portal) ? r->portal_y : (kind == WgT_Fortress) ? r->gate_y : (r->bbox_y1 + r->bbox_y2) / 2;
            extra = (kind == WgT_Portal) ? -20.0 : (kind == WgT_Fortress) ? 60.0 : 0.0;
        } else
        {
            if (arena) break; /* No Endless outposts on the frozen board. */
            /* the hero outpost nearest it (outposts are decided by regions, not the generator's list) */
            int64_t x0, y0, hxw, hyw, gx, gy;
            int odx, ody;
            if (!world_outpost_nearest(hwx, hwy, &x0, &y0, &sx, &sy, &odx, &ody, &hxw, &hyw, &gx, &gy))
                break;
            kind = -1;
            extra = 40.0;
        }
        const double dx = (double)(sx - hwx), dy = (double)(sy - hwy), d = sqrt(dx * dx + dy * dy);
        if ((d < 8.0) || (d > R) || (away && (dx * ux + dy * uy < -4.0)))
            continue; /* (here already, too far, or towards a human keeper) */
        TbBool done = false;
        for (int k = 0; (k < KAI_EXPLORE_DONE) && !done; k++)
            done = (kai_explore_done[p][k][0] == sx) && (kai_explore_done[p][k][1] == sy);
        if (done)
            continue;
        MapSlabCoord ex, ey;
        if (world_engine_slab(sx, sy, &ex, &ey))
        {
            const struct SlabMap *slb = get_slabmap_block(ex, ey);
            if (slabmap_block_invalid(slb) || (slabmap_owner(slb) == p))
                continue; /* (reached: its own ground, a portal taken) */
            struct Coord3d c;
            c.x.val = subtile_coord_center(slab_subtile_center(ex));
            c.y.val = subtile_coord_center(slab_subtile_center(ey));
            c.z.val = 0;
            if ((kind != WgT_Fortress) && (kind != -1) && !kai_may_claim(p, &c))
                continue; /* (another keeper's ground) */
        }
        if (d + extra < best)
        {
            best = d + extra;
            tx = sx;
            ty = sy;
            what = (kind == WgT_Portal) ? "a portal to take" : (kind == WgT_Fortress) ? "a hero fortress" :
                (kind == -1) ? "a hero outpost" : "a reward cave";
        }
    }
    TbBool way_out = false;
    if (what == NULL)
    {
        static const double dirs[8][2] = {{1, 0}, {0.707, 0.707}, {0, 1}, {-0.707, 0.707}, {-1, 0}, {-0.707, -0.707}, {0, -1},
            {0.707, -0.707}};
        int k = kai_wx_dir[p]++ % 8;
        for (int t = 0; (t < 8) && away && (dirs[k][0] * ux + dirs[k][1] * uy < -0.2); t++)
            k = kai_wx_dir[p]++ % 8;
        const double dist = 60.0 + 5.0 * kai_wx_ring[p];
        tx = hwx + (int64_t)lround(dist * dirs[k][0]);
        ty = hwy + (int64_t)lround(dist * dirs[k][1]);
        if (arena) {
            /* A perimeter start often points away from its rival and straight
             * into the rim. Explore inward instead of digging off the board. */
            const int left = DmHome+arena->left, top = DmHome+arena->top;
            const int inset = DmRimDepth+1;
            if (tx < left+inset || tx >= left+arena->side-inset)
                tx = left+arena->side/2;
            if (ty < top+inset || ty >= top+arena->side-inset)
                ty = top+arena->side/2;
        }
        what = arena ? "the arena interior" : "the world beyond its ground";
        way_out = true;
    }
    MapSlabCoord ex, ey;
    if (!world_engine_slab_unloaded(tx, ty, &ex, &ey))
        return;
    struct Coord3d to, edge;
    to.x.val = subtile_coord_center(slab_subtile_center(ex));
    to.y.val = subtile_coord_center(slab_subtile_center(ey));
    to.z.val = 0;
    if (!kai_edge_toward(p, heart, &to, &edge))
        return;
    const int marked = kai_mark_tunnel(p, &edge, &to);
    if (marked == 0)
    {
        if (way_out)
        {
            if (kai_wx_ring[p] < 255)
                kai_wx_ring[p]++;
        } else
        {
            const int k = kai_explore_done_n[p]++ % KAI_EXPLORE_DONE;
            kai_explore_done[p][k][0] = tx;
            kai_explore_done[p][k][1] = ty;
        }
        /* the next one soon, but after four that marked nothing it waits its gap (943 of 1,069 tries marked nothing,
           one every think, play-test 2026-12-03) */
        if (++kai_wx_zero[p] < 4)
            kai_wx_turn[p] = now - gap + 20 * 3;
        else
            kai_wx_zero[p] = 0;
    } else
        kai_wx_zero[p] = 0;
    SYNCLOG("Keeper AI: player %d (%s) explores towards %s at world slab (%ld,%ld), %d slabs out: %d slabs marked for its"
        " Imps", (int)p, tr->name, what, (long)tx, (long)ty,
        (int)lround(sqrt((double)(tx - hwx) * (double)(tx - hwx) + (double)(ty - hwy) * (double)(ty - hwy))), marked);
}

static void kai_think_rival(PlayerNumber p, struct Computer2 *comp, struct KaiState *ks, const struct Coord3d *heart,
    const struct KaiView *v, const struct WorldRivalView *rv)
{
    const struct KaiTraits *tr = &kai_traits[ks->personality];
    const GameTurn now = game.play_gameturn;
    /* its Imps' work between battles: exploring outwards, whatever else it does (but not with a human at home) */
    if (!rv->invaded && ((GameTurnDelta)(now - kai_war_explore[p]) > KAI_WAR_EXPLORE))
    {
        kai_war_explore[p] = now;
        kai_rival_explore(p, comp, heart);
    }
    /* a human in its territory: it defends there (in a truce its rival comes to help) */
    if (rv->invaded)
    {
        static struct KaiView dv;
        dv = *v;
        dv.home_pos = rv->invader_pos;
        const double human = ((rv->invader >= 0) && (rv->invader < PLAYERS_MAX)) ? v->near_power[rv->invader] : 0.0;
        const TbBool turtle = (human * 100.0 > max(v->army.power, 1.0) * tr->turtle);
        kai_set_stance(ks, turtle ? KaiS_Turtle : KaiS_Defend, rv->invader, v, p);
        kai_defend(comp, ks, &dv, p);
        if (turtle && ((GameTurnDelta)(now - ks->last_cut) > KAI_CUT_GAP))
        {
            ks->last_cut = now;
            kai_cut_off(comp, p, heart, &rv->invader_pos);
        }
        return;
    }
    /* raiding heroes at its home (world_daynight.c raids it too): it defends, whatever its war or truce */
    if (v->home_power[PLAYER_GOOD] > 0.0)
    {
        kai_set_stance(ks, KaiS_Defend, PLAYER_GOOD, v, p);
        kai_defend(comp, ks, v, p);
        return;
    }
    if (rv->truce)
    {
        if (rv->rival_invaded && (v->own - v->wounded >= 2) && ((GameTurnDelta)(now - kai_war_help[p]) > KAI_HELP_GAP))
        {
            kai_war_help[p] = now;
            kai_set_stance(ks, KaiS_Defend, rv->rival, v, p);
            /* its Hand drops them on its rival's ground nearest the intruder (truced, that ground takes them); a Call
               To Arms instead when it has one (truce run, 2026-11-25: dropped on its own ground nearest the intruder, the
               help never got there) */
            struct Coord3d spot;
            TbBool found = false;
            const MapSlabCoord ix = subtile_slab(rv->rival_invader_pos.x.stl.num), iy = subtile_slab(rv->rival_invader_pos.y.stl.num);
            for (int r = 1; (r <= 6) && !found; r++)
                for (int dy = -r; (dy <= r) && !found; dy++)
                    for (int dx = -r; (dx <= r) && !found; dx++)
                    {
                        if ((abs(dx) != r) && (abs(dy) != r))
                            continue;
                        const struct SlabMap *slb = get_slabmap_block(ix + dx, iy + dy);
                        if (slabmap_block_invalid(slb) || (slabmap_owner(slb) != rv->rival) ||
                            ((slb->kind != SlbT_CLAIMED) && (slb->room_index <= 0)))
                            continue;
                        spot.x.val = subtile_coord_center(slab_subtile_center(ix + dx));
                        spot.y.val = subtile_coord_center(slab_subtile_center(iy + dy));
                        spot.z.val = 0;
                        if (can_drop_thing_here_as(spot.x.stl.num, spot.y.stl.num, p, 0, true))
                            found = true;
                    }
            if (computer_able_to_use_power(comp, PwrK_CALL2ARMS, 0, 1) || !found)
                kai_send_party(comp, p, heart, &rv->rival_invader_pos, kai_free_fighters(v, 60));
            else if (!is_task_in_progress(comp, CTT_MoveCreaturesToDefend) &&
                create_task_move_creatures_to_defend(comp, &spot, kai_free_fighters(v, 60), 0))
                SYNCLOG("Keeper AI: player %d drops %d creatures on its rival's ground at engine slab (%d,%d), beside the intruder",
                    (int)p, kai_free_fighters(v, 60), (int)subtile_slab(spot.x.stl.num), (int)subtile_slab(spot.y.stl.num));
            SYNCLOG("Keeper AI: player %d (%s) sends its creatures to help player %d, its rival, drive an intruder away", (int)p,
                tr->name, (int)rv->rival);
            return;
        }
        if (rv->rest && !rv->rival_invaded)
        {
            /* the safe day's rest: no war, but a human's creature in sight (within KAI_RIVAL_SIGHT of its heart, on the
               battlefield too) is attacked, by a player's means (the user, 2026-11-25: "the truce is not applicable to
               Player so they will attack Player on sight") */
            long best = KAI_SLABS2(KAI_RIVAL_SIGHT);
            PlayerNumber who = -1;
            struct Coord3d at;
            memset(&at, 0, sizeof(at));
            for (PlayerNumber o = 0; o < PLAYERS_MAX; o++)
            {
                if (!kai_is_human(o) || !kai_enemy(p, o))
                    continue;
                if (v->near_d2[o] < best)
                {
                    best = v->near_d2[o];
                    at = v->near_pos[o];
                    who = o;
                }
                if (v->imp_d2[o] < best)
                {
                    best = v->imp_d2[o];
                    at = v->imp_pos[o];
                    who = o;
                }
            }
            if ((who >= 0) && (v->own - v->wounded >= 2) && ((GameTurnDelta)(now - kai_war_help[p]) > KAI_HELP_GAP) &&
                kai_eco_attack_ok(p))
            {
                kai_war_help[p] = now;
                kai_set_stance(ks, KaiS_Defend, who, v, p);
                kai_send_party(comp, p, heart, &at, kai_free_fighters(v, 60));
                SYNCLOG("Keeper AI: player %d (%s) rests from its war on the safe day, and goes for player %d's creature it sees at "
                    "engine slab (%d,%d)", (int)p, tr->name, (int)who, (int)subtile_slab(at.x.stl.num), (int)subtile_slab(at.y.stl.num));
                return;
            }
        }
        if (!rv->rival_invaded)
        {
            kai_set_stance(ks, KaiS_Calm, -1, v, p);
            kai_nurture(comp, ks, v, p, heart);
        }
        return;
    }
    if (rv->rival == PLAYER_NONE)
    {
        /* its rival asleep or gone: no war; and it leaves everyone else alone */
        kai_set_stance(ks, KaiS_Calm, -1, v, p);
        kai_nurture(comp, ks, v, p, heart);
        return;
    }
    /* its rival's creatures at its home: it defends (they cannot take it, but they fight there) */
    if ((rv->rival < PLAYERS_MAX) && (v->home_power[rv->rival] > 0.0))
    {
        kai_set_stance(ks, KaiS_Defend, rv->rival, v, p);
        kai_defend(comp, ks, v, p);
        return;
    }
    /* the war: waves onto the battlefield, the Imps' way across marked */
    kai_set_stance(ks, KaiS_War, rv->rival, v, p);
    if (rv->field_known)
    {
        if ((GameTurnDelta)(now - kai_war_way[p]) > KAI_WAR_WAY)
        {
            kai_war_way[p] = now;
            struct Coord3d edge;
            if (kai_edge_toward(p, heart, &rv->field_far, &edge))
            {
                const int marked = kai_mark_tunnel(p, &edge, &rv->field_far);
                if ((marked > 0) && !is_task_in_progress(comp, CTT_SlapDiggers))
                    create_task_slap_imps(comp, 2, false);
            }
        }
        const GameTurnDelta wave_gap = KAI_WAR_WAVE * 100 / max(40, min(160, tr->probe + 60));
        if ((v->own - v->wounded >= KAI_MIN_FIGHTERS) && ((GameTurnDelta)(now - kai_war_wave[p]) > wave_gap))
        {
            kai_war_wave[p] = now;
            struct WorldArmy theirs;
            world_threat_army(rv->rival, &theirs);
            const double ratio = max(v->army.power, 1.0) * 100.0 / max(theirs.power, 1.0);
            if (ratio > 150.0)
            {
                /* half again as strong: it has overreached; it pulls back and regroups while its rival's portal sends
                   reinforcements (world_rivals.c), and the war goes on even (second run: the stronger side kept 20
                   creatures on the battlefield and killed every newcomer as it came) */
                SYNCLOG("Keeper AI: player %d (%s) regroups at home: its army %.0f against player %d's %.0f", (int)p, tr->name,
                    v->army.power, (int)rv->rival, theirs.power);
                kai_bring_home(comp, v, heart);
                return;
            }
            /* weaker: it holds its own end of the battlefield; stronger: it pushes towards the far end */
            const struct Coord3d *to = (ratio < 70.0) ? &rv->field_own : (ratio > 140.0) ? &rv->field_far : &rv->field_mid;
            const int share = (ratio < 70.0) ? 40 : (ratio > 140.0) ? 80 : 60;
            SYNCLOG("Keeper AI: player %d (%s) sends a wave to the %s of %s against player %d (armies %.0f against %.0f)", (int)p,
                tr->name, (ratio < 70.0) ? "near end" : (ratio > 140.0) ? "far end" : "middle", wg_field_name(rv->field_kind),
                (int)rv->rival, v->army.power, theirs.power);
            kai_send_party(comp, p, heart, to, kai_free_fighters(v, share));
            return;
        }
    }
    kai_nurture(comp, ks, v, p, heart);
}

static void kai_think_stance(PlayerNumber p, struct Computer2 *comp, struct KaiState *ks, const struct Coord3d *heartp,
    struct KaiView *vp)
{
    const struct KaiTraits *tr = &kai_traits[ks->personality];
    const struct Coord3d heart = *heartp;
    static struct KaiView v;
    v = *vp;
    {
        struct WorldRivalView rv;
        if (world_mode_active() && world_rivals_view(p, &rv))
        {
            kai_think_rival(p, comp, ks, heartp, vp, &rv);
            return;
        }
    }
    const double own = max(v.army.power, 1.0);
    /* intruders at home */
    double home = 0.0;
    for (PlayerNumber o = 0; o < PLAYERS_MAX; o++)
    {
        home += v.home_power[o];
        if ((v.home_power[o] > 0.0) && (o != PLAYER_GOOD))
            pmask_add(&ks->provoked_by, o);
    }
    if (home > 0.0)
    {
        const TbBool turtle = (home * 100.0 > own * tr->turtle);
        kai_set_stance(ks, turtle ? KaiS_Turtle : KaiS_Defend, -1, &v, p);
        kai_defend(comp, ks, &v, p);
        if (turtle && ((GameTurnDelta)(game.play_gameturn - ks->last_cut) > KAI_CUT_GAP))
        {
            ks->last_cut = game.play_gameturn;
            kai_cut_off(comp, p, &heart, &v.home_pos);
        }
        return;
    }
    /* a much stronger force coming near (not home yet), on the march: off its own keeper's ground (2026-12-10: a
       neighbour's creatures at home in their own dungeon are no force coming): cut the tunnels towards it and gather */
    {
        PlayerNumber big = -1;
        double big_power = 0.0;
        for (PlayerNumber o = 0; o < PLAYERS_MAX; o++)
            if ((v.march_power[o] > big_power) && kai_enemy(p, o))
            {
                big = o;
                big_power = v.march_power[o];
            }
        if ((big >= 0) && (big_power * 100.0 > own * tr->turtle) && (ks->stance != KaiS_Assault))
        {
            kai_set_stance(ks, KaiS_Turtle, big, &v, p);
            kai_bring_home(comp, &v, &heart);
            if ((GameTurnDelta)(game.play_gameturn - ks->last_cut) > KAI_CUT_GAP)
            {
                ks->last_cut = game.play_gameturn;
                kai_cut_off(comp, p, &heart, &v.march_pos[big]);
            }
            return;
        }
    }
    /* an assault in progress: on, or back when it cost too much */
    if (ks->stance == KaiS_Assault)
    {
        const double lost = (ks->assault_power > 0.0f) ? (ks->assault_power - v.army.power) * 100.0 / ks->assault_power : 0.0;
        if (lost >= tr->retreat)
        {
            kai_set_stance(ks, KaiS_Retreat, ks->target, &v, p);
            ks->last_retreat = game.play_gameturn;
            kai_bring_home(comp, &v, &heart);
            return;
        }
        /* nothing left to march on (the neighbour went, its heart out of reach): the assault ends */
        const struct Thing *theirs_heart = (ks->target >= 0) ? world_keeper_ai_known_heart(p, ks->target) : INVALID_THING;
        const TbBool reachable = thing_exists(theirs_heart) && (kai_dist2(&theirs_heart->mappos, &heart) <= KAI_SLABS2(KAI_REACH_R));
        if ((ks->target < 0) || ((v.near_d2[ks->target] == LONG_MAX) && !reachable && !is_there_an_attack_task(comp) &&
            ((GameTurnDelta)(game.play_gameturn - ks->since) > KAI_IDLE_ASSAULT)))
        {
            kai_set_stance(ks, KaiS_Calm, -1, &v, p);
            kai_nurture(comp, ks, &v, p, &heart);
            return;
        }
        if ((ks->target >= 0) && (v.near_d2[ks->target] != LONG_MAX))
        {
            kai_send_party(comp, p, &heart, &v.near_pos[ks->target], kai_free_fighters(&v, 70));
            if (kai_start_attack(comp, ks->target, &v.near_pos[ks->target]))
                SYNCLOG("Keeper AI: player %d (%s) marches on player %d's creatures at engine slab (%d,%d)", (int)p, tr->name,
                    (int)ks->target, (int)subtile_slab(v.near_pos[ks->target].x.stl.num), (int)subtile_slab(v.near_pos[ks->target].y.stl.num));
        } else if (reachable)
        {
            if (kai_start_attack(comp, ks->target, &theirs_heart->mappos))
                SYNCLOG("Keeper AI: player %d (%s) marches on player %d's heart", (int)p, tr->name, (int)ks->target);
        }
        return;
    }
    if ((ks->stance == KaiS_Retreat) && ((GameTurnDelta)(game.play_gameturn - ks->since) < KAI_RETREAT_TURNS))
    {
        kai_bring_home(comp, &v, &heart);
        return;
    }
    /* the neighbour that matters most: the strongest presence near it */
    PlayerNumber target = -1;
    double target_near = 0.0;
    for (PlayerNumber o = 0; o < PLAYERS_MAX; o++)
    {
        if ((o == PLAYER_GOOD) || !kai_enemy(p, o))
            continue;
        const TbBool near = (v.near_d2[o] != LONG_MAX) || (v.imp_d2[o] != LONG_MAX);
        if (!near)
            continue;
        const double weight = v.near_power[o] + ((v.imp_d2[o] != LONG_MAX) ? 1.0 : 0.0);
        if ((target < 0) || (weight > target_near))
        {
            target = o;
            target_near = weight;
        }
    }
    /* Once neighbours fall, the next opponent can lie outside the normal
     * contact radius. In Classic only previously discovered Hearts qualify. */
    if (target < 0 && dm_match_active())
    {
        long best = LONG_MAX;
        for (PlayerNumber o = 0; o < PLAYERS_COUNT; ++o)
        {
            if (o == PLAYER_GOOD || !kai_enemy(p, o) || get_player(o)->victory_state == VicS_LostLevel)
                continue;
            const struct Thing *other = world_keeper_ai_known_heart(p, o);
            if (!thing_exists(other))
                continue;
            const long distance = kai_dist2(&other->mappos, &heart);
            if (distance < best)
            {
                best = distance;
                target = o;
                v.near_d2[o] = distance;
                v.near_pos[o] = other->mappos;
            }
        }
    }
    if (target < 0)
    {
        kai_set_stance(ks, KaiS_Calm, -1, &v, p);
        kai_nurture(comp, ks, &v, p, &heart);
        return;
    }
    if (v.own - v.wounded < KAI_MIN_FIGHTERS)
    {
        /* nothing to send yet (a new dungeon whose creatures are still to come, play-test 2026-11-23: a Bully with no
           creatures marked a tunnel to the player at turn 57): it keeps to itself and grows */
        kai_set_stance(ks, KaiS_Calm, target, &v, p);
        kai_nurture(comp, ks, &v, p, &heart);
        return;
    }
    struct WorldArmy theirs;
    world_threat_army(target, &theirs);
    const double ratio = own * 100.0 / max(theirs.power, 1.0);
    const TbBool busy = v.fighting[target];
    const TbBool regrouping = (ks->last_retreat != 0) && (ks->target == target) &&
        ((GameTurnDelta)(game.play_gameturn - ks->last_retreat) < KAI_REGROUP_TURNS);
    const TbBool may_assault = (ratio >= tr->assault) && (!tr->needs_busy || busy) && !regrouping &&
        (!tr->provoked || pmask_has(ks->provoked_by, target)) && (v.wounded * 3 < max(v.own, 1));
    if (!kai_eco_attack_ok(p))
    {
        /* its treasury first (the economy, 2026-11-30: "assess their economy before attacking a Player") */
        static GameTurn told[PLAYERS_MAX];
        if (may_assault || ((tr->bully > 0) && (ratio >= tr->bully)) || (tr->probe > 0))
            if ((told[p] == 0) || ((GameTurnDelta)(game.play_gameturn - told[p]) >= KAI_ECO_LOG_GAP) || (game.play_gameturn < told[p]))
            {
                told[p] = game.play_gameturn;
                SYNCLOG("Keeper AI: player %d (%s) holds back from player %d: its treasury first (gold %ld, reserve %ld, Imps %d of "
                    "%d, Training Room %s)%s", (int)p, tr->name, (int)target, kai_eco[p].gold, kai_eco[p].reserve, kai_eco[p].imps,
                    kai_eco[p].cap, kai_eco[p].closed ? "closed" : "open", may_assault ? ": it would have assaulted" : "");
            }
        kai_set_stance(ks, KaiS_Calm, target, &v, p);
        kai_nurture(comp, ks, &v, p, &heart);
        return;
    }
    if (may_assault)
    {
        kai_set_stance(ks, KaiS_Assault, target, &v, p);
        if (v.near_d2[target] != LONG_MAX)
        {
            kai_send_party(comp, p, &heart, &v.near_pos[target], kai_free_fighters(&v, 70));
            kai_start_attack(comp, target, &v.near_pos[target]);
            SYNCLOG("Keeper AI: player %d (%s) marches on player %d's creatures", (int)p, tr->name, (int)target);
        }
        return;
    }
    if ((tr->bully > 0) && (ratio >= tr->bully) && (v.imp_d2[target] != LONG_MAX))
    {
        kai_set_stance(ks, KaiS_Bully, target, &v, p);
        if ((ks->last_probe == 0) || ((GameTurnDelta)(game.play_gameturn - ks->last_probe) > KAI_PROBE_GAP / 4))
        {
            ks->last_probe = game.play_gameturn;
            kai_send_party(comp, p, &heart, &v.imp_pos[target], max(2, kai_free_fighters(&v, 25)));
            SYNCLOG("Keeper AI: player %d (%s) hunts player %d's Imps", (int)p, tr->name, (int)target);
        }
        return;
    }
    if ((tr->probe > 0) && ((ks->last_probe == 0) || ((GameTurnDelta)(game.play_gameturn - ks->last_probe) > KAI_PROBE_GAP * 100 / tr->probe)) &&
        (v.near_d2[target] != LONG_MAX) && (ratio >= 50))
    {
        kai_set_stance(ks, KaiS_Probe, target, &v, p);
        ks->last_probe = game.play_gameturn;
        kai_send_party(comp, p, &heart, &v.near_pos[target], 3);
        SYNCLOG("Keeper AI: player %d (%s) tests player %d with a small party", (int)p, tr->name, (int)target);
        return;
    }
    /* otherwise it keeps to itself and grows */
    kai_set_stance(ks, KaiS_Calm, target, &v, p);
    kai_nurture(comp, ks, &v, p, &heart);
}

/******************************************************************************/
/* Test hook KFX_WORLD_KAITEST=T (with KFX_WORLD_PROFKEEPERS=1 and KFX_WORLD_WAKE=1): the first awake keeper gets an
   army of 8 at level 5 and 8,000 gold at T; at T+400 four of player 0's creatures (level 2) stand on open ground
   30-60 slabs from its heart; at T+3000 fourteen (level 9) stand 6 slabs from its heart. Its thoughts are logged. */
static PlayerNumber kai_test_keeper = -1;
static TbBool kai_classic_keeper(PlayerNumber p, struct WorldKeeperInfo *wi);

/** The test switch's rooms: every room of the build plans is known to player 0 (computer keepers know what it knows)
 *  and to the keeper, which also gets two wooden doors. */
static void kai_test_unlock(PlayerNumber p)
{
    for (int r = 0; r < KaiR_COUNT; r++)
    {
        const RoomKind rkind = kai_room_kind(r);
        if (rkind <= 0)
            continue;
        set_room_available(PLAYER0, rkind, 1, 1);
        if (p >= 0)
            set_room_available(p, rkind, 1, 1);
    }
    struct Dungeon *dungeon = (p >= 0) ? get_players_num_dungeon(p) : INVALID_DUNGEON;
    const ThingModel wood = (ThingModel)get_id(door_desc, "WOOD");
    if (!dungeon_invalid(dungeon) && (wood > 0))
        set_door_buildable_and_add_to_amount(p, wood, 1, 2);
    /* a normal level: and Call To Arms, so that its parties can go out under the banner (KFX_KAI_CLASSIC tests) */
    if (!dungeon_invalid(dungeon) && kai_classic())
        set_power_available(p, PwrK_CALL2ARMS, 1, 1);
}

static TbBool kai_test_open_spot(const struct Coord3d *heart, int r_min, int r_max, struct Coord3d *out)
{
    const MapSlabCoord hx = subtile_slab(heart->x.stl.num), hy = subtile_slab(heart->y.stl.num);
    for (int r = r_min; r <= r_max; r++)
        for (int a = 0; a < 64; a++)
        {
            const double ang = a * 6.2831853 / 64.0;
            const MapSlabCoord x = hx + (MapSlabCoord)(r * cos(ang)), y = hy + (MapSlabCoord)(r * sin(ang));
            const struct SlabMap *slb = get_slabmap_block(x, y);
            if (slabmap_block_invalid(slb) || (slb->room_index > 0) ||
                !(slab_kind_is_unowned_floor(slb->kind) || ((slb->kind == SlbT_CLAIMED) && ((r_min < KAI_HOME_R) ||
                (kai_classic() && (slabmap_owner(slb) == PLAYER0)))))) /* (a normal level: player 0's own ground will do) */
                continue;
            out->x.val = subtile_coord_center(slab_subtile_center(x));
            out->y.val = subtile_coord_center(slab_subtile_center(y));
            out->z.val = 0;
            out->z.val = get_floor_height_at(out);
            return true;
        }
    return false;
}

static int kai_test_spawn(PlayerNumber owner, const struct Coord3d *at, int n, int level)
{
    static const char *const kinds[] = {"ORC", "TROLL", "DARK_MISTRESS", "DEMONSPAWN", "SORCEROR", "BILE_DEMON", "SPIDER",
        "HELL_HOUND"};
    int made = 0;
    for (int k = 0; k < n; k++)
    {
        const ThingModel model = (ThingModel)get_id(creature_desc, kinds[k % 8]);
        if (model <= 0)
            continue;
        struct Coord3d pos = *at;
        pos.x.val += (k % 3) * 64;
        pos.y.val += (k / 3 % 3) * 64;
        struct Thing *c = create_creature(&pos, model, owner);
        if (!thing_exists(c))
            continue;
        move_thing_in_map(c, &pos);
        if (level > 1)
            init_creature_level(c, (CrtrExpLevel)(level - 1));
        made++;
    }
    return made;
}

/* Test hook KFX_WORLD_HEARTRAID="T[,n,level[,cta]]" (2026-12-02, the Defensive assistant and attacks on the Heart): at T
   and every 3,000 turns after, n heroes (default 6, level 4) stand 3 slabs from player 0's Heart; cta=1 gives player 0
   Call To Arms at T, cta=0 (default) leaves it as it is. */
static void kai_heartraid_turn(void)
{
    static long at = -2;
    static int n = 6, level = 4, cta = 0;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_HEARTRAID");
        at = (v != NULL) ? max(2L, atol(v)) : -1;
        const char *c = (v != NULL) ? strchr(v, ',') : NULL;
        if (c != NULL)
            sscanf(c + 1, "%d,%d,%d", &n, &level, &cta);
    }
    if ((at < 0) || ((long)game.play_gameturn < at) || ((((long)game.play_gameturn - at) % 3000) != 0))
        return;
    const struct Thing *heart = find_players_dungeon_heart(PLAYER0);
    if (!thing_exists(heart))
        return;
    if ((cta != 0) && ((long)game.play_gameturn == at))
        set_power_available(PLAYER0, PwrK_CALL2ARMS, 1, 1);
    static const char *const kinds[] = {"KNIGHT", "ARCHER", "BARBARIAN", "SAMURAI", "WIZARD", "DWARFA"};
    struct Coord3d pos = heart->mappos;
    pos.x.val += 3 * COORD_PER_STL * STL_PER_SLB;
    int made = 0;
    for (int k = 0; k < n; k++)
    {
        const ThingModel model = (ThingModel)get_id(creature_desc, kinds[k % 6]);
        if (model <= 0)
            continue;
        struct Coord3d cp = pos;
        cp.x.val += (k % 3) * 64;
        cp.y.val += (k / 3 % 3) * 64;
        cp.z.val = get_floor_height_at(&cp);
        struct Thing *c = create_creature(&cp, model, PLAYER_GOOD);
        if (!thing_exists(c))
            continue;
        move_thing_in_map(c, &cp);
        if (level > 1)
            init_creature_level(c, (CrtrExpLevel)(level - 1));
        made++;
    }
    SYNCLOG("Keeper AI: test switch KFX_WORLD_HEARTRAID: %d heroes (level %d) beside player 0's Heart%s", made, level,
        is_power_available(PLAYER0, PwrK_CALL2ARMS) ? ", it has Call To Arms" : ", no Call To Arms");
}

/* Test hook KFX_WORLD_GEMTEST="T[,dist]" (with KFX_WORLD_PROFKEEPERS=1 and KFX_WORLD_WAKE=1, 2026-12-02): at T a gem slab
   dist (14) slabs east of the first awake computer keeper's Heart, in a 13x13 of earth, revealed to it. */
static void kai_gemtest_turn(void)
{
    static long at = -2;
    static int dist = 14;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_GEMTEST");
        at = (v != NULL) ? max(2L, atol(v)) : -1;
        const char *c = (v != NULL) ? strchr(v, ',') : NULL;
        if (c != NULL)
            dist = max(4, atoi(c + 1));
    }
    if ((at < 0) || ((long)game.play_gameturn != at))
        return;
    for (PlayerNumber p = 1; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX); p++)
    {
        if (!kai[p].used || kai_is_human(p) || (p == PLAYER_GOOD) || (p == game.neutral_player_num))
            continue;
        const struct Thing *heart = find_players_dungeon_heart(p);
        if (!thing_exists(heart))
            continue;
        /* the first spot dist..28 slabs out (east, south, west, north) with none of its ground within 4 slabs (it
           was on its own floor at 14 east, 2026-12-02) */
        const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
        static const int dirs[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
        MapSlabCoord gx = hx + dist, gy = hy;
        TbBool found = false;
        for (int d = dist; (d <= 28) && !found; d += 2)
            for (int k = 0; (k < 4) && !found; k++)
            {
                const MapSlabCoord cx = hx + dirs[k][0] * d, cy = hy + dirs[k][1] * d;
                TbBool clear = true;
                for (int dy = -4; (dy <= 4) && clear; dy++)
                    for (int dx = -4; (dx <= 4) && clear; dx++)
                    {
                        const struct SlabMap *slb = get_slabmap_block(cx + dx, cy + dy);
                        if (slabmap_block_invalid(slb) || (slb->room_index > 0) || (slabmap_owner(slb) == p))
                            clear = false;
                    }
                if (clear)
                {
                    gx = cx;
                    gy = cy;
                    dist = d;
                    found = true;
                }
            }
        for (int dy = -6; dy <= 6; dy++)
            for (int dx = -6; dx <= 6; dx++)
            {
                const struct SlabMap *slb = get_slabmap_block(gx + dx, gy + dy);
                if (slabmap_block_invalid(slb) || (slb->room_index > 0) || (slb->kind == SlbT_DUNGHEART) ||
                    (slabmap_owner(slb) == p))
                    continue;
                place_slab_type_on_map(((dx == 0) && (dy == 0)) ? SlbT_GEMS : SlbT_EARTH, slab_subtile_center(gx + dx),
                    slab_subtile_center(gy + dy), game.neutral_player_num, 0);
            }
        reveal_map_area(p, slab_subtile(gx - 6, 0), slab_subtile(gx + 6, 2), slab_subtile(gy - 6, 0), slab_subtile(gy + 6, 2));
        const struct SlabMap *gslb = get_slabmap_block(gx, gy);
        SYNCLOG("Keeper AI: test switch KFX_WORLD_GEMTEST: gems at engine slab (%d,%d), %d slabs from player %d's Heart "
            "(slab kind %d, revealed %d, open ground %d)", (int)gx, (int)gy, dist, (int)p, slabmap_block_invalid(gslb) ? -1 : (int)gslb->kind,
            (int)subtile_revealed(slab_subtile_center(gx), slab_subtile_center(gy), p), (int)found);
        return;
    }
}

static void kai_test_turn(void)
{
    static long at = -2;
    static int near_n = 4, near_level = 2;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_KAITEST"); /* "T[,n,level]": the party near it */
        at = (v != NULL) ? atol(v) : -1;
        if (v != NULL)
            sscanf(v, "%ld,%d,%d", &at, &near_n, &near_level);
        if (at >= 0)
            SYNCLOG("Keeper AI: test switch KFX_WORLD_KAITEST=%ld", at);
    }
    if (at < 0)
        return;
    const long t = (long)game.play_gameturn;
    if ((t != at) && (t != at + 400) && (t != at + 3000) && (((t - at) % 1000) != 500))
        return;
    if (kai_test_keeper < 0)
        for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX) && (kai_test_keeper < 0); p++)
        {
            struct WorldKeeperInfo wi;
            if (!kai_is_human(p) && (kai_classic() ? kai_classic_keeper(p, &wi) : (world_keeper_of_player(p, &wi) && wi.active)) &&
                thing_exists(find_players_dungeon_heart(p)))
                kai_test_keeper = p;
        }
    const PlayerNumber p = kai_test_keeper;
    const struct Thing *heart = (p >= 0) ? find_players_dungeon_heart(p) : INVALID_THING;
    if (!thing_exists(heart))
    {
        if (t == at)
            SYNCLOG("Keeper AI test: no awake keeper with a heart");
        return;
    }
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (t == at)
    {
        kai_test_unlock(p);
        const int made = kai_test_spawn(p, &heart->mappos, 8, 5);
        dungeon->total_money_owned += 8000;
        dungeon->offmap_money_owned += 8000;
        SYNCLOG("Keeper AI test: player %d (%s) gets %d creatures and 8000 gold", (int)p, world_keeper_ai_personality_name(p), made);
    } else if ((t == at + 400) || (t == at + 3000))
    {
        struct Coord3d spot;
        const TbBool home = (t == at + 3000);
        if (kai_test_open_spot(&heart->mappos, home ? 4 : 30, home ? 10 : 60, &spot))
        {
            const int made = kai_test_spawn(PLAYER0, &spot, home ? 14 : near_n, home ? 9 : near_level);
            if (!home)
            {
                /* and two of its Imps beside them (for a Bully to hunt) */
                const ThingModel imp = get_players_special_digger_model(PLAYER0);
                for (int k = 0; (k < 2) && (imp > 0); k++)
                {
                    struct Coord3d ip = spot;
                    ip.x.val += 128 + k * 64;
                    struct Thing *c = create_creature(&ip, imp, PLAYER0);
                    if (thing_exists(c))
                        move_thing_in_map(c, &ip);
                }
            }
            SYNCLOG("Keeper AI test: %d of player 0's creatures at engine slab (%d,%d), %ld slabs from player %d's heart", made,
                (int)subtile_slab(spot.x.stl.num), (int)subtile_slab(spot.y.stl.num),
                (long)LbDiagonalLength(abs(spot.x.stl.num - heart->mappos.x.stl.num), abs(spot.y.stl.num - heart->mappos.y.stl.num)) / STL_PER_SLB, (int)p);
        } else
            SYNCLOG("Keeper AI test: no open ground for player 0's creatures near player %d", (int)p);
    } else
    {
        struct WorldArmy a0, ap;
        world_threat_army(PLAYER0, &a0);
        world_threat_army(p, &ap);
        SYNCLOG("Keeper AI test: turn %ld: player %d (%s) %s, army %.0f (%d), player 0 army %.0f (%d), gold %ld", t, (int)p,
            world_keeper_ai_personality_name(p), kai[p].used ? kai_stance_names[kai[p].stance] : "-", ap.power, ap.count, a0.power,
            a0.count, (long)dungeon->total_money_owned);
    }
}

/* Test hook KFX_KAI_ECOTEST="T[,end[,ff[,level]]]" (2026-11-30, the economy; the Keeper Duel map with KFX_KAI_CLASSIC=1, or
   an endless world with KFX_WORLD_PROFKEEPERS=1 and KFX_WORLD_WAKE=1). The first computer keeper, at T: 8 creatures at
   `level` (default 8: high wages), 3,000 gold, every room of the build plans known (six wooden doors), a 5x5 Training
   Room set to be built by KeeperFX's own room building (its corridor and all) when it has none, and a 3x3 Prison, Temple
   and Barracks laid at once if it has none. At T+200, and every 1,500 turns after, player 0's claimed floor runs as a
   corridor from player 0's heart until it touches the keeper's ground (the player dug up to it); the first time 4 of
   player 0's fighters (level 8) stand on it 16-19 slabs from its end. At T+5000 a
   blow: 8 of the keeper's Imps die and its treasury is emptied to 50 gold (it must sell to make Imps again); from T+5200
   to T+10500 a lean time: its treasury is held at half again its reserve (Training Room closed, wages paid at the payday
   in it). Its Imps' deaths and the economy's line every 512 turns go to the log (also with KFX_KAI_ECO=0, the comparison
   run). A normal level also runs ff turns a frame (default 64) and quits at `end` (default T+28000: three paydays). */
static void kai_ecotest_corridor(PlayerNumber p, TbBool guards)
{
    const struct Thing *h0 = find_players_dungeon_heart(PLAYER0), *h1 = find_players_dungeon_heart(p);
    if (!thing_exists(h0) || !thing_exists(h1))
        return;
    const MapSlabCoord ax = subtile_slab(h0->mappos.x.stl.num) + 4, ay = subtile_slab(h0->mappos.y.stl.num);
    const MapSlabCoord bx = subtile_slab(h1->mappos.x.stl.num) + 4, by = subtile_slab(h1->mappos.y.stl.num);
    const int steps = max(abs(bx - ax), abs(by - ay));
    if (steps > 120)
    {
        SYNCLOG("Keeper AI eco test: player %d is %d slabs from player 0: no corridor", (int)p, steps);
        return; /* (an endless world's keepers far apart: the corridor would run over unloaded ground) */
    }
    enum { KAI_ECO_PATH = 256 };
    static MapSlabCoord px[KAI_ECO_PATH], py[KAI_ECO_PATH];
    int n = 0, made = 0;
    TbBool touched = false;
    for (int s = 0; (s <= steps) && (n < KAI_ECO_PATH) && !touched; s++)
    {
        const MapSlabCoord x = ax + (MapSlabCoord)((int64_t)(bx - ax) * s / max(steps, 1));
        const MapSlabCoord y = ay + (MapSlabCoord)((int64_t)(by - ay) * s / max(steps, 1));
        if ((n > 0) && (px[n - 1] == x) && (py[n - 1] == y))
            continue;
        const struct SlabMap *slb = get_slabmap_block(x, y);
        if (slabmap_block_invalid(slb))
            break;
        if (slabmap_owner(slb) == p)
            break;
        static const int dx4[4] = {1, -1, 0, 0}, dy4[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; k++)
        {
            const struct SlabMap *nb = get_slabmap_block(x + dx4[k], y + dy4[k]);
            if (!slabmap_block_invalid(nb) && (slabmap_owner(nb) == p) && ((nb->kind == SlbT_CLAIMED) || (nb->room_index > 0)))
                touched = true;
        }
        if ((slb->room_index <= 0) && (slb->kind != SlbT_ROCK) && (slb->kind != SlbT_GEMS) && (slb->kind != SlbT_LAVA) &&
            !((slb->kind == SlbT_CLAIMED) && (slabmap_owner(slb) == PLAYER0)))
        {
            place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(x), slab_subtile_center(y), PLAYER0, 0);
            made++;
        }
        px[n] = x;
        py[n++] = y;
    }
    SYNCLOG("Keeper AI eco test: player 0's corridor of %d slabs (%d new) from its heart %s player %d's ground, ends at engine slab "
        "(%d,%d)", n, made, touched ? "touches" : "does not reach", (int)p, (n > 0) ? (int)px[n - 1] : -1, (n > 0) ? (int)py[n - 1] : -1);
    if (guards && (n > 20))
    {
        int placed = 0;
        for (int k = 0; k < 4; k++)
        {
            const int at = n - 16 - k; /* (outside its home: 20 slabs round its heart) */
            struct Coord3d pos;
            pos.x.val = subtile_coord_center(slab_subtile_center(px[at]));
            pos.y.val = subtile_coord_center(slab_subtile_center(py[at]));
            pos.z.val = 0;
            pos.z.val = get_floor_height_at(&pos);
            placed += kai_test_spawn(PLAYER0, &pos, 1, 8);
        }
        SYNCLOG("Keeper AI eco test: %d of player 0's fighters (level 8) stand on its corridor near engine slab (%d,%d)", placed,
            (int)px[n - 17], (int)py[n - 17]);
    }
}

static void kai_ecotest_turn(void)
{
    static long at = -2, end = 0;
    static int ff = 64, level = 8;
    if (at == -2)
    {
        const char *v = getenv("KFX_KAI_ECOTEST");
        at = -1;
        if (v != NULL)
        {
            long e = 0;
            int f = 64, l = 8;
            const int got = sscanf(v, "%ld,%ld,%d,%d", &at, &e, &f, &l);
            end = (got >= 2) ? e : at + 28000;
            ff = f;
            level = max(1, min(l, 10));
            SYNCLOG("Keeper AI eco test: KFX_KAI_ECOTEST at turn %ld, ends %ld, %d turns a frame, army level %d, economy rules %s", at,
                end, ff, level, kai_eco_on() ? "on" : "off (KFX_KAI_ECO=0)");
        }
    }
    if (at < 0)
        return;
    const long t = (long)game.play_gameturn;
    if (kai_classic())
    {
        if ((ff > 0) && (local_state.fast_forward != ff))
            local_state.fast_forward = ff;
        if (t >= end)
        {
            SYNCLOG("Keeper AI eco test: the end (turn %ld)", t);
            quit_game = 1;
            exit_keeper = 1;
            return;
        }
    }
    if (kai_test_keeper < 0)
        for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX) && (kai_test_keeper < 0); p++)
        {
            struct WorldKeeperInfo wi;
            if (!kai_is_human(p) && (kai_classic() ? kai_classic_keeper(p, &wi) : (world_keeper_of_player(p, &wi) && wi.active)) &&
                thing_exists(find_players_dungeon_heart(p)))
                kai_test_keeper = p;
        }
    const PlayerNumber p = kai_test_keeper;
    const struct Thing *heart = (p >= 0) ? find_players_dungeon_heart(p) : INVALID_THING;
    if (!thing_exists(heart))
        return;
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (t == at)
    {
        kai_test_unlock(p);
        const ThingModel wood = (ThingModel)get_id(door_desc, "WOOD");
        if (wood > 0)
            set_door_buildable_and_add_to_amount(p, wood, 1, 4); /* (its Training Room's doors: its foe takes the first two) */
        const int made = kai_test_spawn(p, &heart->mappos, 8, level);
        dungeon->total_money_owned += 3000;
        dungeon->offmap_money_owned += 3000;
        const RoomKind train = kai_room_kind(KaiR_Training);
        struct Computer2 *comp = get_computer_player(p);
        if ((train > 0) && !dungeon_has_room(dungeon, train) && !computer_player_invalid(comp))
        {
            dungeon->total_money_owned += 25 * get_room_kind_stats(train)->cost;
            dungeon->offmap_money_owned += 25 * get_room_kind_stats(train)->cost;
            struct ComputerTask *ctask = computer_setup_build_room(comp, train, 5, 5, -1);
            if (!computer_task_invalid(ctask))
                ctask->cproc_idx = COMPUTER_PROCESSES_COUNT; /* (no process of its own: as kai_rival_rooms) */
            SYNCLOG("Keeper AI eco test: player %d %s a 5x5 Training Room (KeeperFX's own building)", (int)p,
                computer_task_invalid(ctask) ? "finds no place for" : "is to build");
        }
        /* (no rooms laid for it to sell: rooms are no longer sold for Imps, 2026-12-02) */
        SYNCLOG("Keeper AI eco test: player %d (%s) gets %d creatures at level %d and 3000 gold (gold now %ld)", (int)p,
            world_keeper_ai_personality_name(p), made, level, (long)dungeon->total_money_owned);
    }
    if ((t >= at + 200) && (((t - at - 200) % 1500) == 0))
        kai_ecotest_corridor(p, t == at + 200);
    if (t == at + 5000)
    {
        int killed = 0;
        long guard = 0;
        for (ThingIndex i = dungeon->digger_list_start; (i > 0) && (killed < 8) && (guard++ < CREATURES_COUNT);)
        {
            struct Thing *imp = thing_get(i);
            const struct CreatureControl *cctrl = creature_control_get_from_thing(imp);
            if (thing_is_invalid(imp) || creature_control_invalid(cctrl))
                break;
            i = cctrl->players_next_creature_idx;
            if (thing_is_picked_up(imp))
                continue;
            kill_creature(imp, INVALID_THING, -1, CrDed_NoEffects | CrDed_NoUnconscious);
            killed++;
        }
        const long had = dungeon->total_money_owned;
        if (had > 50)
            take_money_from_dungeon(p, had - 50, 0);
        SYNCLOG("Keeper AI eco test: a blow - %d of player %d's Imps killed (not by the player: these deaths are the test's), its "
            "treasury emptied from %ld to %ld gold", killed, (int)p, had, (long)dungeon->total_money_owned);
    }
    if ((t > at + 5200) && (t < at + 10500) && ((t % 32) == 0) && (kai_eco[p].reserve > 0))
    {
        const long cap = kai_eco[p].reserve * 3 / 2;
        if (dungeon->total_money_owned > cap)
            take_money_from_dungeon(p, dungeon->total_money_owned - cap, 0);
    }
    if ((t == at + 5200) || (t == at + 10500))
        SYNCLOG("Keeper AI eco test: a lean time %s: player %d's treasury held at half again its reserve", (t == at + 5200) ? "begins" :
            "ends", (int)p);
}

/** KFX_KAI_CLASSIC: a normal level's computer keeper, as the world would describe it (its personality from the level and
 *  its player number). */
static TbBool kai_classic_keeper(PlayerNumber p, struct WorldKeeperInfo *wi)
{
    const struct PlayerInfo *player = get_player(p);
    if (!player_exists(player) || ((player->allocflags & PlaF_CompCtrl) == 0) || !thing_exists(find_players_dungeon_heart(p)))
        return false;
    memset(wi, 0, sizeof(*wi));
    wi->index = -1;
    wi->active = wi->set_up = true;
    uint64_t z = (uint64_t)get_loaded_level_number() * 0x9E3779B97F4A7C15ull + (uint64_t)p + 1;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    wi->id_hash = (uint32_t)((z ^ (z >> 31)) >> 32);
    return true;
}

void world_keeper_ai_turn(void)
{
    const TbBool classic = kai_classic();
    if (!world_mode_active() && !classic)
        return;
    if (classic)
    {
        /* a new level (or an earlier turn: a load): what the brain knew belongs to another game */
        static LevelNumber level = -1;
        static GameTurn last = 0;
        if ((level != get_loaded_level_number()) || (game.play_gameturn < last))
            world_keeper_ai_reset();
        level = get_loaded_level_number();
        last = game.play_gameturn;
    }
    kai_test_turn();
    kai_heartraid_turn();
    kai_gemtest_turn();
    kai_ecotest_turn();
    for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX); p++)
    {
        const unsigned step = (game.play_gameturn + (GameTurn)p * 7) % KAI_THINK;
        if (!classic && step)
            world_assist_watch(p);
        if (!classic && step && step%8==0 && kai_is_human(p) &&
            (step%32==0 || kai_eco[p].foe_n || world_raid_on(p)))
        {
            const int mode=kai_assist_mode(p);
            /* mp: server */
            if (mode>=0 && mode!=KaiA_Move && !netstate_is_client() && !world_boss_player_away(p))
            {
                struct Computer2 *comp=get_computer_player(p);
                const struct Thing *heart=find_players_dungeon_heart(p);
                if (thing_exists(heart) && !computer_player_invalid(comp) && !dungeon_invalid(comp->dungeon))
                {
                    if (step%16==0) kai_eco_scan_foes(p,&heart->mappos);
                    kai_eco_rescue(p,comp,&heart->mappos);
                }
            }
        }
        if (((game.play_gameturn + (GameTurn)p * 7) % KAI_THINK) == KAI_IMP_WATCH)
        {
            /* between two thoughts: its Imps' safety (the economy, 2026-11-30) */
            struct Computer2 *comp = get_computer_player(p);
            const struct Thing *heartng = find_players_dungeon_heart(p);
            if (kai_eco_keeper(p) && !computer_player_invalid(comp) && !dungeon_invalid(comp->dungeon) && thing_exists(heartng))
            {
                kai_eco_scan_foes(p, &heartng->mappos);
                kai_eco_rescue(p, comp, &heartng->mappos);
            }
            continue;
        }
        if (((game.play_gameturn + (GameTurn)p * 7) % KAI_THINK) != 0)
            continue;
        if (kai_is_human(p))
        {
            const int mode = kai_assist_mode(p);
            if (mode >= 0)
                kai_assist_think(p, mode); /* (the player's computer assistant, 2026-12-01) */
            continue;
        }
        if ((p == PLAYER_GOOD) || (p == game.neutral_player_num))
            continue;
        struct WorldKeeperInfo wi;
        if (classic)
        {
            if (!kai_classic_keeper(p, &wi))
                continue;
        } else if (undead_keeper(p) || !world_keeper_of_player(p, &wi) || !wi.set_up || !wi.active || !player_exists(get_player(p)))
        {
            if (kai[p].used && !world_keeper_of_player(p, NULL))
                memset(&kai[p], 0, sizeof(kai[p])); /* the slot is another keeper's now */
            continue;
        }
        kai_think(p, &wi);
        if (kai_logging())
        {
            /* its stock tasks, for the log: type and where its digging is */
            char tasks[200] = "";
            const struct Computer2 *comp = get_computer_player(p);
            long ti = computer_player_invalid(comp) ? 0 : comp->task_idx;
            for (int k = 0; (ti != 0) && (k < 12); k++)
            {
                const struct ComputerTask *ctask = get_computer_task(ti);
                if (computer_task_invalid(ctask))
                    break;
                snprintf(tasks + strlen(tasks), sizeof(tasks) - strlen(tasks), " %d%s@%d,%d", (int)ctask->ttype,
                    flag_is_set(ctask->flags, ComTsk_Unkn0001) ? "" : "(off)", (int)subtile_slab(ctask->dig.pos_next.x.stl.num),
                    (int)subtile_slab(ctask->dig.pos_next.y.stl.num));
                ti = ctask->next_task;
            }
            SYNCLOG("Keeper AI: player %d thinks: %s, tasks:%s", (int)p, kai_stance_names[kai[p].stance], tasks);
        }
    }
}

static int kai_assist_mode(PlayerNumber p);

TbBool world_keeper_ai_may_attack(PlayerNumber plyr_idx, PlayerNumber victim)
{
    if (world_crown_colour(plyr_idx)) return false;
    if (kai_assist_mode(plyr_idx) >= 0)
        return false; /* (the player's assistant attacks no keeper's dungeon: 2026-12-01) */
    if ((!world_mode_active() && !kai_classic()) || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX) || kai_is_human(plyr_idx))
        return true;
    if (world_mode_active() && world_rivals_is_rival(plyr_idx))
        return false; /* (a rival pair's keeper: never KeeperFX's attack plans; its war is waves onto the battlefield) */
    const struct KaiState *ks = &kai[plyr_idx];
    if (!ks->used)
        return false; /* (not thought yet: no assault) */
    return (ks->stance == KaiS_Assault) && ((ks->target < 0) || (ks->target == victim));
}

void world_keeper_ai_woke(PlayerNumber plyr_idx, long days_alone)
{
    {
        /* test hook: KFX_WORLD_KAISLEPT=<n> - a keeper that wakes without days alone slept n days */
        const char *t = getenv("KFX_WORLD_KAISLEPT");
        if ((t != NULL) && (days_alone <= 0))
            days_alone = atol(t);
    }
    if (!world_mode_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX) || (days_alone <= 0))
        return;
    struct Dungeon *dungeon = get_players_num_dungeon(plyr_idx);
    if (dungeon_invalid(dungeon))
        return;
    /* its life while it slept: gold its imps would have mined */
    const long gold = min(days_alone * 1500L, 30000L);
    dungeon->offmap_money_owned += gold;
    dungeon->total_money_owned += gold;
    SYNCLOG("Keeper AI: player %d slept %ld days: %ld gold", (int)plyr_idx, days_alone, gold);
    struct WorldKeeperInfo wi;
    if (world_keeper_of_player(plyr_idx, &wi))
    {
        kai_init(plyr_idx, wi.id_hash);
        if (getenv("KFX_WORLD_KAITEST") != NULL)
            kai_test_unlock(plyr_idx); /* (the test switch: rooms it may build while it slept) */
        /* its level: the nearest human's (no XP of its own for the days it slept since 2026-12-02: it follows the player) */
        kai_pent_spend(plyr_idx, wi.id_hash);
    }
}

/******************************************************************************/
/* Human presets are the configured KeeperFX models. The extra decisions
 * live in world_assist.c. Never apply a keeper personality's research,
 * scouting, prisoner or attack policy to a human. */
static const int kai_assist_persona[KaiA_COUNT] = {KaiP_Warlord, KaiP_Turtle, KaiP_Collector, KaiP_Diplomat};
static const char *const kai_assist_names[KaiA_COUNT] = {"Aggressive", "Defensive", "Construction", "Move Only"};
#define KAI_WOUNDED_PM 350    /* health (per mille) under which a creature not fighting is carried to its lair */
#define KAI_BREACH_TURNS (20 * 60) /* Defensive: after the game reports a breach, this long it may call to arms */
static uint32_t kai_breach_seen[PLAYERS_MAX];
static uint8_t kai_breach_known[PLAYERS_MAX]; /* kai_breach_seen holds this world's count (cleared with the rest: a
                                                 load or another world in the same run, 2026-12-09 audit 05-2) */
static GameTurn kai_breach_until[PLAYERS_MAX];
static GameTurn kai_breach_said[PLAYERS_MAX]; /* (when it last said why it could not call) */
static TbBool kai_assist_calling; /* (its own call: the Call To Arms, or the drop at the attacked Heart, it may make) */

TbBool world_keeper_ai_assist_holds_back(PlayerNumber plyr_idx, TbBool call_to_arms)
{
    /* the user, 2026-12-01: "computer assist defensive mode keeps dropping creatures near where the heroes are tunnelling.
       I think that is unnecessary. Only do this when the game reports a breach and use Call At Arms instead constant
       dropping": no drops at all (KeeperFX's battle and fighter events, the brain's), only its own calls: a Call To Arms
       on a breach or an attack on the Heart, or (2026-12-02, while it has no Call To Arms) fighters dropped at the
       attacked Heart */
    const int mode = kai_assist_mode(plyr_idx);
    if (mode == KaiA_Build) return true;
    if (mode != KaiA_Defensive) return false;
    (void)call_to_arms;
    return !kai_assist_calling;
}

static int kai_assist_mode(PlayerNumber p)
{
    if (!world_mode_active() || (p < 0) || (p >= PLAYERS_MAX) || !world_player_is_human(p) || world_caretaker_active(p) || world_coop_seat_away(p))
        return -1;
    const struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (dungeon_invalid(dungeon) || ((dungeon->computer_enabled & 0x01) == 0))
        return -1;
    const struct Computer2 *comp = get_computer_player(p);
    if (computer_player_invalid(comp))
        return -1;
    for (int m = 0; (m < KaiA_COUNT) && (m < COMPUTER_ASSIST_TYPES_COUNT); m++)
        if (comp_player_conf.computer_assist_types[m] == comp->model)
            return m;
    return -1;
}

/** Books its player could pick up are read (the assistant's player, or since 2026-12-02 an enemy keeper), as a click with the Hand does (the first teaches the Library, the second the
 *  Training Room; a lore book offer gets its first book picked). Two a thought at most. */
static void kai_assist_books(PlayerNumber p)
{
    struct PlayerInfo *player = get_player(p);
    const struct StructureList *slist = get_list_for_thing_class(TCls_Object);
    int read = 0;
    long guard = 0;
    for (ThingIndex i = slist->index; (i > 0) && (guard++ < THINGS_COUNT) && (read < 2);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if (!world_progress_is_book(t) || thing_is_dragged_or_pulled(t) || !can_thing_be_picked_up_by_player(t, p))
            continue; /* (one an Imp is carrying stays its load) */
        SYNCLOG("Keeper AI: player %d%s reads the book at engine slab (%d,%d)", (int)p,
            world_player_is_human(p) ? "'s assistant" : "", (int)subtile_slab(t->mappos.x.stl.num), (int)subtile_slab(t->mappos.y.stl.num));
        activate_dungeon_special(t, player);
        read++;
    }
}

/** Gold its player has seen near its ground is dug, when its Imps have little to do (the stock Construction mode digs
 *  none; a dungeon without income stalls). */
#define KAI_GOLD_R 30
#define KAI_GOLD_GAP (20 * 30)
static GameTurn kai_gold_look[PLAYERS_MAX];
#define KAI_ASSIST_KEEP 2000  /* gold the assistant keeps back from rooms and Imps */
static void kai_assist_gold(PlayerNumber p, const struct Coord3d *heart, const struct Dungeon *dungeon)
{
    if ((kai_gold_look[p] != 0) && ((GameTurnDelta)(game.play_gameturn - kai_gold_look[p]) < KAI_GOLD_GAP) &&
        (game.play_gameturn >= kai_gold_look[p]))
        return;
    kai_gold_look[p] = game.play_gameturn;
    if (world_keeper_ai_is_assistant(p) && kai_marks_count(p)>=24) return;
    if ((dungeon->total_money_owned >= KAI_ASSIST_KEEP + 3000) && (dungeon->digger_stack_length > (uint32_t)(2 * dungeon->num_active_diggers)))
        return; /* (enough to do, and gold enough) */
    const MapSlabCoord hx = subtile_slab(heart->x.stl.num), hy = subtile_slab(heart->y.stl.num);
    long best = LONG_MAX;
    MapSlabCoord bx = 0, by = 0;
    /* (an enemy keeper's: none beside a foe's ground, where the economy takes its marks back: the user's play
       2026-12-09, it chose the same four gold slabs by the player's ground every thought and dug nothing) */
    const TbBool eco = kai_eco_keeper(p);
    for (int dy = -KAI_GOLD_R; dy <= KAI_GOLD_R; dy++)
        for (int dx = -KAI_GOLD_R; dx <= KAI_GOLD_R; dx++)
        {
            const struct SlabMap *slb = get_slabmap_block(hx + dx, hy + dy);
            if (slabmap_block_invalid(slb) || (slb->kind != SlbT_GOLD) ||
                !subtile_revealed(slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), p) ||
                (find_from_task_list(p, get_subtile_number(slab_subtile_center(hx + dx), slab_subtile_center(hy + dy))) >= 0) ||
                kai_eco_foe_ground(p,hx+dx,hy+dy,KAI_DANGER_R,true) ||
                (!eco && !world_assist_safe_route(p,hx+dx,hy+dy,INT64_MAX,INT64_MAX)))
                continue;
            const long d = (long)dx * dx + (long)dy * dy;
            if (d < best)
            {
                best = d;
                bx = hx + dx;
                by = hy + dy;
            }
        }
    if (best == LONG_MAX)
        return;
    struct Coord3d to, edge;
    to.x.val = subtile_coord_center(slab_subtile_center(bx));
    to.y.val = subtile_coord_center(slab_subtile_center(by));
    to.z.val = 0;
    const int marked = kai_edge_toward(p, heart, &to, &edge) ? kai_mark_tunnel(p, &edge, &to) : 0;
    int gold = 0;
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++)
        {
            const struct SlabMap *slb = get_slabmap_block(bx + dx, by + dy);
            if (!slabmap_block_invalid(slb) && (slb->kind == SlbT_GOLD) &&
                (eco || subtile_revealed(slab_subtile_center(bx+dx),slab_subtile_center(by+dy),p)) &&
                !kai_eco_foe_ground(p,bx+dx,by+dy,KAI_DANGER_R,true) &&
                (eco || (gold<6 && world_assist_safe_route(p,bx+dx,by+dy,INT64_MAX,INT64_MAX))) &&
                kai_tag(p, bx + dx, by + dy))
                gold++;
        }
    if (kai_logging())
        SYNCLOG("Keeper AI: player %d's assistant mines gold at engine slab (%d,%d): %d gold slabs, %d tunnel slabs", (int)p,
            (int)bx, (int)by, gold, marked);
}

/******************************************************************************/
/* Gold when it is short (the user's play 2026-12-09: "Its treasuries are empty ... it doesn't dig more gold"): its gold
   near home was dug out, the only gold it had seen lay beside the player's ground (no Imp work there, the economy's
   rule), and KeeperFX's own dig-to-gold kept trying a vein it could not reach. Below its reserve, every
   KAI_PROSPECT_GAP turns: one target, the nearest gold within KAI_PROSPECT_R slabs on loaded ground, seen or not (a
   computer keeper knows its map, as KeeperFX's dig-to-gold does), not beside a foe's ground; its tunnel goes on from its
   ground a dozen slabs at a time till the gold is dug; a target whose tunnel is blocked (a foe's ground on the way, no
   way through) is let be for KAI_TRIED_TURNS. No gold at all: it is dry and explores outwards below its reserve too
   (kai_world_explore). Not saved (timers and a target found again). */
#define KAI_PROSPECT_R 90
#define KAI_PROSPECT_GAP (20 * 10)
#define KAI_PROSPECT_MARKS 8
#define KAI_TRIED 16
#define KAI_TRIED_TURNS (20 * 60 * 10)
static GameTurn kai_prospect_look[PLAYERS_MAX];
static int64_t kai_prospect_at[PLAYERS_MAX][2]; /* its target (world slab) */
static TbBool kai_prospect_has[PLAYERS_MAX];
static int64_t kai_tried_w[PLAYERS_MAX][KAI_TRIED][2];
static GameTurn kai_tried_t[PLAYERS_MAX][KAI_TRIED];
static uint8_t kai_tried_n[PLAYERS_MAX];

static TbBool kai_tried_has(PlayerNumber p, MapSlabCoord x, MapSlabCoord y)
{
    int64_t wx, wy;
    world_slab_to_world(x, y, &wx, &wy);
    const GameTurn now = game.play_gameturn;
    for (int k = 0; k < KAI_TRIED; k++)
    {
        const GameTurn t = kai_tried_t[p][k];
        if ((t == 0) || (now < t) || ((GameTurnDelta)(now - t) >= KAI_TRIED_TURNS))
            continue;
        const int64_t ddx = kai_tried_w[p][k][0] - wx, ddy = kai_tried_w[p][k][1] - wy;
        if ((ddx >= -3) && (ddx <= 3) && (ddy >= -3) && (ddy <= 3))
            return true;
    }
    return false;
}

static void kai_tried_add(PlayerNumber p, MapSlabCoord x, MapSlabCoord y)
{
    const int k = kai_tried_n[p]++ % KAI_TRIED;
    world_slab_to_world(x, y, &kai_tried_w[p][k][0], &kai_tried_w[p][k][1]);
    kai_tried_t[p][k] = max((GameTurn)game.play_gameturn, (GameTurn)1);
}

static TbBool kai_prospect_ok(PlayerNumber p, MapSlabCoord x, MapSlabCoord y)
{
    const struct SlabMap *slb = get_slabmap_block(x, y);
    return !slabmap_block_invalid(slb) && ((slb->kind == SlbT_GOLD) || (slb->kind == SlbT_DENSEGOLD)) && world_slab_loaded(x, y) &&
        !kai_eco_foe_ground(p, x, y, KAI_DANGER_R, true) && !kai_tried_has(p, x, y);
}

static void kai_prospect(PlayerNumber p, const struct Coord3d *heart, const struct Dungeon *dungeon)
{
    const GameTurn now = game.play_gameturn;
    if ((kai_prospect_look[p] != 0) && (now >= kai_prospect_look[p]) && ((GameTurnDelta)(now - kai_prospect_look[p]) < KAI_PROSPECT_GAP))
        return;
    kai_prospect_look[p] = max(now, (GameTurn)1);
    const long need = kai_eco[p].reserve;
    if ((long)dungeon->total_money_owned >= need)
    {
        kai_prospect_dry[p] = false;
        kai_prospect_has[p] = false;
        return;
    }
    const MapSlabCoord hx = subtile_slab(heart->x.stl.num), hy = subtile_slab(heart->y.stl.num);
    const int r = KAI_PROSPECT_R;
    MapSlabCoord bx = 0, by = 0;
    TbBool have = false;
    /* its target still: on with its tunnel */
    if (kai_prospect_has[p] && world_engine_slab(kai_prospect_at[p][0], kai_prospect_at[p][1], &bx, &by) && kai_prospect_ok(p, bx, by))
        have = true;
    if (!have)
    {
        kai_prospect_has[p] = false;
        /* gold marked near enough already: its Imps have that to dig */
        long marks = 0;
        const long tasks = min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT);
        for (long k = 0; k < tasks; k++)
        {
            const struct MapTask *mtask = &dungeon->task_list[k];
            if (mtask->kind != SDDigTask_MineGold)
                continue;
            const long mx = (long)subtile_slab(stl_num_decode_x(mtask->coords)) - hx, my = (long)subtile_slab(stl_num_decode_y(mtask->coords)) - hy;
            if (mx * mx + my * my <= (long)r * r)
                marks++;
        }
        if (marks >= KAI_PROSPECT_MARKS)
            return;
        long best = LONG_MAX;
        for (int dy = -r; dy <= r; dy++)
            for (int dx = -r; dx <= r; dx++)
            {
                const long d = (long)dx * dx + (long)dy * dy;
                if ((d >= best) || (d > (long)r * r))
                    continue;
                const struct SlabMap *slb = get_slabmap_block(hx + dx, hy + dy);
                if (slabmap_block_invalid(slb) || ((slb->kind != SlbT_GOLD) && (slb->kind != SlbT_DENSEGOLD)))
                    continue;
                if ((find_from_task_list(p, get_subtile_number(slab_subtile_center(hx + dx), slab_subtile_center(hy + dy))) >= 0) ||
                    !kai_prospect_ok(p, hx + dx, hy + dy))
                    continue;
                best = d;
                bx = hx + dx;
                by = hy + dy;
            }
        if (best == LONG_MAX)
        {
            if (!kai_prospect_dry[p])
                SYNCLOG("Keeper AI: player %d is short of gold (%ld, needs %ld) and finds none within %d slabs its Imps may dig: "
                    "it explores outwards", (int)p, (long)dungeon->total_money_owned, need, r);
            kai_prospect_dry[p] = true;
            return;
        }
    }
    kai_prospect_dry[p] = false;
    struct Coord3d to, edge;
    to.x.val = subtile_coord_center(slab_subtile_center(bx));
    to.y.val = subtile_coord_center(slab_subtile_center(by));
    to.z.val = 0;
    int marked = 0;
    char stop = 'n';
    if (kai_floor_nearest(p, bx, by, 40, &edge) || kai_edge_toward(p, heart, &to, &edge))
    {
        marked = kai_mark_tunnel(p, &edge, &to);
        stop = kai_tunnel_stop;
    }
    if ((stop == '!') || (stop == 'w') || (stop == 'n'))
    {
        kai_tried_add(p, bx, by);
        kai_prospect_has[p] = false;
        SYNCLOG("Keeper AI: player %d lets the gold at engine slab (%d,%d) be for now: %s", (int)p, (int)bx, (int)by,
            (stop == '!') ? "a foe's ground on the way" : (stop == 'w') ? "no way through" : "no ground of its own towards it");
        return;
    }
    int gold = 0;
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++)
        {
            const struct SlabMap *slb = get_slabmap_block(bx + dx, by + dy);
            if (!slabmap_block_invalid(slb) && ((slb->kind == SlbT_GOLD) || (slb->kind == SlbT_DENSEGOLD)) &&
                (find_from_task_list(p, get_subtile_number(slab_subtile_center(bx + dx), slab_subtile_center(by + dy))) < 0) &&
                !kai_eco_foe_ground(p, bx + dx, by + dy, KAI_DANGER_R, true) && kai_tag(p, bx + dx, by + dy))
                gold++;
        }
    if (!have)
    {
        kai_prospect_has[p] = true;
        world_slab_to_world(bx, by, &kai_prospect_at[p][0], &kai_prospect_at[p][1]);
        SYNCLOG("Keeper AI: player %d is short of gold (%ld, needs %ld): it digs to gold at engine slab (%d,%d), %ld slabs out "
            "(%d gold slabs, %d tunnel slabs marked)", (int)p, (long)dungeon->total_money_owned, need, (int)bx, (int)by,
            (long)sqrt((double)((bx - hx) * (bx - hx) + (by - hy) * (by - hy))), gold, marked);
    }
}

/** One wounded creature, not fighting, not resting, carried to its lair. */
static void kai_assist_wounded(struct Computer2 *comp, PlayerNumber p)
{
    if (is_task_in_progress(comp, CTT_MoveCreatureToPos) || is_task_in_progress_using_hand(comp))
        return;
    struct Dungeon *dungeon = comp->dungeon;
    long guard = 0;
    for (ThingIndex i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        struct Thing *t = thing_get(i);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if (world_assist_locked(t) || world_champion_is(t) || (t->alloc_flags & TAlF_IsControlled) ||
            (get_creature_health_permil(t) >= KAI_WOUNDED_PM) || (cctrl->combat_flags != 0) || (cctrl->lairtng_idx <= 0) ||
            creature_is_sleeping(t) || (get_creature_state_besides_interruptions(t) == CrSt_CreatureGoingHomeToSleep))
            continue;
        const int state = get_creature_state_type(t);
        if (state == CrStTyp_Feed || state == CrStTyp_GetsSalary || state == CrStTyp_Sleep ||
            hunger_is_creature_hungry(t) || cctrl->paydays_owed || creature_is_called_to_arms(t))
            continue;
        const struct Thing *lair = thing_get(cctrl->lairtng_idx);
        if (!world_assist_can_carry_to_lair(t, lair))
            continue;
        if (create_task_move_creature_to_subtile(comp, t, lair->mappos.x.stl.num, lair->mappos.y.stl.num, CrSt_CreatureGoingHomeToSleep))
        {
            if (kai_logging())
                SYNCLOG("Keeper AI: player %d's assistant carries wounded %s index %d to its lair", (int)p, thing_model_name(t), (int)t->index);
            return;
        }
    }
}

TbBool world_assist_work_face(PlayerNumber p, MapSlabCoord x, MapSlabCoord y)
{
    /* The planner checked that the face is revealed and connected.
     * Keep the player's jobs and the diggers' safety margin. */
    /* mp: server */
    if (netstate_is_client() || !world_keeper_ai_is_assistant(p) || kai_marks_count(p)>=MAPTASKS_COUNT-24 ||
        kai_eco_foe_ground(p,x,y,KAI_DANGER_R,true) || !world_assist_safe_route(p,x,y,INT64_MAX,INT64_MAX))
        return false;
    return kai_tag(p,x,y);
}

/* Search from the nearest owned floor. Only revealed obstacles affect
 * the search. Fog and frozen slabs cost one step of exploration, and are
 * validated by the normal digging machinery as the world opens up. */
static void kai_route_branch(struct Computer2 *comp, PlayerNumber p, const struct AssistOrders *o, int branch, int budget)
{
    MapSlabCoord tx,ty;
    if (!o->dig || kai_marks_count(p)>=MAPTASKS_COUNT-24 ||
        (!world_engine_slab(o->x,o->y,&tx,&ty) && !world_engine_slab_unloaded(o->x,o->y,&tx,&ty))) return;
    enum { R = 20, N = 2*R+1, CENTER = R*N+R };
    static const int step[4] = {1,-1,N,-N};
    int16_t from[N*N] = {0}, queue[N*N];
    MapSlabCoord sx,sy;
    if (!world_engine_slab(o->edge_x,o->edge_y,&sx,&sy)) return;
    const int ox=sx-R,oy=sy-R;
    const TbBool bridge=is_room_available(p,RoK_BRIDGE) &&
        comp->dungeon->total_money_owned-world_pentagram_room_cost(p,RoK_BRIDGE,get_room_kind_stats(RoK_BRIDGE)->cost)>=o->reserve;
    int space = world_assist_mark_space(p);
    if (o->local_work) space-=7;
    space=min(space,budget);
    if (space<=0) return;
    int n = 1, best = CENTER, distance = abs(ox+R-tx)+abs(oy+R-ty);
    TbBool open_wall=o->first || o->prospect;
retry_exit:
    queue[0] = CENTER;
    from[CENTER] = -1;
    for (int j = 0; j < n && distance; ++j)
    {
        const int u = queue[j];
        for (int k = 0; k < 4; ++k)
        {
            const int v = u+step[k];
            if (v < 0 || v >= N*N || from[v] || abs(v%N-u%N) > 1) continue;
            const int x = ox+v%N, y = oy+v/N;
            if (u==CENTER && (o->step_x || o->step_y) && (x!=sx+o->step_x || y!=sy+o->step_y)) continue;
            if (x < 1 || y < 1 || slab_subtile_center(x) >= game.map_subtiles_x ||
                slab_subtile_center(y) >= game.map_subtiles_y || world_apart_engine_slab(x,y)) continue;
            if (!world_assist_safe_route(p,x,y,o->x,o->y)) continue;
            if (world_slab_loaded(x,y) && subtile_revealed(slab_subtile_center(x),slab_subtile_center(y),p))
            {
                const struct SlabMap *s = get_slabmap_block(x,y);
                if ((kai_undiggable(s) && !(bridge && s->kind==SlbT_LAVA)) ||
                    (slab_kind_is_door(s->kind) && subtile_has_locked_door(slab_subtile_center(x),slab_subtile_center(y))) ||
                    (slabmap_owner(s)!=p && slabmap_owner(s)!=game.neutral_player_num) ||
                    (slab_kind_is_fortified_wall(s->kind) && (!open_wall || slabmap_owner(s)!=p)) ||
                    (vault_dirt(s->kind) && vault_false_wall(x,y) &&
                     !(o->passage && x==tx && y==ty))) continue;
                if (kai_eco_foe_ground(p,x,y,KAI_DANGER_R,true)) continue;
            }
            from[v] = u+1;
            queue[n++] = v;
            const int d = abs(x-tx)+abs(y-ty);
            if (d < distance) { distance = d; best = v; }
        }
    }
    if (best==CENTER && o->exit_wall && !open_wall)
    {
        /* Preserve every wall if an open route exists. An established
         * Aggressive dungeon can make one exit to a known objective. */
        open_wall=true;
        memset(from,0,sizeof(from));
        n=1;
        goto retry_exit;
    }
    TbBool pending=false;
    if (best==CENTER && kai_logging())
        SYNCLOG("Assist player %d blocked at road end, %d accessible, exit %d",(int)p,n,open_wall);
    n = 0;
    for (int v = best; v != CENTER; v = from[v]-1)
        queue[n++] = v;
    int tagged = 0;
    while (n && space)
    {
        const int v = queue[--n], x = ox+v%N, y = oy+v/N;
        if (world_slab_loaded(x,y) && subtile_revealed(slab_subtile_center(x),slab_subtile_center(y),p))
        {
            const struct SlabMap *s = get_slabmap_block(x,y);
            if (bridge && (s->kind==SlbT_LAVA || s->kind==SlbT_WATER) && can_build_room_at_slab(p,RoK_BRIDGE,x,y))
            {
                if (try_game_action(comp,p,GA_PlaceRoom,0,slab_subtile_center(x),slab_subtile_center(y),1,RoK_BRIDGE)>Lb_OK)
                {
                    pending=true;
                    SYNCLOG("Assist player %d built a bridge on its route",(int)p);
                }
                break;
            }
            if (s->kind==SlbT_LAVA) break;
            if (s->room_index > 0 || s->kind == SlbT_CLAIMED || slab_kind_is_unowned_floor(s->kind) ||
                s->kind == SlbT_WATER || slab_kind_is_door(s->kind)) continue;
        }
        const TbBool wall=world_slab_loaded(x,y) && subtile_revealed(slab_subtile_center(x),slab_subtile_center(y),p) &&
            slab_kind_is_fortified_wall(get_slabmap_block(x,y)->kind);
        if (kai_tag(p,x,y))
        {
            /* A Gem route ends on its future Treasury plot. Only an
             * actual ore face may outlive this approach. */
            const TbBool face=o->mine && x==tx && y==ty && world_slab_loaded(x,y) &&
                subtile_revealed(slab_subtile_center(x),slab_subtile_center(y),p) &&
                (get_slabmap_block(x,y)->kind==SlbT_GOLD || get_slabmap_block(x,y)->kind==SlbT_DENSEGOLD);
            world_assist_mark(p,x,y,face ? 3 : branch);
            space--;
            tagged++;
        }
        else if (!pending && !branch)
            pending=world_slab_loaded(x,y) ? find_from_task_list_by_slab(p,x,y)>=0 : world_dig_mark_held(x,y,p);
        if (wall) break;
    }
    if (!branch) world_assist_route_blocked(p,best==CENTER,!tagged && !pending);
    if (kai_logging() || tagged)
        SYNCLOG("Assist player %d route (%d,%d) to (%d,%d), %d marked, %d left to goal",
            (int)p,ox+R,oy+R,tx,ty,tagged,distance);
}

void world_assist_route(struct Computer2 *comp, PlayerNumber p, const struct AssistOrders *o)
{
    if (!o->dig) return;
    const int budget=12/(1+o->branches);
    kai_route_branch(comp,p,o,0,budget);
    for (int i=0;i<o->branches;++i)
    {
        const struct AssistBranch *r=&o->extra[i];
        const struct AssistOrders job={.x=r->x,.y=r->y,.edge_x=r->edge_x,.edge_y=r->edge_y,.dig=1,.reserve=o->reserve};
        kai_route_branch(comp,p,&job,r->site,budget);
    }
}

int world_assist_mode(PlayerNumber p)
{
    return kai_assist_mode(p);
}

static void kai_assist_think(PlayerNumber p, int mode)
{
    /* mp: server */
    if (netstate_is_client() || world_boss_player_away(p)) return;
    struct Computer2 *comp = get_computer_player(p);
    struct Thing *heartng = find_players_dungeon_heart(p);
    if (computer_player_invalid(comp) || dungeon_invalid(comp->dungeon) || !thing_exists(heartng))
        return;
    struct Dungeon *dungeon = comp->dungeon;
    if (mode != KaiA_Move) world_assist_clean(p,false); /* (its marks nothing reached in 3 minutes: the user, 2026-12-02) */
    /* why a room it may build is not built (the user, 2026-12-03: "Aggressive computer assist does not build the unlocked
       rooms"): every 3000 turns, each room-building process whose room is buildable and that the player has none of */
    if (mode != KaiA_Move)
    {
        const TbBool say = ((game.play_gameturn % 3000) < 64);
        const struct ComputerProcess *on = ((comp->ongoing_process > 0) && (comp->ongoing_process <= COMPUTER_PROCESSES_COUNT)) ?
            &comp->processes[comp->ongoing_process] : NULL;
        for (int i = 0; i <= COMPUTER_PROCESSES_COUNT; i++)
        {
            const struct ComputerProcess *cproc = &comp->processes[i];
            if (flag_is_set(cproc->flags, ComProc_ListEnd))
                break;
            if (cproc->func_check != cpfl_computer_check_any_room)
                continue;
            /* The human assistant has its own process list. Give its
             * Hatchery plan to the pool until living quarters unlock. */
            if (world_undead_player(p) && cproc != on)
            {
                struct ComputerProcess *plan = &comp->processes[i];
                /* Recruitment starts in the Graveyard. Give its first
                 * build the same precedence as early living quarters. */
                if (plan->process_configuration_value_4==RoK_GRAVEYARD &&
                    !dungeon->room_list_start[RoK_GRAVEYARD] && (dungeon->room_buildable[RoK_GRAVEYARD]&1))
                    plan->priority=max(plan->priority,100);
                if (plan->process_configuration_value_4 == RoK_GARDEN || plan->process_configuration_value_4 == RoK_BLOODY_POOL)
                    plan->process_configuration_value_4 = (dungeon->room_buildable[RoK_BLOODY_POOL]&1) &&
                        (!dungeon->room_list_start[RoK_BLOODY_POOL] || !(dungeon->room_buildable[RoK_GARDEN]&1)) ?
                        RoK_BLOODY_POOL : RoK_GARDEN;
            }
            const RoomKind rk = (RoomKind)cproc->process_configuration_value_4;
            if ((rk <= 0) || (rk >= game.conf.slab_conf.room_types_count) || ((dungeon->room_buildable[rk] & 1) == 0) ||
                !dungeon->room_resrchable[rk] || (get_room_slabs_count(p, rk) > 0))
                continue;
            if (say)
                SYNCLOG("Keeper AI: player %d's assistant has no %s yet: process %d flags 0x%x, last run %ld, gold %ld, "
                    "ongoing %s (flags 0x%x)", (int)p, room_code_name(rk), i, (unsigned)cproc->flags, (long)cproc->last_run_turn,
                    (long)dungeon->total_money_owned, (on != NULL) ? on->name : "none", (on != NULL) ? (unsigned)on->flags : 0u);
            /* a room it may build and has none of, its process left "done" (0x8: the processes are set up when the
               assistant is switched on, and a room learnt later from a book found it shut, test ag2): opened again as
               KeeperFX does when a room is lost (computer_event_check_rooms_full's reset), unless it is being built */
            struct ComputerProcess *wp = &comp->processes[i];
            if (((game.play_gameturn % 600) < 64) && /* (at most every 30 s: a room it can't place fails again) */
                any_flag_is_set(wp->flags, (ComProc_Unkn0008 | ComProc_Unkn0004 | ComProc_Unkn0001)) &&
                !flag_is_set(wp->flags, ComProc_Unkn0020) && (on != wp))
            {
                clear_flag(wp->flags, (ComProc_Unkn0008 | ComProc_Unkn0004 | ComProc_Unkn0001));
                wp->last_run_turn = 0;
                SYNCLOG("Keeper AI: player %d's assistant opens its %s process again (it has none and may build one)", (int)p,
                    room_code_name(rk));
            }
        }
    }
    struct KaiState *ks = &kai[p];
    if (!ks->used || (ks->personality != (uint8_t)kai_assist_persona[mode]))
    {
        memset(ks, 0, sizeof(*ks));
        ks->used = 1;
        ks->target = -1;
        ks->personality = (uint8_t)kai_assist_persona[mode];
        SYNCLOG("Keeper AI: player %d's computer assistant: %s", (int)p, kai_assist_names[mode]);
    }
    const struct Coord3d heart = heartng->mappos;
    static struct KaiView v;
    kai_look(p, &heart, &v);
    const struct AssistOrders orders = world_assist_plan(p, mode, comp, &heart,
        v.home_d2 == LONG_MAX ? NULL : &v.home_pos);
    const TbBool builds = (mode != KaiA_Move);
    if (builds)
    {
        /* its Imps: carried out of danger, made up to the limit with gold kept back */
        kai_eco_scan_foes(p, &heart);
        kai_eco_rescue(p, comp, &heart);
        const int cap = world_pentagram_imp_cap(p, world_imp_cap_base(p));
        const int imps = (int)dungeon->num_active_diggers;
        const int want = min(cap, max(6, 6 + (int)(dungeon->total_area / 30)));
        const long price = is_power_available(p, PwrK_MKDIGGER) ? compute_power_price(p, PwrK_MKDIGGER, 0) : LONG_MAX / 2;
        const TbBool afford = (dungeon->total_money_owned - price >= orders.reserve) ||
            ((imps < 4) && (dungeon->total_money_owned >= price)); /* (its last Imps: below the reserve too) */
        if ((imps < want) && afford &&
            xy_walkable(heart.x.stl.num, heart.y.stl.num, p) && !kai_eco_foe_near(p, heart.x.stl.num, heart.y.stl.num, KAI_FOE_R))
            try_game_action(comp, p, GA_UseMkDigger, 0, heart.x.stl.num, heart.y.stl.num, 1, 1);
        /* Strategic prospecting shares the dig budget. Keep a small
         * local income alongside the first Portal and ordinary building. */
        if (!orders.urgent && orders.phase!=AsRecover && !orders.prospect && !orders.mine &&
            dungeon->total_money_owned < orders.reserve + (orders.first ? 500 : 4000))
            kai_assist_gold(p, &heart, dungeon);
        if (orders.fortify)
        {
            struct Coord3d front = heart;
            MapSlabCoord x, y;
            if (world_engine_slab(orders.front_x, orders.front_y, &x, &y))
            {
                front.x.val = subtile_coord_center(slab_subtile_center(x));
                front.y.val = subtile_coord_center(slab_subtile_center(y));
            }
            kai_fortify(comp, ks, p, &heart, &front, orders.urgent);
        }
        world_assist_route(comp,p,&orders);
    }
    /* Defensive: a Call To Arms on the intruders when the game reports a breach or an attack on the Heart, nothing else
       (no drops). The user, 2026-12-02: it "at some point stops responding to dungeon heart attacks": it answered only
       the minute after a breach, and a raid that reached the Heart later got nothing. */
    if (mode == KaiA_Defensive)
    {
        if (!kai_breach_known[p])
        {
            kai_breach_seen[p] = dungeon->times_broken_into; /* (a load's or a new world's count: no breach now) */
            kai_breach_known[p] = 1;
        }
        else if (dungeon->times_broken_into != kai_breach_seen[p])
        {
            kai_breach_seen[p] = dungeon->times_broken_into;
            kai_breach_until[p] = game.play_gameturn + KAI_BREACH_TURNS;
            SYNCLOG("Keeper AI: player %d's dungeon is breached: its Defensive assistant may call to arms", (int)p);
        }
        const TbBool heart_attacked = event_exists(get_event_of_type_for_player(EvKind_HeartAttacked, p)) && (v.home_d2 != LONG_MAX);
        if (heart_attacked)
        {
            if (game.play_gameturn >= kai_breach_until[p])
                SYNCLOG("Keeper AI: player %d's Heart is attacked: its Defensive assistant may call to arms", (int)p);
            kai_breach_until[p] = game.play_gameturn + KAI_BREACH_TURNS;
        }
        /* no Call To Arms yet (a grade 2 book in endless worlds): fighters dropped at the attacked Heart, nowhere else */
        if (heart_attacked && !is_power_available(p, PwrK_CALL2ARMS) && !is_task_in_progress(comp, CTT_MoveCreaturesToDefend))
        {
            struct Coord3d drop = v.home_pos;
            if (!can_drop_thing_here_as(drop.x.stl.num, drop.y.stl.num, p, 0, true))
                kai_edge_toward(p, &heart, &v.home_pos, &drop);
            kai_assist_calling = true;
            if (create_task_move_creatures_to_defend(comp, &drop, kai_free_fighters(&v, 70), 0))
                SYNCLOG("Keeper AI: player %d's assistant drops fighters at its attacked Heart, engine slab (%d,%d) (no Call To Arms)",
                    (int)p, (int)subtile_slab(drop.x.stl.num), (int)subtile_slab(drop.y.stl.num));
            kai_assist_calling = false;
        }
        if ((v.home_d2 != LONG_MAX) && (game.play_gameturn < kai_breach_until[p]) &&
            !is_task_in_progress(comp, CTT_MagicCallToArms) && computer_able_to_use_power(comp, PwrK_CALL2ARMS, 0, 1))
        {
            struct Coord3d at = v.home_pos;
            kai_assist_calling = true;
            if (create_task_magic_battle_call_to_arms(comp, &at, KAI_CTA_TURNS, kai_free_fighters(&v, 70)))
                SYNCLOG("Keeper AI: player %d's assistant calls to arms against the breach at engine slab (%d,%d)", (int)p,
                    (int)subtile_slab(at.x.stl.num), (int)subtile_slab(at.y.stl.num));
            else
                SYNCLOG("Keeper AI: player %d's assistant could not make its Call To Arms task", (int)p);
            kai_assist_calling = false;
        } else
        if ((v.home_d2 != LONG_MAX) && (game.play_gameturn < kai_breach_until[p]) &&
            ((game.play_gameturn - kai_breach_said[p]) >= 20 * 30))
        {
            kai_breach_said[p] = game.play_gameturn;
            SYNCLOG("Keeper AI: player %d's assistant cannot call to arms: %s", (int)p,
                is_task_in_progress(comp, CTT_MagicCallToArms) ? "its Call To Arms task is still running" :
                !is_power_available(p, PwrK_CALL2ARMS) ? "it does not have Call To Arms" : "not enough gold or mana");
        }
    }
    /* Do not follow the Defensive response or a split defence with
     * another order to send the whole army to one entrance. */
    if (orders.split) return;
    if ((mode == KaiA_Aggressive || mode == KaiA_Move) && (v.home_d2 != LONG_MAX))
    {
        kai_defend(comp, ks, &v, p);
        return;
    }
    if (mode != KaiA_Build)
    {
        kai_assist_wounded(comp, p);
        world_captives_think(comp, p, v.home_d2 != LONG_MAX, false, 0);
    }
}

/******************************************************************************/
/* The Pentagram for enemy keepers (the user, 2026-12-01: "Same tree, same XP, spent by personality"; their Imps stayed
   at 13 for good). XP comes from the same events as a human's (world_pentagram_xp lets a world keeper's seat earn: raids
   beaten, wild creatures, Hearts, room and spell levels) and from its days asleep (world_keeper_ai_woke); each free point
   is spent at once (world_pentagram_ai_spend): Swarm, the Imp limit, first for every keeper, then its personality's Foci.
   A world keeper lends its seat out while it sleeps, so its XP is kept by the keeper (kai_xp, the world extra KXP1) and
   its web learnt again from it, the same way, when it takes a seat again. */

/* each personality's Foci, best first: 0 Dominion, 1 Tyranny, 2 Dark Arts, 3 Nightfall, 4 Conquest, 5 Warband,
   6 Bulwark, 7 Artifice, 8 Delving, 9 Avarice */
static const int8_t kai_pent_foci[KaiP_COUNT][4] = {
    {5, 4, 3, 6}, /* the Warlord: Warband, Conquest, Nightfall, Bulwark */
    {4, 1, 5, 3}, /* the Bully: Conquest, Tyranny, Warband, Nightfall */
    {6, 7, 2, 9}, /* the Turtle: Bulwark, Artifice, Dark Arts, Avarice */
    {9, 8, 0, 6}, /* the Collector: Avarice, Delving, Dominion, Bulwark */
    {1, 0, 2, 6}, /* the Torturer: Tyranny, Dominion, Dark Arts, Bulwark */
    {4, 3, 9, 5}, /* the Opportunist: Conquest, Nightfall, Avarice, Warband */
    {0, 9, 6, 2}, /* the Diplomat: Dominion, Avarice, Bulwark, Dark Arts */
};

static uint32_t kai_xp[KAI_XP_KEEPERS]; /* each world keeper's XP while it holds no seat (by its record's index) */

TbBool world_keeper_ai_earns_xp(PlayerNumber plyr_idx)
{
    if (!world_mode_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX) || (plyr_idx == PLAYER_GOOD) ||
        (plyr_idx == game.neutral_player_num) || world_player_is_human(plyr_idx))
        return false;
    struct WorldKeeperInfo wi;
    return world_keeper_of_player(plyr_idx, &wi) && wi.set_up;
}

/** Test switch KFX_KAI_XP=n: every world keeper with less has n XP (its points spent at once). */
static void kai_test_xp(PlayerNumber p)
{
    static long want = -2;
    if (want == -2)
    {
        const char *v = getenv("KFX_KAI_XP");
        want = (v != NULL) ? atol(v) : -1;
    }
    if ((want > 0) && (world_player_xp(p) < (uint32_t)want))
    {
        SYNCLOG("Keeper AI: test: player %d given XP up to %ld", (int)p, want);
        world_set_player_xp(p, (uint32_t)want);
    }
}

/** The human keeper whose Heart is nearest p's (-1: none). */
static PlayerNumber kai_nearest_human(PlayerNumber p)
{
    const struct Thing *mine = find_players_dungeon_heart(p);
    if (!thing_exists(mine))
        return -1;
    PlayerNumber h = -1;
    int64_t best = INT64_MAX;
    for (PlayerNumber q = 0; (q < PLAYERS_COUNT) && (q < PLAYERS_MAX); q++)
    {
        if (!world_player_is_human(q) || !player_exists(get_player(q)))
            continue;
        const struct Thing *hh = world_keeper_ai_known_heart(p, q);
        if (!thing_exists(hh))
            continue;
        const int64_t dx = (int64_t)hh->mappos.x.stl.num - mine->mappos.x.stl.num;
        const int64_t dy = (int64_t)hh->mappos.y.stl.num - mine->mappos.y.stl.num;
        if (dx * dx + dy * dy < best)
        {
            best = dx * dx + dy * dy;
            h = q;
        }
    }
    return h;
}

/******************************************************************************/
/* Enemy keepers' growth (the user, 2026-12-11):
 *   - "Every 10th day after encountering an Enemy Keeper, it will receive 2 Levels. Uses the extra points into its Skill
 *     Tree, randomly, not just on the skills that were mirrored from the Player. Their training room gains 2 levels,
 *     their spells and traps also gain 2 levels. These Levels stop at each kind's maximum level."
 *   - "Enemy Keepers in the first 3 circles ... receive +1 level on everything on top of the mirrored gains from Player
 *     on encounter. From circle 4 to 6 gains 2 levels. From 7 to 9 gains 3 levels."
 * A keeper meets a human the first time the brain thinks for it with a human keeper about (its seat set up and awake):
 * that world day is kept by the keeper (its record, KGR1), with its grants. Its level
 * is the nearest human's (as since 2026-12-02) plus its circle's levels plus 2 a grant; those levels' Ability Points go
 * anywhere in the web at random, the rest by its personality. Its rooms, spells, traps and doors are at least the
 * human's levels plus its circle's (Training Room, spells and traps 2 more a grant too), each at most its top: Amenity
 * levels follow the player as its unlocks do. Only its own Portals set its creature cap (world_stream.c). */
#define KGR_DAYS 10      /* a grant every this many world days after they met ... */
#define KGR_LEVELS 2     /* ... of this many levels */
#define KGR_OVER_MAX 3   /* its levels over the human's, at most (2026-12-12: a soft cap) */
struct KgrKeeper {
    int32_t met_day;     /* the world day it met a human keeper (0: not yet) */
    uint8_t grants;      /* grants given */
    uint8_t reserved[3]; /* KGR1 formerly stored the human's creature cap here. Ignore it on load. */
};
static struct KgrKeeper kgr[KAI_XP_KEEPERS];
static uint16_t kgr_random[PLAYERS_MAX]; /* the seat's web: points spent at random (its bonus levels') */
static uint8_t kgr_extra[PLAYERS_MAX];   /* the seat's keeper: its levels over the human's (last thought) */

static struct KgrKeeper *kgr_of(PlayerNumber p)
{
    struct WorldKeeperInfo wi;
    if (!world_keeper_of_player(p, &wi) || (wi.index < 0) || (wi.index >= KAI_XP_KEEPERS))
        return NULL;
    return &kgr[wi.index];
}

/** The levels its circle gives: 1 in the first three, 2 in the 4th to 6th, 3 in the 7th to 9th. */
static int kgr_circle_levels(PlayerNumber p, int *circle)
{
    const struct Thing *heartng = find_players_dungeon_heart(p);
    int c = 1;
    if (thing_exists(heartng))
        c = world_circle_at_engine_slab(subtile_slab(heartng->mappos.x.stl.num), subtile_slab(heartng->mappos.y.stl.num));
    if (circle != NULL)
        *circle = c;
    return (c <= 3) ? 1 : (c <= 6) ? 2 : 3;
}

/** Its meeting and grants brought up to date; the levels over human h's: all (everything) and grow (its Training Room,
 *  spells and traps, and its level). */
static void kgr_update(PlayerNumber p, PlayerNumber h, int *all, int *grow)
{
    *all = 0;
    *grow = 0;
    struct KgrKeeper *g = kgr_of(p);
    if ((g == NULL) || (h < 0))
        return;
    const long today = max(1L, world_day_number());
    int circle = 1;
    const int circle_levels = kgr_circle_levels(p, &circle);
    if (g->met_day <= 0)
    {
        g->met_day = (int32_t)today;
        g->grants = 0;
        SYNCLOG("Keeper AI: player %d meets player %d on day %ld: in circle %d, +%d levels on everything",
            (int)p, (int)h, today, circle, circle_levels);
    }
    const long due = min((today - g->met_day) / KGR_DAYS, 200L);
    if (due > (long)g->grants)
    {
        SYNCLOG("Keeper AI: player %d, day %ld (%ld days since it met a keeper): +%d levels (%ld grants)", (int)p, today,
            today - g->met_day, KGR_LEVELS * (int)(due - g->grants), due);
        g->grants = (uint8_t)due;
    }
    *all = circle_levels;
    *grow = KGR_LEVELS * (int)g->grants;
    /* (2026-12-12, the user: "This needs a soft cap of max 3 levels above Player's level. That cap increases as Player's
       level increases."): its circle's levels and its grants together at most KGR_OVER_MAX over the human's; the human's
       own level rises the cap. The grants still count (g->grants), so the cap holds them back and gives nothing more */
    if (*all > KGR_OVER_MAX)
        *all = KGR_OVER_MAX;
    if (*all + *grow > KGR_OVER_MAX)
        *grow = KGR_OVER_MAX - *all;
}

void world_keeper_ai_growth_reset(void)
{
    memset(kgr, 0, sizeof(kgr));
    memset(kgr_random, 0, sizeof(kgr_random));
    memset(kgr_extra, 0, sizeof(kgr_extra));
}

size_t world_keeper_ai_growth_save_size(void)
{
    for (int k = 0; k < KAI_XP_KEEPERS; k++)
        if (kgr[k].met_day > 0)
            return 8 + sizeof(kgr) + sizeof(kgr_random);
    return 0;
}

void world_keeper_ai_growth_save(uint8_t *buf)
{
    const uint32_t n = KAI_XP_KEEPERS, np = PLAYERS_MAX;
    memcpy(buf, &n, 4);
    memcpy(buf + 4, &np, 4);
    memcpy(buf + 8, kgr, sizeof(kgr));
    memcpy(buf + 8 + sizeof(kgr), kgr_random, sizeof(kgr_random));
}

TbBool world_keeper_ai_growth_load(const uint8_t *buf, size_t len)
{
    world_keeper_ai_growth_reset();
    if (len < 8)
        return (len == 0);
    uint32_t n, np;
    memcpy(&n, buf, 4);
    memcpy(&np, buf + 4, 4);
    if (len < 8 + (size_t)n * sizeof(struct KgrKeeper) + (size_t)np * 2)
        return false;
    memcpy(kgr, buf + 8, (size_t)min((long)n, (long)KAI_XP_KEEPERS) * sizeof(struct KgrKeeper));
    memcpy(kgr_random, buf + 8 + (size_t)n * sizeof(struct KgrKeeper), (size_t)min((long)np, (long)PLAYERS_MAX) * 2);
    return true;
}

/** The user, 2026-12-02: "Let them level up as Player levels up ... as they level automatically, give them the appropriate
 *  skill points for them to fill in": a computer keeper's XP (so its level and its Ability Points) follows the human keeper
 *  nearest it; it earns none of its own (world_pentagram_xp) and its points are spent at once (kai_pent_spend). It never
 *  goes down (a keeper that had more keeps it). */
static void kai_follow_level(PlayerNumber p)
{
    const PlayerNumber h = kai_nearest_human(p);
    if (h < 0)
        return;
    /* (2026-12-11) its circle's levels and its grants' over the human's: its level, its rooms, spells and traps */
    int all = 0, grow = 0;
    kgr_update(p, h, &all, &grow);
    kgr_extra[p] = (uint8_t)min(all + grow, 255);
    const int raised = world_progress_keeper_raise(p, h, all, grow);
    if (raised > 0)
        SYNCLOG("Keeper AI: player %d: %d of its rooms, spells, traps and doors raised (player %d's levels, +%d, +%d more for"
            " its Training Room, spells and traps)", (int)p, raised, (int)h, all, grow);
    uint32_t xp = world_player_xp(h);
    if (all + grow > 0)
        xp = max(xp, world_pentagram_level_xp(world_player_level(h) + all + grow));
    if (world_player_xp(p) >= xp)
        return;
    const int was = world_player_level(p);
    world_set_player_xp(p, xp);
    if (world_player_level(p) != was)
        SYNCLOG("Keeper AI: player %d follows player %d's level: level %d (was %d), %d Ability Points", (int)p, (int)h,
            world_player_level(p), was, world_pentagram_total(p));
}

static void kai_pent_spend(PlayerNumber p, uint32_t id_hash)
{
    if (!world_mode_active() || (p < 0) || (p >= PLAYERS_MAX) || !kai[p].used || !world_keeper_ai_earns_xp(p))
        return;
    kai_follow_level(p);
    kai_test_xp(p);
    if (world_pentagram_free(p) <= 0)
        return;
    /* its bonus levels' points (2026-12-11): anywhere in the web, at random */
    const int owed = (int)kgr_extra[p] - (int)kgr_random[p];
    if (owed > 0)
    {
        const int r = world_pentagram_ai_spend_random(p, owed, id_hash ^ 0x6B677231u ^ (uint32_t)kgr_random[p] * 0x9E3779B9u);
        kgr_random[p] = (uint16_t)(kgr_random[p] + r);
        if (r > 0)
            SYNCLOG("Keeper AI: player %d spent %d Ability Point%s at random (its bonus levels'; %d so far)", (int)p, r,
                (r == 1) ? "" : "s", (int)kgr_random[p]);
        if (world_pentagram_free(p) <= 0)
            return;
    }
    const int n = world_pentagram_ai_spend(p, kai_pent_foci[kai[p].personality], 4, id_hash);
    if (n > 0)
        SYNCLOG("Keeper AI: player %d (%s, level %d) spent %d Ability Point%s: %d spent, %d free; Imp limit %d", (int)p,
            kai_traits[kai[p].personality].name, world_player_level(p), n, (n == 1) ? "" : "s", world_pentagram_spent(p),
            world_pentagram_free(p), world_pentagram_imp_cap(p, world_imp_cap_base(p)));
}

void world_keeper_ai_slot_taken(PlayerNumber plyr_idx, int k)
{
    if (!world_mode_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX) || (k < 0) || (k >= KAI_XP_KEEPERS))
        return;
    world_pentagram_seat_reset(plyr_idx, false);
    kgr_random[plyr_idx] = 0; /* (its web is learnt again: its bonus points go at random again) */
    world_set_player_xp(plyr_idx, kai_xp[k]);
    struct WorldKeeperInfo wi;
    if (!world_keeper_of_player(plyr_idx, &wi))
        return;
    kai_init(plyr_idx, wi.id_hash);
    if (kai_xp[k] > 0)
        SYNCLOG("Keeper AI: player %d takes keeper %d's %u XP back (level %d)", (int)plyr_idx, k, (unsigned)kai_xp[k],
            world_player_level(plyr_idx));
    kai_pent_spend(plyr_idx, wi.id_hash);
}

void world_keeper_ai_slot_released(PlayerNumber plyr_idx, int k)
{
    if (!world_mode_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return;
    if ((k >= 0) && (k < KAI_XP_KEEPERS))
        kai_xp[k] = world_player_xp(plyr_idx);
    /* the seat's next holder starts with none of it: XP, web, and the brain's state (its personality is the keeper's) */
    world_set_player_xp(plyr_idx, 0);
    world_pentagram_seat_reset(plyr_idx, false);
    kgr_random[plyr_idx] = 0;
    kgr_extra[plyr_idx] = 0;
    world_layout_forget(plyr_idx);
    memset(&kai[plyr_idx], 0, sizeof(kai[plyr_idx]));
}

void world_keeper_ai_xp_reset(void)
{
    memset(kai_xp, 0, sizeof(kai_xp));
}

size_t world_keeper_ai_xp_save_size(void)
{
    for (int k = 0; k < KAI_XP_KEEPERS; k++)
        if (kai_xp[k] != 0)
            return 4 + sizeof(kai_xp);
    return 0;
}

void world_keeper_ai_xp_save(uint8_t *buf)
{
    const uint32_t n = KAI_XP_KEEPERS;
    memcpy(buf, &n, 4);
    memcpy(buf + 4, kai_xp, sizeof(kai_xp));
}

TbBool world_keeper_ai_xp_load(const uint8_t *buf, size_t len)
{
    world_keeper_ai_xp_reset();
    if (len < 4)
        return false;
    uint32_t n;
    memcpy(&n, buf, 4);
    n = (uint32_t)min((long)n, (long)KAI_XP_KEEPERS);
    if (len < 4 + (size_t)n * 4)
        return false;
    memcpy(kai_xp, buf + 4, (size_t)n * 4);
    return true;
}

/******************************************************************************/
/* Saving (world extra KAI1) */
void world_keeper_ai_reset(void)
{
    memset(kai_amark, 0, sizeof(kai_amark));
    memset(kai_amark_w, 0, sizeof(kai_amark_w));
    memset(kai, 0, sizeof(kai));
    memset(kai_eco, 0, sizeof(kai_eco));
    memset(kai_mood_who, 0, sizeof(kai_mood_who));
    memset(kai_mood_when, 0, sizeof(kai_mood_when));
    memset(kai_set_side, 0, sizeof(kai_set_side));
    memset(kai_procs_stock, 0, sizeof(kai_procs_stock));
    memset(kai_war_wave, 0, sizeof(kai_war_wave));
    memset(kai_war_way, 0, sizeof(kai_war_way));
    memset(kai_war_help, 0, sizeof(kai_war_help));
    memset(kai_war_explore, 0, sizeof(kai_war_explore));
    memset(kai_war_explore_dir, 0, sizeof(kai_war_explore_dir));
    memset(kai_room_look, 0, sizeof(kai_room_look));
    memset(kai_room_gold, 0, sizeof(kai_room_gold));
    memset(kai_room_fail, 0, sizeof(kai_room_fail));
    memset(kai_explore_done, 0, sizeof(kai_explore_done));
    memset(kai_breach_until, 0, sizeof(kai_breach_until));
    memset(kai_breach_known, 0, sizeof(kai_breach_known));
    memset(kai_breach_said, 0, sizeof(kai_breach_said));
    memset(kai_gem_look, 0, sizeof(kai_gem_look));
    memset(kai_gem_said_s, 0, sizeof(kai_gem_said_s));
    memset(kai_gold_look, 0, sizeof(kai_gold_look));
    memset(kai_explore_done_n, 0, sizeof(kai_explore_done_n));
    world_captives_reset();
}

size_t world_keeper_ai_save_size(void)
{
    return 2 + sizeof(kai);
}

void world_keeper_ai_save(uint8_t *buf)
{
    buf[0] = (uint8_t)PLAYERS_MAX;
    buf[1] = (uint8_t)sizeof(struct KaiState);
    memcpy(buf + 2, kai, sizeof(kai));
}

TbBool world_keeper_ai_load(const uint8_t *buf, size_t len)
{
    world_keeper_ai_reset();
    if ((len < 2) || (buf[1] != (uint8_t)sizeof(struct KaiState)))
        return false;
    const int n = min((int)buf[0], PLAYERS_MAX);
    if (len < 2 + (size_t)n * sizeof(struct KaiState))
        return false;
    memcpy(kai, buf + 2, (size_t)n * sizeof(struct KaiState));
    return true;
}

#ifdef __cplusplus
}
#endif
