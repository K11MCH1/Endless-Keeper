/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_ice.c
 *     Ice terrain: slab ICE (terrain.cfg slab62) is floor nobody can claim, and creatures slide on it.
 * @par Purpose:
 *     The user, 2026-11-28: "Make Ice a real terrain type": "Ice is not claimable" (creatures and heroes walk on it like
 *     unclaimed path, Imps never claim it, it stays ice) and a "Sliding" effect: "a creature that stops or turns keeps
 *     sliding in its old direction, by an amount relative to its speed and momentum", easing out, with wide turns,
 *     "no sliding through walls or into lava, and no getting stuck", deterministic for network games.
 *     - Not claimable: ICE is its own slab kind with IsOwnable 0. The Imps' jobs only ever claim PATH (pretty) or
 *       CLAIMED and rooms (convert), and rooms need owned ground, so nothing turns ice into anything; Indestructible
 *       keeps spells and effects from turning it into lava or path.
 *     - Sliding: each creature keeps a slide (cctrl->ice_slide, in 1/ICE_FRAC map coordinates). Off ice it is simply
 *       the creature's step, so it enters the ice at its walking speed. On ice, each turn the slide moves only a share
 *       (the grip, out of ICE_GRIP_ONE) of the way to the step the creature wants: a creature that stops slides on and
 *       slows down (it goes about ICE_GRIP_ONE/grip steps further), one that turns swings wide (sideways drift goes
 *       ICE_SIDE_GRIP_X times faster than the slide along its way, so it doesn't circle what it steers at). The grip is 10% of the
 *       creature's floor inertia (InertiaFloor in its .cfg, the number that stops it when it is pushed; KFX_ICE_GRIP),
 *       so a fast creature slides further than a slow one; heavy creatures (Bile Demon, Dragon, Giant, Knight, Samurai,
 *       Avatar) have ICE_HEAVY_PCT of that. A possessed creature has traction instead (ice_traction): each turn its
 *       slide changes by at most a share of its speed, in any direction, so it gets going and stops at an even pace,
 *       and turning the view swings it round slowly: it keeps going the old way meanwhile.
 *     - Safety: the slide goes through the same wall and door collision as any move; the part of it that a wall, door
 *       or creature stops is dropped (creature_ice_after_move), so nobody presses into a wall or sticks there. The part
 *       that would carry it onto lava or into an abyss it can't cross is braked before (it skids to a stop at the edge,
 *       ice_hazard_ahead) and, as a last guard, dropped before the move. After hitting a wall a creature has its footing
 *       for ICE_FOOTING turns, and it has it while the navigation follows a wall or works round a corner (those steer
 *       to exact points), so a creature doesn't bounce along a wall or circle a corner. Flying creatures,
 *       creatures in the air and creatures not updated last turn (held in the Hand, just dropped) don't slide.
 *     - Network: integer maths only, no randomness; the slide is part of CreatureControl, so it is saved (schema) and
 *       reaches thin clients with the rest of the creature; the possession prediction runs the same code.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_ice.h"

#include <stdlib.h>
#include <string.h>

#include "game_legacy.h"
#include "slab_data.h"
#include "map_data.h"
#include "map_columns.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_creature.h"
#include "thing_physics.h"
#include "thing_navigate.h"
#include "creature_control.h"
#include "ariadne.h"
#include "ariadne_update.h"
#include "creature_states.h"
#include "config_creature.h"
#include "player_data.h"
#include "player_instances.h"
#include "local_camera.h"
#include "scrcapt.h"
#include "magic_powers.h"
#include "bflib_keybrd.h"
#include "net_state.h"
#include "world_pages.h"
#include "world_stream.h"
#include "world_gen.h"
#include "thing_shots.h"
#include "thing_effects.h"
#include "config_magic.h"
#include "frontmenu_ingame_map.h"
#include "map_blocks.h"
#include "sounds.h"

extern unsigned char exit_keeper; /* main.cpp (keeperfx.hpp is C++) */
#include "post_inc.h"

#define ICE_FRAC 16          /* the slide is kept in 1/16 map coordinates, so slow creatures ease out smoothly too */
#define ICE_GRIP_ONE 1024    /* the grip is out of this: the share of the wanted step the feet win each turn */
#define ICE_GRIP_MIN 4       /* the slipperiest a creature can be (it slides ~256 steps on) */
#define ICE_GRIP_MAX 512     /* the firmest (it slides ~1 step on) */
#define ICE_HEAVY_PCT 65     /* a heavy creature's grip, percent of a light one's (the user, 2026-11-28: "Heavy weight
                                creatures should slide even more because of their weight", "Like Bile Demons, Dragons,
                                Giants", "Heroes in armor like Knights, Samurai, Avatar") */
#define ICE_POSSESSED_X 3    /* a possessed creature's grip, times: its keeper steers it (with the grip of the others it
                                took some 80 turns to get going; the user, 2026-11-28: "in possession mode creatures no
                                longer move forward nor backwards") */
#define ICE_POSSESSED_MIN 96 /* and at least this (out of ICE_GRIP_ONE): at a 10% grip x3 gave 36 and forward and back
                                hardly answered again (the user, 2026-11-28); 75 (20% x3) answered */
#define ICE_FOOTING 8        /* turns a creature that hit a wall walks without sliding */
#define ICE_TRACTION 28      /* a possessed creature's traction: its slide changes by at most this much of its speed
                                (out of ICE_GRIP_ONE) a turn, any way (about 37 turns from standing to full speed, 52 to
                                swing round a right angle; heavy ones ICE_HEAVY_PCT of it). The user, 2026-12-05: "Holding
                                down 'move forward' and then turning the camera to attempt to change direction should keep
                                the momentum to the initial direction"; at 72 playing it: "too slightly. Make it harsher", at 36 "good. But slightly more harsher" (the grip model gave back the speed along the new
                                view at once, so only a little sideways drift was left) */
#define ICE_SIDE_GRIP_X 4    /* the grip across the wanted direction, times the grip along it (ice_steer) */

/* test switch KFX_ICE_GRIP=<percent>: the grip is that share of the creature's floor inertia (default 10: the user,
   2026-11-28, "lower the grip to 20%", then playing it "skidding still needs to be harsher"; 0 turns
   sliding off, for comparison runs). Read once; every machine of a network game must use the same value. */
static int ice_grip_pct = -1;
static unsigned long ice_hard_cuts = 0; /* the last guard used (the test logs it): the skid should leave it little to do */

TbBool slab_kind_is_ice(SlabKind slbkind)
{
    return (slbkind == SlbT_ICE) || (slbkind == SlbT_CRACKED_ICE);
}

TbBool slab_kind_is_unowned_floor(SlabKind slbkind)
{
    return (slbkind == SlbT_PATH) || slab_kind_is_ice(slbkind);
}

TbBool creature_on_ice(const struct Thing *thing)
{
    if (flag_is_set(thing->movement_flags, TMvF_Flying))
        return false;
    if (thing->mappos.z.val > thing->floor_height)
        return false; /* in the air: thrown, falling, jumping */
    const struct SlabMap *slb = get_slabmap_for_subtile(thing->mappos.x.stl.num, thing->mappos.y.stl.num);
    return slab_kind_is_ice(slb->kind);
}

