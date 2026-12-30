/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_resurrect.c
 *     Endless Keeper: the Monk's Resurrection (2026-12-15).
 * @par Comment:
 *     The user: "Monks can resurrect allies. 5 minute cooldown. The resurrected receive 1/3 their health back. The dead
 *     have 10 seconds to be resurrected. Projectile: white pulsing orb that flies towards the targeted corpse. The
 *     revived stands back up with a white shader shining over its sprite for 2.5 seconds that vanishes in a slow
 *     transition. During that time some white sparkle particle effects. Also works with the Imprison toggled on. They
 *     can do this to corpses 5 slabs away."
 *
 *     - The world's machine: a creature that dies leaving a body is written down as it was (kind, keeper, level,
 *       experience, kills, name) with its body; one that falls senseless (an enemy keeper's Imprison) is written down
 *       too. For 10 seconds a Monk of its keeper's (or of a mutual ally's), off its 5 minute cooldown, within 5 slabs
 *       of it, sends an orb to it (any Monk: a keeper's or the heroes'; not one the keeper has taken over). When the orb
 *       lands the body becomes the creature again (as it was, at a third of its health; the game's own Resurrect: out
 *       of the keeper's dead list), or the senseless creature wakes at a third of its health at least.
 *     - The orbs and the glow are in the game's state (game.world_res_orbs, game.world_res_shine): sent to joined
 *       games, so every machine draws them: the orb a pulsing white light flying in an arc, its trail; the raised
 *       creature a white edge (the sprite glow Intimidation uses) and a white light over it that eases in, holds and
 *       slowly fades over 2.5 seconds, white sparkles rising round it meanwhile. Drawn whatever PARTICLES is (they are
 *       what the spell is seen by), on OpenGL and Vulkan.
 *     - Its Misdeeds record (its vices, the name its keeper gave it, its past lives; world_misdeeds.c) is held while it
 *       may be raised and is its again when it is (the user: "They need to be kept"); not raised, it is lost as at any
 *       death. An Unfinished Business body gives its record up the same way.
 *     - At a World Boss fight (the user: "Should work in World Boss Events"): every keeper's team there is one side (as
 *       Support heals them all), so a Monk on any team raises a fallen creature of any team there, a fallen Champion
 *       too (up at once: world_champion_raised); one raised from its body takes the fallen one's place on its keeper's
 *       team (world_boss_raised). Not once its keeper is Defeated.
 *     - Not raised: a World Boss, a neutral creature, a body or creature being carried or dragged; a fallen Champion
 *       away from a World Boss fight (it lies out its day: the Champion's own rule).
 *     - Endless worlds only.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_resurrect.h"

#include <math.h>
#include <string.h>

#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "config_creature.h"
#include "creature_control.h"
#include "creature_states.h"
#include "dungeon_data.h"
#include "engine_camera.h"
#include "engine_render.h"
#include "game_legacy.h"
#include "map_data.h"
#include "net_state.h"
#include "player_data.h"
#include "power_hand.h"
#include "thing_corpses.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_physics.h"
#include "world_boss.h"
#include "world_champion.h"
#include "world_consecrate.h"
#include "world_keepsake.h"
#include "world_misdeeds.h"
#include "world_stream.h"
#include "kfx/renderer/RendererManager.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WRES_TPS 20                                  /* game turns a second */
#define WRES_REACH (5 * STL_PER_SLB * COORD_PER_STL) /* 5 slabs */
#define WRES_WINDOW (10 * WRES_TPS)                  /* the dead have 10 seconds */
#define WRES_COOLDOWN (300 * WRES_TPS)               /* 5 minutes */
#define WRES_SHINE_MS 2500
#define WRES_ORB_SPEED (12 * COORD_PER_STL)          /* map units a second */
#define WRES_DEAD 32

enum WresKind { WresK_None = 0, WresK_Body, WresK_Senseless };

struct WresDead {
    uint16_t thing;      /* the body (WresK_Body) or the senseless creature */
    GameTurn born;       /* its creation turn */
    GameTurn turn;       /* when it fell */
    uint8_t kind;
    uint8_t claimed;     /* an orb flies to it */
    PlayerNumber owner;
    ThingModel model;
    CrtrExpLevel level;
    int32_t exp_points;
    short kills_num, kills_allied, kills_enemy;
    char name[CREATURE_NAME_MAX];
    uint16_t misdeed;    /* its Misdeeds record, held for it (0: none) */
    ThingIndex was;      /* the creature it was, and when that was made (its place on a World Boss team) */
    GameTurn was_born;
    uint8_t at_fight;    /* it fell at a World Boss fight */
    uint16_t gems;       /* its Keepsakes' set, held for it (0: none) */
};

static struct WresDead wres_dead[WRES_DEAD];
static struct WresDead wres_dying;      /* between world_resurrect_dying and world_resurrect_corpse */
static TbBool wres_dying_on;
static struct { GameTurn born, ready; } wres_caster[THINGS_COUNT];
static int16_t wres_orb_dead[WRES_ORBS]; /* the record each orb flies to (-1: none) */
static int wres_casts, wres_last_monk, wres_last_target;

static TbBool wres_on(void)
{
    return world_uses_endless_rules();
}

static TbBool wres_runs_world(void)
{
    return wres_on() && !netstate_is_client(); /* mp: server */
}

void world_resurrect_reset(void)
{
    memset(wres_dead, 0, sizeof(wres_dead));
    memset(wres_caster, 0, sizeof(wres_caster));
    for (int i = 0; i < WRES_ORBS; i++)
        wres_orb_dead[i] = -1;
    memset(game.world_res_orbs, 0, sizeof(game.world_res_orbs));
    memset(game.world_res_shine, 0, sizeof(game.world_res_shine));
    wres_dying_on = false;
    wres_casts = 0;
    wres_last_monk = wres_last_target = 0;
}

int world_resurrect_casts(int *last_monk, int *last_target)
{
    if (last_monk != NULL)
        *last_monk = wres_last_monk;
    if (last_target != NULL)
        *last_target = wres_last_target;
    return wres_casts;
}

/******************************************************************************/
/* The dead written down (the world's machine) */

/** Did it fall at a World Boss fight: in the world apart, its keeper at the fight. */
static TbBool wres_at_fight(const struct Thing *creatng)
{
    return world_apart_thing(creatng) && world_boss_player_away(creatng->owner);
}

static void wres_note(struct WresDead *r, const struct Thing *creatng)
{
    const struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    memset(r, 0, sizeof(*r));
    r->owner = creatng->owner;
    r->model = creatng->model;
    r->turn = game.play_gameturn;
    r->was = creatng->index;
    r->was_born = creatng->creation_turn;
    r->at_fight = wres_at_fight(creatng) ? 1 : 0;
    if (creature_control_invalid(cctrl))
        return;
    r->level = cctrl->exp_level;
    r->exp_points = cctrl->exp_points;
    r->kills_num = cctrl->kills_num;
    r->kills_allied = cctrl->kills_num_allied;
    r->kills_enemy = cctrl->kills_num_enemy;
    memcpy(r->name, cctrl->creature_name, sizeof(r->name));
}

static TbBool wres_may_note(const struct Thing *creatng)
{
    if (!wres_runs_world() || !thing_is_creature(creatng))
        return false;
    if (((int)creatng->owner >= PLAYERS_MAX) || (creatng->owner == game.neutral_player_num))
        return false;
    if (world_boss_corpse_size(creatng) > 0)
        return false; /* (a World Boss stays down) */
    if (world_champion_is(creatng) && !wres_at_fight(creatng))
        return false; /* (a felled Champion lies out its day: the Champion's own rule; at a World Boss fight a Monk raises
                         it) */
    return true;
}

/** The record's end (raised, too late, or gone): its held Misdeeds record is lost unless `raised` has it. */
static void wres_forget(struct WresDead *r, struct Thing *raised)
{
    if (r->misdeed != 0)
    {
        if (raised != NULL)
            world_misdeeds_raised(raised, r->misdeed);
        else
            world_misdeeds_release(r->misdeed);
    }
    if (r->gems != 0)
    {
        if (raised != NULL)
            world_keepsake_raised(raised, r->gems); /* (the gems it wore: on it again) */
        else
            world_keepsake_release(r->gems);
    }
    r->misdeed = 0;
    r->gems = 0;
    r->kind = WresK_None;
}

static struct WresDead *wres_free_record(void)
{
    int at = -1;
    for (int i = 0; i < WRES_DEAD; i++)
    {
        if (wres_dead[i].kind == WresK_None)
            return &wres_dead[i];
        if (!wres_dead[i].claimed && ((at < 0) || (wres_dead[i].turn < wres_dead[at].turn)))
            at = i;
    }
    if (at < 0)
        return NULL;
    wres_forget(&wres_dead[at], NULL); /* (all 32 within their 10 seconds: the oldest makes room) */
    return &wres_dead[at];
}

void world_resurrect_dying(struct Thing *creatng)
{
    if (wres_dying_on)
        wres_forget(&wres_dying, NULL); /* (a death that made no body after it: not for the Monks) */
    wres_dying_on = false;
    if (!wres_may_note(creatng))
        return;
    wres_note(&wres_dying, creatng);
    wres_dying.misdeed = world_misdeeds_hold(creatng); /* (its record kept back from its deletion) */
    wres_dying.gems = world_keepsake_hold(creatng); /* (and the Keepsakes it wears) */
    wres_dying_on = true;
}

void world_resurrect_corpse(const struct Thing *deadtng)
{
    if (!wres_dying_on)
        return;
    wres_dying_on = false;
    struct WresDead *r = NULL;
    if (thing_exists(deadtng) && (deadtng->class_id == TCls_DeadCreature))
        r = wres_free_record();
    if (r == NULL)
    {
        wres_forget(&wres_dying, NULL); /* (no body to raise: its record is lost now, as at any death) */
        return;
    }
    *r = wres_dying;
    r->kind = WresK_Body;
    r->thing = deadtng->index;
    r->born = deadtng->creation_turn;
}

void world_resurrect_fainted(const struct Thing *creatng)
{
    if (!wres_may_note(creatng))
        return;
    struct WresDead *r = wres_free_record();
    if (r == NULL)
        return;
    wres_note(r, creatng);
    r->kind = WresK_Senseless;
    r->thing = creatng->index;
    r->born = creatng->creation_turn;
}

/** The record's thing as it was written down (NULL: gone, or no longer what it was). */
static struct Thing *wres_target(const struct WresDead *r)
{
    struct Thing *t = thing_get(r->thing);
    if (!thing_exists(t) || (t->creation_turn != r->born))
        return NULL;
    if (thing_is_picked_up(t) || thing_is_dragged_or_pulled(t))
        return NULL;
    if (r->kind == WresK_Body)
        return (t->class_id == TCls_DeadCreature) ? t : NULL; /* (an Unfinished Business body too: its record goes with it) */
    return (thing_is_creature(t) && creature_is_being_unconscious(t) && !creature_is_dying(t)) ? t : NULL;
}

/******************************************************************************/
/* Casting and landing (the world's machine) */

static TbBool wres_monk_ready(struct Thing *monk)
{
    if (!thing_is_creature(monk) || !world_consecrate_kind(monk) || ((monk->alloc_flags & TAlF_IsControlled) != 0))
        return false;
    if (creature_is_dying(monk) || creature_is_being_unconscious(monk) || creature_is_kept_in_custody(monk) ||
        thing_is_picked_up(monk) || thing_is_dragged_or_pulled(monk))
        return false;
    if (wres_caster[monk->index].born != monk->creation_turn)
    {
        wres_caster[monk->index].born = monk->creation_turn;
        wres_caster[monk->index].ready = 0;
    }
    return game.play_gameturn >= wres_caster[monk->index].ready;
}

/** The nearest ready Monk on the record's side within reach of the point: its keeper's or a mutual ally's; at a World
 *  Boss fight any team's there (the teams there are one side). */
static struct Thing *wres_find_monk(const struct WresDead *r, const struct Coord3d *at)
{
    struct Thing *best = NULL;
    long best_d = WRES_REACH + 1;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if ((p != r->owner) && !players_are_mutual_allies(p, r->owner) &&
            !(r->at_fight && world_boss_player_away(p) && !world_boss_keeper_defeated(p)))
            continue;
        const struct Dungeon *dungeon = get_players_num_dungeon(p);
        if (dungeon_invalid(dungeon))
            continue;
        long i = dungeon->creatr_list_start;
        long guard = 0;
        while ((i > 0) && (guard++ < CREATURES_COUNT))
        {
            struct Thing *t = thing_get(i);
            if (!thing_exists(t))
                break;
            const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
            if (creature_control_invalid(cctrl))
                break;
            i = cctrl->players_next_creature_idx;
            if (!world_consecrate_kind(t) || (world_apart_thing(t) != (r->at_fight != 0)))
                continue; /* (a Monk on the body's side of the world: the arena's or the world's) */
            const long d = get_2d_distance(&t->mappos, at);
            if ((d < best_d) && wres_monk_ready(t))
            {
                best_d = d;
                best = t;
            }
        }
    }
    return best;
}

