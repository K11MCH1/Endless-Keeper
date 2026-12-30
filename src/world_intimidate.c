/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_intimidate.c
 *     Endless worlds: Intimidation, the Tank's own ability (see world_intimidate.h).
 * @par Comment:
 *     The user, 2026-12-11: "For the Tank role, attempt to implement a Intimidation creature spell. This spell when
 *     used emits a Red circular effect that starts from the creature and expands to 2 slabs of distance ... a shader
 *     that makes the circular's edge move along the shape of the Enemy creature/heroes' sprites. This spell makes the
 *     Enemies focus on the creature that cast it within the mentioned distance" - "implement it on Bile Demon and
 *     Dragon for now. When they cast it they should play their battle cry track ... Intimidation wears off the enemy
 *     after 10 seconds then they can choose whoever does the most damage again ... cooldown ... 20 seconds."
 *
 *     Who casts: a Bile Demon or a Dragon in a fight with an enemy creature within 2 slabs, whose Siege role and World
 *     Boss role are Tank or none (one given another role doesn't), not in possession, in an endless world, on the
 *     machine that runs the world (a joined machine only draws it). What it does: each enemy creature within 2 slabs
 *     (round, on the ground) is held for 10 seconds: in a fight with another it turns on the caster
 *     (change_current_combat), out of one its next fight is with the caster, and it looks for no better fight while
 *     on the caster. It ends early when the caster dies, is picked up or taken. The World Boss goes for the caster
 *     before the nearest creature (wb_boss_hunt). Kept for the play only (not in saves: a load starts with none).
 *     The picture: a red ring out to 2 slabs in 0.6 s (the world's particles), and the enemies' outlines light red as
 *     its edge passes them (the sprite renderers' edge shader), then a faint red pulse on them for the 10 seconds.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_intimidate.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "bflib_datetm.h"
#include "bflib_planar.h"
#include "config_creature.h"
#include "creature_control.h"
#include "creature_states.h"
#include "creature_states_combt.h"
#include "engine_camera.h"
#include "engine_render.h"
#include "game_legacy.h"
#include "game_merge.h"
#include "map_data.h"
#include "net_state.h"
#include "player_data.h"
#include "power_hand.h"
#include "sounds.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_stats.h"
#include "world_boss.h"
#include "world_boss_roles.h"
#include "world_siege_roles.h"
#include "world_stream.h"
#include "kfx/renderer/RendererManager.h"
#include "post_inc.h"

#define WIN_REACH         (2 * STL_PER_SLB * COORD_PER_STL)   /* 2 slabs */
#define WIN_TURNS_PER_SEC 20
#define WIN_COOLDOWN      (20 * WIN_TURNS_PER_SEC)
#define WIN_HOLD          (10 * WIN_TURNS_PER_SEC)
#define WIN_RETRY         4                                    /* turns between tries to turn on the caster */
#define WIN_WAVE_MS       600
#define WIN_FADE_MS       250
#define WIN_HOLD_MS       10000
#define WIN_WAVES         16

struct WinHold {     /* by the held creature's thing index */
    int32_t my_born;     /* the held creature's creation turn (the index is somebody else's later) */
    int32_t by_born;     /* the caster's */
    GameTurn until;
    GameTurn next_try;
    uint16_t by;
};
struct WinCaster {   /* by the caster's thing index */
    int32_t born;
    GameTurn ready;
    GameTurn fight_seen;   /* the last turn it was in a fight (creature_in_combat) */
    GameTurn fight_since;  /* the first turn of its fight */
    long fight_dist;       /* its enemy's distance then */
};
struct WinWave {
    double x, y;
    float z;
    TbClockMSec start;
    uint16_t caster;
    int8_t owner;
    uint8_t used;
};
struct WinGlow {     /* by the drawn creature's thing index (this machine's picture only) */
    int32_t born;
    TbClockMSec until;
    uint16_t caster;
};

static struct WinHold win_hold[THINGS_COUNT];
static struct WinCaster win_caster[THINGS_COUNT];
static struct WinGlow win_glow[THINGS_COUNT];
static struct WinWave win_wave[WIN_WAVES];
static TbClockMSec win_live_until = 0;   /* no wave nor glow after this: the sprites skip all checks */
static signed char win_kind_of[256];     /* by creature model: 0 not looked at, 1 yes, 2 no */
static int win_said = 0;
static int win_casts = 0;
static int win_last_caster = 0;
static GameTurn win_last_turn = 0;
static long win_last_dist = 0;          /* the caster's enemy's distance at its roar */
static long win_last_first_dist = 0;    /* ... and when its fight began */
static GameTurn win_last_fight_turns = 0; /* turns from the fight's start to the roar */

void world_intimidate_last_cast(long *dist, long *first_dist, GameTurn *fight_turns)
{
    *dist = win_last_dist;
    *first_dist = win_last_first_dist;
    *fight_turns = win_last_fight_turns;
}

int world_intimidate_casts(int *last_caster, GameTurn *last_turn)
{
    if (last_caster != NULL)
        *last_caster = win_last_caster;
    if (last_turn != NULL)
        *last_turn = win_last_turn;
    return win_casts;
}

/* (2026-12-15) The hate list (Threat), the user with the Keepsakes' Hate: "The creature/hero having dealt the most
   damage to the opposing team will be the target of his attacks and spells. At first, enemies attacks are directed to
   the first one they saw, but as soon as they have been dealt damage by a creature/hero, the enemy may redirect their
   attack to the one at the top of their hate list." Each creature remembers the four enemies that hurt it most (their
   damage halves every 10 seconds); once a second a fighter turns on the top of its list when that one has hurt it more
   than the one it fights, and holds to it 5 seconds (the Intimidation hold: no rubber band). Hate's blow (a Keepsake)
   puts its striker on top and holds the enemy on it 4 seconds. The world's machine only; a World Boss and a possessed
   creature keep their own ways. */
#define WHL_N 4
#define WHL_DECAY_TURNS 200   /* the hate halves every 10 seconds */
#define WHL_CHECK_TURNS 20    /* a fighter looks at its list once a second */
#define WHL_HOLD 100          /* turning on the top of its list: 5 seconds */
#define WHL_TAUNT 80          /* Hate's draw: 4 seconds */
struct WinHate {             /* by the hated-at creature's thing index */
    int32_t my_born;
    uint32_t decayed;        /* when its list last halved */
    uint16_t by[WHL_N];
    int32_t by_born[WHL_N];
    uint16_t amount[WHL_N];
};
static struct WinHate win_hate[THINGS_COUNT];
static int win_hate_turns = 0;  /* (the rule tests: fighters turned by their lists) */

void world_intimidate_reset(void)
{
    memset(win_hate, 0, sizeof(win_hate));
    win_hate_turns = 0;
    memset(win_hold, 0, sizeof(win_hold));
    memset(win_caster, 0, sizeof(win_caster));
    memset(win_glow, 0, sizeof(win_glow));
    memset(win_wave, 0, sizeof(win_wave));
    memset(win_kind_of, 0, sizeof(win_kind_of));
    win_live_until = 0;
    win_casts = 0;
    win_last_caster = 0;
    win_last_turn = 0;
}

TbBool world_intimidate_kind(const struct Thing *thing)
{
    if (!thing_is_creature(thing) || (thing->model >= 256))
        return false;
    signed char *k = &win_kind_of[thing->model];
    if (*k == 0)
    {
        const char *name = creature_code_name(thing->model);
        *k = ((name != NULL) && ((strcmp(name, "BILE_DEMON") == 0) || (strcmp(name, "DRAGON") == 0))) ? 1 : 2;
    }
    return (*k == 1);
}

static TbBool win_runs_world(void)
{
    return world_uses_endless_rules() && !netstate_is_client(); /* mp: server */
}

/** A creature that can still hold others, or be held. */
static TbBool win_standing(const struct Thing *thing)
{
    return thing_is_creature(thing) && !creature_is_dying(thing) && !thing_is_picked_up(thing) &&
        !creature_is_kept_in_custody(thing) && !creature_is_being_unconscious(thing);
}

struct Thing *world_intimidate_taunter(const struct Thing *victim)
{
    if (!thing_is_creature(victim) || (victim->index <= 0) || (victim->index >= THINGS_COUNT))
        return NULL;
    struct WinHold *h = &win_hold[victim->index];
    if ((h->by == 0) || (h->my_born != victim->creation_turn))
        return NULL;
    if (game.play_gameturn >= h->until)
    {
        h->by = 0;
        return NULL;
    }
    struct Thing *by = thing_get(h->by);
    if (!win_standing(by) || (by->creation_turn != h->by_born) || !players_are_enemies(by->owner, victim->owner))
    {
        h->by = 0;
        return NULL;
    }
    return by;
}

/* the rule test "tanks": Bile Demons roar outside a World Boss fight too, to test the roar itself */
static TbBool win_test_anywhere = false;

void world_intimidate_test_anywhere(TbBool on)
{
    win_test_anywhere = on;
}

static TbBool win_may_cast(const struct Thing *thing)
{
    if (!world_intimidate_kind(thing) || ((thing->alloc_flags & TAlF_IsControlled) != 0))
        return false;
    /* (2026-12-12, the user: "Intimidation spell should only work on World Boss Event for now."): only a Tank of a
       team at a World Boss fight roars; Sieges, enemy keepers' creatures and a keeper's own creatures elsewhere don't */
    if (!win_test_anywhere && (world_boss_role_of(thing) != WBR_Tank))
        return false;
    const struct WinCaster *c = &win_caster[thing->index];
    return (c->born != thing->creation_turn) || (game.play_gameturn >= c->ready);  /* (ready 0: never roared) */
}

static void win_cast(struct Thing *caster, long dist)
{
    struct WinCaster *c = &win_caster[caster->index];
    win_last_dist = dist;
    win_last_first_dist = c->fight_dist;
    win_last_fight_turns = game.play_gameturn - c->fight_since;
    c->born = caster->creation_turn;
    c->ready = game.play_gameturn + WIN_COOLDOWN;
    win_casts++;
    win_last_caster = caster->index;
    win_last_turn = game.play_gameturn;
    int held = 0;
    const long reach_stl = WIN_REACH / COORD_PER_STL + 1;
    const long cx = caster->mappos.x.stl.num, cy = caster->mappos.y.stl.num;
    for (long dy = -reach_stl; dy <= reach_stl; dy++)
    {
        for (long dx = -reach_stl; dx <= reach_stl; dx++)
        {
            if ((cx + dx < 0) || (cy + dy < 0))
                continue;
            const struct Map *mapblk = get_map_block_at(cx + dx, cy + dy);
            if (map_block_invalid(mapblk))
                continue;
            long guard = 0;
            for (ThingIndex i = get_mapwho_thing_index(mapblk); (i != 0) && (guard++ < (long)THINGS_COUNT);)
            {
                struct Thing *t = thing_get(i);
                if (thing_is_invalid(t))
                    break;
                i = t->next_on_mapblk;
                if ((t->index == caster->index) || !win_standing(t) || !players_are_enemies(caster->owner, t->owner))
                    continue;
                if (get_2d_distance(&caster->mappos, &t->mappos) > WIN_REACH)
                    continue;
                struct WinHold *h = &win_hold[t->index];
                h->my_born = t->creation_turn;
                h->by_born = caster->creation_turn;
                h->by = caster->index;
                h->until = game.play_gameturn + WIN_HOLD;
                h->next_try = 0;
                held++;
            }
        }
    }
    /* its battle cry, as when it sees an enemy (creature_states.c seek the enemy) */
    struct CreatureSound *crsound = get_creature_sound(caster, CrSnd_Fight);
    if ((crsound != NULL) && (crsound->count > 0))
    {
        const long n = SOUND_RANDOM(crsound->count);
        thing_play_sample(caster, creature_sound_unified_id(crsound, n), (SoundPitch)creature_voice_pitch(caster, CrSnd_Fight), 0, 3,
            0, 2, FULL_LOUDNESS);
    }
    netstate_event_intimidate(caster);
    world_intimidate_show(caster->index, caster->owner, caster->mappos.x.val, caster->mappos.y.val, caster->mappos.z.val);
    if (win_said < 200)
    {
        win_said++;
        SYNCLOG("Intimidation: %s %d of player %d holds %d enemies for %d turns (its enemy %ld subtiles away; %ld when its "
            "fight began, %lu turns before)", thing_model_name(caster), (int)caster->index, (int)caster->owner, held, WIN_HOLD,
            dist / COORD_PER_STL, win_last_first_dist / COORD_PER_STL, (unsigned long)win_last_fight_turns);
    }
}

/** Turn the fighter on its taunter, if it can fight it. -1: it left combat, 1: done, 0: not done. */
static int win_turn_on(struct Thing *fighter, struct Thing *by)
{
    struct WinHold *h = &win_hold[fighter->index];
    if (game.play_gameturn < h->next_try)
        return 0;
    h->next_try = game.play_gameturn + WIN_RETRY;
    const long dist = get_combat_distance(fighter, by);
    const CrAttackType at = creature_can_have_combat_with_creature(fighter, by, dist, 1, 0);
    if (at <= AttckT_Unset)
        return 0;
    return change_current_combat(fighter, by, at) ? 1 : -1;
}

static struct WinHate *whl_get(const struct Thing *victim, TbBool make)
{
    if ((victim->index <= 0) || (victim->index >= THINGS_COUNT))
        return NULL;
    struct WinHate *h = &win_hate[victim->index];
    if (h->my_born != (int32_t)victim->creation_turn)
    {
        if (!make)
            return NULL;
        memset(h, 0, sizeof(*h));
        h->my_born = (int32_t)victim->creation_turn;
        h->decayed = game.play_gameturn;
    }
    const uint32_t periods = (game.play_gameturn - h->decayed) / WHL_DECAY_TURNS;
    if (periods > 0)
    {
        for (int k = 0; k < WHL_N; k++)
            h->amount[k] = (periods >= 16) ? 0 : (uint16_t)(h->amount[k] >> periods);
        h->decayed += periods * WHL_DECAY_TURNS;
    }
    return h;
}

/** The attacker's place in the list (-1: not in it). */
static int whl_find(const struct WinHate *h, const struct Thing *attacker)
{
    for (int k = 0; k < WHL_N; k++)
        if ((h->by[k] == attacker->index) && (h->by_born[k] == (int32_t)attacker->creation_turn) && (h->amount[k] > 0))
            return k;
    return -1;
}

static int whl_place(struct WinHate *h, const struct Thing *attacker)
{
    int at = whl_find(h, attacker);
    if (at >= 0)
        return at;
    at = 0;
    for (int k = 1; k < WHL_N; k++)
        if (h->amount[k] < h->amount[at])
            at = k;
    h->by[at] = attacker->index;
    h->by_born[at] = (int32_t)attacker->creation_turn;
    h->amount[at] = 0;
    return at;
}

void world_intimidate_hurt(struct Thing *victim, const struct Thing *attacker, long damage)
{
    if (!win_runs_world() || (damage <= 0) || !thing_is_creature(victim) || !thing_is_creature(attacker) ||
        !players_are_enemies(victim->owner, attacker->owner))
        return;
    struct WinHate *h = whl_get(victim, true);
    if (h == NULL)
        return;
    const int at = whl_place(h, attacker);
    h->amount[at] = (uint16_t)min(65535L, (long)h->amount[at] + damage);
}

void world_intimidate_hate(struct Thing *victim, struct Thing *by)
{
    if (!win_runs_world() || !thing_is_creature(victim) || !thing_is_creature(by) || !win_standing(by) ||
        !players_are_enemies(victim->owner, by->owner) || (world_boss_corpse_size(victim) > 0))
        return;
    struct WinHate *h = whl_get(victim, true);
    if (h == NULL)
        return;
    uint16_t top = 0;
    for (int k = 0; k < WHL_N; k++)
        top = max(top, h->amount[k]);
    const int at = whl_place(h, by);
    h->amount[at] = (uint16_t)min(65535, (int)top + 1); /* the top of its list */
    struct WinHold *w = &win_hold[victim->index];
    const TbBool same = (w->by == by->index) && (w->my_born == (int32_t)victim->creation_turn) &&
        (w->by_born == (int32_t)by->creation_turn) && (w->until > game.play_gameturn);
    if (!same && (world_intimidate_taunter(victim) != NULL))
        return; /* (a Tank's roar holds it already: that stands) */
    w->my_born = (int32_t)victim->creation_turn;
    w->by_born = (int32_t)by->creation_turn;
    w->by = by->index;
    w->until = max(same ? w->until : 0, game.play_gameturn + WHL_TAUNT);
    w->next_try = 0;
}

struct Thing *world_intimidate_hated(const struct Thing *victim, long *amount)
{
    if (!thing_is_creature(victim))
        return NULL;
    struct WinHate *h = whl_get(victim, false);
    if (h == NULL)
        return NULL;
    struct Thing *best = NULL;
    long best_amount = 0;
    for (int k = 0; k < WHL_N; k++)
    {
        if (h->amount[k] <= best_amount)
            continue;
        struct Thing *t = thing_get(h->by[k]);
        if (!win_standing(t) || ((int32_t)t->creation_turn != h->by_born[k]) || !players_are_enemies(t->owner, victim->owner))
            continue;
        best = t;
        best_amount = h->amount[k];
    }
    if (amount != NULL)
        *amount = best_amount;
    return best;
}

int world_intimidate_hate_turns(void)
{
    return win_hate_turns;
}

/** Once a second a fighter not held by a roar turns on the top of its hate list, when that one has hurt it more than
 *  the one it fights. */
static int whl_turn(struct Thing *fighter, struct Thing *enemy)
{
    if (((game.play_gameturn + fighter->index) % WHL_CHECK_TURNS) != 0)
        return 0;
    if (((fighter->alloc_flags & TAlF_IsControlled) != 0) || (world_boss_corpse_size(fighter) > 0))
        return 0;
    long top_amount = 0;
    struct Thing *top = world_intimidate_hated(fighter, &top_amount);
    if ((top == NULL) || (top->index == enemy->index))
        return 0;
    struct WinHate *h = whl_get(fighter, false);
    const int at = (h != NULL) ? whl_find(h, enemy) : -1;
    if ((at >= 0) && (h->amount[at] >= top_amount))
        return 0;
    struct WinHold *w = &win_hold[fighter->index];
    w->my_born = (int32_t)fighter->creation_turn;
    w->by_born = (int32_t)top->creation_turn;
    w->by = top->index;
    w->until = game.play_gameturn + WHL_HOLD;
    w->next_try = 0;
    const int turned = win_turn_on(fighter, top);
    if (turned > 0)
        win_hate_turns++;
    return turned;
}

int world_intimidate_combat_turn(struct Thing *fighter, struct Thing *enemy)
{
    if (!win_runs_world() || !thing_is_creature(fighter) || !thing_is_creature(enemy))
        return 0;
    /* the user, 2026-12-11: it roars only once the enemy it fights has come within 2 slabs (centre to centre), not on
       sight as a creature's ranged and passive spells are cast */
    const long dist = get_2d_distance(&fighter->mappos, &enemy->mappos);
    if (world_intimidate_kind(fighter))
    {
        struct WinCaster *c = &win_caster[fighter->index];
        if ((c->born != fighter->creation_turn) || (c->fight_seen + 1 < game.play_gameturn))
        {
            if (c->born != fighter->creation_turn)
            {
                c->born = fighter->creation_turn;
                c->ready = 0;
            }
            c->fight_since = game.play_gameturn;
            c->fight_dist = dist;
        }
        c->fight_seen = game.play_gameturn;
    }
    if ((dist <= WIN_REACH) && win_may_cast(fighter) && players_are_enemies(fighter->owner, enemy->owner))
        win_cast(fighter, dist);
    struct Thing *by = world_intimidate_taunter(fighter);
    if (by == NULL)
        return whl_turn(fighter, enemy); /* (no roar holds it: its hate list may turn it) */
    if (by->index == enemy->index)
        return 0;
    return win_turn_on(fighter, by);
}

int world_intimidate_possible(struct Thing *creatng, struct Thing **enmtng)
{
    if (!win_runs_world())
        return AttckT_Unset;
    struct Thing *by = world_intimidate_taunter(creatng);
    if (by == NULL)
        return AttckT_Unset;
    const long dist = get_combat_distance(creatng, by);
    const CrAttackType at = creature_can_have_combat_with_creature(creatng, by, dist, 1, 0);
    if (at > AttckT_Unset)
        *enmtng = by;
    return at;
}

TbBool world_intimidate_holds(const struct Thing *fighter)
{
    if (!win_runs_world())
        return false;
    const struct Thing *by = world_intimidate_taunter(fighter);
    if (by == NULL)
        return false;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(fighter);
    return !creature_control_invalid(cctrl) && (cctrl->combat.battle_enemy_idx == by->index);
}

/******************************************************************************/
/* The picture (any machine that draws the world) */

/** The picture's clock: real milliseconds at the game's speed (Fast Forward x8 runs it 8 times as fast; still while the
 *  world is paused), so the ring and the glow keep to the hold's 10 seconds of game time (2026-12-11: Fast Forward
 *  speeds up everything it speeds up when used, the user) */
static TbClockMSec win_now(void)
{
    static TbClockMSec last_real = 0;
    static double game_ms = 1.0;
    const TbClockMSec real = LbTimerClock();
    if (last_real == 0)
        last_real = real;
    const long d = (long)(real - last_real);
    last_real = real;
    if ((d > 0) && !flag_is_set(game.operation_flags, GOF_Paused))
        game_ms += (double)d * (double)max(local_state.fast_forward, 1);
    return (TbClockMSec)game_ms;
}

void world_intimidate_show(int caster_idx, int owner, long x, long y, long z)
{
    const TbClockMSec now = win_now();
    int slot = 0;
    for (int i = 0; i < WIN_WAVES; i++)
    {
        if (!win_wave[i].used)
        {
            slot = i;
            break;
        }
        if (win_wave[i].start < win_wave[slot].start)
            slot = i;
    }
    struct WinWave *w = &win_wave[slot];
    w->x = (double)x;
    w->y = (double)y;
    w->z = (float)z;
    w->start = now;
    w->caster = (uint16_t)caster_idx;
    w->owner = (int8_t)owner;
    w->used = 1;
    if (win_live_until < now + WIN_HOLD_MS + WIN_WAVE_MS)
        win_live_until = now + WIN_HOLD_MS + WIN_WAVE_MS;
}

static float win_radius(TbClockMSec age)
{
    float t = (float)age / (float)WIN_WAVE_MS;
    if (t > 1.0f)
        t = 1.0f;
    return (float)WIN_REACH * (1.0f - (1.0f - t) * (1.0f - t));
}

static void win_dot(double x, double y, float z, float size, float r, float g, float b, float a)
{
    long sx, sy, bucket, ox, oy, ob;
    if (!engine_project_point((long)x, (long)y, (long)z, &sx, &sy, &bucket))
        return;
    if (!engine_project_point((long)(x + size), (long)y, (long)z, &ox, &oy, &ob))
        return;
    float px = sqrtf((float)((ox - sx) * (ox - sx) + (oy - sy) * (oy - sy)));
    if (px < 1.5f)
        px = 1.5f;
    RendererAddWorldParticle((float)sx, (float)sy, px, (int32_t)bucket, r, g, b, a, 1);
}

void world_intimidate_iso(const struct Camera *cam)
{
    (void)cam;
    const TbClockMSec now = win_now();
    if (now > win_live_until)
        return;
    for (int i = 0; i < WIN_WAVES; i++)
    {
        struct WinWave *w = &win_wave[i];
        if (!w->used)
            continue;
        const TbClockMSec age = now - w->start;
        if (age > WIN_WAVE_MS + WIN_FADE_MS)
        {
            w->used = 0;
            continue;
        }
        const float r = win_radius(age);
        const float a = (age < WIN_WAVE_MS) ? 1.0f : 1.0f - (float)(age - WIN_WAVE_MS) / (float)WIN_FADE_MS;
        const int dots = 56;
        for (int k = 0; k < dots; k++)
        {
            const float ang = (float)k * 6.2831853f / (float)dots;
            const double cs = cos(ang), sn = sin(ang);
            win_dot(w->x + cs * r, w->y + sn * r, w->z + 24.0f, 70.0f, 1.0f, 0.12f, 0.06f, 0.9f * a);
            win_dot(w->x + cs * r * 0.86, w->y + sn * r * 0.86, w->z + 24.0f, 50.0f, 0.9f, 0.05f, 0.03f, 0.35f * a);
        }
    }
}

void world_intimidate_sprite_glow(const struct Thing *thing)
{
    const TbClockMSec now = win_now();
    if ((now > win_live_until) || !thing_is_creature(thing) || (thing->index <= 0) || (thing->index >= THINGS_COUNT))
        return;
    float a = 0.0f;
    struct WinGlow *g = &win_glow[thing->index];
    for (int i = 0; i < WIN_WAVES; i++)
    {
        const struct WinWave *w = &win_wave[i];
        if (!w->used || (w->caster == thing->index) || !players_are_enemies(w->owner, thing->owner))
            continue;
        const TbClockMSec age = now - w->start;
        const double dx = (double)thing->mappos.x.val - w->x, dy = (double)thing->mappos.y.val - w->y;
        const float d = (float)sqrt(dx * dx + dy * dy);
        if (d > (float)WIN_REACH + 64.0f)
            continue;
        const float r = win_radius(age);
        if (age < WIN_WAVE_MS)
        {
            const float e = 1.0f - fabsf(d - r) / 200.0f;
            if (e > a)
                a = e;
        }
        if ((r >= d) && ((g->born != thing->creation_turn) || (g->until < w->start + WIN_HOLD_MS)))
        {
            g->born = thing->creation_turn;
            g->until = w->start + WIN_HOLD_MS;
            g->caster = w->caster;
        }
    }
    if ((g->born == thing->creation_turn) && (now < g->until))
    {
        const struct Thing *by = thing_get(g->caster);
        if (thing_is_creature(by) && !creature_is_dying(by))
        {
            const float left = (float)(g->until - now);
            const float fade = (left < 500.0f) ? left / 500.0f : 1.0f;
            const float pulse = (0.32f + 0.14f * sinf((float)now * 0.008f)) * fade;
            if (pulse > a)
                a = pulse;
        } else
            g->until = 0;
    }
    if (a > 0.02f)
        RendererSetCurrentSpriteGlow(1.0f, 0.1f, 0.05f, (a > 1.0f) ? 1.0f : a);
}