/* the heavy kinds (no creature setting says weight: size and health don't follow it), their model numbers found once */
static const char *const ice_heavy_names[] = {"BILE_DEMON", "DRAGON", "GIANT", "KNIGHT", "SAMURAI", "AVATAR"};
#define ICE_HEAVY_COUNT (int)(sizeof(ice_heavy_names) / sizeof(ice_heavy_names[0]))
static long ice_heavy_models[ICE_HEAVY_COUNT];
static TbBool ice_heavy_read = false;

TbBool world_creature_is_heavy(const struct Thing *thing)
{
    if (!ice_heavy_read)
    {
        for (int i = 0; i < ICE_HEAVY_COUNT; i++)
            ice_heavy_models[i] = get_id(creature_desc, ice_heavy_names[i]);
        ice_heavy_read = true;
    }
    for (int i = 0; i < ICE_HEAVY_COUNT; i++)
        if ((ice_heavy_models[i] > 0) && (ice_heavy_models[i] == thing->model))
            return true;
    return false;
}

static int ice_grip(const struct Thing *thing)
{
    if (ice_grip_pct < 0)
    {
        const char *v = getenv("KFX_ICE_GRIP");
        ice_grip_pct = (v != NULL) ? atoi(v) : 10;
        if (ice_grip_pct < 0)
            ice_grip_pct = 0;
    }
    if (ice_grip_pct == 0)
        return ICE_GRIP_ONE; /* full grip: no sliding */
    int g = thing->inertia_floor * 4 * ice_grip_pct / 100; /* InertiaFloor is out of 256 */
    if (world_creature_is_heavy(thing))
        g = g * ICE_HEAVY_PCT / 100;
    if (flag_is_set(thing->alloc_flags, TAlF_IsControlled))
    {
        g *= ICE_POSSESSED_X;
        if (g < ICE_POSSESSED_MIN)
            g = ICE_POSSESSED_MIN;
    }
    if (g < ICE_GRIP_MIN)
        g = ICE_GRIP_MIN;
    if (g > ICE_GRIP_MAX)
        g = ICE_GRIP_MAX;
    return g;
}

/* one axis of the slide, a share grip/ICE_GRIP_ONE of the way to want; always at least one unit when not there yet, so the
   slide comes to rest exactly (C's division rounds toward zero on both sides: the same on every machine) */
/* the navigation follows a wall or works round a corner (not a straight line): that needs exact steps and positions,
   so the creature keeps its footing meanwhile */
static TbBool ice_nav_needs_footing(const struct CreatureControl *cctrl)
{
    return (cctrl->arid.update_state == AridUpSt_Wallhug) || (cctrl->arid.update_state == AridUpSt_Manoeuvre);
}

static int32_t ice_blend(int32_t have, int32_t want, int grip)
{
    const int32_t d = want - have;
    int32_t m = (int32_t)(((int64_t)d * grip) / ICE_GRIP_ONE);
    if ((m == 0) && (d != 0))
        m = (d > 0) ? 1 : -1;
    return have + m;
}

/* the slide follows the wanted step: along its direction by the grip (a long skid to slow down or turn back; to
   speed up as fast as sideways), across it ICE_SIDE_GRIP_X times faster - a skid holds better sideways than lengthways. Without that, at a low
   grip a creature circled a point it was steering at for ever (2026-11-28, grip 10%). With no step wanted (stopping)
   the whole slide eases out by the grip. Integer maths only. */
static void ice_steer(struct CreatureControl *cctrl, int32_t wx, int32_t wy, int grip, TbBool possessed)
{
    int32_t *px = &cctrl->ice_slide.x.val;
    int32_t *py = &cctrl->ice_slide.y.val;
    const int64_t ww = (int64_t)wx * wx + (int64_t)wy * wy;
    if (ww == 0)
    {
        *px = ice_blend(*px, 0, grip);
        *py = ice_blend(*py, 0, grip);
        return;
    }
    const int64_t dot = (int64_t)(*px) * wx + (int64_t)(*py) * wy;
    int32_t ax = (int32_t)(wx * dot / ww);
    int32_t ay = (int32_t)(wy * dot / ww);
    int32_t cx = *px - ax;
    int32_t cy = *py - ay;
    int side = grip * ICE_SIDE_GRIP_X;
    if (side > ICE_GRIP_ONE)
        side = ICE_GRIP_ONE;
    /* speeding up the way it already goes, it pushes off as firmly as it holds sideways; slowing down, stopping and
       turning back it skids on by the grip (a heavy Bile Demon took 150 turns to get going after each turn) */
    const int along = ((dot >= 0) && (dot < ww)) ? side : grip;
    ax = ice_blend(ax, wx, along);
    ay = ice_blend(ay, wy, along);
    /* (possessed creatures take ice_traction instead) */
    const int across = possessed ? grip : side;
    cx = ice_blend(cx, 0, across);
    cy = ice_blend(cy, 0, across);
    *px = ax + cx;
    *py = ay + cy;
}

/* the user, 2026-11-28: "the loss of momentum the moment they reach the edge of the ice before the lava does not make
   sense". So a creature that sees lava or an abyss ahead on one axis, within the distance it would still slide, digs
   in: that axis of its slide loses a quarter each turn, and it skids to a stop before the edge (the part along the edge
   slides on). Looks ahead a subtile and a half at most, half a subtile at a time. */
#define ICE_LOOK_MAX (COORD_PER_STL * 3 / 2)
#define ICE_LOOK_STEP (COORD_PER_STL / 2)
static TbBool ice_hazard_ahead(const struct Thing *thing, int32_t v, int grip, TbBool along_x)
{
    if (v == 0)
        return false;
    int32_t stop = (int32_t)(((int64_t)abs(v) * (ICE_GRIP_ONE - grip)) / grip);
    if (stop > ICE_LOOK_MAX)
        stop = ICE_LOOK_MAX;
    const struct Coord3d *pos = &thing->mappos;
    for (int32_t d = ICE_LOOK_STEP; d <= stop + ICE_LOOK_STEP - 1; d += ICE_LOOK_STEP)
    {
        struct Coord3d at;
        at.x.val = pos->x.val + (along_x ? ((v > 0) ? d : -d) : 0);
        at.y.val = pos->y.val + (along_x ? 0 : ((v > 0) ? d : -d));
        if ((at.x.val < 0) || (at.y.val < 0))
            return false;
        if (terrain_toxic_for_creature_at_position(thing, at.x.stl.num, at.y.stl.num))
            return true;
    }
    return false;
}

/* integer square root, the same on every machine */
static uint32_t ice_isqrt(uint64_t v)
{
    uint64_t r = 0, bit = (uint64_t)1 << 62;
    while (bit > v)
        bit >>= 2;
    while (bit != 0)
    {
        if (v >= r + bit)
        {
            v -= r + bit;
            r = (r >> 1) + bit;
        }
        else
            r >>= 1;
        bit >>= 2;
    }
    return (uint32_t)r;
}

