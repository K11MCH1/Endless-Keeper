/******************************************************************************/
/** @file world_consecrate.c
 *     Endless Keeper: Consecrated Ground, the Monk and Ghost silence circle (2026-12-12).
 * @par Purpose:
 *     The circle is four slabs across. All World Bosses are immune,
 *     including alternate forms. Their escorts can still be silenced.
 *     A Monk casts when a susceptible opponent is inside the radius
 *     and its 30 second cooldown is over. Monks
 *       held back by a live circle wait in a queue (by side, first come first served): once the circle ends, the
 *       first of them still fighting casts before any other.
 *     - Silenced: a creature inside an enemy's circle can't cast a spell (any instance that casts or shoots, but its
 *       melee blows and a plain arrow); the Hand and the keeper's powers can't be used inside an enemy's circle:
 *       no spells, no drop, no pick-up, no slap.
 *     - The circles are kfx_rewindable (sent to joined games), so every machine draws the "silenced" mark and checks
 *       its own Hand; the world's server checks again.
 *     - The flames: room-edge flames (the side's colour, as room_util.c makes them) made by the world each turn at
 *       four points going round the edge clockwise; only on open floor (a wall stops them, not the silence).
 *     - Endless worlds only (world_mode_active); a classic level's Monks are untouched.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_consecrate.h"
#include "world_boss.h"
#include <math.h>
#include <string.h>
#include "bflib_planar.h"
#include "bflib_sprite.h"
#include "bflib_vidraw.h"
#include "config_creature.h"
#include "creature_control.h"
#include "creature_instances.h"
#include "creature_shadow.h"
#include "creature_states.h"
#include "custom_sprites.h"
#include "engine_render.h"
#include "sprites.h"
#include "game_legacy.h"
#include "map_data.h"
#include "net_state.h"
#include "player_data.h"
#include "player_utils.h"
#include "power_hand.h"
#include "replay_rewind.h"
#include "room_data.h"
#include "slab_data.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_effects.h"
#include "thing_physics.h"
#include "thing_shots.h"
#include "config_magic.h"
#include "world_stream.h"
#include "kfx/renderer/RendererManager.h"
#include "post_inc.h"

#define WCG_RADIUS        (2 * STL_PER_SLB * COORD_PER_STL)  /* two slabs from the Monk */
#define WCG_TURNS         (10 * 20)
#define WCG_COOLDOWN      (30 * 20)
#define WCG_CIRCLES       16
#define WCG_QUEUE         8
#define WCG_QUEUE_STALE   40      /* a queued Monk that has not asked again for 2 seconds leaves the queue */
#define WCG_FLAMES        4       /* flames made each turn per circle, evenly round its edge */
#define WCG_SILENCED_SPR  924     /* gui2 sprite 924: the user's "silenced" mark (new ui/extracted/gui2-64/0924.png) */

struct WcgCircle {
    int32_t x, y;
    uint32_t start, until;
    uint16_t caster;
    int8_t owner;
    uint8_t used;
};

struct WcgCaster {
    GameTurn born;     /* its creation turn (a reused thing slot starts afresh) */
    GameTurn ready;    /* its cooldown's end */
};

struct WcgQueue {
    uint16_t idx[WCG_QUEUE];
    GameTurn born[WCG_QUEUE];
    GameTurn seen[WCG_QUEUE];
    int n;
};

kfx_rewindable static struct WcgCircle wcg_circle[WCG_CIRCLES];
static struct WcgCaster wcg_caster[THINGS_COUNT];
static struct WcgQueue wcg_queue[PLAYERS_MAX];
static signed char wcg_kind_of[256];   /* by creature model: 0 not looked at, 1 a Monk, 2 other, 3 a Ghost */
static int wcg_casts = 0;
static int wcg_said = 0;
static GameTurn wcg_last_turn = 0;
static int wcg_last_caster = 0;
static TbBool wcg_test_anywhere = false;

void world_consecrate_reset(void)
{
    memset(wcg_kind_of, 0, sizeof(wcg_kind_of));
    memset(wcg_circle, 0, sizeof(wcg_circle));
    memset(wcg_caster, 0, sizeof(wcg_caster));
    memset(wcg_queue, 0, sizeof(wcg_queue));
    wcg_casts = 0;
    wcg_said = 0;
    wcg_last_turn = 0;
    wcg_last_caster = 0;
}

void world_consecrate_test_anywhere(TbBool on)
{
    wcg_test_anywhere = on;
}