static void wres_cast(struct Thing *monk, struct Thing *target, int di)
{
    int slot = -1;
    for (int i = 0; (i < WRES_ORBS) && (slot < 0); i++)
        if (game.world_res_orbs[i].arrive == 0)
            slot = i;
    if (slot < 0)
        return; /* (16 orbs in the air: it waits) */
    struct WorldResOrb *o = &game.world_res_orbs[slot];
    const long d = get_2d_distance(&monk->mappos, &target->mappos);
    o->caster = monk->index;
    o->target = target->index;
    o->sx = monk->mappos.x.val;
    o->sy = monk->mappos.y.val;
    o->sz = monk->mappos.z.val + max(160, (int)monk->clipbox_size_z * 3 / 4); /* (out of its hands) */
    o->tx = target->mappos.x.val;
    o->ty = target->mappos.y.val;
    o->tz = target->mappos.z.val + 64;
    o->start = game.play_gameturn;
    o->arrive = game.play_gameturn + (uint32_t)max(8L, d * WRES_TPS / WRES_ORB_SPEED);
    wres_orb_dead[slot] = (int16_t)di;
    wres_dead[di].claimed = 1;
    wres_caster[monk->index].ready = game.play_gameturn + WRES_COOLDOWN;
    monk->move_angle_xy = get_angle_xy_to(&monk->mappos, &target->mappos); /* (it turns to the body) */
    wres_casts++;
    wres_last_monk = monk->index;
    wres_last_target = target->index;
    SYNCLOG("Resurrection: Monk %d of player %d sends its orb to %s %s of player %d (%ld subtiles away, %d turns after it fell)",
        (int)monk->index, (int)monk->owner, (wres_dead[di].kind == WresK_Body) ? "the body of" : "the senseless",
        creature_code_name(wres_dead[di].model), (int)wres_dead[di].owner, d / COORD_PER_STL,
        (int)(game.play_gameturn - wres_dead[di].turn));
}