/* a possessed creature: the slide moves straight towards the wanted step by at most the traction a turn (a share of
   the creature's speed, or of the step or the slide when larger: running, or slid in faster). So it speeds up, stops
   and turns at an even pace, and turning the view leaves it going the old way while it swings round. Integer maths. */
static void ice_traction(const struct Thing *thing, struct CreatureControl *cctrl, int32_t wx, int32_t wy)
{
    int32_t *px = &cctrl->ice_slide.x.val;
    int32_t *py = &cctrl->ice_slide.y.val;
    const int64_t dx = (int64_t)wx - *px;
    const int64_t dy = (int64_t)wy - *py;
    const uint32_t d = ice_isqrt((uint64_t)(dx * dx + dy * dy));
    if (d == 0)
        return;
    int64_t ref = (int64_t)get_creature_speed(thing) * ICE_FRAC;
    const int64_t w = ice_isqrt((uint64_t)((int64_t)wx * wx + (int64_t)wy * wy));
    const int64_t v = ice_isqrt((uint64_t)((int64_t)(*px) * (*px) + (int64_t)(*py) * (*py)));
    if (w > ref)
        ref = w;
    if (v > ref)
        ref = v;
    int pct = ice_grip_pct; /* KFX_ICE_GRIP scales it like the grip (10 = as made) */
    int64_t a = ref * ICE_TRACTION / ICE_GRIP_ONE * pct / 10;
    if (world_creature_is_heavy(thing))
        a = a * ICE_HEAVY_PCT / 100;
    if (a < ICE_FRAC)
        a = ICE_FRAC; /* at least one map unit a turn, so it comes to rest */
    if ((int64_t)d <= a)
    {
        *px = wx;
        *py = wy;
        return;
    }
    *px += (int32_t)(dx * a / (int64_t)d);
    *py += (int32_t)(dy * a / (int64_t)d);
}

TbBool creature_ice_walk(struct Thing *thing, struct CreatureControl *cctrl, TbBool stepping, GameTurn turn)
{
    const int32_t sx = stepping ? cctrl->moveaccel.x.val : 0;
    const int32_t sy = stepping ? cctrl->moveaccel.y.val : 0;
    /* a creature not updated last turn (in the Hand, just created or dropped) starts afresh */
    const TbBool fresh = (cctrl->ice_turn + 1 != turn);
    cctrl->ice_turn = turn;
    const int grip = ice_grip(thing);
    /* ice_slide.z counts the turns of footing a creature has after it hit a wall: the navigation's wall-following
       needs exact steps, so it walks normally for a moment and does not bounce along the wall */
    TbBool footing = (cctrl->ice_slide.z.val > 0);
    if (footing)
        cctrl->ice_slide.z.val--;
    if (ice_nav_needs_footing(cctrl))
        footing = true;
    if (fresh || footing || (grip >= ICE_GRIP_ONE) || !creature_on_ice(thing))
    {
        cctrl->ice_slide.x.val = sx * ICE_FRAC;
        cctrl->ice_slide.y.val = sy * ICE_FRAC;
        if (stepping)
        {
            thing->velocity.x.val += cctrl->moveaccel.x.val;
            thing->velocity.y.val += cctrl->moveaccel.y.val;
            thing->velocity.z.val += cctrl->moveaccel.z.val;
        }
        return false;
    }
    if (flag_is_set(thing->alloc_flags, TAlF_IsControlled))
        ice_traction(thing, cctrl, sx * ICE_FRAC, sy * ICE_FRAC);
    else
        ice_steer(cctrl, sx * ICE_FRAC, sy * ICE_FRAC, grip, false);
    const TbBool may_cross = flag_is_set(thing->alloc_flags, TAlF_IsControlled)
        || terrain_toxic_for_creature_at_position(thing, thing->mappos.x.stl.num, thing->mappos.y.stl.num);
    if (!may_cross && ice_hazard_ahead(thing, cctrl->ice_slide.x.val / ICE_FRAC, grip, true))
        cctrl->ice_slide.x.val -= cctrl->ice_slide.x.val / 4;
    if (!may_cross && ice_hazard_ahead(thing, cctrl->ice_slide.y.val / ICE_FRAC, grip, false))
        cctrl->ice_slide.y.val -= cctrl->ice_slide.y.val / 4;
    int32_t wx = cctrl->ice_slide.x.val / ICE_FRAC;
    int32_t wy = cctrl->ice_slide.y.val / ICE_FRAC;
    /* the last guard: never slide onto lava or into an abyss the creature can't cross: that part of the slide is lost (as the stock
       code keeps a walking creature off them); not when it already stands on such ground, so it can get off */
    const struct Coord3d *pos = &thing->mappos;
    if (((wx != 0) || (wy != 0)) && !terrain_toxic_for_creature_at_position(thing, pos->x.stl.num, pos->y.stl.num))
    {
        struct Coord3d nx;
        nx.x.val = pos->x.val + wx;
        nx.y.val = pos->y.val + wy;
        if (terrain_toxic_for_creature_at_position(thing, nx.x.stl.num, pos->y.stl.num))
        {
            wx = 0;
            cctrl->ice_slide.x.val = 0;
            ice_hard_cuts++;
        }
        if (terrain_toxic_for_creature_at_position(thing, pos->x.stl.num, nx.y.stl.num))
        {
            wy = 0;
            cctrl->ice_slide.y.val = 0;
            ice_hard_cuts++;
        }
        if ((wx != 0) && (wy != 0) && terrain_toxic_for_creature_at_position(thing, nx.x.stl.num, nx.y.stl.num))
        {
            wx = wy = 0;
            cctrl->ice_slide.x.val = cctrl->ice_slide.y.val = 0;
            ice_hard_cuts++;
        }
    }
    thing->velocity.x.val += wx;
    thing->velocity.y.val += wy;
    if (stepping)
        thing->velocity.z.val += cctrl->moveaccel.z.val;
    /* on ice a push slides as well: whatever of the whole move (a knock-back too) would carry the creature onto lava
       or into an abyss is dropped, here and in the push it keeps (veloc_base); a possessed creature goes where its
       keeper steers it, as on any ground */
    if (!flag_is_set(thing->alloc_flags, TAlF_IsControlled)
        && !terrain_toxic_for_creature_at_position(thing, pos->x.stl.num, pos->y.stl.num))
    {
        const int32_t vx = clamp(thing->velocity.x.val, -MAX_VELOCITY, MAX_VELOCITY);
        const int32_t vy = clamp(thing->velocity.y.val, -MAX_VELOCITY, MAX_VELOCITY);
        struct Coord3d nx;
        nx.x.val = pos->x.val + vx;
        nx.y.val = pos->y.val + vy;
        TbBool cut_x = terrain_toxic_for_creature_at_position(thing, nx.x.stl.num, pos->y.stl.num);
        TbBool cut_y = terrain_toxic_for_creature_at_position(thing, pos->x.stl.num, nx.y.stl.num);
        if (!cut_x && !cut_y && (vx != 0) && (vy != 0) && terrain_toxic_for_creature_at_position(thing, nx.x.stl.num, nx.y.stl.num))
            cut_x = cut_y = true;
        if (cut_x)
        {
            thing->velocity.x.val = 0;
            thing->veloc_base.x.val = 0;
            cctrl->ice_slide.x.val = 0;
        }
        if (cut_y)
        {
            thing->velocity.y.val = 0;
            thing->veloc_base.y.val = 0;
            cctrl->ice_slide.y.val = 0;
        }
    }
    return true;
}