int world_consecrate_casts(int *last_caster, GameTurn *last_turn)
{
    if (last_caster != NULL)
        *last_caster = wcg_last_caster;
    if (last_turn != NULL)
        *last_turn = wcg_last_turn;
    return wcg_casts;
}

static TbBool wcg_on(void)
{
    return world_uses_endless_rules() || wcg_test_anywhere;
}

static int wcg_kind(const struct Thing *thing)
{
    if (!thing_is_creature(thing))
        return false;
    const int m = thing->model & 0xFF;
    if (wcg_kind_of[m] == 0)
    {
        const char *name = creature_code_name(thing->model);
        wcg_kind_of[m] = name && !strcasecmp(name, "MONK") ? 1 :
            name && !strcasecmp(name, "GHOST") ? 3 : 2;
    }
    return wcg_kind_of[m];
}

TbBool world_consecrate_kind(const struct Thing *thing)
{
    return wcg_kind(thing) == 1;
}

/* Resurrection still uses the Monk-only predicate above. */
static TbBool wcg_can_consecrate(const struct Thing *t)
{
    const int kind = wcg_kind(t);
    return kind == 1 || (kind == 3 &&
        creature_control_get_from_thing(t)->exp_level >= 1);
}

static TbBool wcg_live(const struct WcgCircle *c)
{
    return (c->used != 0) && (game.play_gameturn >= c->start) && (game.play_gameturn < c->until);
}

/* On Windows a signed long overflows when squaring even a 61-slab
 * separation. Reject distant points before squaring, including on diagonals. */
static TbBool wcg_contains(const struct WcgCircle *c, MapCoord x, MapCoord y)
{
    const int64_t dx = (int64_t)x - c->x, dy = (int64_t)y - c->y;
    if (dx < -WCG_RADIUS || dx > WCG_RADIUS || dy < -WCG_RADIUS || dy > WCG_RADIUS)
        return false;
    return dx * dx + dy * dy <= WCG_RADIUS * WCG_RADIUS;
}

/** A live circle of an enemy of plyr covering the point (map coordinates). */
static TbBool wcg_enemy_covers(PlayerNumber plyr, long x, long y)
{
    if (!wcg_on())
        return false;
    for (int i = 0; i < WCG_CIRCLES; i++)
    {
        const struct WcgCircle *c = &wcg_circle[i];
        if (!wcg_live(c) || !players_are_enemies(c->owner, plyr))
            continue;
        if (wcg_contains(c, x, y))
            return true;
    }
    return false;
}

TbBool world_consecrate_silenced(const struct Thing *thing)
{
    /* Resolve the occupant separately from the ground. A portal hero
     * standing on the very same subtile as the boss is still silenced. */
    if (!thing_is_creature(thing) || world_boss_is_active(thing))
        return false;
    return wcg_enemy_covers(thing->owner, thing->mappos.x.val, thing->mappos.y.val);
}

TbBool world_consecrate_blocks_instance(const struct Thing *thing, CrInstance inst_id)
{
    if ((inst_id <= 0) || !world_consecrate_silenced(thing))
        return false;
    if (!instance_action_starts_cooldown(inst_id))
        return false;   /* (digging, eating, a job's instances) */
    const struct InstanceInfo *inst_inf = creature_instance_info_get(inst_id);
    if (creature_instances_func_list[inst_inf->func_idx] == shadow_vanish) return true;
    if ((inst_inf->instance_property_flags & (InstPF_MeleeAttack | InstPF_UsesSwipe)) != 0)
        return false;   /* (its blows) */
    const ThingModel shot = get_instance_shot_model(inst_id);
    if (shot == ShM_Arrow || (shot > 0 && get_shot_model_stats(shot)->update_logic == ShUL_ThrownRock))
        return false;   /* Physical projectiles still work in silence. */
    return true;
}

TbBool world_consecrate_blocks_keeper(PlayerNumber plyr_idx, MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    return wcg_enemy_covers(plyr_idx, subtile_coord_center(stl_x), subtile_coord_center(stl_y));
}

TbBool world_consecrate_blocks_thing(PlayerNumber plyr_idx, const struct Thing *thing)
{
    if (!thing_is_creature(thing) || world_boss_is_active(thing))
        return false;
    return wcg_enemy_covers(plyr_idx, thing->mappos.x.val, thing->mappos.y.val);
}

/******************************************************************************/
/* Casting (the world's machine) */

static TbBool wcg_runs_world(void)
{
    return wcg_on() && !netstate_is_client(); /* mp: server */
}