static void wres_shine(const struct Thing *thing)
{
    int slot = 0;
    for (int i = 0; i < WRES_SHINES; i++)
    {
        if (game.world_res_shine[i].thing == 0)
        {
            slot = i;
            break;
        }
        if (game.world_res_shine[i].start < game.world_res_shine[slot].start)
            slot = i;
    }
    game.world_res_shine[slot].thing = thing->index;
    game.world_res_shine[slot].start = game.play_gameturn;
}

static void wres_land(int oi)
{
    const int di = wres_orb_dead[oi];
    wres_orb_dead[oi] = -1;
    if ((di < 0) || (di >= WRES_DEAD))
        return;
    struct WresDead *r = &wres_dead[di];
    r->claimed = 0;
    struct Thing *t = (r->kind != WresK_None) ? wres_target(r) : NULL;
    const int kind = r->kind;
    if (t == NULL)
    {
        SYNCLOG("Resurrection: the orb lands on nothing (the body or creature is gone)");
        wres_forget(r, NULL);
        return;
    }
    if (r->at_fight && !world_boss_may_raise(r->owner, (kind == WresK_Body) ? r->was : t->index,
        (kind == WresK_Body) ? r->was_born : t->creation_turn))
    {
        SYNCLOG("Resurrection: %s of player %d stays down (its keeper's fight is over)", creature_code_name(r->model),
            (int)r->owner);
        wres_forget(r, NULL);
        return;
    }
    if (kind == WresK_Senseless)
    {
        struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        make_creature_conscious(t);
        if (!creature_control_invalid(cctrl))
            t->health = max(t->health, (HitPoints)max(1L, (long)cctrl->max_health / 3));
        world_champion_raised(t); /* (a fallen Champion at a World Boss fight: up at once) */
        wres_shine(t);
        SYNCLOG("Resurrection: %s index %d of player %d wakes (health %ld)", thing_model_name(t), (int)t->index, (int)t->owner,
            (long)t->health);
        wres_forget(r, NULL);
        return;
    }
    if (!creature_count_below_map_limit(0))
    {
        SYNCLOG("Resurrection: %s stays dead (the map's creature limit)", creature_code_name(r->model));
        wres_forget(r, NULL);
        return;
    }
    if (r->misdeed == 0)
        r->misdeed = world_misdeeds_hold_body(t); /* (an Unfinished Business body's record: the creature's again) */
    struct Coord3d pos = t->mappos;
    const short angle = t->move_angle_xy;
    delete_thing_structure(t, 0);
    struct Thing *c = create_creature(&pos, r->model, r->owner);
    if (thing_is_invalid(c))
    {
        wres_forget(r, NULL);
        return;
    }
    init_creature_level(c, r->level);
    struct CreatureControl *cctrl = creature_control_get_from_thing(c);
    if (!creature_control_invalid(cctrl))
    {
        cctrl->exp_points = r->exp_points;
        cctrl->kills_num = r->kills_num;
        cctrl->kills_num_allied = r->kills_allied;
        cctrl->kills_num_enemy = r->kills_enemy;
        if (r->name[0] != '\0')
            memcpy(cctrl->creature_name, r->name, sizeof(cctrl->creature_name));
        c->health = (HitPoints)max(1L, (long)cctrl->max_health / 3);
    }
    c->move_angle_xy = angle;
    struct Dungeon *dungeon = get_players_num_dungeon(r->owner);
    if (!dungeon_invalid(dungeon))
        remove_item_from_dead_creature_list(dungeon, r->model, r->level);
    wres_forget(r, c); /* (its Misdeeds record, its past lives with it) */
    if (r->at_fight)
        world_boss_raised(c, r->was, r->was_born);
    wres_shine(c);
    SYNCLOG("Resurrection: %s of player %d stands again as index %d (level %d, health %ld)", creature_code_name(r->model),
        (int)r->owner, (int)c->index, (int)r->level + 1, (long)c->health);
}