MapCoordDelta creature_ice_reach(const struct Thing *thing)
{
    if (!thing_is_creature(thing) || !creature_on_ice(thing))
        return 0;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl) || ice_nav_needs_footing(cctrl) || (cctrl->ice_slide.z.val > 0))
        return 0; /* it has its footing: exact, as anywhere */
    /* a sliding creature can't stop on a point: it is there once it passes this close, which grows with its slide
       (four turns of it), at least half a subtile */
    const MapCoordDelta s = (abs(cctrl->ice_slide.x.val) + abs(cctrl->ice_slide.y.val)) / ICE_FRAC;
    const MapCoordDelta r = 4 * s;
    return (r < COORD_PER_STL / 2) ? COORD_PER_STL / 2 : r;
}

void creature_ice_after_move(struct Thing *thing, struct CreatureControl *cctrl, const struct Coord3d *prevpos)
{
    if (creature_gait_holds_still(thing))
        return; /* a fat creature between steps: it didn't move, but nothing stopped it */
    const int32_t vx = clamp(thing->velocity.x.val, -MAX_VELOCITY, MAX_VELOCITY);
    const int32_t vy = clamp(thing->velocity.y.val, -MAX_VELOCITY, MAX_VELOCITY);
    const int32_t ax = (int32_t)thing->mappos.x.val - (int32_t)prevpos->x.val;
    const int32_t ay = (int32_t)thing->mappos.y.val - (int32_t)prevpos->y.val;
    if ((ax != vx) || (ay != vy))
    {
        if (ax != vx)
            cctrl->ice_slide.x.val = 0;
        if (ay != vy)
            cctrl->ice_slide.y.val = 0;
        cctrl->ice_slide.z.val = ICE_FOOTING;
    }
}

/******************************************************************************/
/* Test switch KFX_ICE_TEST=T (single player, the Ice test map: tools/test-maps/make_ice_map.py). From turn T the
   keeper's creatures that are not Imps are sent on trips across the ice, one each, in turn to the four targets ICE_TGT
   (slabs, relative to the ice field's north-west corner): across it, back, to the edge of the lava pool and to the
   face of the rock pillar, each approached at full speed. At each arrival the creature is held still (as under the
   Hand) for 40 turns while it slides out. Logged: "ICE: trip" lines (turns taken, where it came to rest, how far past
   the target it slid), "ICE: pos" lines each turn a test creature is on the ice (for a picture of the paths),
   "ICE: claims" every 250 turns (ice slabs, ice slabs owned by anyone, unclaimed path left), and "ICE ERROR" for a
   creature in a wall or on lava, a trip that takes over 600 turns, or ice owned or changed. Screenshots of the ice
   field: KFX_ICE_SHOTS="T1,T2,..." (scrshots/ice_t<turn>.png). KFX_ICE_QUIT=<turn>: the game ends there. */
#define ICE_TEST_CREATURES 4
#define ICE_TRIP_MAX 600
#define ICE_HOLD 40
#define ICE_SLAP_AT 60    /* turns after the start: the slap check, at the first slide after that */
#define ICE_SLAP_MAX 60   /* a slapped creature cowers 18 turns; more than this is stuck */
static const int ICE_TGT[4][2] = {{21, 7}, {3, 7}, {12, 2}, {16, 7}};

struct IceTester {
    ThingIndex idx;
    int target;          /* which ICE_TGT it is going to */
    GameTurn started;    /* the trip's first turn */
    GameTurn arrived;    /* 0: still going */
    int32_t peak_slide;  /* largest slide seen on this trip (map coordinates) */
    TbBool off;          /* no longer driven (it couldn't be sent) */
    GameTurn slapped;    /* the turn it was slapped (the slap check), or 0 */
};
static struct IceTester ice_testers[ICE_TEST_CREATURES];
static int ice_tester_count = 0;
static long ice_test_at = -2;
static MapSlabCoord ice_x0, ice_y0, ice_x1 = -1, ice_y1 = -1;
static int ice_slabs_at_start = -1;

static void ice_field_bounds(void)
{
    ice_x0 = ice_y0 = 32767;
    ice_x1 = ice_y1 = -1;
    for (MapSlabCoord y = 0; y < game.map_tiles_y; y++)
        for (MapSlabCoord x = 0; x < game.map_tiles_x; x++)
            if (get_slabmap_block(x, y)->kind == SlbT_ICE)
            {
                if (x < ice_x0) ice_x0 = x;
                if (y < ice_y0) ice_y0 = y;
                if (x > ice_x1) ice_x1 = x;
                if (y > ice_y1) ice_y1 = y;
            }
}

static void ice_count_claims(GameTurn t)
{
    int ice = 0, owned = 0, path = 0;
    for (MapSlabCoord y = 0; y < game.map_tiles_y; y++)
        for (MapSlabCoord x = 0; x < game.map_tiles_x; x++)
        {
            const struct SlabMap *slb = get_slabmap_block(x, y);
            if (slb->kind == SlbT_ICE)
            {
                ice++;
                if (slabmap_owner(slb) != game.neutral_player_num)
                    owned++;
            }
            else if (slb->kind == SlbT_PATH)
                path++;
        }
    if (ice_slabs_at_start < 0)
        ice_slabs_at_start = ice;
    const TbBool bad = (owned != 0) || (ice != ice_slabs_at_start);
    SYNCLOG("ICE%s: claims turn %lu: %d ice slabs (%d at start), %d owned by a keeper, %d unclaimed path slabs left; "
        "slides cut at a lava or abyss edge so far: %lu", bad ? " ERROR" : "", (unsigned long)t, ice, ice_slabs_at_start,
        owned, path, ice_hard_cuts);
}

static void ice_send(struct IceTester *it, struct Thing *thing, GameTurn t)
{
    const MapSubtlCoord stl_x = slab_subtile_center(ice_x0 + ICE_TGT[it->target][0]);
    const MapSubtlCoord stl_y = slab_subtile_center(ice_y0 + ICE_TGT[it->target][1]);
    it->started = t;
    it->arrived = 0;
    it->peak_slide = 0;
    if (setup_person_move_to_position(thing, stl_x, stl_y, NavRtF_Default))
        thing->continue_state = CrSt_CreatureDoingNothing;
    else
    {
        it->off = true;
        SYNCLOG("ICE ERROR: %s index %d can't be sent to target %d", thing_model_name(thing), (int)thing->index, it->target);
    }
}

