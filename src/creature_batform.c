/******************************************************************************/
// Endless Keeper (private): bat form.
/******************************************************************************/
/** @file creature_batform.c
 *     The spell effect BAT_FORM (magic.cfg SpellFlags = BAT_FORM; the Vampire Lord's Swarm of Bats, the user's
 *     design of 2026-12-14): the creature disappears into a swarm of bats, the swarm flies up to 6 slabs, the bats
 *     close on its middle and the creature appears again.
 * @par Purpose:
 *     While the spell lasts the creature is blocked like a teleporting one (CCSpl_BatForm), is not drawn, cannot be
 *     hit or picked up, and is carried in a straight line to the landing place picked when the spell was cast
 *     (kept in cctrl->teleport_x/y, which the save holds). The bats are effect elements of the model the spell
 *     names as its AuraEffect; they are things like any other, so every renderer, Possession and a joined game
 *     show them. Each turn every bat is put where a formula of the game turn says: round the creature, on its own
 *     wandering loop, the whole swarm scaled by a "spread" that eases from 0 (they come out of his middle) to 1
 *     and back to 0 at the landing place (they fuse). Bats may pass through each other.
 *
 *     Phases, by the spell's turns left: the first BATFORM_BURST_TURNS the swarm spreads where he stood; then it
 *     flies; on arrival the turns left are cut to BATFORM_FUSE_TURNS. The creature's own picture is half-clear for
 *     the first and last BATFORM_FADE_TURNS and hidden between. Everything is read from the spell's turns left and
 *     the creature's position, so a save made in mid-flight loads into the same flight; only the list of a
 *     creature's bats is not saved (new ones are made, the old ones run out within a few turns).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "creature_batform.h"

#include "bflib_math.h"
#include "bflib_planar.h"
#include "config_creature.h"
#include "config_effects.h"
#include "config_magic.h"
#include "creature_control.h"
#include "creature_graphics.h"
#include "creature_instances.h"
#include "creature_states.h"
#include "engine_camera.h"
#include "game_legacy.h"
#include "map_columns.h"
#include "map_data.h"
#include "sound_manager.h"
#include "sounds.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_doors.h"
#include "thing_effects.h"
#include "thing_list.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "thing_stats.h"
#include "post_inc.h"

/* The retreat (the user's rule, 2026-12-14): a creature fighting on its own becomes the swarm only to get away from
 * its enemy, and only each time it has lost two more petals of its health flower since the last time. Once it has
 * landed it holds its ground and uses what reaches the enemy from there (the Vampire Lord: Drain) until the enemy is
 * close again; from then on it fights by hand as before. */
#define BATFORM_RETREAT_PETALS 2
/* Ways tried for the retreat, all round, the one straight away from the enemy first. */
#define BATFORM_RETREAT_WAYS 16
/* "Close again": the enemy this near ends the holding. Farther than BATFORM_HOLD_FAR it walks nearer instead. */
#define BATFORM_HOLD_CLOSE (COORD_PER_SLB * 3 / 2)
#define BATFORM_HOLD_FAR (COORD_PER_SLB * 7)
/* The holding ends by itself after this many turns; a creature with nothing that reaches the enemy only waits a
 * short while for it to come. */
#define BATFORM_HOLD_TURNS 600
#define BATFORM_HOLD_BARE_TURNS 60
/* The swarm's size at full spread: radius across the floor and up and down, map units. */
#define BATFORM_RADIUS 300
#define BATFORM_RADIUS_Z 110
/* Turns a bat lives without being steered again. */
#define BATFORM_BAT_LIFE 3
/* Rebirth (the user, 2026-12-15): where it died its bats "spread out, make it procedural between 3 slabs to 5"; at
 * the lair "the bats appear procedurally between 5 to 3 slabs and move in to merge" */
#define BATFORM_FAR_MIN (COORD_PER_SLB * 3)
#define BATFORM_FAR_MAX (COORD_PER_SLB * 5)
#define BATFORM_SEE_THROUGH_TURNS 4     /* twice this: see-through, then more so (or the other way round, arriving) */
#define BATFORM_SOUND_TAIL 4            /* the sound files end 0.2 s after the turns they are made for */
#define BATFORM_FLOCKS 16
#define BATFORM_SWARMS 24

struct BatSwarm {
    ThingIndex owner;
    int32_t born;                      /* the owner's creation turn: tells a new thing in a reused slot */
    uint32_t seen;                     /* game turn of the last steering */
    unsigned char arriving;            /* the bats come in from far off and it appears where it stands (rebirth) */
    ThingIndex bat[BATFORM_BATS];
};
static struct BatSwarm swarms[BATFORM_SWARMS];
static TbBool batform_arriving = false;   /* creature_batform_begin: this one is an arrival (rebirth), not a flight */
static SpellKind batform_test_spell = 0;    /* rule tests: every creature's own swarm spell */
static struct BatSwarm *batform_swarm(const struct Thing *thing);

