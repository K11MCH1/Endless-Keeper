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
 *     When a keeper wakes after being left alone it has grown: gold and more room for creatures (world_keeper_ai_woke).
 *
 *     Game state: it runs on the simulating machine (lockstep machines alike: no randomness of its own, only the game's
 *     state), and is saved (the world extra KAI1).
 *
 * Test hooks: KFX_WORLD_KAILOG=1 logs every thought; KFX_WORLD_KAIPERSONA=n gives every keeper personality n (0-6).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_keeper_ai.h"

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
#include "dungeon_data.h"
#include "game_legacy.h"
#include "map_data.h"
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
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
#define KAI_THINK 64                 /* turns between a keeper's thoughts */
#define KAI_HOME_R 20                /* slabs from its heart: home */
#define KAI_CONTACT_R 70             /* slabs from its heart: neighbours it reacts to */
#define KAI_REACH_R 120              /* slabs: hearts it may march on */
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

static void kai_look(PlayerNumber p, const struct Coord3d *heart, struct KaiView *v)
{
    memset(v, 0, sizeof(*v));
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
            if (!slabmap_block_invalid(n) && ((n->kind == SlbT_CLAIMED) || (n->kind == SlbT_PATH) || (n->room_index > 0)))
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
static int kai_eco_need_boost(PlayerNumber p, int r);
static void kai_eco_think(PlayerNumber p, struct Computer2 *comp, const struct Coord3d *heart, TbBool act);
static void kai_eco_scan_foes(PlayerNumber p, const struct Coord3d *heart);
static void kai_eco_rescue(PlayerNumber p, struct Computer2 *comp, const struct Coord3d *heart);

static int kai_mark_tunnel(PlayerNumber p, const struct Coord3d *from, const struct Coord3d *to)
{
    MapSlabCoord x = subtile_slab(from->x.stl.num), y = subtile_slab(from->y.stl.num);
    const MapSlabCoord tx = subtile_slab(to->x.stl.num), ty = subtile_slab(to->y.stl.num);
    /* a step at a time towards the target, round what can't be dug (four ways only: a creature can't squeeze between
       two corners), never back onto the last few slabs it went by */
    MapSlabCoord seen_x[24], seen_y[24];
    int seen_n = 0, seen_w = 0, marked = 0;
    char trail[KAI_TUNNEL + 1];
    int tn = 0, front_left = 12;
    static const int dx4[4] = {1, -1, 0, 0}, dy4[4] = {0, 0, 1, -1};
    for (int step = 0; (step < KAI_TUNNEL) && ((x != tx) || (y != ty)); step++)
    {
        int best = -1;
        long best_d = LONG_MAX;
        for (int k = 0; k < 4; k++)
        {
            const MapSlabCoord nx = x + dx4[k], ny = y + dy4[k];
            if (kai_undiggable(get_slabmap_block(nx, ny)))
                continue;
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
            break; /* (walled in by rock and its own trail: give up for now) */
        seen_x[seen_w] = x;
        seen_y[seen_w] = y;
        seen_w = (seen_w + 1) % 24;
        seen_n = min(seen_n + 1, 24);
        x += dx4[best];
        y += dy4[best];
        const struct SlabMap *ns = get_slabmap_block(x, y);
        /* only the front: the next dozen slabs still to dig (its Imps dig there together, not all along the way) */
        const TbBool solid = (ns->kind != SlbT_PATH) && (ns->kind != SlbT_CLAIMED) && (ns->kind != SlbT_WATER) &&
            (ns->room_index <= 0);
        TbBool tagged = false;
        if (solid && (front_left > 0) && kai_eco_keeper(p) && kai_eco_foe_ground(p, x, y, KAI_DANGER_R, true))
        {
            /* (the economy's rules: its Imps dig nothing beside a foe's ground it is not at war with) */
            if (tn < KAI_TUNNEL)
                trail[tn++] = '!';
            break;
        }
        if (solid && (front_left > 0))
        {
            front_left--;
            tagged = tag_blocks_for_digging_in_area(slab_subtile(x, 0), slab_subtile(y, 0), p);
        }
        if (tagged)
            marked++;
        if (tn < KAI_TUNNEL)
            trail[tn++] = tagged ? '+' : (ns->kind == SlbT_PATH) ? 'p' : (ns->kind == SlbT_CLAIMED) ? 'c' :
                (ns->kind == SlbT_EARTH) ? 'e' : (ns->room_index > 0) ? 'r' : 'o';
    }
    trail[tn] = 0;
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
    if (kai_logging())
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
    KaiN_Revealed = 0x20, KaiN_All = 0x1F };
static int kai_nurture_mask = KaiN_All;
static int kai_nurture_explore = 0; /* (non-zero: the liking for exploring instead of its personality's) */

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
    /* training, while there is gold for it (not under the economy's rules, 2026-11-30: "not force them to train"; its
       creatures train by themselves while its Training Room is open) */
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
            const int n = (gen != NULL) ? wg_structures_in(gen, hwx - KAI_EXPLORE_R, hwy - KAI_EXPLORE_R, hwx + KAI_EXPLORE_R,
                hwy + KAI_EXPLORE_R, (1u << WgT_Portal) | (1u << WgT_Reward), refs, 24) : 0;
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
    /* an outpost: raided when its army is strong enough for the guess of what guards it */
    if ((kai_nurture_mask & KaiN_Outpost) && world_mode_active() && (tr->outpost > 0) && ((ks->last_outpost == 0) || ((GameTurnDelta)(game.play_gameturn - ks->last_outpost) > KAI_EXPLORE_GAP * 2)))
    {
        ks->last_outpost = game.play_gameturn;
        int64_t wx, wy;
        world_slab_to_world(subtile_slab(heart->x.stl.num), subtile_slab(heart->y.stl.num), &wx, &wy);
        int64_t x0, y0, exw, eyw, hxw, hyw, gx, gy;
        int odx, ody;
        if (world_outpost_nearest(wx, wy, &x0, &y0, &exw, &eyw, &odx, &ody, &hxw, &hyw, &gx, &gy))
        {
            MapSlabCoord ex, ey;
            const long dx = (long)(exw - wx), dy = (long)(eyw - wy);
            /* the guess of what guards it: six Barbarians at the level of its own army's upper quarter */
            const ThingModel guard_kind = (ThingModel)max(1L, (long)get_id(creature_desc, "BARBARIAN"));
            const double guess = 6.0 * world_threat_power(guard_kind, v->army.upper);
            if ((dx * dx + dy * dy <= (long)KAI_EXPLORE_R * KAI_EXPLORE_R) && world_engine_slab(exw, eyw, &ex, &ey) &&
                (v->army.power * 100.0 >= guess * tr->outpost) && kai_eco_attack_ok(p))
            {
                struct Coord3d to;
                to.x.val = subtile_coord_center(slab_subtile_center(ex));
                to.y.val = subtile_coord_center(slab_subtile_center(ey));
                to.z.val = 0;
                kai_send_party(comp, p, heart, &to, kai_free_fighters(v, 50));
                SYNCLOG("Keeper AI: player %d (%s) raids the hero outpost at world slab (%ld,%ld)", (int)p, tr->name,
                    (long)exw, (long)eyw);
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

struct KaiRoomPlan {
    int8_t prio[KaiR_COUNT]; /* the room process's priority (KeeperFX picks the highest of those ready) */
    int8_t size[KaiR_COUNT]; /* slabs added to (or taken from) the side its needs give */
};

static const struct KaiRoomPlan kai_room_plans[KaiP_COUNT] = {
    /*                Tres Lair Hatc Libr Trai Work Pris Tort Barr Grav Temp */
    /* Warlord */   {{ 10,   9,   8,   5,  10,   4,   3,   2,   7,   2,   3}, { 0,  1,  1,  0,  2,  0,  0,  0,  1,  0,  0}},
    /* Bully */     {{ 10,   8,   8,   5,  10,   3,   4,   2,   6,   2,   3}, { 0,  0,  1,  0,  1,  0,  0,  0,  1,  0,  0}},
    /* Turtle */    {{ 10,   8,   7,   6,   6,  11,   3,   2,   1,   2,   5}, { 0, -1, -1,  0,  0,  2,  0,  0, -1,  0,  0}},
    /* Collector */ {{ 12,   7,   7,   9,   5,   6,   3,   2,   2,   2,   4}, { 2,  0,  0,  1,  0,  0,  0,  0,  0,  0,  0}},
    /* Torturer */  {{ 10,   8,   8,   5,   6,   4,  11,  11,   3,   6,   3}, { 0,  0,  0,  0,  0,  0,  1,  1,  0,  1,  0}},
    /* Opportunist*/{{ 10,   8,   8,   7,   7,   6,   3,   3,   4,   2,   3}, { 0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0}},
    /* Diplomat */  {{ 10,   8,   8,   7,   7,   6,   3,   3,   2,   2,   6}, { 0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0}},
};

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

/** How many of its creatures research (for the Library's size). */
static int kai_researchers(const struct Dungeon *dungeon)
{
    int n = 0;
    long guard = 0;
    for (ThingIndex i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        const struct Thing *t = thing_get(i);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        const struct CreatureModelConfig *crconf = creature_stats_get_from_thing(t);
        if ((crconf != NULL) && (crconf->research_value > 0))
            n++;
    }
    return n;
}

/** The side of the next room of a kind, from what the dungeon needs and its personality's liking. */
static int kai_room_side(const struct Dungeon *dungeon, int r, int personality, int own, int researchers)
{
    int side;
    switch (r)
    {
    case KaiR_Lair: side = (int)ceil(sqrt((double)max(9, (int)dungeon->max_creatures_attracted))); break;
    case KaiR_Hatchery: side = 3 + own / 8; break;
    case KaiR_Treasury: side = 3 + (int)(dungeon->total_money_owned / 8000); break;
    case KaiR_Library: side = 3 + researchers / 2; break;
    case KaiR_Training: case KaiR_Workshop: side = 4; break;
    default: side = 3; break;
    }
    side += kai_room_plans[personality].size[r];
    return max(3, min(side, (r == KaiR_Lair) ? 9 : 7));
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

static void kai_build_plan(struct Computer2 *comp, const struct KaiState *ks, const struct KaiView *v, PlayerNumber p)
{
    const struct Dungeon *dungeon = comp->dungeon;
    const int researchers = kai_researchers(dungeon);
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
        cproc->priority = kai_room_plans[ks->personality].prio[r] + kai_eco_need_boost(p, r);
        const TbBool rival = world_mode_active() && world_rivals_is_rival(p);
        const int side = rival ? kai_endgame_side[r] : kai_room_side(dungeon, r, ks->personality, v->own, researchers);
        if (kai_set_side[p][i] != side)
        {
            kai_set_side[p][i] = (uint8_t)side;
            cproc->process_configuration_value_2 = side;
            cproc->process_configuration_value_3 = ((r == KaiR_Hatchery) && !rival) ? side + 1 : side;
            if (kai_logging())
                SYNCLOG("Keeper AI: player %d (%s) plans its next %s at %dx%d, priority %d", (int)p,
                    kai_traits[ks->personality].name, kai_room_names[r], (int)cproc->process_configuration_value_2,
                    (int)cproc->process_configuration_value_3, (int)cproc->priority);
        }
    }
}

/* Its rooms laid out in plots (world_layout.c; the user, 2026-12-01: a neat dungeon as the campaign's keepers built,
   rooms sized to its creatures, carved bigger in place as it grows; no Barracks: they waste a creature's time). */
#define KAI_FULL_PCT 80 /* a room this full (of its capacity) is wanted a step bigger */

static int kai_assist_mode(PlayerNumber p);
static void kai_assist_think(PlayerNumber p, int mode);
/** The layout style of a keeper: from its record (world_layout_style_for), or KFX_WORLD_LAYOUT=n for every keeper. */
static int kai_layout_style(uint32_t id_hash)
{
    static int forced = -2;
    if (forced == -2)
    {
        const char *v = getenv("KFX_WORLD_LAYOUT");
        forced = (v != NULL) ? max(0, min(atoi(v), WlS_COUNT - 1)) : -1;
    }
    return (forced >= 0) ? forced : world_layout_style_for(id_hash);
}

static int kai_layout_wants(PlayerNumber p, const struct KaiState *ks, const struct Dungeon *dungeon, int own,
    struct WorldLayoutWant *wants)
{
    const struct KaiRoomPlan *plan = &kai_room_plans[ks->personality];
    const int researchers = kai_researchers(dungeon);
    const TbBool rival = world_mode_active() && world_rivals_is_rival(p);
    int order[KaiR_COUNT];
    for (int r = 0; r < KaiR_COUNT; r++)
        order[r] = r;
    for (int a = 0; a < KaiR_COUNT; a++)
        for (int b = a + 1; b < KaiR_COUNT; b++)
            if (plan->prio[order[b]] > plan->prio[order[a]])
            {
                const int t = order[a];
                order[a] = order[b];
                order[b] = t;
            }
    int n = 0;
    for (int k = 0; k < KaiR_COUNT; k++)
    {
        const int r = order[k];
        const RoomKind rkind = kai_room_kind(r);
        if ((r == KaiR_Barracks) || (rkind <= 0) || (plan->prio[r] < 3) || !is_room_available(p, rkind))
            continue;
        if (!world_keeper_ai_may_build_room(p, rkind) && !world_layout_kind_planned(p, rkind))
            continue; /* (the economy's pause: no new room; one begun is finished) */
        int side = rival ? kai_endgame_side[r] : kai_room_side(dungeon, r, ks->personality, own, researchers);
        const int have = world_layout_room_side(p, rkind);
        const int fill = world_layout_fill_pct(p, rkind);
        if ((have > 0) && (fill >= KAI_FULL_PCT) && (r != KaiR_Hatchery))
            side = max(side, have + 2); /* (not the Hatchery: its chickens fill it whatever its size; it goes by creatures) */
        if ((have == 0) && (fill < KAI_FULL_PCT) && (get_room_slabs_count(p, rkind) * 5 >= (long)side * side * 4) &&
            !world_layout_room_small(p, rkind))
            continue; /* (rooms of the kind it has elsewhere are big enough and not full: none in a plot yet) */
        wants[n].kind = rkind;
        wants[n].side = min(WORLD_LAYOUT_MAX_SIDE, side | 1);
        n++;
    }
    return n;
}

TbBool world_keeper_ai_layout_builds(PlayerNumber plyr_idx)
{
    /* (KeeperFX's own room building and expanding are off for the world's keepers: the plots are theirs) */
    if (!world_mode_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return false;
    if (kai_is_human(plyr_idx))
        return kai_assist_mode(plyr_idx) >= 0; /* (the player's assistant: its plots, 2026-12-01) */
    return world_keeper_of_player(plyr_idx, NULL);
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

/** KeeperFX's own digging (gold, entrances) stays off other keepers' ground too, unless it is assaulting. */
static void kai_keep_out(struct Computer2 *comp, PlayerNumber p)
{
    if (kai[p].stance == KaiS_Assault)
        return;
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
        if (!kai_foreign_near(p, x, y, KAI_KEEP_OUT / 2) && (!world_mode_active() || world_rivals_site_ok(p, x, y)))
            continue;
        SYNCLOG("Keeper AI: player %d drops its digging to engine slab (%d,%d): another keeper's ground", (int)p, (int)x, (int)y);
        remove_task(comp, ctask);
    }
}

/** Is the slab a corridor of its own (claimed, no room, at most two open sides)? opposite: its open sides face each
 *  other (a door fits). */
static TbBool kai_corridor(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, TbBool *opposite)
{
    const struct SlabMap *slb = get_slabmap_block(x, y);
    if (slabmap_block_invalid(slb) || (slb->kind != SlbT_CLAIMED) || (slabmap_owner(slb) != p) || (slb->room_index > 0))
        return false;
    static const int dx4[4] = {1, -1, 0, 0}, dy4[4] = {0, 0, 1, -1};
    TbBool open[4];
    int n = 0;
    for (int k = 0; k < 4; k++)
    {
        const struct SlabMap *nb = get_slabmap_block(x + dx4[k], y + dy4[k]);
        open[k] = !slabmap_block_invalid(nb) && ((nb->kind == SlbT_CLAIMED) || (nb->kind == SlbT_PATH) || (nb->room_index > 0) ||
            slab_kind_is_door(nb->kind));
        n += open[k] ? 1 : 0;
    }
    if (opposite != NULL)
        *opposite = (n == 2) && ((open[0] && open[1]) || (open[2] && open[3]));
    return n <= 2;
}

/** Defences towards a foe: a door on the first straight corridor slab of its own on the way from its heart, and trap
 *  places on the next ones (KeeperFX's own trap check sets traps there when it has them). Its Imps reinforce the walls
 *  by themselves. */
static void kai_fortify(struct Computer2 *comp, struct KaiState *ks, PlayerNumber p, const struct Coord3d *heart,
    const struct Coord3d *foe)
{
    const GameTurnDelta gap = (ks->personality == KaiP_Turtle) ? KAI_FORTIFY_GAP / 3 : KAI_FORTIFY_GAP;
    if ((ks->last_fortify != 0) && ((GameTurnDelta)(game.play_gameturn - ks->last_fortify) < gap))
        return;
    ks->last_fortify = game.play_gameturn;
    ThingModel door = 0;
    for (ThingModel k = game.conf.trapdoor_conf.door_types_count - 1; (k > 0) && (door == 0); k--)
        if (is_door_placeable(p, k))
            door = k;
    const int traps = (ks->personality == KaiP_Turtle) ? 3 : 1;
    /* its own corridor slabs near home, the nearest the foe first (the edge of its dungeon that faces it) */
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
            if (!kai_corridor(p, x, y, &straight))
                continue;
            const int64_t d64 = (int64_t)(x - fx) * (x - fx) + (int64_t)(y - fy) * (y - fy); /* (audit 2026-11-28) */
            const long d = (d64 > (int64_t)LONG_MAX) ? LONG_MAX : (long)d64;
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
            if (add_to_trap_locations(comp, &pos))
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

/** An outpost: a Lair beside a portal of its own far from its heart, so its creatures rest there and guard it. */
static void kai_outpost_build(struct Computer2 *comp, struct KaiState *ks, PlayerNumber p, const struct Coord3d *heart)
{
    if ((ks->last_outpost_build != 0) && ((GameTurnDelta)(game.play_gameturn - ks->last_outpost_build) < KAI_OUTPOST_GAP))
        return;
    ks->last_outpost_build = game.play_gameturn;
    struct Dungeon *dungeon = comp->dungeon;
    const RoomKind entrance = (RoomKind)max(0L, (long)get_id(room_desc, "ENTRANCE"));
    const RoomKind lair = kai_room_kind(KaiR_Lair);
    if ((entrance <= 0) || (lair <= 0) || !is_room_available(p, lair) || (dungeon->total_money_owned < 2000) ||
        is_task_in_progress(comp, CTT_DigRoom) || is_task_in_progress(comp, CTT_DigRoomPassage))
        return;
    long guard = 0;
    for (long i = dungeon->room_list_start[entrance]; (i != 0) && (guard++ < ROOMS_COUNT);)
    {
        const struct Room *room = room_get(i);
        if (room_is_invalid(room))
            break;
        i = room->next_of_owner;
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(room->central_stl_x);
        pos.y.val = subtile_coord_center(room->central_stl_y);
        pos.z.val = subtile_coord(1, 0);
        if (kai_dist2(&pos, heart) < KAI_SLABS2(KAI_OUTPOST_FAR))
            continue;
        /* a Lair of its own near it already? */
        TbBool has = false;
        long g2 = 0;
        for (long j = dungeon->room_list_start[lair]; (j != 0) && (g2++ < ROOMS_COUNT) && !has;)
        {
            const struct Room *lr = room_get(j);
            if (room_is_invalid(lr))
                break;
            j = lr->next_of_owner;
            struct Coord3d lp;
            lp.x.val = subtile_coord_center(lr->central_stl_x);
            lp.y.val = subtile_coord_center(lr->central_stl_y);
            lp.z.val = 0;
            has = (kai_dist2(&lp, &pos) <= KAI_SLABS2(10));
        }
        if (has)
            continue;
        for (int perfect = 1; perfect >= 0; perfect--)
        {
            const struct ComputerTask *ctask = able_to_build_room(comp, &pos, lair, 3, 3, 6, perfect);
            if (!computer_task_invalid(ctask))
            {
                SYNCLOG("Keeper AI: player %d (%s) builds an outpost Lair beside its portal at engine slab (%d,%d)", (int)p,
                    kai_traits[ks->personality].name, (int)subtile_slab(room->central_stl_x), (int)subtile_slab(room->central_stl_y));
                return;
            }
        }
    }
}

/** May a room of its own go on this slab: plain earth or a wall of its own (its Imps reinforce the new edge)? */
static TbBool kai_site_slab(PlayerNumber p, const struct SlabMap *slb)
{
    if (slabmap_block_invalid(slb))
        return false;
    if ((slb->kind == SlbT_EARTH) || (slb->kind == SlbT_TORCHDIRT))
        return true;
    return (slb->kind >= SlbT_WALLDRAPE) && (slb->kind <= SlbT_WALLPAIRSHR) && (slabmap_owner(slb) == p);
}

/** A place for a w x h room: plain earth or its own walls, on loaded ground, touching its own ground (or, to grow a room, that
 *  room's kind), r_min to r_max slabs from (cx, cy); its top-left corner in *ox, *oy. */
static TbBool kai_find_site(PlayerNumber p, MapSlabCoord cx, MapSlabCoord cy, int w, int h, int r_min, int r_max,
    RoomKind touch_kind, MapSlabCoord *ox, MapSlabCoord *oy)
{
    for (int r = r_min; r <= r_max; r++)
    {
        const int ring_n = max(8, r * 6);
        for (int a = 0; a < ring_n; a++)
        {
            const double ang = a * 6.2831853 / ring_n;
            const MapSlabCoord x0 = cx + (MapSlabCoord)lround(r * cos(ang)) - w / 2;
            const MapSlabCoord y0 = cy + (MapSlabCoord)lround(r * sin(ang)) - h / 2;
            TbBool ok = true;
            for (int dy = 0; (dy < h) && ok; dy++)
                for (int dx = 0; (dx < w) && ok; dx++)
                {
                    const struct SlabMap *slb = get_slabmap_block(x0 + dx, y0 + dy);
                    ok = kai_site_slab(p, slb);
                }
            if (!ok)
                continue;
            /* touching: a slab beside the rectangle's edge (not its corners) */
            TbBool touches = false;
            for (int k = 0; (k < 2 * (w + h)) && !touches; k++)
            {
                MapSlabCoord bx, by;
                if (k < w) { bx = x0 + k; by = y0 - 1; }
                else if (k < 2 * w) { bx = x0 + k - w; by = y0 + h; }
                else if (k < 2 * w + h) { bx = x0 - 1; by = y0 + k - 2 * w; }
                else { bx = x0 + w; by = y0 + k - 2 * w - h; }
                const struct SlabMap *nb = get_slabmap_block(bx, by);
                if (slabmap_block_invalid(nb) || (slabmap_owner(nb) != p))
                    continue;
                if (touch_kind > 0)
                {
                    const struct Room *room = slab_room_get(bx, by);
                    touches = !room_is_invalid(room) && (room->kind == touch_kind) && (room->owner == p);
                } else
                    touches = (nb->kind == SlbT_CLAIMED) || (nb->room_index > 0);
            }
            if (!touches || kai_foreign_near(p, x0 + w / 2, y0 + h / 2, KAI_KEEP_OUT) ||
                (world_mode_active() && !world_rivals_site_ok(p, x0 + w / 2, y0 + h / 2)))
                continue;
            *ox = x0;
            *oy = y0;
            return true;
        }
    }
    return false;
}

/** Makes a w x h room of its own at once (the rooms it built while it slept). */
static void kai_place_room(PlayerNumber p, RoomKind rkind, MapSlabCoord x0, MapSlabCoord y0, int w, int h)
{
    const struct RoomConfigStats *roomst = get_room_kind_stats(rkind);
    for (int dy = 0; dy < h; dy++)
        for (int dx = 0; dx < w; dx++)
        {
            place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(x0 + dx), slab_subtile_center(y0 + dy), p, 0);
            replace_slab_from_script(x0 + dx, y0 + dy, roomst->assigned_slab);
        }
}

/** What it built while it slept: a room a day (at most KAI_CATCH_UP_MAX), the rooms it lacks first in its
 *  personality's order, then its fullest rooms grown by a strip beside them. */
static void kai_catch_up(PlayerNumber p, const struct KaiState *ks, long days_alone)
{
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    const struct Thing *heart = find_players_dungeon_heart(p);
    if (dungeon_invalid(dungeon) || !thing_exists(heart))
        return;
    const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
    const struct KaiRoomPlan *plan = &kai_room_plans[ks->personality];
    int order[KaiR_COUNT];
    for (int r = 0; r < KaiR_COUNT; r++)
        order[r] = r;
    for (int a = 0; a < KaiR_COUNT; a++) /* by its priorities, highest first */
        for (int b = a + 1; b < KaiR_COUNT; b++)
            if (plan->prio[order[b]] > plan->prio[order[a]])
            {
                const int t = order[a];
                order[a] = order[b];
                order[b] = t;
            }
    if (world_mode_active())
    {
        /* (2026-12-01: in its plots, each at the size it needs, a room a day) */
        struct WorldLayoutWant wants[KaiR_COUNT];
        int n = kai_layout_wants(p, ks, dungeon, 0, wants);
        n = (int)min((long)n, min((long)KAI_CATCH_UP_MAX, days_alone));
        struct WorldKeeperInfo wk;
        const uint32_t seed = world_keeper_of_player(p, &wk) ? wk.id_hash : 0;
        const int did = world_layout_step(get_computer_player(p), p, kai_layout_style(seed), seed, wants, n, true, 0);
        SYNCLOG("Keeper AI: player %d slept %ld days: its %d rooms built or grown in their plots (%d slabs)", (int)p,
            days_alone, n, did);
        return;
    }
    int left = (int)min((long)KAI_CATCH_UP_MAX, days_alone);
    int built = 0, grown = 0;
    /* the rooms it lacks */
    for (int k = 0; (k < KaiR_COUNT) && (left > 0); k++)
    {
        const int r = order[k];
        const RoomKind rkind = kai_room_kind(r);
        if ((rkind <= 0) || dungeon_has_room(dungeon, rkind) || !is_room_available(p, rkind))
            continue;
        const int side = kai_room_side(dungeon, r, ks->personality, 0, 0);
        MapSlabCoord x0, y0;
        if (!kai_find_site(p, hx, hy, side, side, 4, KAI_HOME_R, 0, &x0, &y0))
            continue;
        kai_place_room(p, rkind, x0, y0, side, side);
        SYNCLOG("Keeper AI: player %d (%s) built a %dx%d %s while it slept", (int)p, kai_traits[ks->personality].name, side,
            side, kai_room_names[r]);
        built++;
        left--;
    }
    /* its rooms grown: each pass the best-liked rooms it has get a strip of two slabs' depth beside them */
    for (int pass = 0; (pass < 3) && (left > 0); pass++)
        for (int k = 0; (k < KaiR_COUNT) && (left > 0); k++)
        {
            const int r = order[k];
            const RoomKind rkind = kai_room_kind(r);
            if ((rkind <= 0) || !dungeon_has_room(dungeon, rkind) || (plan->prio[r] < 6))
                continue;
            const struct Room *room = room_get(dungeon->room_list_start[rkind]);
            if (room_is_invalid(room))
                continue;
            const MapSlabCoord rx = subtile_slab(room->central_stl_x), ry = subtile_slab(room->central_stl_y);
            const int side = kai_room_side(dungeon, r, ks->personality, 0, 0);
            MapSlabCoord x0, y0;
            TbBool wide = true;
            if (!kai_find_site(p, rx, ry, side, 2, 1, 7, rkind, &x0, &y0))
            {
                wide = false;
                if (!kai_find_site(p, rx, ry, 2, side, 1, 7, rkind, &x0, &y0))
                    continue;
            }
            kai_place_room(p, rkind, x0, y0, wide ? side : 2, wide ? 2 : side);
            SYNCLOG("Keeper AI: player %d (%s) grew its %s by %d slabs while it slept", (int)p, kai_traits[ks->personality].name,
                kai_room_names[r], side * 2);
            grown++;
            left--;
        }
    SYNCLOG("Keeper AI: player %d slept %ld days: %d rooms built, %d grown", (int)p, days_alone, built, grown);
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
        if (!kai_enemy(p, o) || thing_is_creature_digger(t) || creature_is_kept_in_prison(t) ||
            creature_is_being_tortured(t) || creature_is_being_unconscious(t))
            continue;
        const long d2 = kai_dist2(&t->mappos, heart);
        if (d2 > KAI_SLABS2(KAI_CONTACT_R + KAI_FOE_R))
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
        return true;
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
        return true;
    if (kai_eco_foe_ground(plyr_idx, slb_x, slb_y, KAI_DANGER_R, false))
        return false;
    return !kai_eco_foe_near(plyr_idx, slab_subtile_center(slb_x), slab_subtile_center(slb_y), KAI_FOE_R);
}

TbBool world_keeper_ai_training_closed(PlayerNumber plyr_idx)
{
    return kai_eco_keeper(plyr_idx) && kai_eco[plyr_idx].closed;
}

TbBool world_keeper_ai_lets_creatures_be(PlayerNumber plyr_idx)
{
    return kai_eco_keeper(plyr_idx);
}

TbBool world_keeper_ai_may_build_room(PlayerNumber plyr_idx, RoomKind rkind)
{
    if (!kai_eco_keeper(plyr_idx) || (kai_eco[plyr_idx].looked == 0))
        return true;
    const struct KaiEco *e = &kai_eco[plyr_idx];
    const int r = kai_room_of_kind(rkind);
    if ((r >= 0) && ((e->sold & (1u << r)) != 0))
        return false; /* (sold for Imps: not again until it is healthy) */
    if ((e->imps < e->cap) && (e->imp_price > 0) && (e->gold < e->imp_price))
    {
        /* short of an Imp it can't pay for: the gold goes to Imps (a Treasury if it has none: its gold needs a home) */
        const struct Dungeon *dungeon = get_players_num_dungeon(plyr_idx);
        return (r == KaiR_Treasury) && !dungeon_invalid(dungeon) && !dungeon_has_room(dungeon, rkind);
    }
    return true;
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
    if (!kai_eco_keeper(p) && !((p >= 0) && (p < PLAYERS_MAX) && kai[p].used && kai_ecotest_on()))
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
static void kai_eco_rescue(PlayerNumber p, struct Computer2 *comp, const struct Coord3d *heart)
{
    struct KaiEco *e = &kai_eco[p];
    struct Dungeon *dungeon = comp->dungeon;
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
        if (kai_dist2(&t->mappos, heart) <= KAI_SLABS2(4))
            continue; /* (at home already) */
        const MapSlabCoord x = subtile_slab(t->mappos.x.stl.num), y = subtile_slab(t->mappos.y.stl.num);
        const TbBool on_foe = kai_eco_foe_ground(p, x, y, 0, false);
        const TbBool near = kai_eco_foe_near(p, t->mappos.x.stl.num, t->mappos.y.stl.num, KAI_RESCUE_R);
        if ((!on_foe && !near) || !can_thing_be_picked_up_by_player(t, p))
            continue;
        if (create_task_move_creature_to_subtile(comp, t, heart->x.stl.num, heart->y.stl.num, CrSt_ImpDoingNothing))
        {
            e->rescued++;
            SYNCLOG("Keeper AI: player %d carries its Imp index %d home from engine slab (%d,%d): %s (%d carried home)", (int)p,
                (int)t->index, (int)x, (int)y, on_foe ? "on a foe's ground" : "a foe's fighter beside it", e->rescued);
            return;
        }
    }
}

/** Its digging marks on or near a foe's ground are taken back (KeeperFX's gold and portal tunnels, a probe's tunnel). */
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

/** Does any creature of its own stand in the room? */
static TbBool kai_room_has_own_creature(const struct Dungeon *dungeon, const struct Room *room)
{
    for (int list = 0; list < 2; list++)
    {
        long guard = 0;
        for (ThingIndex i = (list == 0) ? dungeon->creatr_list_start : dungeon->digger_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
        {
            const struct Thing *t = thing_get(i);
            const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
            if (thing_is_invalid(t) || creature_control_invalid(cctrl))
                break;
            i = cctrl->players_next_creature_idx;
            if (thing_is_picked_up(t))
                continue;
            const struct Room *on = get_room_thing_is_on(t);
            if (!room_is_invalid(on) && (on->index == room->index))
                return true;
        }
    }
    return false;
}

static TbBool kai_flood_walkable(PlayerNumber p, MapSlabCoord x, MapSlabCoord y)
{
    const struct SlabMap *slb = get_slabmap_block(x, y);
    if (slabmap_block_invalid(slb))
        return false;
    if (slb->kind == SlbT_PATH)
        return true;
    if (slabmap_owner(slb) != p)
        return false;
    return (slb->kind == SlbT_CLAIMED) || (slb->room_index > 0) || slab_kind_is_door(slb->kind);
}

/** With the room and its ways in shut, is every way in still reached from its heart on its own ground? */
static TbBool kai_doors_keep_way(PlayerNumber p, const struct Room *room, const struct Coord3d *heart, const MapSlabCoord *ex,
    const MapSlabCoord *ey, const MapSlabCoord *ox, const MapSlabCoord *oy, int n)
{
    enum { SIDE = 2 * KAI_FLOOD_R + 1 };
    static uint8_t seen[SIDE * SIDE];
    static int16_t qx[SIDE * SIDE], qy[SIDE * SIDE];
    memset(seen, 0, sizeof(seen));
    const MapSlabCoord hx = subtile_slab(heart->x.stl.num), hy = subtile_slab(heart->y.stl.num);
    int head = 0, tail = 0;
    qx[tail] = 0;
    qy[tail++] = 0;
    seen[KAI_FLOOD_R * SIDE + KAI_FLOOD_R] = 1;
    static const int dx4[4] = {1, -1, 0, 0}, dy4[4] = {0, 0, 1, -1};
    while (head < tail)
    {
        const int cx = qx[head], cy = qy[head];
        head++;
        for (int k = 0; k < 4; k++)
        {
            const int nx = cx + dx4[k], ny = cy + dy4[k];
            if ((abs(nx) > KAI_FLOOD_R) || (abs(ny) > KAI_FLOOD_R) || seen[(ny + KAI_FLOOD_R) * SIDE + nx + KAI_FLOOD_R])
                continue;
            const MapSlabCoord sx = hx + nx, sy = hy + ny;
            TbBool shut = false;
            for (int j = 0; (j < n) && !shut; j++)
                shut = (ex[j] == sx) && (ey[j] == sy);
            const struct SlabMap *slb = get_slabmap_block(sx, sy);
            if (shut || slabmap_block_invalid(slb) || (slb->room_index == room->index) || !kai_flood_walkable(p, sx, sy))
                continue;
            seen[(ny + KAI_FLOOD_R) * SIDE + nx + KAI_FLOOD_R] = 1;
            qx[tail] = (int16_t)nx;
            qy[tail++] = (int16_t)ny;
        }
    }
    for (int j = 0; j < n; j++)
    {
        const int rx = ox[j] - hx, ry = oy[j] - hy;
        if ((abs(rx) > KAI_FLOOD_R) || (abs(ry) > KAI_FLOOD_R) || !seen[(ry + KAI_FLOOD_R) * SIDE + rx + KAI_FLOOD_R])
            return false;
    }
    return true;
}

/** From (fx,fy), the slab beside a room, one step dir onwards and along a winding corridor of its own (up to 4 slabs):
 *  the first slab where a door fits (a straight corridor of its own, or a door of its own); its place and the way on. */
static TbBool kai_door_spot(PlayerNumber p, MapSlabCoord fx, MapSlabCoord fy, int dir, MapSlabCoord *dx_out,
    MapSlabCoord *dy_out, int *dir_out)
{
    static const int dx4[4] = {1, -1, 0, 0}, dy4[4] = {0, 0, 1, -1};
    static const int back[4] = {1, 0, 3, 2};
    MapSlabCoord x = fx + dx4[dir], y = fy + dy4[dir];
    for (int step = 0; step < 4; step++)
    {
        const struct SlabMap *slb = get_slabmap_block(x, y);
        if (slabmap_block_invalid(slb) || (slb->room_index > 0))
            return false;
        TbBool straight = false;
        const TbBool corridor = kai_corridor(p, x, y, &straight);
        if ((slab_kind_is_door(slb->kind) && (slabmap_owner(slb) == p)) || (corridor && straight))
        {
            *dx_out = x;
            *dy_out = y;
            *dir_out = dir;
            return true;
        }
        if (!corridor)
            return false;
        /* a bend: on along its other way out */
        int next = -1, opens = 0;
        for (int k = 0; k < 4; k++)
        {
            if (k == back[dir])
                continue;
            const struct SlabMap *nb = get_slabmap_block(x + dx4[k], y + dy4[k]);
            if (!slabmap_block_invalid(nb) && ((nb->kind == SlbT_CLAIMED) || (nb->kind == SlbT_PATH) || (nb->room_index > 0) ||
                slab_kind_is_door(nb->kind)))
            {
                opens++;
                next = k;
            }
        }
        if (opens != 1)
            return false;
        dir = next;
        x += dx4[dir];
        y += dy4[dir];
    }
    return false;
}

/** Its Training Room's ways in: shut with doors of its own and locked while its treasury keeps the room closed (once
 *  nobody of its own is inside), unlocked when it opens. */
static void kai_eco_room_doors(PlayerNumber p, struct Computer2 *comp, const struct Room *room, const struct Coord3d *heart)
{
    struct KaiEco *e = &kai_eco[p];
    MapSlabCoord ex[KAI_DOORS_MAX], ey[KAI_DOORS_MAX], ox[KAI_DOORS_MAX], oy[KAI_DOORS_MAX];
    int n = 0;
    const char *why = NULL;
    static const int dx4[4] = {1, -1, 0, 0}, dy4[4] = {0, 0, 1, -1};
    long guard = 0;
    for (SlabCodedCoords si = room->slabs_list; (si > 0) && (guard++ < 1024); si = get_next_slab_number_in_room(si))
    {
        const MapSlabCoord x = slb_num_decode_x(si), y = slb_num_decode_y(si);
        for (int k = 0; k < 4; k++)
        {
            const MapSlabCoord nx = x + dx4[k], ny = y + dy4[k];
            const struct SlabMap *nb = get_slabmap_block(nx, ny);
            if (slabmap_block_invalid(nb) || (nb->room_index == room->index))
                continue;
            if (nb->room_index > 0)
            {
                why = "it opens straight into another room";
                continue;
            }
            if (!slab_kind_is_door(nb->kind) && (nb->kind != SlbT_CLAIMED) && (nb->kind != SlbT_PATH) && (nb->kind != SlbT_WATER))
                continue; /* (a wall, earth, rock: shut already) */
            TbBool dup = false;
            for (int j = 0; (j < n) && !dup; j++)
                dup = (ex[j] == nx) && (ey[j] == ny);
            if (dup)
                continue;
            if (n == KAI_DOORS_MAX)
            {
                why = "it has too many ways in";
                continue;
            }
            /* the doors' places: this slab when it is a straight corridor of its own (or has its door), else the slabs round
               it where it opens on (a room laid against a corridor's side or end: the slab beside it is a bend or a T, shut
               by a door on each of its other ways out) */
            MapSlabCoord cx[3], cy[3];
            int cd[3], cn = 0;
            TbBool straight = false;
            if (slab_kind_is_door(nb->kind) || (kai_corridor(p, nx, ny, &straight) && straight))
            {
                cx[0] = nx;
                cy[0] = ny;
                cd[cn++] = k;
            } else
                for (int j = 0; j < 4; j++)
                {
                    const struct SlabMap *o2 = get_slabmap_block(nx + dx4[j], ny + dy4[j]);
                    if (slabmap_block_invalid(o2) || (o2->room_index == room->index))
                        continue;
                    if (o2->room_index > 0)
                    {
                        why = "it opens straight into another room";
                        continue;
                    }
                    if ((o2->kind != SlbT_CLAIMED) && (o2->kind != SlbT_PATH) && !slab_kind_is_door(o2->kind))
                        continue;
                    if (cn == 3)
                        continue;
                    /* (on along the corridor to where a door fits; else this slab itself, refused below) */
                    if (!kai_door_spot(p, nx, ny, j, &cx[cn], &cy[cn], &cd[cn]))
                    {
                        cx[cn] = nx + dx4[j];
                        cy[cn] = ny + dy4[j];
                        cd[cn] = j;
                    }
                    cn++;
                }
            for (int c = 0; c < cn; c++)
            {
                TbBool seen = false;
                for (int j = 0; (j < n) && !seen; j++)
                    seen = (ex[j] == cx[c]) && (ey[j] == cy[c]);
                if (seen)
                    continue;
                if (n == KAI_DOORS_MAX)
                {
                    why = "it has too many ways in";
                    break;
                }
                ex[n] = cx[c];
                ey[n] = cy[c];
                ox[n] = cx[c] + dx4[cd[c]];
                oy[n++] = cy[c] + dy4[cd[c]];
            }
        }
    }
    if (n == 0)
        return;
    if (!e->closed)
    {
        int opened = 0;
        for (int j = 0; j < n; j++)
        {
            struct Thing *dt = get_door_for_position(slab_subtile_center(ex[j]), slab_subtile_center(ey[j]));
            if (thing_exists(dt) && (dt->owner == p) && dt->door.is_locked)
            {
                unlock_door(dt);
                opened++;
            }
        }
        if (opened > 0)
            SYNCLOG("Keeper AI: player %d unlocks its Training Room's %d doors: its treasury holds %ld gold (reserve %ld)", (int)p,
                opened, e->gold, e->reserve);
        e->locked = false;
        return;
    }
    if (kai_room_has_own_creature(comp->dungeon, room))
        return; /* (it waits for the room to empty: nobody is shut in) */
    for (int j = 0; (j < n) && (why == NULL); j++)
    {
        const struct Thing *dt = get_door_for_position(slab_subtile_center(ex[j]), slab_subtile_center(ey[j]));
        if (thing_exists(dt) && (dt->owner == p))
            continue;
        TbBool straight = false;
        if (!kai_corridor(p, ex[j], ey[j], &straight) || !straight)
            why = "a way in where no door fits";
    }
    if ((why == NULL) && !kai_doors_keep_way(p, room, heart, ex, ey, ox, oy, n))
        why = "shutting it would cut its dungeon in two";
    if (why != NULL)
    {
        if (!e->door_note)
        {
            SYNCLOG("Keeper AI: player %d keeps its Training Room closed by its own order only (no doors): %s", (int)p, why);
            for (int j = 0; (j < n) && kai_eco_logging(); j++)
            {
                const struct SlabMap *sb = get_slabmap_block(ex[j], ey[j]);
                TbBool st = false;
                const TbBool cor = kai_corridor(p, ex[j], ey[j], &st);
                char sides[8];
                static const int ddx[4] = {1, -1, 0, 0}, ddy[4] = {0, 0, 1, -1};
                for (int k = 0; k < 4; k++)
                {
                    const struct SlabMap *nb = get_slabmap_block(ex[j] + ddx[k], ey[j] + ddy[k]);
                    sides[k] = slabmap_block_invalid(nb) ? '?' : (nb->room_index > 0) ? 'r' : (nb->kind == SlbT_CLAIMED) ? 'c' :
                        (nb->kind == SlbT_PATH) ? 'p' : slab_kind_is_door(nb->kind) ? 'd' : '#';
                }
                sides[4] = 0;
                SYNCLOG("Keeper AI:   way in %d at engine slab (%d,%d): kind %d owner %d, corridor %d straight %d, E W S N: %s", j,
                    (int)ex[j], (int)ey[j], (int)sb->kind, (int)slabmap_owner(sb), (int)cor, (int)st, sides);
            }
        }
        e->door_note = true;
        return;
    }
    int have = 0;
    for (int j = 0; j < n; j++)
    {
        const MapSubtlCoord sx = slab_subtile_center(ex[j]), sy = slab_subtile_center(ey[j]);
        struct Thing *dt = get_door_for_position(sx, sy);
        if (!thing_exists(dt))
        {
            ThingModel door = 0;
            for (ThingModel k = game.conf.trapdoor_conf.door_types_count - 1; (k > 0) && (door == 0); k--)
                if (is_door_placeable(p, k))
                    door = k;
            if ((door > 0) && (try_game_action(comp, p, GA_PlaceDoor, 0, sx, sy, door, 0) > Lb_OK))
                SYNCLOG("Keeper AI: player %d puts a door at engine slab (%d,%d), a way into its Training Room", (int)p, (int)ex[j],
                    (int)ey[j]);
            dt = get_door_for_position(sx, sy);
        }
        if (thing_exists(dt) && (dt->owner == p))
            have++;
    }
    if (have < n)
    {
        if (!e->door_note)
            SYNCLOG("Keeper AI: player %d has doors for %d of its Training Room's %d ways in: closed by its own order meanwhile",
                (int)p, have, n);
        e->door_note = true;
        return;
    }
    int locked = 0;
    for (int j = 0; j < n; j++)
    {
        struct Thing *dt = get_door_for_position(slab_subtile_center(ex[j]), slab_subtile_center(ey[j]));
        if (thing_exists(dt) && !dt->door.is_locked)
        {
            lock_door(dt);
            locked++;
        }
    }
    if (locked > 0)
        SYNCLOG("Keeper AI: player %d locks its Training Room (%d doors): gold %ld under its reserve %ld (wages %ld, an Imp %ld)",
            (int)p, locked, e->gold, e->reserve, e->wages, e->imp_price);
    e->locked = true;
}

/** Short of an Imp it can't pay for: a room sold, the user's order (Prison, Torture Chamber, Graveyard, Temple, Barracks);
 *  a Prison with prisoners or a Torture Chamber in use waits. */
static TbBool kai_eco_sell(PlayerNumber p)
{
    static const int order[] = {KaiR_Prison, KaiR_Torture, KaiR_Graveyard, KaiR_Temple, KaiR_Barracks};
    struct KaiEco *e = &kai_eco[p];
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    for (int k = 0; k < (int)(sizeof(order) / sizeof(order[0])); k++)
    {
        const int r = order[k];
        const RoomKind rkind = kai_room_kind(r);
        if (rkind <= 0)
            continue;
        long guard = 0;
        for (long ri = dungeon->room_list_start[rkind]; (ri != 0) && (guard++ < ROOMS_COUNT);)
        {
            const struct Room *room = room_get(ri);
            if (room_is_invalid(room))
                break;
            ri = room->next_of_owner;
            if (((r == KaiR_Prison) || (r == KaiR_Torture)) && (room->used_capacity > 0))
                continue; /* (prisoners or a victim in it) */
            enum { KAI_SELL_MAX = 256 };
            static MapSlabCoord sx[KAI_SELL_MAX], sy[KAI_SELL_MAX];
            int n = 0;
            long g2 = 0;
            for (SlabCodedCoords si = room->slabs_list; (si > 0) && (n < KAI_SELL_MAX) && (g2++ < 1024); si = get_next_slab_number_in_room(si))
            {
                sx[n] = slb_num_decode_x(si);
                sy[n++] = slb_num_decode_y(si);
            }
            const long before = dungeon->total_money_owned;
            int sold = 0;
            for (int j = 0; j < n; j++)
            {
                const struct Room *at = subtile_room_get(slab_subtile_center(sx[j]), slab_subtile_center(sy[j]));
                if (room_is_invalid(at) || (at->owner != p) || (at->kind != rkind))
                    continue;
                if (player_sell_room_at_subtile(p, slab_subtile_center(sx[j]), slab_subtile_center(sy[j])))
                    sold++;
            }
            if (sold == 0)
                continue;
            e->sold |= (uint16_t)(1u << r);
            e->sold_n++;
            e->sold_gold += dungeon->total_money_owned - before;
            SYNCLOG("Keeper AI: player %d sells its %s (%d slabs, %ld gold) to afford Imps: %d Imps of %d, an Imp costs %ld, gold "
                "was %ld", (int)p, kai_room_names[r], sold, (long)(dungeon->total_money_owned - before), e->imps, e->cap, e->imp_price,
                before);
            return true;
        }
    }
    if (!e->sell_note)
        SYNCLOG("Keeper AI: player %d can't afford an Imp (%d of %d, %ld gold, an Imp %ld) and has nothing it would sell", (int)p,
            e->imps, e->cap, e->gold, e->imp_price);
    e->sell_note = true;
    return false;
}

/** Its creatures' needs: an angry one is carried to its Temple (one a thought, not while it defends; the same one at most
 *  once in KAI_MOOD_AGAIN turns: a first run carried one Spider eight times). */
#define KAI_MOOD_AGAIN (20 * 120)
static ThingIndex kai_mood_who[PLAYERS_MAX][4];
static GameTurn kai_mood_when[PLAYERS_MAX][4];
static void kai_eco_mood(PlayerNumber p, struct Computer2 *comp)
{
    const struct KaiState *ks = &kai[p];
    struct Dungeon *dungeon = comp->dungeon;
    const RoomKind temple = kai_room_kind(KaiR_Temple);
    if ((temple <= 0) || (dungeon->room_list_start[temple] <= 0) || (ks->stance == KaiS_Defend) || (ks->stance == KaiS_Turtle) ||
        is_task_in_progress_using_hand(comp))
        return;
    const struct Room *room = room_get(dungeon->room_list_start[temple]);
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
        if (create_task_move_creature_to_subtile(comp, t, room->central_stl_x, room->central_stl_y, CrSt_AtTemple))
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
    e->cap = world_mode_active() ? world_pentagram_imp_cap(p, WORLD_MAX_IMPS) : WORLD_MAX_IMPS;
    e->imps = (int)dungeon->num_active_diggers;
    e->imp_price = is_power_available(p, PwrK_MKDIGGER) ? compute_power_price(p, PwrK_MKDIGGER, 0) : 0;
    /* its Imps at their cap, as many as it can pay for (its first priority: before wages, rooms or training) */
    const TbBool heart_fight = kai_eco_foe_near(p, heart->x.stl.num, heart->y.stl.num, KAI_FOE_R);
    if (act && heart_fight && (e->imps < e->cap) && kai_eco_logging())
        SYNCLOG("Keeper AI: player %d makes no Imp: a foe's fighter by its heart (%d of %d Imps)", (int)p, e->imps, e->cap);
    for (int k = 0; act && !heart_fight && (k < 3) && (e->imps < e->cap) && (e->imp_price > 0) && (dungeon->total_money_owned >= e->imp_price); k++)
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
    if (e->healthy && (e->sold != 0))
    {
        SYNCLOG("Keeper AI: player %d's treasury is healthy again (%ld gold, %d Imps): it may build what it sold", (int)p, e->gold,
            e->imps);
        e->sold = 0;
    }
    /* the Training Room: closed under the reserve, open again at twice the reserve with its Imps at their cap */
    const RoomKind train = kai_room_kind(KaiR_Training);
    const TbBool has_train = (train > 0) && (dungeon->room_list_start[train] > 0);
    const TbBool closed = act && has_train && (e->closed ? !e->healthy : (e->gold < e->reserve));
    if (closed != e->closed)
    {
        SYNCLOG("Keeper AI: player %d %s its Training Room: gold %ld, reserve %ld (wages %ld, an Imp %ld), Imps %d of %d, %d "
            "training", (int)p, closed ? "closes" : "opens", e->gold, e->reserve, e->wages, e->imp_price, e->imps, e->cap,
            e->trainees);
        e->closed = closed;
        e->door_note = false;
    }
    if (act && has_train)
    {
        long g2 = 0;
        for (long ri = dungeon->room_list_start[train]; (ri != 0) && (g2++ < ROOMS_COUNT);)
        {
            const struct Room *room = room_get(ri);
            if (room_is_invalid(room))
                break;
            ri = room->next_of_owner;
            kai_eco_room_doors(p, comp, room, heart);
        }
    }
    /* short of an Imp it can't pay for: it sells */
    if (act && (e->starved_n >= KAI_SELL_AFTER) && kai_eco_sell(p))
        e->starved_n = 0;
    /* gold first while it is short */
    if (act && (e->gold < e->reserve))
    {
        for (int k = 0; k <= COMPUTER_PROCESSES_COUNT; k++)
        {
            struct ComputerProcess *cproc = &comp->processes[k];
            if (flag_is_set(cproc->flags, ComProc_ListEnd))
                break;
            if ((cproc->func_check == cpfl_computer_check_dig_to_gold) && (cproc->priority < 13))
                cproc->priority = 13;
        }
    }
    /* attacks wait for its treasury */
    e->attack_ok = (e->imps >= e->cap - 1) && (e->gold >= e->reserve * 3 / 2) && !e->closed;
    if (act)
    {
        kai_eco_mood(p, comp);
        kai_eco_untag(p);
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
            "no lair %d, angry %d, praying %d, unpaid %d; paydays %d; rooms sold %d (%ld gold), marks taken back %d, Imp jobs refused "
            "%ld/%ld (foe/ground); slabs:%s", (int)p,
            (long)game.play_gameturn, e->imps, e->cap, e->made, e->imp_gold, e->lost, e->rescued, e->gold, e->wages, e->reserve,
            !has_train ? "none" : e->closed ? "closed" : "open", e->locked ? ", locked" : "", e->trainees,
            e->attack_ok ? "allowed" : "held", e->own, e->hungry, e->eating, e->sleeping, e->no_lair, e->angry, e->praying, e->unpaid,
            e->paydays, e->sold_n, e->sold_gold, e->untagged, e->refused_foe, e->refused_ground, rooms);
    }
}

/** What its needs put first in its building: a Hatchery when its hungry have none, a Lair when some have none. */
static int kai_eco_need_boost(PlayerNumber p, int r)
{
    if (!kai_eco_keeper(p) || (kai_eco[p].looked == 0))
        return 0;
    const struct KaiEco *e = &kai_eco[p];
    const struct Dungeon *dungeon = get_players_num_dungeon(p);
    if ((r == KaiR_Hatchery) && (e->hungry > 0) && !dungeon_has_room(dungeon, kai_room_kind(KaiR_Hatchery)))
        return 4;
    if ((r == KaiR_Lair) && (e->no_lair > 0))
        return 3;
    return 0;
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
    memset(kai_set_side[p], 0, sizeof(kai_set_side[p]));
    SYNCLOG("Keeper AI: player %d is %s", (int)p, kai_traits[ks->personality].name);
}

static void kai_think_stance(PlayerNumber p, struct Computer2 *comp, struct KaiState *ks, const struct Coord3d *heartp,
    struct KaiView *vp);
static void kai_rival_rooms(struct Computer2 *comp, PlayerNumber p) __attribute__((unused)); /* (2026-12-01: the plots build a rival's endgame rooms now: world_layout.c) */

static void kai_pent_spend(PlayerNumber p, uint32_t id_hash);

static void kai_think(PlayerNumber p, const struct WorldKeeperInfo *wi)
{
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
    if (kai_eco_keeper(p))
    {
        /* the economy and its Imps first (2026-11-30) */
        kai_eco_scan_foes(p, &heart);
        kai_eco_think(p, comp, &heart, true);
        kai_eco_rescue(p, comp, &heart);
    } else if (kai_ecotest_on())
        kai_eco_think(p, comp, &heart, false); /* (the comparison run: its economy logged, nothing done) */
    kai_think_stance(p, comp, ks, &heart, &v);
    /* its captives: each one's fate by what it is worth now (the user, 2026-12-01), Heal from gold above its reserve */
    {
        const TbBool threatened = (v.home_d2 != LONG_MAX) || (ks->stance == KaiS_Retreat) || (ks->stance == KaiS_Defend) ||
            (ks->stance == KaiS_Turtle) || (ks->stance == KaiS_War);
        const long keep = kai_eco_keeper(p) ? kai_eco[p].reserve : 3000;
        world_captives_think(comp, p, threatened, true, (long)comp->dungeon->total_money_owned - keep);
    }
    /* building (every thought, whatever its stance): its plan, its expansion rules, defences towards a foe, outposts */
    kai_build_plan(comp, ks, &v, p);
    if (world_mode_active())
    {
        struct WorldLayoutWant wants[KaiR_COUNT];
        const int n = kai_layout_wants(p, ks, comp->dungeon, v.own, wants);
        const long keep = kai_eco_keeper(p) ? kai_eco[p].reserve : 0;
        const int did = world_layout_step(comp, p, kai_layout_style(wi->id_hash), wi->id_hash, wants, n, false, keep);
        if ((did > 0) && kai_logging())
            SYNCLOG("Keeper AI: player %d's layout: %d slabs marked or built", (int)p, did);
    }
    kai_keep_out(comp, p);
    {
        const struct Coord3d *foe = NULL;
        if (v.home_d2 != LONG_MAX)
            foe = &v.home_pos;
        else if ((ks->target >= 0) && (ks->target < PLAYERS_MAX) && (v.near_d2[ks->target] != LONG_MAX))
            foe = &v.near_pos[ks->target];
        else
        {
            long best = LONG_MAX;
            for (PlayerNumber o = 0; o < PLAYERS_MAX; o++)
                if ((v.near_d2[o] < best) && kai_enemy(p, o))
                {
                    best = v.near_d2[o];
                    foe = &v.near_pos[o];
                }
        }
        if (foe != NULL)
            kai_fortify(comp, ks, p, &heart, foe);
    }
    if (ks->stance == KaiS_Calm)
        kai_outpost_build(comp, ks, p, &heart);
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

long world_keeper_ai_room_gold(PlayerNumber plyr_idx)
{
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return 0;
    return kai_room_gold[plyr_idx];
}
static uint8_t kai_war_explore_dir[PLAYERS_MAX];
/* targets whose tunnel had nothing left to dig (reached, or no way on from its ground): the next is chosen instead (a
   play-test run: half the marks went to such a target, its Imps idle meanwhile) */
#define KAI_EXPLORE_DONE 8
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
    const int n = min(32, wg_structures_in(gen, hwx - KAI_WAR_EXPLORE_R, hwy - KAI_WAR_EXPLORE_R, hwx + KAI_WAR_EXPLORE_R,
        hwy + KAI_WAR_EXPLORE_R, (1u << WgT_Portal) | (1u << WgT_Reward) | (1u << WgT_Fortress), refs, 32));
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
    /* a much stronger force coming near (not home yet): cut the tunnels towards it and gather at home */
    {
        PlayerNumber big = -1;
        double big_power = 0.0;
        for (PlayerNumber o = 0; o < PLAYERS_MAX; o++)
            if ((v.near_power[o] > big_power) && kai_enemy(p, o))
            {
                big = o;
                big_power = v.near_power[o];
            }
        if ((big >= 0) && (big_power * 100.0 > own * tr->turtle) && (ks->stance != KaiS_Assault))
        {
            kai_set_stance(ks, KaiS_Turtle, big, &v, p);
            kai_bring_home(comp, &v, &heart);
            if ((GameTurnDelta)(game.play_gameturn - ks->last_cut) > KAI_CUT_GAP)
            {
                ks->last_cut = game.play_gameturn;
                kai_cut_off(comp, p, &heart, &v.near_pos[big]);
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
        const struct Thing *theirs_heart = (ks->target >= 0) ? find_players_dungeon_heart(ks->target) : INVALID_THING;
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
        } else if (ks->target >= 0)
        {
            const struct Thing *theirs = find_players_dungeon_heart(ks->target);
            if (thing_exists(theirs) && (kai_dist2(&theirs->mappos, &heart) <= KAI_SLABS2(KAI_REACH_R)) &&
                kai_start_attack(comp, ks->target, &theirs->mappos))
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
                !((slb->kind == SlbT_PATH) || ((slb->kind == SlbT_CLAIMED) && ((r_min < KAI_HOME_R) ||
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
        static const int want[] = {KaiR_Prison, KaiR_Temple, KaiR_Barracks};
        const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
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
        for (int k = 0; k < (int)(sizeof(want) / sizeof(want[0])); k++)
        {
            const RoomKind rkind = kai_room_kind(want[k]);
            const int side = (want[k] == KaiR_Training) ? 4 : 3;
            MapSlabCoord x0, y0;
            if ((rkind <= 0) || dungeon_has_room(dungeon, rkind) || !kai_find_site(p, hx, hy, side, side, 4, KAI_HOME_R, 0, &x0, &y0))
                continue;
            kai_place_room(p, rkind, x0, y0, side, side);
            SYNCLOG("Keeper AI eco test: player %d gets a %dx%d %s at engine slab (%d,%d)", (int)p, side, side, kai_room_names[want[k]],
                (int)x0, (int)y0);
        }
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
    kai_ecotest_turn();
    for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX); p++)
    {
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
        } else if (!world_keeper_of_player(p, &wi) || !wi.set_up || !wi.active || !player_exists(get_player(p)))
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
    /* its life while it slept: gold its imps would have mined, room for more creatures (portals bring them) */
    const long gold = min(days_alone * 1500L, 30000L);
    dungeon->offmap_money_owned += gold;
    dungeon->total_money_owned += gold;
    dungeon->max_creatures_attracted = (unsigned char)min(60L, (long)dungeon->max_creatures_attracted + days_alone * 2);
    SYNCLOG("Keeper AI: player %d slept %ld days: %ld gold, room for %d creatures", (int)plyr_idx, days_alone, gold,
        (int)dungeon->max_creatures_attracted);
    struct WorldKeeperInfo wi;
    if (world_keeper_of_player(plyr_idx, &wi))
    {
        kai_init(plyr_idx, wi.id_hash);
        if (getenv("KFX_WORLD_KAITEST") != NULL)
            kai_test_unlock(plyr_idx); /* (the test switch: rooms it may build while it slept) */
        kai_catch_up(plyr_idx, &kai[plyr_idx], days_alone);
        /* and its XP: what a keeper living alone those days would have earned (raids beaten, packs, levels) */
        const uint32_t xp = (uint32_t)min(days_alone, (long)KAI_SLEEP_XP_DAYS) * KAI_SLEEP_XP_DAY;
        SYNCLOG("Keeper AI: player %d earned %u XP while it slept", (int)plyr_idx, (unsigned)xp);
        world_add_player_xp(plyr_idx, xp);
        kai_pent_spend(plyr_idx, wi.id_hash);
    }
}

/******************************************************************************/
/* The player's computer assistant in endless worlds (the user, 2026-12-01: "overhaul and improve the current existing
   Assistant modes: Aggressive, Defensive, Construction Only, Move Only"; measured with tools/ai-harness: in an endless
   world every mode stalled within minutes - it never explored, so no research books, no Library or Training Room,
   creatures idle at level 1, tens of thousands of gold unspent). KeeperFX's assistant (computer6-9, keepcompp.cfg)
   still does its stock work; the brain adds, by mode:
   - Aggressive, Defensive, Construction: its Library's choice, Imps up to the limit (gold kept back), its Imps carried
     out of danger, rooms in plots round the Heart sized to the dungeon (world_layout.c; KeeperFX's own room building
     and expanding are off), digging out to what its player has seen (neutral creatures, portals, reward caves);
   - Aggressive: a party after wild packs and raiders it is clearly stronger than, hero outposts raided;
   - Defensive: a Call To Arms between raiders or a pack coming near and the Heart, its fighters dropped there; doors
     and trap places towards the danger; the wounded carried to their lairs;
   - Aggressive, Defensive, Move Only: fighters dropped on intruders, training, prisoners to torture;
   - Move Only: creatures only, as the stock mode (no digging, no building), the wounded carried to their lairs.
   It never attacks another keeper's dungeon (KeeperFX's attack plans are off for it), nor puts creatures in the
   Barracks. Runs on the simulating machine, from game state only. */
enum KaiAssistMode { KaiA_Aggressive = 0, KaiA_Defensive, KaiA_Build, KaiA_Move, KaiA_COUNT };
static const int kai_assist_persona[KaiA_COUNT] = {KaiP_Warlord, KaiP_Turtle, KaiP_Collector, KaiP_Diplomat};
static const char *const kai_assist_names[KaiA_COUNT] = {"Aggressive", "Defensive", "Construction", "Move Only"};
#define KAI_WOUNDED_PM 350    /* health (per mille) under which a creature not fighting is carried to its lair */
#define KAI_HUNT_RATIO 150    /* its army's power, % of a pack's or raid's near it, to go out after it (Aggressive) */
#define KAI_HUNT_R 50         /* slabs: wild packs and raiders it hunts (Aggressive) or meets on their way (Defensive) */
#define KAI_HUNT_GAP (20 * 60)
#define KAI_BREACH_TURNS (20 * 60) /* Defensive: after the game reports a breach, this long it may call to arms */
static uint32_t kai_breach_seen[PLAYERS_MAX];
static GameTurn kai_breach_until[PLAYERS_MAX];
static TbBool kai_assist_calling; /* (its own breach call: the one Call To Arms a Defensive assistant may make) */

TbBool world_keeper_ai_assist_holds_back(PlayerNumber plyr_idx, TbBool call_to_arms)
{
    /* the user, 2026-12-01: "computer assist defensive mode keeps dropping creatures near where the heroes are tunnelling.
       I think that is unnecessary. Only do this when the game reports a breach and use Call At Arms instead constant
       dropping": no drops at all (KeeperFX's battle and fighter events, the brain's), a Call To Arms only its own */
    if (kai_assist_mode(plyr_idx) != KaiA_Defensive)
        return false;
    return !call_to_arms || !kai_assist_calling;
}

static int kai_assist_mode(PlayerNumber p)
{
    if (!world_mode_active() || (p < 0) || (p >= PLAYERS_MAX) || !world_player_is_human(p) || world_caretaker_active(p))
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

/** Books its player could pick up are read, as a click with the Hand does (the first teaches the Library, the second the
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
        SYNCLOG("Keeper AI: player %d's assistant reads the book at engine slab (%d,%d)", (int)p,
            (int)subtile_slab(t->mappos.x.stl.num), (int)subtile_slab(t->mappos.y.stl.num));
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
    if ((dungeon->total_money_owned >= KAI_ASSIST_KEEP + 3000) && (dungeon->digger_stack_length > (uint32_t)(2 * dungeon->num_active_diggers)))
        return; /* (enough to do, and gold enough) */
    const MapSlabCoord hx = subtile_slab(heart->x.stl.num), hy = subtile_slab(heart->y.stl.num);
    long best = LONG_MAX;
    MapSlabCoord bx = 0, by = 0;
    for (int dy = -KAI_GOLD_R; dy <= KAI_GOLD_R; dy++)
        for (int dx = -KAI_GOLD_R; dx <= KAI_GOLD_R; dx++)
        {
            const struct SlabMap *slb = get_slabmap_block(hx + dx, hy + dy);
            if (slabmap_block_invalid(slb) || (slb->kind != SlbT_GOLD) ||
                !subtile_revealed(slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), p) ||
                (find_from_task_list(p, get_subtile_number(slab_subtile_center(hx + dx), slab_subtile_center(hy + dy))) >= 0))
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
                tag_blocks_for_digging_in_area(slab_subtile(bx + dx, 0), slab_subtile(by + dy, 0), p))
                gold++;
        }
    if (kai_logging())
        SYNCLOG("Keeper AI: player %d's assistant mines gold at engine slab (%d,%d): %d gold slabs, %d tunnel slabs", (int)p,
            (int)bx, (int)by, gold, marked);
}

/** A tunnel into ground its player hasn't seen (a player finds what lies round them by digging): the way with the most
 *  unseen ground and nothing that can't be dug, a dozen slabs at a time. */
#define KAI_SCOUT_GAP (20 * 120)
static GameTurn kai_scout_look[PLAYERS_MAX];
static uint8_t kai_scout_n[PLAYERS_MAX];
static void kai_assist_scout(PlayerNumber p, const struct Coord3d *heart, int reach)
{
    if ((kai_scout_look[p] != 0) && ((GameTurnDelta)(game.play_gameturn - kai_scout_look[p]) < KAI_SCOUT_GAP) &&
        (game.play_gameturn >= kai_scout_look[p]))
        return;
    kai_scout_look[p] = game.play_gameturn;
    static const int dx8[8] = {1, 1, 0, -1, -1, -1, 0, 1}, dy8[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    const MapSlabCoord hx = subtile_slab(heart->x.stl.num), hy = subtile_slab(heart->y.stl.num);
    const int d = min(reach, 22 + 6 * (int)kai_scout_n[p]);
    int best = -1, best_score = 0;
    for (int k = 0; k < 8; k++)
    {
        const MapSlabCoord cx = hx + dx8[k] * d, cy = hy + dy8[k] * d;
        int unseen = 0, solid = 0;
        for (int yy = -4; yy <= 4; yy += 2)
            for (int xx = -4; xx <= 4; xx += 2)
            {
                const struct SlabMap *slb = get_slabmap_block(cx + xx, cy + yy);
                if (slabmap_block_invalid(slb) || (slb->kind == SlbT_ROCK) || (slb->kind == SlbT_LAVA))
                    solid++;
                else if (!subtile_revealed(slab_subtile_center(cx + xx), slab_subtile_center(cy + yy), p))
                    unseen++;
            }
        const int score = unseen * 2 - solid * 3 + (int)((k + kai_scout_n[p]) % 8 == 0); /* (a turn each time on ties) */
        if ((solid < 12) && (score > best_score))
        {
            best_score = score;
            best = k;
        }
    }
    if (best < 0)
        return;
    struct Coord3d to, edge;
    to.x.val = subtile_coord_center(slab_subtile_center(hx + dx8[best] * d));
    to.y.val = subtile_coord_center(slab_subtile_center(hy + dy8[best] * d));
    to.z.val = 0;
    if (!kai_edge_toward(p, heart, &to, &edge))
        return;
    const int marked = kai_mark_tunnel(p, &edge, &to);
    kai_scout_n[p]++;
    if (kai_logging() || (marked > 0))
        SYNCLOG("Keeper AI: player %d's assistant scouts towards engine slab (%d,%d), %d slabs out: %d slabs marked", (int)p,
            (int)subtile_slab(to.x.stl.num), (int)subtile_slab(to.y.stl.num), d, marked);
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
        if ((get_creature_health_permil(t) >= KAI_WOUNDED_PM) || (cctrl->combat_flags != 0) || (cctrl->lairtng_idx <= 0) ||
            creature_is_sleeping(t) || (get_creature_state_besides_interruptions(t) == CrSt_CreatureGoingHomeToSleep))
            continue;
        const struct Thing *lair = thing_get(cctrl->lairtng_idx);
        if (!thing_exists(lair))
            continue;
        if (create_task_move_creature_to_subtile(comp, t, lair->mappos.x.stl.num, lair->mappos.y.stl.num, CrSt_CreatureGoingHomeToSleep))
        {
            if (kai_logging())
                SYNCLOG("Keeper AI: player %d's assistant carries wounded %s index %d to its lair", (int)p, thing_model_name(t), (int)t->index);
            return;
        }
    }
}

static void kai_assist_think(PlayerNumber p, int mode)
{
    struct Computer2 *comp = get_computer_player(p);
    struct Thing *heartng = find_players_dungeon_heart(p);
    if (computer_player_invalid(comp) || dungeon_invalid(comp->dungeon) || !thing_exists(heartng))
        return;
    struct Dungeon *dungeon = comp->dungeon;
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
    const TbBool builds = (mode != KaiA_Move);
    if (builds)
    {
        /* its Imps: carried out of danger, made up to the limit with gold kept back */
        kai_eco_scan_foes(p, &heart);
        kai_eco_rescue(p, comp, &heart);
        const int cap = world_pentagram_imp_cap(p, WORLD_MAX_IMPS);
        const int imps = (int)dungeon->num_active_diggers;
        const int want = min(cap, max(6, 6 + (int)(dungeon->total_area / 30)));
        const long price = is_power_available(p, PwrK_MKDIGGER) ? compute_power_price(p, PwrK_MKDIGGER, 0) : LONG_MAX / 2;
        const TbBool afford = (dungeon->total_money_owned - price >= KAI_ASSIST_KEEP) ||
            ((imps < 4) && (dungeon->total_money_owned >= price)); /* (its last Imps: below the reserve too) */
        if ((imps < want) && afford &&
            xy_walkable(heart.x.stl.num, heart.y.stl.num, p) && !kai_eco_foe_near(p, heart.x.stl.num, heart.y.stl.num, KAI_FOE_R))
            try_game_action(comp, p, GA_UseMkDigger, 0, heart.x.stl.num, heart.y.stl.num, 1, 1);
        /* books read; gold mined; ground scouted */
        kai_assist_books(p);
        kai_assist_gold(p, &heart, dungeon);
        if ((v.home_d2 == LONG_MAX) && (v.near_d2[PLAYER_GOOD] == LONG_MAX) && (dungeon->total_money_owned >= 2 * KAI_ASSIST_KEEP))
            kai_assist_scout(p, &heart, (mode == KaiA_Defensive) ? 40 : (mode == KaiA_Build) ? 45 : 70);
        /* its rooms, in plots */
        struct WorldLayoutWant wants[KaiR_COUNT];
        const int n = kai_layout_wants(p, ks, dungeon, v.own, wants);
        world_layout_step(comp, p, WlS_Compact, 0, wants, n, false, KAI_ASSIST_KEEP);
    }
    /* Defensive: a Call To Arms on the intruders when the game reports a breach, nothing else (no drops) */
    if (mode == KaiA_Defensive)
    {
        if (dungeon->times_broken_into != kai_breach_seen[p])
        {
            kai_breach_seen[p] = dungeon->times_broken_into;
            kai_breach_until[p] = game.play_gameturn + KAI_BREACH_TURNS;
            SYNCLOG("Keeper AI: player %d's dungeon is breached: its Defensive assistant may call to arms", (int)p);
        }
        if ((v.home_d2 != LONG_MAX) && (game.play_gameturn < kai_breach_until[p]) &&
            !is_task_in_progress(comp, CTT_MagicCallToArms) && computer_able_to_use_power(comp, PwrK_CALL2ARMS, 0, 1))
        {
            struct Coord3d at = v.home_pos;
            kai_assist_calling = true;
            if (create_task_magic_battle_call_to_arms(comp, &at, KAI_CTA_TURNS, kai_free_fighters(&v, 70)))
                SYNCLOG("Keeper AI: player %d's assistant calls to arms against the breach at engine slab (%d,%d)", (int)p,
                    (int)subtile_slab(at.x.stl.num), (int)subtile_slab(at.y.stl.num));
            kai_assist_calling = false;
        }
    } else
    /* intruders at home: fighters dropped on them, a Call To Arms (not Construction: it never moves creatures) */
    if ((mode != KaiA_Build) && (v.home_d2 != LONG_MAX))
    {
        kai_defend(comp, ks, &v, p);
        return;
    }
    const double own = max(v.army.power, 1.0);
    const double wild = v.near_power[PLAYER_GOOD];
    if ((mode == KaiA_Aggressive) && (wild > 0.0) && (v.near_d2[PLAYER_GOOD] <= KAI_SLABS2(KAI_HUNT_R)) &&
        (own * 100.0 >= wild * KAI_HUNT_RATIO) && (v.own - v.wounded >= KAI_MIN_FIGHTERS) &&
        ((ks->last_probe == 0) || ((GameTurnDelta)(game.play_gameturn - ks->last_probe) > KAI_HUNT_GAP)))
    {
        ks->last_probe = game.play_gameturn;
        kai_send_party(comp, p, &heart, &v.near_pos[PLAYER_GOOD], kai_free_fighters(&v, 70));
        SYNCLOG("Keeper AI: player %d's assistant goes after the heroes or a pack at engine slab (%d,%d)", (int)p,
            (int)subtile_slab(v.near_pos[PLAYER_GOOD].x.stl.num), (int)subtile_slab(v.near_pos[PLAYER_GOOD].y.stl.num));
    }
    if (mode == KaiA_Defensive)
    {
        /* doors and trap places towards the nearest danger */
        const struct Coord3d *foe = NULL;
        long best = LONG_MAX;
        for (PlayerNumber o = 0; o < PLAYERS_MAX; o++)
            if ((v.near_d2[o] < best) && kai_enemy(p, o))
            {
                best = v.near_d2[o];
                foe = &v.near_pos[o];
            }
        if (foe != NULL)
            kai_fortify(comp, ks, p, &heart, foe);
    }
    if ((mode == KaiA_Defensive) || (mode == KaiA_Move))
        kai_assist_wounded(comp, p);
    if (mode == KaiA_Move)
        kai_assist_books(p); /* (reading what lies on its ground is no digging or building) */
    /* calm work, by mode */
    static const int masks[KaiA_COUNT] = {
        KaiN_Focus | KaiN_Train | KaiN_Torture | KaiN_Explore | KaiN_Outpost | KaiN_Revealed,
        KaiN_Focus | KaiN_Train | KaiN_Torture | KaiN_Explore | KaiN_Revealed,
        KaiN_Focus | KaiN_Explore | KaiN_Revealed,
        KaiN_Train | KaiN_Torture};
    kai_nurture_mask = masks[mode];
    if (kai_nurture_mask & KaiN_Torture) /* (its player's captives: the same ledger, no Heal from its player's gold) */
        world_captives_think(comp, p, v.home_d2 != LONG_MAX, false, 0);
    kai_nurture_explore = 80;
    kai_nurture(comp, ks, &v, p, &heart);
    kai_nurture_mask = KaiN_All;
    kai_nurture_explore = 0;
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

static void kai_pent_spend(PlayerNumber p, uint32_t id_hash)
{
    if (!world_mode_active() || (p < 0) || (p >= PLAYERS_MAX) || !kai[p].used || !world_keeper_ai_earns_xp(p))
        return;
    kai_test_xp(p);
    if (world_pentagram_free(p) <= 0)
        return;
    const int n = world_pentagram_ai_spend(p, kai_pent_foci[kai[p].personality], 4, id_hash);
    if (n > 0)
        SYNCLOG("Keeper AI: player %d (%s, level %d) spent %d Ability Point%s: %d spent, %d free; Imp limit %d", (int)p,
            kai_traits[kai[p].personality].name, world_player_level(p), n, (n == 1) ? "" : "s", world_pentagram_spent(p),
            world_pentagram_free(p), world_pentagram_imp_cap(p, WORLD_MAX_IMPS));
}

void world_keeper_ai_slot_taken(PlayerNumber plyr_idx, int k)
{
    if (!world_mode_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX) || (k < 0) || (k >= KAI_XP_KEEPERS))
        return;
    world_pentagram_seat_reset(plyr_idx, false);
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
    memset(kai, 0, sizeof(kai));
    memset(kai_eco, 0, sizeof(kai_eco));
    memset(kai_mood_who, 0, sizeof(kai_mood_who));
    memset(kai_mood_when, 0, sizeof(kai_mood_when));
    memset(kai_set_side, 0, sizeof(kai_set_side));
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
    memset(kai_gold_look, 0, sizeof(kai_gold_look));
    memset(kai_scout_look, 0, sizeof(kai_scout_look));
    memset(kai_scout_n, 0, sizeof(kai_scout_n));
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