/** A live circle of this side (or an ally's) that the Monk stands in: it must step out to cast another. */
static TbBool wcg_friend_covers(const struct Thing *monk)
{
    for (int i = 0; i < WCG_CIRCLES; i++)
    {
        const struct WcgCircle *c = &wcg_circle[i];
        if (!wcg_live(c))
            continue;
        if ((c->owner != monk->owner) && !players_are_mutual_allies(c->owner, monk->owner))
            continue;
        if (wcg_contains(c, monk->mappos.x.val, monk->mappos.y.val))
            return true;
    }
    return false;
}

static int wcg_queue_find(const struct WcgQueue *q, const struct Thing *monk)
{
    for (int i = 0; i < q->n; i++)
        if ((q->idx[i] == monk->index) && (q->born[i] == monk->creation_turn))
            return i;
    return -1;
}

static void wcg_queue_drop(struct WcgQueue *q, int at)
{
    for (int i = at; i + 1 < q->n; i++)
    {
        q->idx[i] = q->idx[i + 1];
        q->born[i] = q->born[i + 1];
        q->seen[i] = q->seen[i + 1];
    }
    q->n--;
}

/** Stale or gone Monks leave the queue. */
static void wcg_queue_tidy(struct WcgQueue *q)
{
    for (int i = q->n - 1; i >= 0; i--)
    {
        const struct Thing *t = thing_get(q->idx[i]);
        if (!thing_is_creature(t) || (t->creation_turn != q->born[i]) || creature_is_dying(t) ||
            (q->seen[i] + WCG_QUEUE_STALE < game.play_gameturn))
            wcg_queue_drop(q, i);
    }
}

/** Whether the Monk may cast now, joining its side's queue if a live circle holds it back. */
static TbBool wcg_may_cast(struct Thing *monk)
{
    if ((monk->alloc_flags & TAlF_IsControlled) != 0)
        return false;
    if (monk->owner >= PLAYERS_MAX)
        return false;
    struct WcgCaster *c = &wcg_caster[monk->index];
    if (c->born != monk->creation_turn)
    {
        c->born = monk->creation_turn;
        c->ready = 0;
    }
    if (game.play_gameturn < c->ready)
        return false;
    struct WcgQueue *q = &wcg_queue[monk->owner];
    wcg_queue_tidy(q);
    int at = wcg_queue_find(q, monk);
    if (wcg_friend_covers(monk))
    {
        if (at < 0)
        {
            if (q->n < WCG_QUEUE)
            {
                q->idx[q->n] = monk->index;
                q->born[q->n] = monk->creation_turn;
                q->seen[q->n] = game.play_gameturn;
                q->n++;
            }
        }
        else
            q->seen[at] = game.play_gameturn;
        return false;
    }
    if (at > 0)
    {
        q->seen[at] = game.play_gameturn;
        return false;   /* (a Monk ahead of it in the queue casts first) */
    }
    if ((at < 0) && (q->n > 0))
        return false;   /* (the queue's Monks first) */
    if (at == 0)
        wcg_queue_drop(q, 0);
    return true;
}

static void wcg_cast(struct Thing *monk, long dist)
{
    int slot = -1;
    for (int i = 0; i < WCG_CIRCLES; i++)
    {
        if (!wcg_live(&wcg_circle[i]))
        {
            slot = i;
            break;
        }
    }
    if (slot < 0)
    {
        slot = 0;   /* (all 16 live: the oldest makes room) */
        for (int i = 1; i < WCG_CIRCLES; i++)
            if (wcg_circle[i].start < wcg_circle[slot].start)
                slot = i;
    }
    struct WcgCircle *cc = &wcg_circle[slot];
    cc->x = monk->mappos.x.val;
    cc->y = monk->mappos.y.val;
    cc->start = game.play_gameturn;
    cc->until = game.play_gameturn + WCG_TURNS;
    cc->caster = monk->index;
    cc->owner = (int8_t)monk->owner;
    cc->used = 1;
    wcg_caster[monk->index].ready = game.play_gameturn + WCG_COOLDOWN;
    wcg_casts++;
    wcg_last_turn = game.play_gameturn;
    wcg_last_caster = monk->index;
    if (wcg_said < 200)
    {
        wcg_said++;
        SYNCLOG("Consecrated Ground: %s %d of player %d silences a four-slab-wide circle for %d turns (its enemy %ld subtiles away)",
            creature_code_name(monk->model), (int)monk->index, (int)monk->owner, WCG_TURNS, dist / COORD_PER_STL);
    }
}