static void ice_shots(GameTurn t)
{
    static const char *shots = NULL;
    static int read = 0;
    if (!read)
    {
        shots = getenv("KFX_ICE_SHOTS");
        read = 1;
    }
    for (const char *sp = shots; sp != NULL; sp = strchr(sp, ','))
    {
        if (*sp == ',')
            sp++;
        const long at = atol(sp);
        if (at - 20 == (long)t)
        {
            /* the view on the middle of the ice field */
            struct UserState *ustate = get_user_state(get_my_user());
            if (ustate != NULL)
            {
                struct DungeonCamera pose = ustate->dungeon_camera;
                /* "<turn>s": on the ice field's east edge instead (the snow path lies beyond it), "<turn>w": its west edge */
                const char *e = sp;
                while ((*e >= '0') && (*e <= '9'))
                    e++;
                pose.x = subtile_coord_center(slab_subtile_center((*e == 's') ? ice_x1 : (*e == 'w') ? ice_x0 : (ice_x0 + ice_x1) / 2));
                pose.y = subtile_coord_center(slab_subtile_center((ice_y0 + ice_y1) / 2 + 2));
                /* "<turn>a" / "<turn>b": the Abyss pit in the ice / the one across the ice and snow border (map 903) */
                if ((*e == 'a') || (*e == 'b'))
                {
                    pose.x = subtile_coord_center(slab_subtile_center((*e == 'a') ? 34 : 54));
                    pose.y = subtile_coord_center(slab_subtile_center((*e == 'a') ? 25 : 30));
                }
                ustate->dungeon_camera = pose;
                user_camera_jump(get_my_user(), CJmp_Pose); /* (local_screen_turns; the layer split, stage 3) */
            }
        }
        if (at == (long)t)
        {
            char fname[64];
            snprintf(fname, sizeof(fname), "scrshots/ice_t%lu.png", (unsigned long)t);
            take_screenshot(fname);
        }
    }
}

/* Test switch KFX_ICE_POSSESS=T (single player, the Ice test map; the user, 2026-11-28: "in possession mode creatures no
   longer move forward nor backwards, but left and right works"): at T player 0 takes over its Troll, set on the
   claimed strip (slab 25,35); W (forward) is held T+20..T+60, S (back) T+70..T+110; at T+120 it is set on the ice
   (slab 34,30): W T+140..T+220, S T+230..T+290, A (left) T+300..T+330; at T+335 back on the strip, W with Shift held
   (running, PCtr_Run) T+340..T+380: twice the distance of the walk on stone. "ICE: possess" lines give how far it went in each. */
static void ice_possess_test(GameTurn t)
{
    static long at = -2;
    static ThingIndex idx = 0;
    static struct Coord3d mark;
    if (at == -2)
    {
        const char *v = getenv("KFX_ICE_POSSESS");
        at = (v != NULL) ? atol(v) : -1;
    }
    if ((at < 0) || ((long)t < at) || ((long)t > at + 390))
        return;
    const long k = (long)t - at;
    struct Thing *thing = thing_get(idx);
    if (k == 0)
    {
        const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
        for (ThingIndex i = slist->index; i != 0; )
        {
            struct Thing *th = thing_get(i);
            if (thing_is_invalid(th))
                break;
            i = th->next_of_class;
            if ((th->owner == PLAYER0) && (strcmp(thing_model_name(th), "creature TROLL") == 0))
                idx = th->index;
        }
        thing = thing_get(idx);
        if (!thing_exists(thing))
        {
            at = -1;
            return;
        }
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(25));
        pos.y.val = subtile_coord_center(slab_subtile_center(35));
        pos.z.val = 0;
        move_thing_in_map(thing, &pos);
        SYNCLOG("ICE: possess: taking over %s index %d: %d", thing_model_name(thing), (int)thing->index,
            (int)control_creature_as_controller(get_my_user(), thing));
        return;
    }
    if (!thing_exists(thing))
        return;
    if (k == 120)
    {
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(34));
        pos.y.val = subtile_coord_center(slab_subtile_center(30));
        pos.z.val = 0;
        move_thing_in_map(thing, &pos);
    }
    static const struct { long from, to; int key; const char *what; } phase[] = {
        {20, 60, KC_W, "forward on stone"}, {70, 110, KC_S, "back on stone"}, {140, 220, KC_W, "forward on ice"},
        {230, 290, KC_S, "back on ice"}, {300, 330, KC_A, "left on ice"}, {340, 380, KC_W, "running back to stone"}};
    /* (the mouse look can't be scripted here; test switch KFX_ICE_POSSESS_TURN=D: in "forward on ice", from T+180 the
       creature turns D degrees a turn until it faces 90 degrees left, as turning the view does; each turn logged) */
    {
        static int turn_step = -1;
        static int turned = 0;
        if (turn_step < 0)
        {
            const char *tv = getenv("KFX_ICE_POSSESS_TURN");
            turn_step = (tv != NULL) ? (atoi(tv) * 2048 / 360) : 0;
        }
        if ((turn_step > 0) && (k >= 180) && (turned < 512))
        {
            const int s = (turned + turn_step > 512) ? (512 - turned) : turn_step;
            /* the camera's yaw, as the mouse turns it: the look packet carries it to the creature */
            struct Camera *cam = &local_state.camera.destination[CamIV_FirstPerson];
            cam->rotation_angle_x = (cam->rotation_angle_x - s) & ANGLE_MASK;
            local_state.camera.first_person_look_yaw = cam->rotation_angle_x;
            thing->move_angle_xy = cam->rotation_angle_x;
            turned += s;
        }
        if ((turn_step > 0) && (k >= 176) && (k <= 220))
        {
            const struct CreatureControl *tc = creature_control_get_from_thing(thing);
            SYNCLOG("ICE: possess turn t+%ld at %d,%d facing %d slide %d,%d", k, (int)thing->mappos.x.val,
                (int)thing->mappos.y.val, (int)thing->move_angle_xy, (int)(tc->ice_slide.x.val / ICE_FRAC),
                (int)(tc->ice_slide.y.val / ICE_FRAC));
        }
    }
    if (k == 335)
    {
        /* the run (Shift held, PCtr_Run): back on the claimed strip, facing as it was */
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(25));
        pos.y.val = subtile_coord_center(slab_subtile_center(35));
        pos.z.val = 0;
        move_thing_in_map(thing, &pos);
    }
    if ((k >= 340) && (k < 380))
        lbKeyOn[KC_LSHIFT] = 1;
    else if (k == 380)
        lbKeyOn[KC_LSHIFT] = 0;
    for (int n = 0; n < 6; n++)
    {
        if ((k >= phase[n].from) && (k < phase[n].to))
            lbKeyOn[phase[n].key] = 1;
        if (k == phase[n].from)
            mark = thing->mappos;
        if (k == phase[n].to)
        {
            lbKeyOn[phase[n].key] = 0;
            const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            SYNCLOG("ICE: possess: %s: moved %ld,%ld in %ld turns (on ice %d, move speed %d, slide %d,%d, controlled %d)",
                phase[n].what, (long)thing->mappos.x.val - mark.x.val, (long)thing->mappos.y.val - mark.y.val,
                phase[n].to - phase[n].from, (int)creature_on_ice(thing), (int)cctrl->move_speed,
                (int)(cctrl->ice_slide.x.val / ICE_FRAC), (int)(cctrl->ice_slide.y.val / ICE_FRAC),
                (int)flag_is_set(thing->alloc_flags, TAlF_IsControlled));
        }
    }
    if ((k % 10) == 0)
    {
        const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        SYNCLOG("ICE: possess t+%ld at %d,%d move %d orth %d slide %d,%d vel %d,%d", k, (int)thing->mappos.x.val,
            (int)thing->mappos.y.val, (int)cctrl->move_speed, (int)cctrl->orthogn_speed,
            (int)(cctrl->ice_slide.x.val / ICE_FRAC), (int)(cctrl->ice_slide.y.val / ICE_FRAC),
            (int)thing->velocity.x.val, (int)thing->velocity.y.val);
    }
}