/* Per creature, by thing index; not saved: after a load the count of lost petals starts from the health it has. */
struct BatRetreat {
    int32_t born;                      /* the thing's creation turn: tells a new thing in a reused slot */
    uint32_t hold_since;               /* game turn it landed from a retreat */
    unsigned char known;
    unsigned char mark;                /* petals it had when it last became a swarm; goes up again as it heals */
    unsigned char retreating;          /* the swarm it is now is a retreat */
    unsigned char holding;             /* landed from a retreat: holds its ground */
};
static struct BatRetreat retreats[THINGS_COUNT];

/** Petals of the health flower, 0..7, as engine_render.c choose_health_sprite draws them. */
static int batform_petals(const struct Thing *thing)
{
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl) || (cctrl->max_health <= 0) || (thing->health <= 0))
        return 0;
    const long petals = 8 * (long)thing->health / (long)cctrl->max_health;
    return (petals > 7) ? 7 : (int)petals;
}

static struct BatRetreat *batform_retreat(const struct Thing *thing)
{
    if ((thing->index <= 0) || (thing->index >= THINGS_COUNT))
        return NULL;
    struct BatRetreat *rt = &retreats[thing->index];
    const int petals = batform_petals(thing);
    if (!rt->known || (rt->born != (int32_t)thing->creation_turn))
    {
        rt->known = 1;
        rt->born = (int32_t)thing->creation_turn;
        rt->hold_since = 0;
        rt->mark = (unsigned char)petals;
        rt->retreating = 0;
        rt->holding = 0;
    }
    if (petals > rt->mark)
        rt->mark = (unsigned char)petals;
    return rt;
}

/** The creature it fights on its own (not possessed), or INVALID_THING. */
static struct Thing *batform_enemy(const struct Thing *thing)
{
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl) || flag_is_set(thing->alloc_flags, TAlF_IsControlled)
     || (thing->active_state != CrSt_CreatureInCombat))
        return INVALID_THING;
    struct Thing *enemy = thing_get(cctrl->combat.battle_enemy_idx);
    if (!thing_exists(enemy) || !thing_is_creature(enemy))
        return INVALID_THING;
    return enemy;
}

static struct CastedSpellData *batform_spell(const struct Thing *thing)
{
    struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl) || !flag_is_set(cctrl->stateblock_flags, CCSpl_BatForm))
        return NULL;
    for (int i = 0; i < CREATURE_MAX_SPELLS_CASTED_AT; i++)
    {
        struct CastedSpellData *cspell = &cctrl->casted_spells[i];
        if ((cspell->spkind != 0) && flag_is_set(get_spell_config(cspell->spkind)->spell_flags, CSAfF_BatForm))
            return cspell;
    }
    return NULL;
}

TbBool creature_in_bat_form(const struct Thing *thing)
{
    if (!thing_is_creature(thing))
        return false;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    return !creature_control_invalid(cctrl) && flag_is_set(cctrl->stateblock_flags, CCSpl_BatForm);
}

int creature_batform_look(const struct Thing *thing)
{
    if (!creature_in_bat_form(thing))
        return BatLook_Solid;
    const struct CastedSpellData *cspell = batform_spell(thing);
    if (cspell == NULL)
        return BatLook_Solid;
    const struct SpellConfig *spconf = get_spell_config(cspell->spkind);
    if (cspell->duration <= BATFORM_FADE_TURNS)
        return BatLook_Faded;
    if (spconf->duration - cspell->duration < BATFORM_FADE_TURNS)
    {
        /* leaving: it fades out. Arriving (rebirth): it was never here, it is hidden from the first turn. */
        for (int sidx = 0; sidx < BATFORM_SWARMS; sidx++)
        {
            if ((swarms[sidx].owner == thing->index) && (swarms[sidx].born == (int32_t)thing->creation_turn) && swarms[sidx].arriving)
                return BatLook_Hidden;
        }
        return BatLook_Faded;
    }
    return BatLook_Hidden;
}

/** Can the creature be at this place in the air (nothing solid, no door it cannot pass)? */
static TbBool batform_can_pass(const struct Thing *thing, const struct Coord3d *pos)
{
    if (thing_in_wall_at(thing, pos))
        return false;
    struct Thing *doortng = get_door_for_position(pos->x.stl.num, pos->y.stl.num);
    if (!thing_is_invalid(doortng) && !door_will_open_for_thing(doortng, thing))
        return false;
    return true;
}

/** Where a swarm flying this way lands: the last good landing place within reach. False: no way. */
static TbBool batform_landing(const struct Thing *thing, long angle, MapCoordDelta reach, struct Coord3d *dest)
{
    TbBool found = false;
    for (MapCoordDelta dist = COORD_PER_STL / 2; dist <= reach; dist += COORD_PER_STL / 2)
    {
        struct Coord3d pos;
        pos.x.val = thing->mappos.x.val + distance_with_angle_to_coord_x(dist, angle);
        pos.y.val = thing->mappos.y.val + distance_with_angle_to_coord_y(dist, angle);
        pos.z.val = thing->mappos.z.val;
        if (!batform_can_pass(thing, &pos))
            break;
        if (dist < BATFORM_MIN_FLIGHT)
            continue;
        /* a place to land: the middle of this subtile, on ground that does not hurt it */
        struct Coord3d land;
        land.x.val = subtile_coord_center(pos.x.stl.num);
        land.y.val = subtile_coord_center(pos.y.stl.num);
        land.z.val = thing->mappos.z.val;
        if (!batform_can_pass(thing, &land) || !thing_is_invalid(get_door_for_position(land.x.stl.num, land.y.stl.num)))
            continue;
        if (terrain_toxic_for_creature_at_position(thing, land.x.stl.num, land.y.stl.num))
            continue;
        land.z.val = get_floor_height_at(&land);
        *dest = land;
        found = true;
    }
    return found;
}