void world_consecrate_combat_turn(struct Thing *fighter, struct Thing *enemy)
{
    if (!wcg_runs_world() || !thing_is_creature(fighter) || !thing_is_creature(enemy))
        return;
    /* Don't spend the Monk's cooldown on an immune target. */
    if (!wcg_can_consecrate(fighter) || world_boss_is_active(enemy) ||
        !players_are_enemies(fighter->owner, enemy->owner))
        return;
    const long dist = get_2d_distance(&fighter->mappos, &enemy->mappos);
    if (dist > WCG_RADIUS)
        return;
    if (wcg_may_cast(fighter))
        wcg_cast(fighter, dist);
}

/** The flames: four points round each live circle's edge, going clockwise, each turn a room-edge flame of the side's
 *  colour where the floor is open. */
void world_consecrate_turn(void)
{
    if (!wcg_runs_world())
        return;
    for (int i = 0; i < WCG_CIRCLES; i++)
    {
        struct WcgCircle *c = &wcg_circle[i];
        if (!c->used)
            continue;
        if (game.play_gameturn >= c->until)
        {
            c->used = 0;
            continue;
        }
        if (game.play_gameturn < c->start)
            continue;
        const long age = (long)(game.play_gameturn - c->start);
        const double circ = 2.0 * M_PI * (double)WCG_RADIUS;
        const double step = (double)COORD_PER_STL * 0.9 / (double)WCG_RADIUS;   /* about a subtile of edge a turn */
        const double base = (double)age * step;
        const unsigned short eemodel = room_effect_elements[get_player_color_idx(c->owner)];
        if (eemodel == 0)
            continue;
        (void)circ;
        for (int k = 0; k < WCG_FLAMES; k++)
        {
            /* (map y runs down the screen: a growing angle goes clockwise as seen) */
            const double a = base + (double)k * 2.0 * M_PI / (double)WCG_FLAMES;
            const long fx = c->x + (long)(cos(a) * (double)WCG_RADIUS);
            const long fy = c->y + (long)(sin(a) * (double)WCG_RADIUS);
            if ((fx < 0) || (fy < 0))
                continue;
            const MapSubtlCoord sx = coord_subtile(fx), sy = coord_subtile(fy);
            if ((sx < 0) || (sy < 0) || (sx >= game.map_subtiles_x) || (sy >= game.map_subtiles_y))
                continue;
            const struct Map *mapblk = get_map_block_at(sx, sy);
            if (map_block_invalid(mapblk) || ((mapblk->flags & (SlbAtFlg_Blocking | SlbAtFlg_IsDoor)) != 0))
                continue;   /* (floor only: a wall stops the flames, not the silence) */
            struct Coord3d pos;
            pos.x.val = fx;
            pos.y.val = fy;
            pos.z.val = 0;
            struct Thing *eething = create_effect_element(&pos, eemodel, c->owner);
            if (!thing_is_invalid(eething))
            {
                eething->mappos.z.val = get_thing_height_at(eething, &eething->mappos) + 10;
            }
        }
    }
}

/******************************************************************************/
/* The "silenced" mark over a creature (every machine) */

void world_consecrate_status_at(const struct Thing *thing, long scrpos_x, long scrpos_y, long units_per_px)
{
    if (!world_consecrate_silenced(thing))
        return;
    const struct TbSprite *spr = get_panel_sprite(WCG_SILENCED_SPR);
    if ((spr == NULL) || (spr->SWidth == 0))
        return;
    const struct TbSprite *flower = get_button_sprite(GBS_creature_flower_level_01);
    const struct TbSprite *cloud = get_button_sprite(GBS_creature_states_cloud);
    const int base_size = creature_status_size * 256;
    const long w = (base_size * spr->SWidth * units_per_px / 16) >> 13;
    const long h = (base_size * spr->SHeight * units_per_px / 16) >> 13;
    const long fh = (base_size * flower->SHeight * units_per_px / 16) >> 13;
    const long ch = (base_size * cloud->SHeight * units_per_px / 16) >> 13;
    if ((w <= 0) || (h <= 0))
        return;
    /* (over the flower and the thought cloud, which come and go: it stays put above them) */
    const unsigned short flg = RendererGetDrawFlags();
    RendererSetDrawFlags(0);
    LbSpriteDrawScaled(scrpos_x - w / 2, scrpos_y - fh - ch - h, spr, w, h);
    RendererSetDrawFlags(flg);
}

/******************************************************************************/