void world_ice_test_turn(void)
{
    if (ice_test_at == -2)
    {
        const char *v = getenv("KFX_ICE_TEST");
        ice_test_at = (v != NULL) ? atol(v) : -1;
        if (ice_test_at >= 0)
            SYNCLOG("ICE: test switch KFX_ICE_TEST=%s", v);
    }
    ice_possess_test(game.play_gameturn);
    {
        /* KFX_ICE_QUIT=<turn>: the game ends there (unattended runs) */
        static long quit_at = -2;
        if (quit_at == -2)
        {
            const char *q = getenv("KFX_ICE_QUIT");
            quit_at = (q != NULL) ? atol(q) : -1;
        }
        if ((quit_at > 0) && ((long)game.play_gameturn >= quit_at))
            exit_keeper = 1;
    }
    if (ice_test_at < 0)
        return;
    const GameTurn t = game.play_gameturn;
    if (ice_x1 < 0)
        ice_field_bounds();
    if (ice_x1 < 0)
        return; /* no ice on this map */
    ice_shots(t);
    if ((t % 250) == 0)
        ice_count_claims(t);
    if ((long)t < ice_test_at)
        return;
    if ((long)t == ice_test_at)
    {
        /* pick the test creatures: the keeper's first creatures that are not Imps, in thing order */
        ice_tester_count = 0;
        const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
        for (ThingIndex i = slist->index; (i != 0) && (ice_tester_count < ICE_TEST_CREATURES); )
        {
            struct Thing *thing = thing_get(i);
            if (thing_is_invalid(thing))
                break;
            i = thing->next_of_class;
            if ((thing->owner != PLAYER0) || creature_is_for_dungeon_diggers_list(thing))
                continue;
            struct IceTester *it = &ice_testers[ice_tester_count];
            it->idx = thing->index;
            it->off = false;
            it->slapped = 0;
            it->target = ice_tester_count % 4;
            ice_send(it, thing, t);
            SYNCLOG("ICE: tester %d is %s index %d, speed %d, floor inertia %d%s", ice_tester_count,
                thing_model_name(thing), (int)thing->index, (int)creature_control_get_from_thing(thing)->max_speed,
                (int)thing->inertia_floor, flag_is_set(thing->movement_flags, TMvF_Flying) ? " (flies)" : "");
            ice_tester_count++;
        }
        SYNCLOG("ICE: ice field slabs (%d,%d)-(%d,%d), %d testers", (int)ice_x0, (int)ice_y0, (int)ice_x1, (int)ice_y1,
            ice_tester_count);
        {
            /* what is drawn: the top cube of the ice field's middle, and the texture pack (.slx) east of the field */
            int32_t cpos = 0;
            const MapSubtlCoord mx = slab_subtile_center((ice_x0 + ice_x1) / 2), my = slab_subtile_center((ice_y0 + ice_y1) / 2);
            const long cube = get_top_cube_at(mx, my, &cpos);
            SYNCLOG("ICE: the ice field's middle shows cube %ld; texture pack byte east of it %d, on it %d, level texture %d",
                cube, (int)*slab_ext_ptr(get_slab_number(ice_x1 + 5, (ice_y0 + ice_y1) / 2)),
                (int)*slab_ext_ptr(get_slab_number((ice_x0 + ice_x1) / 2, (ice_y0 + ice_y1) / 2)), (int)game.texture_id);
        }
        return;
    }
    for (int n = 0; n < ice_tester_count; n++)
    {
        struct IceTester *it = &ice_testers[n];
        struct Thing *thing = thing_get(it->idx);
        if (!thing_exists(thing) || !thing_is_creature(thing))
            continue;
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        /* the slap check: the second tester is slapped once, from ice_test_at+SLAP_AT the first turn it slides on the
           ice; it must be out of
           its cowering within ICE_SLAP_MAX turns (the user, 2026-11-28: a creature slapped on ice stuck on its hurt
           frame - that was this hook holding the creatures still while their orders failed) */
        static TbBool slap_done = false;
        if ((n == 1) && !slap_done && ((long)t >= ice_test_at + ICE_SLAP_AT) && creature_on_ice(thing)
            && (abs(cctrl->ice_slide.x.val) + abs(cctrl->ice_slide.y.val) > 16 * ICE_FRAC))
        {
            slap_done = true;
            slap_creature(get_player(PLAYER0), thing);
            it->slapped = t;
            SYNCLOG("ICE: slap c%d %s on %s, slide %d,%d", n, thing_model_name(thing), creature_on_ice(thing) ? "ice" : "other ground",
                (int)(cctrl->ice_slide.x.val / ICE_FRAC), (int)(cctrl->ice_slide.y.val / ICE_FRAC));
        }
        if (it->slapped != 0)
        {
            if (thing->active_state != CrSt_CreatureSlapCowers)
            {
                SYNCLOG("ICE: slap c%d: cowering over after %lu turns, at (%d,%d)", n, (unsigned long)(t - it->slapped),
                    (int)thing->mappos.x.val, (int)thing->mappos.y.val);
                it->slapped = 0;
            }
            else if (t - it->slapped > ICE_SLAP_MAX)
            {
                SYNCLOG("ICE ERROR: turn %lu, %s index %d still cowering %d turns after the slap", (unsigned long)t,
                    thing_model_name(thing), (int)thing->index, ICE_SLAP_MAX);
                it->slapped = 0;
            }
        }
        const TbBool on_ice = creature_on_ice(thing);
        const int32_t slide = (abs(cctrl->ice_slide.x.val) + abs(cctrl->ice_slide.y.val)) / ICE_FRAC;
        if (on_ice)
        {
            if (slide > it->peak_slide)
                it->peak_slide = slide;
            SYNCLOG("ICE: pos t%lu c%d x%d y%d slide %d,%d push %d,%d", (unsigned long)t, n, (int)thing->mappos.x.val,
                (int)thing->mappos.y.val, (int)(cctrl->ice_slide.x.val / ICE_FRAC), (int)(cctrl->ice_slide.y.val / ICE_FRAC),
                (int)thing->veloc_base.x.val, (int)thing->veloc_base.y.val);
        }
        if (thing_in_wall_at(thing, &thing->mappos) && !creature_can_pass_through_wall_at(thing, &thing->mappos))
            SYNCLOG("ICE ERROR: turn %lu, %s index %d is in a wall at (%d,%d)", (unsigned long)t, thing_model_name(thing),
                (int)thing->index, (int)thing->mappos.x.val, (int)thing->mappos.y.val);
        if (map_pos_is_lava(thing->mappos.x.stl.num, thing->mappos.y.stl.num) && !flag_is_set(thing->movement_flags, TMvF_Flying))
            SYNCLOG("ICE ERROR: turn %lu, %s index %d is on lava", (unsigned long)t, thing_model_name(thing), (int)thing->index);
        if (it->off || (thing->active_state == CrSt_CreatureSlapCowers))
            continue; /* not driven while it cowers: it goes back to its trip by itself */
        if (it->arrived == 0)
        {
            if (thing->active_state != CrSt_MoveToPosition)
            {
                it->arrived = t;
                cctrl->stopped_for_hand_turns = ICE_HOLD; /* stand still (as under the Hand) while it slides out */
            }
            else if (t - it->started > ICE_TRIP_MAX)
            {
                SYNCLOG("ICE ERROR: turn %lu, %s index %d still going to target %d after %d turns", (unsigned long)t,
                    thing_model_name(thing), (int)thing->index, it->target, ICE_TRIP_MAX);
                it->arrived = t;
            }
        }
        else if (t == it->arrived + ICE_HOLD)
        {
            const MapCoord tx = subtile_coord_center(slab_subtile_center(ice_x0 + ICE_TGT[it->target][0]));
            const MapCoord ty = subtile_coord_center(slab_subtile_center(ice_y0 + ICE_TGT[it->target][1]));
            const long past = labs((long)thing->mappos.x.val - tx) + labs((long)thing->mappos.y.val - ty);
            SYNCLOG("ICE: trip c%d %s to target %d: %lu turns, rests at (%d,%d), %ld from the target (Manhattan, 256 a "
                "subtile), peak slide %d a turn, slide left %d", n, thing_model_name(thing), it->target,
                (unsigned long)(it->arrived - it->started), (int)thing->mappos.x.val, (int)thing->mappos.y.val, past,
                (int)it->peak_slide, (int)slide);
            it->target = (it->target + 1) % 4;
            ice_send(it, thing, t);
        }
    }
}