TbBool creature_batform_destination(const struct Thing *thing, struct Coord3d *dest)
{
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl))
        return false;
    const MapCoordDelta reach = BATFORM_REACH_SLABS * COORD_PER_SLB;
    const struct Thing *enemy = batform_enemy(thing);
    if (thing_is_invalid(enemy))
        return batform_landing(thing, thing->move_angle_xy, reach, dest);
    /* a retreat: the way that leaves it farthest from its enemy; the one straight away from it unless another
     * is better by a subtile; none unless it gains the shortest flight's length */
    const long away = get_angle_xy_to(&enemy->mappos, &thing->mappos);
    MapCoordDelta best = get_2d_distance(&thing->mappos, &enemy->mappos) + BATFORM_MIN_FLIGHT - 1;
    TbBool found = false;
    for (int k = 0; k < BATFORM_RETREAT_WAYS; k++)
    {
        const int off = ((k + 1) / 2) * ((k & 1) ? 1 : -1);        /* 0, 1, -1, 2, -2 ... sixteenths of a turn */
        const long angle = (away + off * (DEGREES_360 / BATFORM_RETREAT_WAYS)) & ANGLE_MASK;
        struct Coord3d land;
        if (!batform_landing(thing, angle, reach, &land))
            continue;
        const MapCoordDelta d = get_2d_distance(&land, &enemy->mappos);
        if (d > best + (found ? COORD_PER_STL : 0))
        {
            best = d;
            *dest = land;
            found = true;
        }
    }
    return found;
}

int creature_batform_flight_turns(MapCoordDelta dist)
{
    /* creature_batform_process, counted through: it sets off 3 turns before the burst is over, gathers speed, slows
     * into the landing, and the bats then close in */
    int turns = BATFORM_BURST_TURNS - 3;
    for (int flown = 0; flown < 400; flown++)
    {
        MapCoordDelta step = 40 + 40 * flown;
        if (step > BATFORM_SPEED)
            step = BATFORM_SPEED;
        if (step > dist / 2 + 24)
            step = dist / 2 + 24;
        turns++;
        if (dist <= step)
            break;
        dist -= step;
    }
    return turns + BATFORM_FUSE_TURNS;
}

int creature_batform_sound_variant(int turns, int count)
{
    if (count < 1)
        return -1;
    int k = (turns - BATFORM_SOUND_FIRST + BATFORM_SOUND_STEP / 2) / BATFORM_SOUND_STEP;
    if (k < 0)
        k = 0;
    if (k > count - 1)
        k = count - 1;
    return k;
}

/* The swarm's sound (the user, 2026-12-15: a bats sound "for when the Vampire Lord turns into bats", "a smooth
 * transition volume at the start of the transformation and the end"). A sound sent to the players of a served game
 * is a one-shot whose volume cannot be changed afterwards, and a swarm lasts as long as it flies; so the sound
 * comes in files of rising length (sounds.cfg name BAT_SWARM, a mod's: file k fits BATFORM_SOUND_FIRST +
 * k * BATFORM_SOUND_STEP turns), each swelling in over the burst and dying away as the bats close in, and the one
 * that fits this flight is played once. No such name: no sound. */
static void batform_sound(struct Thing *thing, const struct Coord3d *dest)
{
    const SoundSmplTblID first = sound_manager_get_id(BATFORM_SOUND_NAME);
    if (first <= 0)
        return;
    int count = sound_manager_get_count(BATFORM_SOUND_NAME);
    if (count < 1)
        count = 1;
    const int turns = creature_batform_flight_turns(get_2d_distance(&thing->mappos, dest));
    const int k = creature_batform_sound_variant(turns, count);
    thing_play_sample(thing, first + k, NORMAL_PITCH, 0, 3, 0, 4, FULL_LOUDNESS);
    SYNCLOG("Bat form: thing %d flies about %d turns, sound %s file %d of %d (sample %d)", (int)thing->index, turns,
        BATFORM_SOUND_NAME, k + 1, count, (int)(first + k));
}