void world_resurrect_turn(void)
{
    if (!wres_runs_world())
        return;
    const GameTurn now = game.play_gameturn;
    for (int i = 0; i < WRES_ORBS; i++)
    {
        struct WorldResOrb *o = &game.world_res_orbs[i];
        if ((o->arrive == 0) || (now < o->arrive))
            continue;
        wres_land(i);
        memset(o, 0, sizeof(*o));
    }
    for (int i = 0; i < WRES_SHINES; i++)
    {
        struct WorldResShine *s = &game.world_res_shine[i];
        if ((s->thing != 0) && (now > s->start + (WRES_SHINE_MS * WRES_TPS) / 1000 + WRES_TPS))
            memset(s, 0, sizeof(*s));
    }
    if ((now % 4) != 1)
        return;
    for (int di = 0; di < WRES_DEAD; di++)
    {
        struct WresDead *r = &wres_dead[di];
        if ((r->kind == WresK_None) || r->claimed)
            continue;
        struct Thing *t = wres_target(r);
        if ((t == NULL) || (now > r->turn + WRES_WINDOW))
        {
            wres_forget(r, NULL); /* (gone, or its 10 seconds are over) */
            continue;
        }
        struct Thing *monk = wres_find_monk(r, &t->mappos);
        if (monk != NULL)
            wres_cast(monk, t, di);
    }
}