/******************************************************************************/
/* Destructible Ice: fire attacks, large creature footsteps, and 30s Snow-biome refreeze */

#define ICE_REFREEZE_TURNS (30 * 20) /* 30 seconds at 20 turns/sec = 600 turns */
#define ICE_REFREEZE_MAX 2048
#define ICE_FIRE_DEDUP_SLOTS 64

struct IceRefreezeEntry {
    MapSlabCoord slb_x;
    MapSlabCoord slb_y;
    GameTurn freeze_at;
    TbBool used;
};

struct IceFireDedup {
    ThingIndex shot_idx;
    GameTurn creation_turn;
    MapSlabCoord slb_x;
    MapSlabCoord slb_y;
};

static struct IceRefreezeEntry ice_refreeze[ICE_REFREEZE_MAX];
static int ice_refreeze_count = 0;
static struct IceFireDedup ice_fire_dedup[ICE_FIRE_DEDUP_SLOTS];
static int ice_fire_dedup_next = 0;
static SlabCodedCoords ice_step_slab[THINGS_COUNT];
static int ice_scan_page_cursor = 0;

static const char *const ice_cracker_names[] = {
    "BILE_DEMON", "DRAGON", "EARTH_ELEMENTAL", "GIANT", "HORNY", "AVATAR"
};
#define ICE_CRACKER_COUNT (int)(sizeof(ice_cracker_names) / sizeof(ice_cracker_names[0]))
static long ice_cracker_models[ICE_CRACKER_COUNT];
static TbBool ice_cracker_read = false;

static TbBool world_creature_cracks_ice(const struct Thing *thing)
{
    if ((thing == NULL) || (thing->class_id != TCls_Creature))
        return false;
    if (!ice_cracker_read)
    {
        for (int i = 0; i < ICE_CRACKER_COUNT; i++)
            ice_cracker_models[i] = get_id(creature_desc, ice_cracker_names[i]);
        ice_cracker_read = true;
    }
    for (int i = 0; i < ICE_CRACKER_COUNT; i++)
        if ((ice_cracker_models[i] > 0) && (ice_cracker_models[i] == thing->model))
            return true;
    return false;
}

static void ice_schedule_refreeze(MapSlabCoord slb_x, MapSlabCoord slb_y, GameTurn freeze_at)
{
    if (!world_uses_endless_rules() || (world_biome_at_engine_slab(slb_x, slb_y) != WgB_Frozen))
        return;
    int free_slot = -1;
    for (int i = 0; i < ice_refreeze_count; i++)
    {
        if (ice_refreeze[i].used)
        {
            if ((ice_refreeze[i].slb_x == slb_x) && (ice_refreeze[i].slb_y == slb_y))
                return; /* already scheduled */
        }
        else if (free_slot < 0)
        {
            free_slot = i;
        }
    }
    if (free_slot < 0)
    {
        if (ice_refreeze_count >= ICE_REFREEZE_MAX)
            return;
        free_slot = ice_refreeze_count++;
    }
    ice_refreeze[free_slot].slb_x = slb_x;
    ice_refreeze[free_slot].slb_y = slb_y;
    ice_refreeze[free_slot].freeze_at = freeze_at;
    ice_refreeze[free_slot].used = true;
}

void world_ice_reset(void)
{
    memset(ice_refreeze, 0, sizeof(ice_refreeze));
    ice_refreeze_count = 0;
    memset(ice_fire_dedup, 0, sizeof(ice_fire_dedup));
    ice_fire_dedup_next = 0;
    memset(ice_step_slab, 0, sizeof(ice_step_slab));
    ice_scan_page_cursor = 0;
}

TbBool world_ice_damage_slab(MapSlabCoord slb_x, MapSlabCoord slb_y)
{
    if (netstate_is_client()) /* mp: server */
        return false;
    if (slab_coords_invalid(slb_x, slb_y))
        return false;
    if (world_paged && (wp_page_of_slab(slb_x, slb_y) == NULL))
        return false;
    struct SlabMap *slb = get_slabmap_block(slb_x, slb_y);
    if (slabmap_block_invalid(slb))
        return false;
    const MapSubtlCoord stl_x = slab_subtile(slb_x, 0);
    const MapSubtlCoord stl_y = slab_subtile(slb_y, 0);
    struct Coord3d effpos;
    effpos.x.val = subtile_coord_center(slab_subtile_center(slb_x));
    effpos.y.val = subtile_coord_center(slab_subtile_center(slb_y));
    effpos.z.val = COORD_PER_STL;
    if (slb->kind == SlbT_ICE)
    {
        place_slab_type_on_map(SlbT_CRACKED_ICE, stl_x, stl_y, game.neutral_player_num, 0);
        do_slab_efficiency_alteration(slb_x, slb_y);
        panel_map_update(stl_x, stl_y, STL_PER_SLB, STL_PER_SLB);
        struct Thing *eff = create_effect(&effpos, TngEff_IceShard, game.neutral_player_num);
        const SoundSmplTblID snd = ice_next_crack_sound(false);
        if ((snd > 0) && !thing_is_invalid(eff))
            thing_play_sample(eff, snd, 92 + SOUND_RANDOM(17), 0, 3, 0, 3, FULL_LOUDNESS);
        return true;
    }
    if (slb->kind == SlbT_CRACKED_ICE)
    {
        place_slab_type_on_map(SlbT_WATER, stl_x, stl_y, game.neutral_player_num, 0);
        do_slab_efficiency_alteration(slb_x, slb_y);
        update_navigation_triangulation(stl_x - 1, stl_y - 1, stl_x + STL_PER_SLB, stl_y + STL_PER_SLB);
        panel_map_update(stl_x, stl_y, STL_PER_SLB, STL_PER_SLB);
        struct Thing *eff = create_effect(&effpos, TngEff_IceShard, game.neutral_player_num);
        create_effect(&effpos, TngEff_TempleSplash, game.neutral_player_num);
        const SoundSmplTblID snd = ice_next_crack_sound(true);
        if ((snd > 0) && !thing_is_invalid(eff))
            thing_play_sample(eff, snd, 94 + SOUND_RANDOM(13), 0, 3, 0, 3, FULL_LOUDNESS);
        ice_schedule_refreeze(slb_x, slb_y, get_gameturn() + ICE_REFREEZE_TURNS);
        return true;
    }
    return false;
}