TbBool creature_batform_begin(struct Thing *thing)
{
    struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    struct Coord3d dest;
    if (creature_control_invalid(cctrl) || (cctrl->stateblock_flags != 0))
        return false;
    if (batform_arriving)
    {
        /* reborn at its lair: it goes nowhere, the bats come to it */
        struct BatSwarm *sw = batform_swarm(thing);
        if (sw == NULL)
            return false;
        sw->arriving = 1;
        struct BatRetreat *art = batform_retreat(thing);
        if (art != NULL)
        {
            art->retreating = 0;
            art->holding = 0;
            art->mark = (unsigned char)batform_petals(thing);
        }
        cctrl->teleport_x = thing->mappos.x.stl.num;
        cctrl->teleport_y = thing->mappos.y.stl.num;
        set_flag(cctrl->stateblock_flags, CCSpl_BatForm);
        thing->movement_flags |= TMvF_Flying;
        const SoundSmplTblID first = sound_manager_get_id(BATFORM_SOUND_NAME);
        if (first > 0)
        {
            int count = sound_manager_get_count(BATFORM_SOUND_NAME);
            const int k = creature_batform_sound_variant(BATFORM_ARRIVE_TURNS + BATFORM_FUSE_TURNS, (count < 1) ? 1 : count);
            thing_play_sample(thing, first + k, NORMAL_PITCH, 0, 3, 0, 4, FULL_LOUDNESS);
        }
        SYNCLOG("Bat form: thing %d appears out of a gathering swarm at (%d,%d) in %d turns", (int)thing->index,
            (int)thing->mappos.x.stl.num, (int)thing->mappos.y.stl.num, BATFORM_ARRIVE_TURNS + BATFORM_FUSE_TURNS);
        return true;
    }
    if (!creature_batform_destination(thing, &dest))
        return false;
    if (creature_is_dragging_something(thing))
    {
        struct Thing *droptng = thing_get(cctrl->dragtng_idx);
        if (droptng->class_id == TCls_Creature)
            stop_creature_being_dragged_by(droptng, thing);
        else
            creature_drop_dragged_object(thing, droptng);
    }
    struct BatRetreat *rt = batform_retreat(thing);
    if (rt != NULL)
    {
        rt->retreating = !thing_is_invalid(batform_enemy(thing));
        rt->holding = 0;
        rt->mark = (unsigned char)batform_petals(thing);
    }
    cctrl->teleport_x = dest.x.stl.num;
    cctrl->teleport_y = dest.y.stl.num;
    set_flag(cctrl->stateblock_flags, CCSpl_BatForm);
    thing->movement_flags |= TMvF_Flying;
    thing->move_angle_xy = get_angle_xy_to(&thing->mappos, &dest);
    batform_sound(thing, &dest);
    return true;
}

void creature_batform_end(struct Thing *thing)
{
    struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl))
        return;
    clear_flag(cctrl->stateblock_flags, CCSpl_BatForm);
    const struct CreatureModelConfig *crconf = creature_stats_get_from_thing(thing);
    if (!crconf->flying && !creature_under_spell_effect(thing, CSAfF_Flying))
    {
        thing->movement_flags &= ~TMvF_Flying;
        struct Coord3d pos = thing->mappos;
        pos.z.val = get_floor_height_at(&pos);
        move_thing_in_map(thing, &pos);
    }
    thing->veloc_base.x.val = 0;
    thing->veloc_base.y.val = 0;
    thing->veloc_base.z.val = 0;
    struct BatRetreat *rt = batform_retreat(thing);
    if ((rt != NULL) && rt->retreating)
    {
        /* landed from a retreat: it holds its ground, facing the enemy it left */
        rt->retreating = 0;
        rt->holding = 1;
        rt->hold_since = (uint32_t)game.play_gameturn;
        const struct Thing *enemy = thing_get(cctrl->combat.battle_enemy_idx);
        if ((cctrl->combat_flags != 0) && thing_exists(enemy) && thing_is_creature(enemy))
            thing->move_angle_xy = get_angle_xy_to(&thing->mappos, &enemy->mappos);
    }
    for (int s = 0; s < BATFORM_SWARMS; s++)
    {
        struct BatSwarm *sw = &swarms[s];
        if ((sw->owner != thing->index) || (sw->born != (int32_t)thing->creation_turn))
            continue;
        for (int i = 0; i < BATFORM_BATS; i++)
        {
            struct Thing *bat = thing_get(sw->bat[i]);
            if (thing_exists(bat) && (bat->class_id == TCls_EffectElem) && (bat->parent_idx == thing->index))
                bat->health = 1;
        }
        sw->owner = 0;
        sw->arriving = 0;
    }
}

/** 0..256, eased at both ends, for a 0..256 input (smoothstep). */
static int batform_ease(int x)
{
    if (x <= 0)
        return 0;
    if (x >= 256)
        return 256;
    return (x * x * (768 - 2 * x)) >> 16;
}