/******************************************************************************/
/* What is seen (every machine) */

struct WresMote {
    double x, y;
    float z, vx, vy, vz, age, life, size;
};
#define WRES_MOTES 384
static struct WresMote wres_mote[WRES_MOTES];
static int wres_motes;
static uint32_t wres_rng = 0x2545F491u;
static TbClockMSec wres_clock;
/* this machine's own clock for each orb and glow (smooth between the turns) */
static struct { uint32_t start; uint16_t caster; TbClockMSec t0; int32_t tx, ty, tz; } wres_orb_seen[WRES_ORBS];
static struct { uint32_t start; uint16_t thing; TbClockMSec t0; } wres_shine_seen[WRES_SHINES];

static float wres_rand(void)
{
    wres_rng ^= wres_rng << 13;
    wres_rng ^= wres_rng >> 17;
    wres_rng ^= wres_rng << 5;
    return (float)(wres_rng & 0xFFFFFF) / 16777216.0f;
}

static float wres_range(float a, float b)
{
    return a + (b - a) * wres_rand();
}

static float wres_smooth(float x)
{
    x = (x < 0.0f) ? 0.0f : (x > 1.0f) ? 1.0f : x;
    return x * x * (3.0f - 2.0f * x);
}

static void wres_mote_add(double x, double y, float z, float spread, float rise, float life, float size)
{
    if (wres_motes >= WRES_MOTES)
        return;
    struct WresMote *m = &wres_mote[wres_motes++];
    const float a = wres_range(0.0f, 6.2832f), d = wres_range(0.0f, spread);
    m->x = x + cosf(a) * d;
    m->y = y + sinf(a) * d;
    m->z = z + wres_range(-spread * 0.4f, spread * 0.4f);
    m->vx = cosf(a) * wres_range(5.0f, 40.0f);
    m->vy = sinf(a) * wres_range(5.0f, 40.0f);
    m->vz = rise * wres_range(0.6f, 1.2f);
    m->age = 0.0f;
    m->life = life * wres_range(0.75f, 1.25f);
    m->size = size * wres_range(0.7f, 1.3f);
}