static TbBool world_ice_shot_is_fire(const struct Thing *shot)
{
    if ((shot == NULL) || (shot->class_id != TCls_Shot))
        return false;
    if ((shot->model == ShM_Fireball) || (shot->model == ShM_Firebomb) || (shot->model == ShM_FlameBreathe))
        return true;
    const char *name = shot_code_name(shot->model);
    if (name == NULL)
        return false;
    return (strstr(name, "FIRE") != NULL) || (strstr(name, "FLAME") != NULL) ||
           (strstr(name, "METEOR") != NULL) || (strstr(name, "LAVA") != NULL);
}

void world_ice_fire_hit(const struct Thing *shot, const struct Coord3d *pos)
{
    if (netstate_is_client() || (pos == NULL) || !world_ice_shot_is_fire(shot)) /* mp: server */
        return;
    const MapSlabCoord slb_x = subtile_slab(pos->x.stl.num);
    const MapSlabCoord slb_y = subtile_slab(pos->y.stl.num);
    if (slab_coords_invalid(slb_x, slb_y))
        return;
    const struct SlabMap *slb = get_slabmap_block(slb_x, slb_y);
    if (slabmap_block_invalid(slb) || !slab_kind_is_ice(slb->kind))
        return;
    for (int i = 0; i < ICE_FIRE_DEDUP_SLOTS; i++)
    {
        if ((ice_fire_dedup[i].shot_idx == shot->index) &&
            (ice_fire_dedup[i].creation_turn == shot->creation_turn) &&
            (ice_fire_dedup[i].slb_x == slb_x) &&
            (ice_fire_dedup[i].slb_y == slb_y))
            return;
    }
    ice_fire_dedup[ice_fire_dedup_next].shot_idx = shot->index;
    ice_fire_dedup[ice_fire_dedup_next].creation_turn = shot->creation_turn;
    ice_fire_dedup[ice_fire_dedup_next].slb_x = slb_x;
    ice_fire_dedup[ice_fire_dedup_next].slb_y = slb_y;
    ice_fire_dedup_next = (ice_fire_dedup_next + 1) % ICE_FIRE_DEDUP_SLOTS;
    world_ice_damage_slab(slb_x, slb_y);
}

void world_ice_heavy_step(const struct Thing *thing)
{
    if (netstate_is_client() || (thing == NULL) || (thing->index <= 0) || (thing->index >= THINGS_COUNT)) /* mp: server */
        return;
    if (!world_creature_cracks_ice(thing))
        return;
    if (flag_is_set(thing->movement_flags, TMvF_Flying) || (thing->mappos.z.val > thing->floor_height))
    {
        ice_step_slab[thing->index] = 0;
        return;
    }
    const MapSlabCoord slb_x = subtile_slab(thing->mappos.x.stl.num);
    const MapSlabCoord slb_y = subtile_slab(thing->mappos.y.stl.num);
    if (slab_coords_invalid(slb_x, slb_y))
        return;
    const SlabCodedCoords cur = get_slab_number(slb_x, slb_y);
    if (ice_step_slab[thing->index] == cur)
        return;
    ice_step_slab[thing->index] = cur;
    world_ice_damage_slab(slb_x, slb_y);
}

void world_ice_turn(void)
{
    if (netstate_is_client() || !world_uses_endless_rules()) /* mp: server */
        return;
    const GameTurn now = get_gameturn();

    /* Scan one loaded chunk per turn so any water slab in a Snow (Frozen) biome freezes after 30 seconds. */
    if (world_paged)
    {
        const int n = wp_count();
        if (n > 0)
        {
            const int target = ice_scan_page_cursor % n;
            ice_scan_page_cursor = (target + 1) % n;
            struct WorldPage *pg = wp_first();
            for (int k = 0; (pg != NULL) && (k < target); k++)
                pg = pg->next;
            if (pg != NULL)
            {
                const MapSlabCoord sx0 = pg->cx * WP_CHUNK_SLABS;
                const MapSlabCoord sy0 = pg->cy * WP_CHUNK_SLABS;
                for (int ly = 0; ly < WP_CHUNK_SLABS; ly++)
                {
                    for (int lx = 0; lx < WP_CHUNK_SLABS; lx++)
                    {
                        if (pg->slab[ly * WP_CHUNK_SLABS + lx].kind == SlbT_WATER)
                            ice_schedule_refreeze(sx0 + lx, sy0 + ly, now + ICE_REFREEZE_TURNS);
                    }
                }
            }
        }
    }

    for (int i = 0; i < ice_refreeze_count; i++)
    {
        if (!ice_refreeze[i].used || (now < ice_refreeze[i].freeze_at))
            continue;
        const MapSlabCoord sx = ice_refreeze[i].slb_x;
        const MapSlabCoord sy = ice_refreeze[i].slb_y;
        ice_refreeze[i].used = false;
        if (slab_coords_invalid(sx, sy))
            continue;
        if (world_paged && (wp_page_of_slab(sx, sy) == NULL))
            continue;
        if (world_biome_at_engine_slab(sx, sy) != WgB_Frozen)
            continue;
        struct SlabMap *slb = get_slabmap_block(sx, sy);
        if (slabmap_block_invalid(slb) || (slb->kind != SlbT_WATER))
            continue;
        const MapSubtlCoord stl_x = slab_subtile(sx, 0);
        const MapSubtlCoord stl_y = slab_subtile(sy, 0);
        place_slab_type_on_map(SlbT_ICE, stl_x, stl_y, game.neutral_player_num, 0);
        do_slab_efficiency_alteration(sx, sy);
        update_navigation_triangulation(stl_x - 1, stl_y - 1, stl_x + STL_PER_SLB, stl_y + STL_PER_SLB);
        panel_map_update(stl_x, stl_y, STL_PER_SLB, STL_PER_SLB);
    }
    while ((ice_refreeze_count > 0) && !ice_refreeze[ice_refreeze_count - 1].used)
        ice_refreeze_count--;
}