static uint32_t batform_hash(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

static struct BatSwarm *batform_swarm(const struct Thing *thing)
{
    struct BatSwarm *spare = NULL;
    for (int s = 0; s < BATFORM_SWARMS; s++)
    {
        struct BatSwarm *sw = &swarms[s];
        if ((sw->owner == thing->index) && (sw->born == (int32_t)thing->creation_turn))
            return sw;
        if ((spare == NULL) && ((sw->owner == 0) || (game.play_gameturn - sw->seen > BATFORM_BAT_LIFE)))
            spare = sw;
    }
    if (spare != NULL)
    {
        memset(spare, 0, sizeof(*spare));
        spare->owner = thing->index;
        spare->born = (int32_t)thing->creation_turn;
    }
    return spare;
}

/** Puts every bat of a swarm where it is this turn, round `centre`. spread 0..256: how far the swarm's own cloud is
 * open. far 0..256: how much of its own way out each bat is (a direction and a length of BATFORM_FAR_MIN..MAX of its
 * own, for the swarm that scatters at a death and the one that gathers at a rebirth). see_through 0..2: the bats are
 * drawn solid, see-through or more so (they ease in and out of sight, never pop). */
static void batform_place(ThingIndex *bats, int count, const struct Coord3d *centre, long mid_z, PlayerNumber owner, ThingIndex parent,
    uint32_t seed, short face, ThingModel eelmodel, int spread, int far, int see_through)
{
    const long t = (long)game.play_gameturn;
    for (int i = 0; i < count; i++)
    {
        const uint32_t h = batform_hash(seed + (uint32_t)i * 40503u);
        /* its own loop: two turnings across the floor that never line up, one up and down */
        const long w1 = 70 + (h & 63), w2 = 95 + ((h >> 6) & 63), w3 = 60 + ((h >> 12) & 63), w4 = 150 + ((h >> 18) & 127);
        const long p1 = (h >> 3) & 2047, p2 = (h >> 9) & 2047, p3 = (h >> 15) & 2047, p4 = (h >> 20) & 2047;
        const long rad = BATFORM_RADIUS * (150 + (long)((h >> 25) & 105)) / 256;     /* 0.6 .. 1.0 of the radius */
        long ox = (rad * (LbSinL(w1 * t + p1) >> 8)) >> 8;
        long oy = (rad * (LbCosL(w2 * t + p2) >> 8)) >> 8;
        ox += ((rad / 3) * (LbSinL(w4 * t + p4) >> 8)) >> 8;
        oy += ((rad / 3) * (LbCosL(w4 * t + p3) >> 8)) >> 8;
        long oz = (BATFORM_RADIUS_Z * (LbSinL(w3 * t + p3) >> 8)) >> 8;
        ox = ox * spread / 256;
        oy = oy * spread / 256;
        if (far > 0)
        {
            /* its own way out: the directions are dealt round the circle, each a little off, so the swarm opens
             * to all sides; the lengths differ from bat to bat */
            const uint32_t g = batform_hash(h ^ 0x9e3779b9u);
            const long ang = (2048L * i / count + (long)(g & 127) + (long)(seed & 2047)) & 2047;
            const long len = BATFORM_FAR_MIN + (long)((g >> 8) % (uint32_t)(BATFORM_FAR_MAX - BATFORM_FAR_MIN + 1));
            ox += ((len * (LbSinL(ang) >> 8)) >> 8) * far / 256;
            oy += ((len * (LbCosL(ang) >> 8)) >> 8) * far / 256;
        }
        struct Coord3d pos;
        long x = (long)centre->x.val + ox, y = (long)centre->y.val + oy;
        const long edge_x = (long)game.map_subtiles_x * COORD_PER_STL - 1, edge_y = (long)game.map_subtiles_y * COORD_PER_STL - 1;
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        if (x > edge_x) x = edge_x;
        if (y > edge_y) y = edge_y;
        pos.x.val = x;
        pos.y.val = y;
        long z = mid_z + oz * spread / 256;
        pos.z.val = (z > 0) ? z : 0;
        struct Thing *bat = thing_get(bats[i]);
        if (!thing_exists(bat) || (bat->class_id != TCls_EffectElem) || (bat->model != eelmodel) || (bat->parent_idx != parent))
        {
            bat = create_effect_element(&pos, eelmodel, owner);
            if (thing_is_invalid(bat))
            {
                bats[i] = 0;
                continue;
            }
            bats[i] = bat->index;
            bat->parent_idx = parent;
            bat->move_angle_xy = face;
            /* wing beats out of step */
            const long frames = keepersprite_frames(bat->anim_sprite);
            if (frames > 1)
                bat->anim_time = (long)((h >> 8) % (uint32_t)frames) << 8;
        } else
        {
            if ((bat->mappos.x.val != pos.x.val) || (bat->mappos.y.val != pos.y.val))
                bat->move_angle_xy = get_angle_xy_to(&bat->mappos, &pos);
            move_thing_in_map(bat, &pos);
        }
        bat->rendering_flags = (bat->rendering_flags & ~TRF_Transpar_Flags)
            | ((see_through >= 2) ? TRF_Transpar_4 : (see_through == 1) ? TRF_Transpar_8 : 0);
        bat->veloc_base.x.val = 0;
        bat->veloc_base.y.val = 0;
        bat->veloc_base.z.val = 0;
        bat->health = BATFORM_BAT_LIFE;
    }
}

/** The creature's own swarm, round the creature. */
static void batform_steer(struct Thing *thing, ThingModel eelmodel, int spread, int far, int see_through)
{
    struct BatSwarm *sw = batform_swarm(thing);
    if (sw == NULL)
        return;
    sw->seen = game.play_gameturn;
    batform_place(sw->bat, BATFORM_BATS, &thing->mappos, (long)thing->mappos.z.val + (long)thing->clipbox_size_z * 5 / 8, thing->owner,
        thing->index, (uint32_t)thing->index * 2654435761u + (uint32_t)sw->born, thing->move_angle_xy, eelmodel, spread, far,
        see_through);
}

/* A swarm without its creature: the bats a creature leaves where it died, when it is reborn at its lair
 * (creature_batform_rebirth_leave). They burst out of the spot and fly apart, each its own 3 to 5 slabs, going
 * see-through at the end. Not saved: after a load the bats left behind run out by themselves (3 turns). */
struct BatFlock {
    unsigned char active;
    PlayerNumber owner;
    ThingModel eel;
    short face;
    uint32_t start, seed;
    long mid_z;
    struct Coord3d centre;
    int count;
    ThingIndex bat[BATFORM_BOSS_BATS];
};
static struct BatFlock flocks[BATFORM_FLOCKS];

int creature_batform_flocks(void)
{
    int n = 0;
    for (int f = 0; f < BATFORM_FLOCKS; f++)
        n += flocks[f].active ? 1 : 0;
    return n;
}

void creature_batform_turn(void)
{
    for (int f = 0; f < BATFORM_FLOCKS; f++)
    {
        struct BatFlock *fl = &flocks[f];
        if (!fl->active)
            continue;
        const long t = (long)game.play_gameturn - (long)fl->start;
        if ((t < 0) || (t >= BATFORM_SCATTER_TURNS))
        {
            /* over (or a game was loaded under it): the bats go at their next turn */
            for (int i = 0; i < fl->count; i++)
            {
                struct Thing *bat = thing_get(fl->bat[i]);
                if (thing_exists(bat) && (bat->class_id == TCls_EffectElem) && (bat->model == fl->eel) && (bat->parent_idx == 0))
                    bat->health = 1;
            }
            fl->active = 0;
            continue;
        }
        /* out fast, slowing: 256 - (1 - x)^2 */
        const long left = 256 - t * 256 / BATFORM_SCATTER_TURNS;
        const int far = (int)(256 - left * left / 256);
        const int fade = (t >= BATFORM_SCATTER_TURNS - BATFORM_SEE_THROUGH_TURNS) ? 2
            : (t >= BATFORM_SCATTER_TURNS - 2 * BATFORM_SEE_THROUGH_TURNS) ? 1 : 0;
        batform_place(fl->bat, fl->count, &fl->centre, fl->mid_z, fl->owner, 0, fl->seed, fl->face, fl->eel,
            batform_ease(t * 256 / BATFORM_BURST_TURNS), far, fade);
        if (t == 0 && fl->count == BATFORM_BATS)
        {
            /* its sound, from one of the bats (the creature itself is at its lair by now) */
            const SoundSmplTblID first = sound_manager_get_id(BATFORM_SOUND_NAME);
            struct Thing *bat = thing_get(fl->bat[0]);
            if ((first > 0) && thing_exists(bat))
            {
                int count = sound_manager_get_count(BATFORM_SOUND_NAME);
                const int k = creature_batform_sound_variant(BATFORM_SCATTER_TURNS - BATFORM_SOUND_TAIL, (count < 1) ? 1 : count);
                thing_play_sample(bat, first + k, NORMAL_PITCH, 0, 3, 0, 4, FULL_LOUDNESS);
            }
        }
    }
}

SpellKind creature_batform_own_spell(const struct Thing *thing)
{
    if (batform_test_spell != 0)
        return batform_test_spell;
    if (!thing_is_creature(thing))
        return 0;
    const struct CreatureModelConfig *crconf = creature_stats_get_from_thing(thing);
    for (int i = 0; i < LEARNED_INSTANCES_COUNT; i++)
    {
        const CrInstance id = crconf->learned_instance_id[i];
        if (id <= CrInst_NULL)
            continue;
        const struct InstanceInfo *inf = creature_instance_info_get(id);
        if ((inf->validate_target_func == 0)
         || (creature_instances_validate_func_list[inf->validate_target_func] != validate_target_benefits_from_bat_form))
            continue;
        const SpellKind spell = (SpellKind)inf->func_params[0];
        const struct SpellConfig *spconf = get_spell_config(spell);
        if ((spell > 0) && flag_is_set(spconf->spell_flags, CSAfF_BatForm) && (spconf->aura_effect < 0))
            return spell;
    }
    return 0;
}

void creature_batform_test_spell(SpellKind spell)
{
    batform_test_spell = spell;
}

static TbBool batform_scatter(struct Thing *thing, TbBool boss)
{
    const SpellKind spell = creature_batform_own_spell(thing);
    if (spell == 0)
        return false;
    struct BatFlock *fl = NULL;
    for (int f = 0; f < BATFORM_FLOCKS; f++)
    {
        if (!flocks[f].active)
        {
            fl = &flocks[f];
            break;
        }
    }
    if (fl == NULL)
        return false;
    /* the bats of a swarm it was in go with the old place */
    creature_batform_end(thing);
    memset(fl, 0, sizeof(*fl));
    fl->active = 1;
    fl->count = boss ? BATFORM_BOSS_BATS : BATFORM_BATS;
    fl->owner = thing->owner;
    fl->eel = (ThingModel)(-get_spell_config(spell)->aura_effect);
    fl->face = thing->move_angle_xy;
    fl->start = (uint32_t)game.play_gameturn;
    fl->seed = batform_hash((uint32_t)thing->index * 2654435761u + (uint32_t)game.play_gameturn);
    fl->centre = thing->mappos;
    fl->mid_z = (long)thing->mappos.z.val + (long)thing->clipbox_size_z * 5 / 8;
    /* The fight can end after this turn's flock update. Fill the space
     * vacated by the boss immediately, even in that case. */
    if (boss)
        batform_place(fl->bat, fl->count, &fl->centre, fl->mid_z, fl->owner, 0, fl->seed, fl->face, fl->eel, 0, 0, 0);
    SYNCLOG("Bat form: thing %d leaves a scattering swarm at (%d,%d) for %d turns", (int)thing->index,
        (int)thing->mappos.x.stl.num, (int)thing->mappos.y.stl.num, BATFORM_SCATTER_TURNS);
    return true;
}

TbBool creature_batform_rebirth_leave(struct Thing *thing)
{
    return batform_scatter(thing, false);
}

TbBool creature_batform_boss_leave(struct Thing *thing)
{
    return batform_scatter(thing, true);
}

TbBool creature_batform_rebirth_arrive(struct Thing *thing)
{
    const SpellKind spell = creature_batform_own_spell(thing);
    struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if ((spell == 0) || creature_control_invalid(cctrl))
        return false;
    if (creature_under_spell_effect(thing, CSAfF_BatForm))
        clean_spell_effect(thing, CSAfF_BatForm);
    if (cctrl->stateblock_flags != 0)
        return false;               /* frozen, a chicken...: it just stands there */
    batform_arriving = true;
    apply_spell_effect_to_thing(thing, spell, cctrl->exp_level, thing->owner);
    batform_arriving = false;
    return creature_in_bat_form(thing);
}

void creature_batform_process(struct Thing *thing, struct CastedSpellData *cspell)
{
    struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    const struct SpellConfig *spconf = get_spell_config(cspell->spkind);
    if (creature_control_invalid(cctrl) || !flag_is_set(cctrl->stateblock_flags, CCSpl_BatForm))
        return;
    /* the phases are timed from the spell's own length: anything that made this cast longer is taken off */
    if (cspell->duration > spconf->duration)
        cspell->duration = spconf->duration;
    const GameTurnDelta elapsed = spconf->duration - cspell->duration;
    struct Coord3d dest;
    dest.x.val = subtile_coord_center(cctrl->teleport_x);
    dest.y.val = subtile_coord_center(cctrl->teleport_y);
    dest.z.val = 0;
    dest.z.val = get_floor_height_at(&dest);
    int spread, far = 0, see_through = 0;
    struct BatSwarm *asw = batform_swarm(thing);
    if ((asw != NULL) && asw->arriving && (cspell->duration > BATFORM_FUSE_TURNS))
    {
        /* reborn: the bats come in from their 3 to 5 slabs, fast at first, slowing into the swarm round the spot
         * (they come into sight see-through); then they close on the middle as any swarm does */
        if (elapsed >= BATFORM_ARRIVE_TURNS)
            cspell->duration = BATFORM_FUSE_TURNS + 1;       /* the caller takes one off this turn */
        const long left = 256 - ((elapsed < BATFORM_ARRIVE_TURNS) ? elapsed : BATFORM_ARRIVE_TURNS) * 256 / BATFORM_ARRIVE_TURNS;
        far = (int)(left * left / 256);
        see_through = (elapsed < BATFORM_SEE_THROUGH_TURNS) ? 2 : (elapsed < 2 * BATFORM_SEE_THROUGH_TURNS) ? 1 : 0;
        spread = 256;
    } else
    if (cspell->duration <= BATFORM_FUSE_TURNS)
    {
        /* at the landing place (a spell that ran out on the way lands here and now): the bats close on the middle */
        if ((thing->mappos.x.val != dest.x.val) || (thing->mappos.y.val != dest.y.val))
        {
            struct Coord3d pos = thing->mappos;
            if (thing_in_wall_at(thing, &pos) || terrain_toxic_for_creature_at_position(thing, pos.x.stl.num, pos.y.stl.num))
                pos = dest;
            pos.z.val = get_floor_height_at(&pos);
            move_thing_in_map(thing, &pos);
            cctrl->teleport_x = pos.x.stl.num;
            cctrl->teleport_y = pos.y.stl.num;
        }
        spread = batform_ease((cspell->duration - 1) * 256 / BATFORM_FUSE_TURNS);
    } else
    {
        spread = batform_ease(elapsed * 256 / BATFORM_BURST_TURNS);
        const GameTurnDelta flown = elapsed - (BATFORM_BURST_TURNS - 3);     /* it sets off before it is fully spread */
        if (flown >= 0)
        {
            const MapCoordDelta dist = get_2d_distance(&thing->mappos, &dest);
            /* it gathers speed and slows into the landing */
            MapCoordDelta step = 40 + 40 * flown;
            if (step > BATFORM_SPEED)
                step = BATFORM_SPEED;
            if (step > dist / 2 + 24)
                step = dist / 2 + 24;
            struct Coord3d pos;
            if (dist <= step)
            {
                pos = dest;
                cspell->duration = BATFORM_FUSE_TURNS + 1;       /* the caller takes one off this turn */
            } else
            {
                const long angle = get_angle_xy_to(&thing->mappos, &dest);
                pos.x.val = thing->mappos.x.val + distance_with_angle_to_coord_x(step, angle);
                pos.y.val = thing->mappos.y.val + distance_with_angle_to_coord_y(step, angle);
                pos.z.val = 0;
                pos.z.val = get_floor_height_at(&pos) + COORD_PER_STL / 2;
                thing->move_angle_xy = angle;
            }
            move_thing_in_map(thing, &pos);
        }
    }
    thing->veloc_base.x.val = 0;
    thing->veloc_base.y.val = 0;
    thing->veloc_base.z.val = 0;
    /* the bats: the effect element the spell names as its aura (an element's id is stored negative) */
    if (spconf->aura_effect < 0)
        batform_steer(thing, (ThingModel)(-spconf->aura_effect), spread, far, see_through);
}

TbBool validate_target_benefits_from_bat_form(struct Thing *source, struct Thing *target, CrInstance inst_idx,
    int32_t param1, int32_t param2)
{
    if ((source != target) || !validate_target_generic(source, target, inst_idx, param1, param2))
        return false;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(source);
    if (creature_control_invalid(cctrl) || (cctrl->stateblock_flags != 0))
        return false;
    if (thing_is_invalid(batform_enemy(source)))
        return false;
    struct BatRetreat *rt = batform_retreat(source);
    if (rt == NULL)
        return false;
    const int need = (param1 > 0) ? param1 : BATFORM_RETREAT_PETALS;
    if ((int)rt->mark - batform_petals(source) < need)
        return false;
    struct Coord3d dest;
    return creature_batform_destination(source, &dest);
}

TbBool creature_batform_combat_turn(struct Thing *thing, long enmdist)
{
    if (flag_is_set(thing->alloc_flags, TAlF_IsControlled))
        return false;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    const struct CreatureModelConfig *crconf = creature_stats_get_from_thing(thing);
    /* which of its powers is the swarm (the one validated by the function above)? Most creatures have none. */
    CrInstance inst = CrInst_NULL;
    const struct InstanceInfo *inst_inf = NULL;
    for (int i = 0; i < LEARNED_INSTANCES_COUNT; i++)
    {
        const CrInstance id = crconf->learned_instance_id[i];
        if (id <= CrInst_NULL)
            continue;
        const struct InstanceInfo *inf = creature_instance_info_get(id);
        if ((inf->validate_target_func != 0)
         && (creature_instances_validate_func_list[inf->validate_target_func] == validate_target_benefits_from_bat_form)
         && creature_instance_is_available(thing, id))
        {
            inst = id;
            inst_inf = inf;
            break;
        }
    }
    if (inst == CrInst_NULL)
        return false;
    struct BatRetreat *rt = batform_retreat(thing);
    if (rt == NULL)
        return false;
    if (rt->holding && (enmdist <= BATFORM_HOLD_CLOSE))
        rt->holding = 0;            /* the enemy is close again: by hand from here on */
    if (cctrl->instance_id != CrInst_NULL)
        return false;
    if (!validate_source_generic(thing, thing, inst, 0, 0))
        return false;               /* not ready again yet, or it cannot cast now */
    if (!validate_target_benefits_from_bat_form(thing, thing, inst, inst_inf->validate_target_func_params[0],
        inst_inf->validate_target_func_params[1]))
        return false;
    set_creature_instance(thing, inst, thing->index, 0);
    return true;
}

TbBool creature_batform_holds_ground(struct Thing *thing, long enmdist)
{
    if ((thing->index <= 0) || (thing->index >= THINGS_COUNT))
        return false;
    struct BatRetreat *rt = &retreats[thing->index];
    if (!rt->known || !rt->holding || (rt->born != (int32_t)thing->creation_turn))
        return false;
    const uint32_t held = (uint32_t)game.play_gameturn - rt->hold_since;
    if ((enmdist <= BATFORM_HOLD_CLOSE) || (held > BATFORM_HOLD_TURNS)
     || ((held > BATFORM_HOLD_BARE_TURNS) && !creature_has_ranged_weapon(thing)))
    {
        rt->holding = 0;
        return false;
    }
    return (enmdist <= BATFORM_HOLD_FAR);
}

int creature_batform_retreat_state(const struct Thing *thing, int *petals_mark)
{
    if (thing_is_invalid(thing) || (thing->index <= 0) || (thing->index >= THINGS_COUNT))
        return 0;
    const struct BatRetreat *rt = &retreats[thing->index];
    if (!rt->known || (rt->born != (int32_t)thing->creation_turn))
        return 0;
    if (petals_mark != NULL)
        *petals_mark = rt->mark;
    return rt->holding ? 2 : (rt->retreating ? 1 : 0);
}