/** A soft white light at a point of the map, `size` map units across. */
static void wres_light(double x, double y, float z, float size, float a)
{
    long sx, sy, bucket, ox, oy, ob;
    if ((a <= 0.01f) || !engine_project_point((long)x, (long)y, (long)z, &sx, &sy, &bucket))
        return;
    if (!engine_project_point((long)(x + size), (long)y, (long)z, &ox, &oy, &ob))
        return;
    float px = sqrtf((float)((ox - sx) * (ox - sx) + (oy - sy) * (oy - sy)));
    if (px < 2.0f)
        px = 2.0f;
    RendererAddWorldParticle((float)sx, (float)sy, px, (int32_t)max(0L, bucket - 1), 1.0f, 1.0f, 1.0f, min(1.0f, a), 1);
}

/** How strong the raised creature's white is, `age` seconds after it stood: in over 0.25 s, held to 0.6 s, then a
 *  slow fade to nothing at 2.5 s. */
static float wres_shine_strength(float age)
{
    if (age < 0.0f)
        return 0.0f;
    if (age < 0.25f)
        return wres_smooth(age / 0.25f);
    if (age < 0.6f)
        return 1.0f;
    return wres_smooth(1.0f - (age - 0.6f) / ((float)WRES_SHINE_MS / 1000.0f - 0.6f));
}

/** Seconds since the glow in that slot began, smooth on this machine's clock (never ahead of the game's turns). */
static float wres_shine_age(int i, TbClockMSec now)
{
    const struct WorldResShine *s = &game.world_res_shine[i];
    if ((wres_shine_seen[i].start != s->start) || (wres_shine_seen[i].thing != s->thing))
    {
        wres_shine_seen[i].start = s->start;
        wres_shine_seen[i].thing = s->thing;
        wres_shine_seen[i].t0 = now - (TbClockMSec)(((GameTurnDelta)(game.play_gameturn - s->start)) * 1000 / WRES_TPS);
    }
    float age = (float)(now - wres_shine_seen[i].t0) / 1000.0f;
    const float by_turns = (float)((GameTurnDelta)(game.play_gameturn - s->start) + 1) / (float)WRES_TPS;
    return min(age, by_turns);
}

void world_resurrect_sprite_glow(const struct Thing *thing)
{
    if (!wres_on() || !thing_is_creature(thing))
        return;
    const TbClockMSec now = LbTimerClock();
    for (int i = 0; i < WRES_SHINES; i++)
    {
        if (game.world_res_shine[i].thing != thing->index)
            continue;
        const float a = wres_shine_strength(wres_shine_age(i, now));
        if (a > 0.02f)
            RendererSetCurrentSpriteGlow(1.0f, 1.0f, 1.0f, a);
        return;
    }
}

void world_resurrect_iso(const struct Camera *cam)
{
    if (!wres_on() || (cam == NULL))
    {
        wres_motes = 0;
        return;
    }
    const TbClockMSec now = LbTimerClock();
    float dt = (wres_clock == 0) ? 0.0f : (float)(now - wres_clock) / 1000.0f;
    wres_clock = now;
    if ((dt < 0.0f) || (dt > 0.1f))
        dt = (dt > 0.1f) ? 0.1f : 0.0f;
    if ((game.operation_flags & GOF_Paused) != 0)
        dt = 0.0f;
    /* the orbs */
    for (int i = 0; i < WRES_ORBS; i++)
    {
        const struct WorldResOrb *o = &game.world_res_orbs[i];
        if (o->arrive == 0)
        {
            if (wres_orb_seen[i].start != 0)
            {
                /* it landed: a burst of sparkles where it came down */
                for (int k = 0; k < 26; k++)
                    wres_mote_add((double)wres_orb_seen[i].tx, (double)wres_orb_seen[i].ty, (float)wres_orb_seen[i].tz + 60.0f,
                        170.0f, 220.0f, 1.0f, 46.0f);
                wres_orb_seen[i].start = 0;
            }
            continue;
        }
        if ((wres_orb_seen[i].start != o->start) || (wres_orb_seen[i].caster != o->caster))
        {
            wres_orb_seen[i].start = o->start;
            wres_orb_seen[i].caster = o->caster;
            wres_orb_seen[i].t0 = now - (TbClockMSec)(((GameTurnDelta)(game.play_gameturn - o->start)) * 1000 / WRES_TPS);
        }
        wres_orb_seen[i].tx = o->tx;
        wres_orb_seen[i].ty = o->ty;
        wres_orb_seen[i].tz = o->tz;
        const float span = (float)max(1L, (long)(o->arrive - o->start));
        float p = (float)(now - wres_orb_seen[i].t0) / 1000.0f * (float)WRES_TPS / span;
        p = min(p, (float)((GameTurnDelta)(game.play_gameturn - o->start) + 1) / span);
        p = max(0.0f, min(1.0f, p));
        const float e = p * p * (3.0f - 2.0f * p) * 0.35f + p * 0.65f; /* (a soft start and landing) */
        const double x = (double)o->sx + ((double)o->tx - (double)o->sx) * e;
        const double y = (double)o->sy + ((double)o->ty - (double)o->sy) * e;
        const float z = (float)o->sz + ((float)o->tz - (float)o->sz) * e + sinf(e * 3.14159f) * 220.0f;
        const float in = wres_smooth((float)(now - wres_orb_seen[i].t0) / 150.0f);
        const float pulse = 0.5f + 0.5f * (float)sin((double)now * 0.018); /* (in double: the clock outgrows a float) */
        wres_light(x, y, z, 210.0f + 60.0f * pulse, 0.30f * in);             /* its halo */
        wres_light(x, y, z, 95.0f + 25.0f * pulse, (0.75f + 0.25f * pulse) * in); /* its core */
        if (dt > 0.0f)
        {
            float want = 40.0f * dt;
            while (want > 0.0f)
            {
                if (wres_rand() < want)
                    wres_mote_add(x, y, z, 40.0f, 30.0f, 0.55f, 34.0f);
                want -= 1.0f;
            }
        }
    }
    /* the raised: a white light over them and sparkles rising round them */
    for (int i = 0; i < WRES_SHINES; i++)
    {
        const struct WorldResShine *s = &game.world_res_shine[i];
        if (s->thing == 0)
            continue;
        const struct Thing *t = thing_get(s->thing);
        if (!thing_is_creature(t))
            continue;
        const float age = wres_shine_age(i, now);
        const float a = wres_shine_strength(age);
        if (a <= 0.0f)
            continue;
        const float h = (float)max(180, (int)t->clipbox_size_z);
        const double x = (double)t->mappos.x.val, y = (double)t->mappos.y.val;
        const float z = (float)t->mappos.z.val + h * 0.5f;
        wres_light(x, y, z, h * 1.1f, 0.42f * a);
        if ((dt > 0.0f) && (age < (float)WRES_SHINE_MS / 1000.0f))
        {
            float want = 26.0f * dt * (0.4f + 0.6f * a);
            while (want > 0.0f)
            {
                if (wres_rand() < want)
                    wres_mote_add(x, y, (float)t->mappos.z.val + wres_range(0.0f, h), (float)max(90, (int)t->clipbox_size_xy),
                        140.0f, 1.1f, 38.0f);
                want -= 1.0f;
            }
        }
    }
    /* the sparkles: they swell in, drift up and fade (never pop) */
    int out = 0;
    for (int i = 0; i < wres_motes; i++)
    {
        struct WresMote m = wres_mote[i];
        m.age += dt;
        if (m.age >= m.life)
            continue;
        m.vx *= expf(-1.5f * dt);
        m.vy *= expf(-1.5f * dt);
        m.x += m.vx * dt;
        m.y += m.vy * dt;
        m.z += m.vz * dt;
        wres_mote[out++] = m;
        const float t = m.age / m.life;
        const float in = wres_smooth(m.age / 0.18f), fade = wres_smooth((1.0f - t) / 0.6f);
        const float tw = 0.75f + 0.25f * sinf(m.age * 18.0f + (float)i);
        wres_light(m.x, m.y, m.z, m.size * (0.6f + 0.4f * in), 0.9f * in * fade * tw);
    }
    wres_motes = out;
}

#ifdef __cplusplus
}
#endif
