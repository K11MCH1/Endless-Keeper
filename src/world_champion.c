/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_champion.c
 *     Endless Keeper: the Keeper's Champion (2026-12-12).
 * @par Comment:
 *     The user: "One of Player's creatures can be made their Champion, at the Profile Panel". Its rules:
 *     - it wears a crown (the user's champion_crown.png) every player sees;
 *     - one key (K) puts its keeper inside it, wherever it is;
 *     - the keeper's levels are its levels on top of its trained levels, capped at the dungeon's age in days; they are
 *       never its exp_level, so they count neither as the keeper's best creature level (raids) nor for the circles -
 *       they are applied as the stats those levels would give (health, armour, damage);
 *     - it is never killed for good: a fallen Champion is pulled back to its lair at 1 health, out of action a whole
 *       (world) day, and wakes one level lower; while it is out its keeper's creatures deal half damage;
 *       at a World Boss fight a Monk's Resurrection wakes it at once, no level lost (world_champion_raised, 2026-12-15);
 *     - one change a week, real time (the world's machine's clock);
 *     - +5% damage, armour, health and walking speed;
 *     - reincarnated (Past Lives), it stays the Champion; given to the Temple, its title and page start again, the
 *       week's wait does not.
 *     The user's further rules (2026-12-12, after trying it):
 *     - held in an enemy's prison or torture chamber, or turned to another keeper, the Champion costs its keeper half
 *       damage on every creature until it is free again or the keeper names another (the week's wait still holds);
 *       naming another ends it, as it ends a fallen Champion's half too;
 *     - a Champion turned by torture stays a Champion - its new keeper's: the crown, the +5%, the aura (not the
 *       keeper's levels on top, the K key or the page, which are the named Champion's); a keeper may have several;
 *     - the aura: +2% damage (melee, ranged, spells), walking and attack speed, defence, armour, luck and dexterity
 *       for its keeper's creatures within 5 slabs, one +2% for each Champion near (every machine works it out).
 *     The world's machine keeps the Champions (saved: "CHM2"; "CHM1" still loads); every machine reads what it shows from the game state
 *     (game.world_ch_*: the crown, the page, the key). The Champion is known by its Misdeeds record (kept in its
 *     creature's control across saves), its thing found again from it.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "world_champion.h"

#include <string.h>
#include <stdio.h>
#include <time.h>

#include "bflib_basics.h"
#include "bflib_sprite.h"
#include "bflib_vidraw.h"
#include "game_legacy.h"
#include "player_data.h"
#include "player_utils.h"
#include "dungeon_data.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_creature.h"
#include "thing_stats.h"
#include "thing_navigate.h"
#include "bflib_planar.h"
#include "creature_control.h"
#include "creature_states.h"
#include "config_creature.h"
#include "config_magic.h"
#include "packets.h"
#include "net_state.h"
#include "local_camera.h"
#include "engine_render.h"
#include "kfx/renderer/RendererManager.h"
#include "custom_sprites.h"
#include "sprites.h"
#include "player_instances.h"
#include "creature_states_spdig.h"
#include "creature_states.h"
#include "power_hand.h"
#include "gui_msgs.h"
#include "map_columns.h"
#include "replay_rewind.h"
#include "world_consecrate.h"
#include "world_stream.h"
#include "world_daynight.h"
#include "world_progress.h"
#include "world_misdeeds.h"
#include "world_pngsprite.h"
#include "keeperfx.hpp"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WCH_SAVE_MAGIC 0x314D4843u   /* "CHM1" */
#define WCH_SAVE_MAGIC2 0x324D4843u  /* "CHM2": + lost, + the turned Champions */
#define WCH_BONUS_PCT 5
#define WCH_AURA_PCT 2
#define WCH_AURA_REACH (5 * 3 * COORD_PER_STL) /* 5 slabs */

struct WchSeat {
    uint16_t rec;          /* its Misdeeds record (0: no Champion) */
    int64_t changed;       /* the world machine's clock when the keeper last named one (0: never) */
    uint32_t since;        /* the turn it became the Champion */
    uint32_t out_until;    /* fallen: the turn it wakes (0: up) */
    uint32_t heroes, creatures, felled;
    uint8_t lost;          /* held or turned by an enemy: half damage until it is free or another is named */
};
kfx_rewindable static struct WchSeat wch[PLAYERS_MAX];
/** Champions turned from an enemy (by torture): their new keeper's (rec 0: an empty place). */
struct WchExtra {
    uint16_t rec;
    uint8_t owner;
};
kfx_rewindable static struct WchExtra wch_ex[WCH_EXTRA_MAX];
static ThingIndex wch_ex_thing[WCH_EXTRA_MAX];
static uint8_t wch_ex_missing[WCH_EXTRA_MAX];
/* the aura (every machine, each turn): how many Champions stand near each creature */
static uint32_t wch_aura_stamp = 1;
static uint32_t wch_aura_at[THINGS_COUNT];
static uint8_t wch_aura_n[THINGS_COUNT];
static ThingIndex wch_thing[PLAYERS_MAX];   /* (the world's machine: its thing, found again from its record) */
static uint8_t wch_missing[PLAYERS_MAX];    /* (turns of looking for it in vain, by 16) */
static struct TbSprite wch_crown;
static TbBool wch_crown_tried;

static TbBool wch_server(void)
{
    return world_endless_active() && !(netstate_is_client() && netstate_thin_mode()); /* mp: server */
}

static TbBool wch_seat_ok(PlayerNumber p)
{
    return (p >= 0) && (p < PLAYERS_MAX);
}

static int64_t wch_now(void)
{
    return (int64_t)time(NULL);
}

/** The keeper's levels on top (the keeper's level, capped at its dungeon's age in days). */
static int wch_bonus_of(PlayerNumber p)
{
    if (!wch_seat_ok(p))
        return 0;
    const int lv = world_player_level(p);
    const long days = world_seat_day(p);
    return (int)max(0L, min((long)lv, days));
}

/** Clears a seat's Champion (the week's wait stays). */
static void wch_clear(PlayerNumber p, const char *why)
{
    if (!wch_seat_ok(p) || (wch[p].rec == 0))
        return;
    SYNCLOG("Champion: player %d's Champion (record %d) is no more: %s", (int)p, (int)wch[p].rec, why);
    struct Thing *thing = thing_get(wch_thing[p]);
    const int64_t changed = wch[p].changed;
    const uint8_t lost = wch[p].lost;
    memset(&wch[p], 0, sizeof(wch[p]));
    wch[p].changed = changed;
    wch[p].lost = lost;
    wch_thing[p] = 0;
    wch_missing[p] = 0;
    game.world_ch_thing[p] = 0;
    if (thing_exists(thing) && (thing->class_id == TCls_Creature))
    {
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (!creature_control_invalid(cctrl))
        {
            const HitPoints was = cctrl->max_health;
            cctrl->max_health = calculate_correct_creature_max_health(thing);
            if ((was > 0) && (thing->health > cctrl->max_health))
                thing->health = cctrl->max_health;
        }
    }
}

/** A Champion's thing, found again from its record (the world's machine); *cache keeps its index. */
static struct Thing *wch_find_rec(uint16_t rec, ThingIndex *cache)
{
    if (rec == 0)
        return NULL;
    struct Thing *thing = thing_get(*cache);
    if (thing_exists(thing) && (thing->class_id == TCls_Creature))
    {
        const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (!creature_control_invalid(cctrl) && (cctrl->misdeed_id == rec))
            return thing;
    }
    *cache = 0;
    /* (every creature of the world: it may be another keeper's now) */
    const struct StructureList *clist = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = clist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *c = thing_get(i);
        if (thing_is_invalid(c))
            break;
        i = c->next_of_class;
        const struct CreatureControl *cc = creature_control_get_from_thing(c);
        if (!creature_control_invalid(cc) && (cc->misdeed_id == rec))
        {
            *cache = c->index;
            return c;
        }
    }
    return NULL;
}

static struct Thing *wch_find(PlayerNumber p)
{
    return wch_find_rec(wch[p].rec, &wch_thing[p]);
}

/** The turned Champions as every machine shows them. */
static void wch_ex_publish(void)
{
    for (int k = 0; k < WCH_EXTRA_MAX; k++)
    {
        const struct Thing *t = (wch_ex[k].rec != 0) ? thing_get(wch_ex_thing[k]) : NULL;
        const TbBool here = thing_exists(t) && (t->class_id == TCls_Creature) && (t->owner == wch_ex[k].owner);
        game.world_ch_extra_thing[k] = here ? t->index : 0;
        game.world_ch_extra_owner[k] = here ? wch_ex[k].owner : 0;
    }
}

/** A Champion turned to another keeper (by torture): it stays a Champion, that keeper's. */
static void wch_ex_add(uint16_t rec, PlayerNumber owner, const struct Thing *thing)
{
    int free_at = -1;
    for (int k = 0; k < WCH_EXTRA_MAX; k++)
    {
        if (wch_ex[k].rec == rec)
        {
            wch_ex[k].owner = (uint8_t)owner;
            wch_ex_thing[k] = thing->index;
            return;
        }
        if ((wch_ex[k].rec == 0) && (free_at < 0))
            free_at = k;
    }
    if (free_at < 0)
    {
        WARNLOG("Champion: no place left for a turned Champion (record %d)", (int)rec);
        return;
    }
    wch_ex[free_at].rec = rec;
    wch_ex[free_at].owner = (uint8_t)owner;
    wch_ex_thing[free_at] = thing->index;
    wch_ex_missing[free_at] = 0;
    SYNCLOG("Champion: record %d is player %d's Champion now (turned)", (int)rec, (int)owner);
}

static void wch_ex_drop(int k, const char *why)
{
    SYNCLOG("Champion: the turned Champion (record %d, player %d's) is no more: %s", (int)wch_ex[k].rec, (int)wch_ex[k].owner, why);
    struct Thing *thing = thing_get(wch_ex_thing[k]);
    wch_ex[k].rec = 0;
    wch_ex[k].owner = 0;
    wch_ex_thing[k] = 0;
    wch_ex_missing[k] = 0;
    game.world_ch_extra_thing[k] = 0;
    game.world_ch_extra_owner[k] = 0;
    if (thing_exists(thing) && (thing->class_id == TCls_Creature))
    {
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (!creature_control_invalid(cctrl))
        {
            cctrl->max_health = calculate_correct_creature_max_health(thing);
            if (thing->health > cctrl->max_health)
                thing->health = cctrl->max_health;
        }
    }
}

/** Is this creature a turned Champion (its index in the list; -1: not)? The world's machine's list. */
static int wch_ex_of(const struct Thing *thing)
{
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl) || (cctrl->misdeed_id == 0))
        return -1;
    for (int k = 0; k < WCH_EXTRA_MAX; k++)
        if ((wch_ex[k].rec != 0) && (wch_ex[k].rec == cctrl->misdeed_id))
            return k;
    return -1;
}

/** A Champion that gives its aura now: up, its keeper's, not held, not in a Hand. */
static TbBool wch_aura_giver(const struct Thing *t)
{
    return thing_exists(t) && (t->class_id == TCls_Creature) && !creature_is_being_unconscious(t) && !creature_is_kept_in_custody(t) &&
        !thing_is_picked_up(t);
}

static void wch_aura_from(const struct Thing *ch)
{
    const struct Dungeon *dungeon = get_players_num_dungeon(ch->owner);
    if (dungeon_invalid(dungeon))
        return;
    long guard = 0;
    for (long i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        const struct Thing *t = thing_get(i);
        if (!thing_exists(t))
            break;
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if (creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if ((t->index == ch->index) || (t->index >= THINGS_COUNT) || thing_is_picked_up(t))
            continue;
        if (get_chessboard_distance(&t->mappos, &ch->mappos) > WCH_AURA_REACH)
            continue;
        if (wch_aura_at[t->index] != wch_aura_stamp)
        {
            wch_aura_at[t->index] = wch_aura_stamp;
            wch_aura_n[t->index] = 0;
        }
        if (wch_aura_n[t->index] < 255)
            wch_aura_n[t->index]++;
    }
}

/** Every machine, each turn: which creatures stand in a Champion's aura (from the game state). */
static void wch_aura_turn(void)
{
    wch_aura_stamp++;
    if (wch_aura_stamp == 0)
    {
        memset(wch_aura_at, 0, sizeof(wch_aura_at));
        wch_aura_stamp = 1;
    }
    if (!world_endless_active())
        return;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if ((game.world_ch_thing[p] == 0) || (game.world_ch_out_until[p] != 0) || (game.world_ch_lost[p] != 0))
            continue;
        const struct Thing *ch = thing_get(game.world_ch_thing[p]);
        if (wch_aura_giver(ch) && (ch->owner == p))
            wch_aura_from(ch);
    }
    for (int k = 0; k < WCH_EXTRA_MAX; k++)
    {
        if (game.world_ch_extra_thing[k] == 0)
            continue;
        const struct Thing *ch = thing_get(game.world_ch_extra_thing[k]);
        if (wch_aura_giver(ch) && (ch->owner == game.world_ch_extra_owner[k]))
            wch_aura_from(ch);
    }
}

int world_champion_aura(const struct Thing *thing)
{
    if (!world_endless_active() || !thing_exists(thing) || (thing->index >= THINGS_COUNT) || (wch_aura_at[thing->index] != wch_aura_stamp))
        return 0;
    return wch_aura_n[thing->index];
}

/** The aura's percent for a creature: 100 + 2 for each Champion near. */
static long wch_aura_pct(const struct Thing *thing)
{
    return 100L + (long)WCH_AURA_PCT * (long)world_champion_aura(thing);
}

long world_champion_stat(const struct Thing *thing, long value, long cap)
{
    const long pct = wch_aura_pct(thing);
    if (pct == 100)
        return value;
    value = value * pct / 100;
    return (cap > 0) ? min(value, cap) : value;
}

void world_champion_reset_time(const struct Thing *thing, int32_t *ritime)
{
    const long pct = wch_aura_pct(thing);
    if ((pct == 100) || (*ritime <= 1))
        return;
    *ritime = (int32_t)max(1L, (long)*ritime * 100L / pct);
}

TbBool world_champion_debuff(PlayerNumber p)
{
    if (!world_endless_active() || !wch_seat_ok(p))
        return false;
    return (game.world_ch_out_until[p] != 0) || (game.world_ch_lost[p] != 0);
}

/** What every machine reads (the game state). */
static void wch_publish(PlayerNumber p, const struct Thing *thing)
{
    if ((thing == NULL) || (wch[p].rec == 0))
    {
        game.world_ch_thing[p] = 0;
        game.world_ch_model[p] = 0;
        game.world_ch_level[p] = 0;
        game.world_ch_bonus[p] = 0;
        game.world_ch_xp[p] = 0;
        game.world_ch_name[p][0] = 0;
        game.world_ch_out_until[p] = 0;
    } else
    {
        const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        game.world_ch_thing[p] = thing->index;
        game.world_ch_model[p] = (uint16_t)thing->model;
        game.world_ch_level[p] = (uint8_t)min((int)cctrl->exp_level + 1, 255);
        game.world_ch_bonus[p] = (uint8_t)min(wch_bonus_of(p), 255);
        {
            /* its bar to the next level (as the creature window's) */
            const long need = creature_thing_exp_to_next_level(thing);
            const long have = cctrl->exp_points;
            game.world_ch_xp[p] = (need > 0) ? (uint8_t)max(0L, min(255L, have * 255L / need)) : 255;
        }
        const char *given = world_misdeeds_shown_name(thing);
        snprintf(game.world_ch_name[p], sizeof(game.world_ch_name[p]), "%s", (given != NULL) ? given : "");
        game.world_ch_out_until[p] = wch[p].out_until;
    }
    game.world_ch_lost[p] = wch[p].lost;
    game.world_ch_since[p] = wch[p].since;
    game.world_ch_heroes[p] = wch[p].heroes;
    game.world_ch_creatures[p] = wch[p].creatures;
    game.world_ch_felled[p] = wch[p].felled;
    game.world_ch_changed[p] = wch[p].changed;
}

/** Its lair (or its keeper's Heart): where a fallen Champion is pulled back to. */
static TbBool wch_home(const struct Thing *thing, struct Coord3d *pos)
{
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    const struct Thing *lair = creature_control_invalid(cctrl) ? NULL : thing_get(cctrl->lairtng_idx);
    if (thing_exists(lair) && (cctrl->lairtng_idx > 0))
    {
        *pos = lair->mappos;
        return true;
    }
    const struct Thing *heart = get_player_soul_container(thing->owner);
    if (thing_exists(heart))
    {
        *pos = heart->mappos;
        pos->x.val += 2 * COORD_PER_STL;
        return true;
    }
    return false;
}

void world_champion_turn(void)
{
    wch_aura_turn();
    if (!wch_server())
        return;
    const GameTurn now = game.play_gameturn;
    /* the turned Champions: still there, still their keeper's */
    for (int k = 0; k < WCH_EXTRA_MAX; k++)
    {
        if ((wch_ex[k].rec == 0) || (((now + (GameTurn)k) & 7) != 0))
            continue;
        struct Thing *thing = wch_find_rec(wch_ex[k].rec, &wch_ex_thing[k]);
        if (thing == NULL)
        {
            if (world_misdeeds_record_frozen(wch_ex[k].rec))
            {
                wch_ex_missing[k] = 0; /* (frozen with its chunk: still a Champion, as below) */
                continue;
            }
            if (++wch_ex_missing[k] >= 40)
                wch_ex_drop(k, "not found for 40 checks");
            continue;
        }
        wch_ex_missing[k] = 0;
        if ((thing->owner != wch_ex[k].owner) && !creature_is_kept_in_custody(thing))
        {
            /* (turned again: it serves its new keeper as a Champion) */
            if (!wch_seat_ok(thing->owner) || (thing->owner == PLAYER_NEUTRAL) || (thing->owner == PLAYER_GOOD))
            {
                wch_ex_drop(k, "it left the keepers");
                continue;
            }
            SYNCLOG("Champion: the turned Champion (record %d) goes over again, from player %d to %d", (int)wch_ex[k].rec,
                (int)wch_ex[k].owner, (int)thing->owner);
            if (wch[thing->owner].rec == wch_ex[k].rec)
            {
                wch_ex_drop(k, "back with the keeper who named it");
                continue;
            }
            wch_ex[k].owner = (uint8_t)thing->owner;
            world_misdeeds_tell(thing->owner, "You turned an enemy's Champion: it wears your crown now.");
        }
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        const HitPoints want = calculate_correct_creature_max_health(thing);
        if ((want > 0) && (want != cctrl->max_health))
            cctrl->max_health = want;
    }
    wch_ex_publish();
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if (wch[p].rec == 0)
        {
            if ((game.world_ch_thing[p] != 0) || (game.world_ch_model[p] != 0) || (game.world_ch_lost[p] != wch[p].lost))
                wch_publish(p, NULL);
            game.world_ch_changed[p] = wch[p].changed;
            continue;
        }
        if (((now + (GameTurn)p) & 7) != 0)
            continue;
        struct Thing *thing = wch_find(p);
        if (thing == NULL)
        {
            if (world_misdeeds_record_frozen(wch[p].rec))
            {
                /* frozen with its chunk (its keeper logged off in a shared world, or it was left far off): still the
                   Champion, shown by its last name, kind and level, with no thing till it thaws, as the Keepsakes keep a
                   frozen set (audit 2026-12-16 RUL-1: it lost its title after 40 checks, and the week's wait stayed) */
                wch_missing[p] = 0;
                game.world_ch_thing[p] = 0; /* (its index may be another thing's now) */
                continue;
            }
            /* (not in the world now: out of the loaded ground for a while, or gone) */
            if (++wch_missing[p] >= 40)
                wch_clear(p, "not found for 40 checks");
            continue;
        }
        wch_missing[p] = 0;
        if ((thing->owner != p) && !creature_is_kept_in_custody(thing))
        {
            /* turned by its captors (the user, 2026-12-12: "Converting an enemies Champion should be possible"): it is
               its new keeper's Champion now; its old keeper strikes at half until it names another */
            const PlayerNumber q = thing->owner;
            const uint16_t rec = wch[p].rec;
            wch[p].lost = 1;
            wch_clear(p, "turned to another keeper");
            wch_publish(p, NULL);
            if (wch_seat_ok(q) && (q != PLAYER_NEUTRAL) && (q != PLAYER_GOOD))
            {
                wch_ex_add(rec, q, thing);
                world_misdeeds_tell(q, "You turned an enemy's Champion: it wears your crown now.");
            }
            world_misdeeds_tell(p, "Your Champion was turned by its captors and serves another keeper now. Your creatures "
                "strike at half strength until you name a new Champion.");
            continue;
        }
        if (creature_is_kept_in_custody_by_enemy(thing))
        {
            if (wch[p].lost == 0)
            {
                wch[p].lost = 1;
                SYNCLOG("Champion: player %d's Champion is held by an enemy", (int)p);
                world_misdeeds_tell(p, "Your Champion is held by the enemy! Your creatures strike at half strength until it is "
                    "free or you name a new Champion.");
            }
        } else if (wch[p].lost != 0)
        {
            wch[p].lost = 0;
            SYNCLOG("Champion: player %d's Champion is free again", (int)p);
            if (wch[p].out_until == 0)
                world_misdeeds_tell(p, "Your Champion is free again. Your creatures strike at full strength.");
        }
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (wch[p].out_until != 0)
        {
            if ((GameTurnDelta)(now - wch[p].out_until) >= 0)
            {
                /* it wakes, one level lower */
                wch[p].out_until = 0;
                if (thing->active_state == CrSt_CreatureUnconscious)
                    make_creature_conscious(thing);
                if (cctrl->exp_level > 0)
                    set_creature_level(thing, cctrl->exp_level - 1);
                cctrl->max_health = calculate_correct_creature_max_health(thing);
                SYNCLOG("Champion: player %d's Champion wakes at level %d", (int)p, (int)cctrl->exp_level + 1);
                if (wch[p].lost == 0)
                    world_misdeeds_tell(p, "Your Champion wakes, one level lower. Your creatures strike at full strength again.");
            } else if (!creature_is_being_unconscious(thing) && !thing_is_picked_up(thing) &&
                !creature_is_dragging_or_being_dragged(thing) && !creature_is_kept_in_custody(thing))
            {
                /* (out of action for its whole day: not while in a Hand, carried off or held in a prison) */
                make_creature_unconscious(thing);
                thing->health = max(thing->health, (HitPoints)1);
            }
        }
        wch_publish(p, thing);
        {
            /* (its health as the Champion's as its keeper's levels on top grow, and back after its fall) */
            const HitPoints want = calculate_correct_creature_max_health(thing);
            if ((want > 0) && (want != cctrl->max_health))
                cctrl->max_health = want;
        }
    }
}

void world_champion_packet_choose(PlayerNumber p, ThingIndex idx)
{
    if (!wch_server() || !wch_seat_ok(p))
        return;
    struct Thing *thing = thing_get(idx);
    if (!thing_exists(thing) || (thing->class_id != TCls_Creature) || (thing->owner != p) || thing_is_creature_digger(thing))
        return;
    struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl))
        return;
    if ((wch[p].rec != 0) && (wch[p].rec == cctrl->misdeed_id))
        return; /* (already it) */
    const long wait = world_champion_wait_seconds(p);
    if (wait > 0)
    {
        world_misdeeds_tell(p, "You may name a new Champion once a week.");
        return;
    }
    if (wch_ex_of(thing) >= 0)
    {
        world_misdeeds_tell(p, "That creature is a Champion already.");
        return;
    }
    const uint16_t rec = world_misdeeds_record_of(thing);
    if (rec == 0)
        return;
    /* (a fallen, held or turned Champion's half strength ends with the new one: the user, 2026-12-12) */
    if (wch[p].rec != 0)
        wch_clear(p, "its keeper named another");
    wch[p].lost = 0;
    wch[p].rec = rec;
    wch[p].changed = wch_now();
    wch[p].since = game.play_gameturn;
    wch[p].out_until = 0;
    wch[p].heroes = wch[p].creatures = wch[p].felled = 0;
    wch_thing[p] = thing->index;
    wch_missing[p] = 0;
    wch_publish(p, thing); /* (first: its health is worked out as the Champion's) */
    cctrl->max_health = calculate_correct_creature_max_health(thing);
    SYNCLOG("Champion: player %d names %s (index %d, record %d) its Champion", (int)p, thing_model_name(thing), (int)thing->index,
        (int)rec);
    world_misdeeds_tell(p, "Your Champion is named. It wears your crown.");
}

/** The keeper's named Champion (the page, the K key, the keeper's levels on top). */
static TbBool wch_named(const struct Thing *thing)
{
    if (!world_endless_active() || !thing_exists(thing) || (thing->class_id != TCls_Creature) || !wch_seat_ok(thing->owner))
        return false;
    return (thing->index != 0) && (game.world_ch_thing[thing->owner] == thing->index);
}

TbBool world_champion_is(const struct Thing *thing)
{
    if (wch_named(thing))
        return true;
    if (!world_endless_active() || !thing_exists(thing) || (thing->class_id != TCls_Creature) || (thing->index == 0))
        return false;
    for (int k = 0; k < WCH_EXTRA_MAX; k++)
        if ((game.world_ch_extra_thing[k] == thing->index) && (game.world_ch_extra_owner[k] == thing->owner))
            return true;
    return false;
}

int world_champion_bonus_levels(const struct Thing *thing)
{
    return wch_named(thing) ? (int)game.world_ch_bonus[thing->owner] : 0;
}

TbBool world_champion_felled(struct Thing *creatng, struct Thing *killertng)
{
    if (!wch_server() || !thing_exists(creatng) || (creatng->class_id != TCls_Creature))
        return false;
    const PlayerNumber p = creatng->owner;
    {
        /* (a turned Champion dies as any creature: it was only lent the crown) */
        const int k = wch_ex_of(creatng);
        if (k >= 0)
            wch_ex_drop(k, "killed");
    }
    if (!wch_seat_ok(p) || (wch[p].rec == 0))
        return false;
    struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    if (creature_control_invalid(cctrl) || (cctrl->misdeed_id != wch[p].rec))
        return false;
    (void)killertng;
    wch_thing[p] = creatng->index;
    if (wch[p].out_until != 0)
    {
        /* (struck down again while it lies fallen: it stays down, its day and its count as they were) */
        if (!creature_is_being_unconscious(creatng))
            make_creature_unconscious(creatng);
        creatng->health = 1;
        return true;
    }
    make_creature_unconscious(creatng);
    creatng->health = 1;
    const long day = max(world_day_turns(), 1L);
    cctrl->conscious_back_turns = (short)min(day, 32000L);
    struct Coord3d pos;
    const TbBool arena = world_apart_thing(creatng); /* (at a World Boss fight: it lies where it fell, and the fight's
                                                         end carries it to the Dungeon Heart, won or lost: 2026-12-13) */
    if (!arena && wch_home(creatng, &pos))
    {
        pos.z.val = get_floor_height_at(&pos);
        move_thing_in_map(creatng, &pos);
        reset_interpolation_of_thing(creatng);
    }
    wch[p].out_until = game.play_gameturn + (GameTurn)day;
    wch[p].felled++;
    wch_publish(p, creatng);
    SYNCLOG("Champion: player %d's Champion falls: back to its lair until turn %lu (felled %lu times)", (int)p,
        (unsigned long)wch[p].out_until, (unsigned long)wch[p].felled);
    if (arena)
        world_misdeeds_tell(p, "Your Champion has fallen! It is carried to your Dungeon Heart when the fight ends and lies "
            "there until tomorrow; your creatures strike at half strength until it wakes.");
    else
        world_misdeeds_tell(p, "Your Champion has fallen! It lies in its lair until tomorrow, and your creatures strike at "
            "half strength until it wakes.");
    return true;
}

void world_champion_raised(struct Thing *thing)
{
    if (!wch_server() || !thing_exists(thing) || (thing->class_id != TCls_Creature))
        return;
    const PlayerNumber p = thing->owner;
    if (!wch_seat_ok(p) || (wch[p].rec == 0) || (wch[p].out_until == 0))
        return;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl) || (cctrl->misdeed_id != wch[p].rec))
        return;
    wch[p].out_until = 0; /* (up at once: no day out, no level lost) */
    wch_thing[p] = thing->index;
    wch_publish(p, thing);
    SYNCLOG("Champion: player %d's Champion is raised by a Monk (felled %lu times)", (int)p, (unsigned long)wch[p].felled);
    if (wch[p].lost == 0)
        world_misdeeds_tell(p, "A Monk raised your Champion! Your creatures strike at full strength again.");
}

void world_champion_on_kill(struct Thing *victim, struct Thing *killer)
{
    if (!wch_server() || !thing_exists(victim) || !thing_exists(killer) || (killer->class_id != TCls_Creature))
        return;
    const PlayerNumber p = killer->owner;
    if (!wch_seat_ok(p) || (wch[p].rec == 0) || (victim->owner == p))
        return;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(killer);
    if (creature_control_invalid(cctrl) || (cctrl->misdeed_id != wch[p].rec))
        return;
    if (victim->owner == PLAYER_GOOD)
        wch[p].heroes++;
    else
        wch[p].creatures++;
}

void world_champion_sacrificed(struct Thing *thing)
{
    if (!wch_server() || !thing_exists(thing) || !wch_seat_ok(thing->owner))
        return;
    const PlayerNumber p = thing->owner;
    {
        const int k = wch_ex_of(thing);
        if (k >= 0)
        {
            wch_ex_drop(k, "given to the Temple");
            return;
        }
    }
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if ((wch[p].rec == 0) || creature_control_invalid(cctrl) || (cctrl->misdeed_id != wch[p].rec))
        return;
    wch_clear(p, "given to the Temple");
    world_misdeeds_tell(p, "Your Champion was given to the Temple. Its title and record start again.");
}

static int8_t wch_reborn_seat = -1;
static struct WchSeat wch_reborn_keep;
static int8_t wch_reborn_ex = -1;

TbBool world_champion_take(struct Thing *thing)
{
    wch_reborn_seat = -1;
    wch_reborn_ex = -1;
    if (!wch_server() || !thing_exists(thing) || !wch_seat_ok(thing->owner))
        return false;
    {
        const int k = wch_ex_of(thing);
        if (k >= 0)
        {
            wch_reborn_ex = (int8_t)k;
            return true;
        }
    }
    const PlayerNumber p = thing->owner;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if ((wch[p].rec == 0) || creature_control_invalid(cctrl) || (cctrl->misdeed_id != wch[p].rec))
        return false;
    wch_reborn_seat = (int8_t)p;
    wch_reborn_keep = wch[p];
    return true;
}

void world_champion_give_reborn(struct Thing *born)
{
    if (wch_reborn_ex >= 0)
    {
        const int k = wch_reborn_ex;
        wch_reborn_ex = -1;
        const uint16_t rec = thing_exists(born) ? world_misdeeds_record_of(born) : 0;
        if ((rec == 0) || (wch_ex[k].rec == 0))
        {
            if (wch_ex[k].rec != 0)
                wch_ex_drop(k, "its new body has no record");
            return;
        }
        wch_ex[k].rec = rec;
        wch_ex[k].owner = (uint8_t)born->owner;
        wch_ex_thing[k] = born->index;
        wch_ex_publish();
        struct CreatureControl *cctrl = creature_control_get_from_thing(born);
        cctrl->max_health = calculate_correct_creature_max_health(born);
        SYNCLOG("Champion: a turned Champion is reborn as %s (index %d): still a Champion", thing_model_name(born), (int)born->index);
        return;
    }
    if ((wch_reborn_seat < 0) || !thing_exists(born) || (born->owner != wch_reborn_seat))
    {
        wch_reborn_seat = -1;
        return;
    }
    const PlayerNumber p = wch_reborn_seat;
    wch_reborn_seat = -1;
    const uint16_t rec = world_misdeeds_record_of(born);
    if (rec == 0)
    {
        wch_clear(p, "its new body has no record");
        return;
    }
    wch[p] = wch_reborn_keep;
    wch[p].rec = rec;
    wch[p].out_until = 0;
    wch[p].lost = 0;
    wch_thing[p] = born->index;
    wch_missing[p] = 0;
    struct CreatureControl *cctrl = creature_control_get_from_thing(born);
    wch_publish(p, born); /* (first: its health is worked out as the Champion's) */
    cctrl->max_health = calculate_correct_creature_max_health(born);
    SYNCLOG("Champion: player %d's Champion is reborn as %s (index %d): still its Champion", (int)p, thing_model_name(born),
        (int)born->index);
}

/** A stat's growth for the keeper's levels on top: (100 + inc * (lvl + bonus)) / (100 + inc * lvl), in percent. */
static long wch_level_pct(long inc, int lvl, int bonus)
{
    if ((bonus <= 0) || (inc <= 0))
        return 100;
    const int top = min(lvl + bonus, CREATURE_MAX_LEVEL_LIMIT - 1);
    /* (on the level curve creatures grow by, thing_stats.c, since 2026-12-14) */
    return (long)((int64_t)100 * world_level_scale_permille(top, (int)inc) / max(1, world_level_scale_permille(lvl, (int)inc)));
}

HitPoints world_champion_adjust_damage(struct Thing *victim, struct Thing *attacker, HitPoints dmg)
{
    (void)victim;
    if (!world_endless_active() || (dmg <= 0) || !thing_exists(attacker) || (attacker->class_id != TCls_Creature) ||
        !wch_seat_ok(attacker->owner))
        return dmg;
    const PlayerNumber p = attacker->owner;
    int64_t out = dmg;
    if (world_champion_debuff(p))
        out = out * 50 / 100; /* (its Champion lies fallen, or is held or turned: half damage, every creature of its keeper) */
    if (world_champion_is(attacker))
        out = out * (100 + WCH_BONUS_PCT) / 100;
    if (wch_named(attacker))
    {
        const struct CreatureControl *cctrl = creature_control_get_from_thing(attacker);
        out = out * wch_level_pct(game.conf.crtr_conf.exp.strength_increase_on_exp, cctrl->exp_level,
            (int)game.world_ch_bonus[p]) / 100;
    }
    out = out * wch_aura_pct(attacker) / 100; /* (a Champion near: +2% each) */
    return (HitPoints)max((int64_t)1, min(out, (int64_t)INT32_MAX));
}

HitPoints world_champion_max_health(const struct Thing *thing, HitPoints max_health)
{
    if (!world_champion_is(thing) || (max_health <= 0))
        return max_health;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    int64_t out = (int64_t)max_health * (100 + WCH_BONUS_PCT) / 100;
    if (wch_named(thing))
        out = out * wch_level_pct(game.conf.crtr_conf.exp.health_increase_on_exp, cctrl->exp_level,
            (int)game.world_ch_bonus[thing->owner]) / 100;
    return (HitPoints)min(out, (int64_t)INT32_MAX);
}

long world_champion_armour_percent(const struct Thing *thing)
{
    long pct = wch_aura_pct(thing);
    if (!world_champion_is(thing))
        return pct;
    pct = pct * (100 + WCH_BONUS_PCT) / 100;
    if (!wch_named(thing))
        return pct;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    return pct * wch_level_pct(game.conf.crtr_conf.exp.armour_increase_on_exp, cctrl->exp_level,
        (int)game.world_ch_bonus[thing->owner]) / 100;
}

long world_champion_speed(const struct Thing *thing, long speed)
{
    speed = speed * wch_aura_pct(thing) / 100;
    if (!world_champion_is(thing))
        return speed;
    return speed * (100 + WCH_BONUS_PCT) / 100;
}

void world_champion_status_at(const struct Thing *thing, long scrpos_x, long scrpos_y, long units_per_px)
{
    if (!(thing->owner==PLAYER_GOOD && (thing->flags & TAF_ShCaptain)) && !world_champion_is(thing))
        return;
    if (!wch_crown_tried)
    {
        wch_crown_tried = true;
        if (!world_png_sprite("ui_icons/HUD/champion_crown.png", &wch_crown))
            WARNLOG("Champion: ui_icons/HUD/champion_crown.png not found in fxdata");
    }
    if (wch_crown.Data == NULL)
        return;
    const struct TbSprite *flower = get_button_sprite(GBS_creature_flower_level_01);
    const struct TbSprite *cloud = get_button_sprite(GBS_creature_states_cloud);
    const int base_size = creature_status_size * 256;
    /* (the crown as big as the flower is wide, whatever the picture's size) */
    const long fw = (base_size * flower->SWidth * units_per_px / 16) >> 13;
    const long fh = (base_size * flower->SHeight * units_per_px / 16) >> 13;
    const long ch = (base_size * cloud->SHeight * units_per_px / 16) >> 13;
    const long w = max(4L, fw * 3 / 2);
    const long h = max(2L, w * wch_crown.SHeight / max(1, (int)wch_crown.SWidth));
    long y = scrpos_y - fh - ch - h;
    if (world_consecrate_silenced(thing))
    {
        const struct TbSprite *mark = get_panel_sprite(924);
        if ((mark != NULL) && (mark->SWidth > 0))
            y -= (base_size * mark->SHeight * units_per_px / 16) >> 13;
    }
    const unsigned short flg = RendererGetDrawFlags();
    RendererSetDrawFlags(0);
    LbSpriteDrawScaled(scrpos_x - w / 2, y, &wch_crown, w, h);
    RendererSetDrawFlags(flg);
}

void world_champion_possess_key(void)
{
    const PlayerNumber me = my_player_number;
    if (!world_endless_active() || !wch_seat_ok(me))
        return;
    if ((game.world_ch_thing[me] == 0) && (game.world_ch_model[me] != 0))
    {
        SYNCLOG("Champion: K pressed while the Champion is frozen with its far ground");
        message_add(MsgType_Blank, 0, world_text("Your Champion is too far away: its ground isn't loaded now."));
        return;
    }
    if (game.world_ch_thing[me] == 0)
    {
        SYNCLOG("Champion: K pressed with no Champion");
        message_add(MsgType_Blank, 0, world_text("You have no Champion. Name one on the Champion page of your Keeper panel."));
        return;
    }
    if (game.world_ch_out_until[me] != 0)
    {
        SYNCLOG("Champion: K pressed while the Champion lies fallen");
        message_add(MsgType_Blank, 0, world_text("Your Champion lies fallen in its lair: it can't be possessed until it wakes."));
        return;
    }
    SYNCLOG("Champion: K - into the Champion (index %d)", (int)game.world_ch_thing[me]);
    set_players_packet_action(get_my_player(), PckA_UsePwrOnThing, PwrK_POSSESS, game.world_ch_thing[me], 0, 0);
    world_far_ask_index(me, game.world_ch_thing[me], 2); /* ("too far away" if it doesn't happen) */
}

/** The rule test only: the week's wait ends now (to name a new Champion at once). */
void world_champion_test_open_week(PlayerNumber p)
{
    if (wch_seat_ok(p))
    {
        wch[p].changed = 0;
        game.world_ch_changed[p] = 0;
    }
}

long world_champion_wait_seconds(PlayerNumber p)
{
    if (!wch_seat_ok(p) || (game.world_ch_changed[p] == 0))
        return 0;
    const int64_t left = game.world_ch_changed[p] + (int64_t)WCH_WEEK_SECONDS - wch_now();
    return (left > 0) ? (long)min(left, (int64_t)WCH_WEEK_SECONDS) : 0;
}

TbBool world_champion_named(PlayerNumber p)
{
    return world_endless_active() && wch_seat_ok(p) && ((game.world_ch_thing[p] != 0) || (game.world_ch_model[p] != 0));
}

void world_champion_seat_reset(PlayerNumber p)
{
    /* (audit 2026-12-16 RUL-3/MP-4: a freed seat's next player inherited the half strength, the week's wait and the
       page's counts; the user, 2026-12-16: Start again by the same player resets the week too) */
    if (!wch_server() || !wch_seat_ok(p))
        return;
    const TbBool had = (wch[p].rec != 0) || (wch[p].changed != 0) || (wch[p].lost != 0);
    wch_clear(p, "its seat starts again");
    memset(&wch[p], 0, sizeof(wch[p]));
    wch_thing[p] = 0;
    wch_missing[p] = 0;
    for (int k = 0; k < WCH_EXTRA_MAX; k++)
        if ((wch_ex[k].rec != 0) && (wch_ex[k].owner == (uint8_t)p))
            wch_ex_drop(k, "its keeper's seat starts again");
    wch_publish(p, NULL);
    wch_ex_publish();
    if (had)
        SYNCLOG("Champion: player %d's seat starts again: no Champion, no week's wait, no half strength", (int)p);
}

/******************************************************************************/
/* The save: "CHM1" */

void world_champion_reset(void)
{
    memset(wch, 0, sizeof(wch));
    memset(wch_thing, 0, sizeof(wch_thing));
    memset(wch_missing, 0, sizeof(wch_missing));
    memset(wch_ex, 0, sizeof(wch_ex));
    memset(wch_ex_thing, 0, sizeof(wch_ex_thing));
    memset(wch_ex_missing, 0, sizeof(wch_ex_missing));
    memset(game.world_ch_lost, 0, sizeof(game.world_ch_lost));
    memset(game.world_ch_extra_thing, 0, sizeof(game.world_ch_extra_thing));
    memset(game.world_ch_extra_owner, 0, sizeof(game.world_ch_extra_owner));
    wch_aura_stamp++;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        wch_publish(p, NULL);
    memset(game.world_ch_changed, 0, sizeof(game.world_ch_changed));
    memset(game.world_ch_since, 0, sizeof(game.world_ch_since));
    memset(game.world_ch_heroes, 0, sizeof(game.world_ch_heroes));
    memset(game.world_ch_creatures, 0, sizeof(game.world_ch_creatures));
    memset(game.world_ch_felled, 0, sizeof(game.world_ch_felled));
}

#define WCH_ONE (4 + 2 + 8 + 4 * 5)
#define WCH_ONE2 (WCH_ONE + 1)
#define WCH_EX_ONE 3

static uint32_t wch_ex_count(void)
{
    uint32_t m = 0;
    for (int k = 0; k < WCH_EXTRA_MAX; k++)
        if (wch_ex[k].rec != 0)
            m++;
    return m;
}

size_t world_champion_save_size(void)
{
    uint32_t n = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        if ((wch[p].rec != 0) || (wch[p].changed != 0) || (wch[p].lost != 0))
            n++;
    const uint32_t m = wch_ex_count();
    return ((n == 0) && (m == 0)) ? 0 : (12 + (size_t)n * WCH_ONE2 + (size_t)m * WCH_EX_ONE);
}

void world_champion_save(uint8_t *buf)
{
    const uint32_t magic = WCH_SAVE_MAGIC2;
    uint32_t n = 0;
    uint8_t *at = buf + 12;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if ((wch[p].rec == 0) && (wch[p].changed == 0) && (wch[p].lost == 0))
            continue;
        const uint32_t seat = (uint32_t)p;
        memcpy(at, &seat, 4); at += 4;
        memcpy(at, &wch[p].rec, 2); at += 2;
        memcpy(at, &wch[p].changed, 8); at += 8;
        memcpy(at, &wch[p].since, 4); at += 4;
        memcpy(at, &wch[p].out_until, 4); at += 4;
        memcpy(at, &wch[p].heroes, 4); at += 4;
        memcpy(at, &wch[p].creatures, 4); at += 4;
        memcpy(at, &wch[p].felled, 4); at += 4;
        *at++ = wch[p].lost;
        n++;
    }
    uint32_t m = 0;
    for (int k = 0; k < WCH_EXTRA_MAX; k++)
    {
        if (wch_ex[k].rec == 0)
            continue;
        memcpy(at, &wch_ex[k].rec, 2); at += 2;
        *at++ = wch_ex[k].owner;
        m++;
    }
    memcpy(buf, &magic, 4);
    memcpy(buf + 4, &n, 4);
    memcpy(buf + 8, &m, 4);
}

TbBool world_champion_load(const uint8_t *buf, size_t len)
{
    world_champion_reset();
    uint32_t magic = 0, n = 0;
    if (len < 8)
        return false;
    memcpy(&magic, buf, 4);
    memcpy(&n, buf + 4, 4);
    const TbBool two = (magic == WCH_SAVE_MAGIC2);
    uint32_t m = 0;
    if (two)
    {
        if (len < 12)
            return false;
        memcpy(&m, buf + 8, 4);
        if ((m > WCH_EXTRA_MAX) || (len < 12 + (size_t)n * WCH_ONE2 + (size_t)m * WCH_EX_ONE))
            return false;
    } else if ((magic != WCH_SAVE_MAGIC) || (len < 8 + (size_t)n * WCH_ONE))
        return false;
    const uint8_t *at = buf + (two ? 12 : 8);
    for (uint32_t k = 0; k < n; k++)
    {
        uint32_t seat = 0;
        struct WchSeat s;
        memset(&s, 0, sizeof(s));
        memcpy(&seat, at, 4); at += 4;
        memcpy(&s.rec, at, 2); at += 2;
        memcpy(&s.changed, at, 8); at += 8;
        memcpy(&s.since, at, 4); at += 4;
        memcpy(&s.out_until, at, 4); at += 4;
        memcpy(&s.heroes, at, 4); at += 4;
        memcpy(&s.creatures, at, 4); at += 4;
        memcpy(&s.felled, at, 4); at += 4;
        if (two)
            s.lost = *at++;
        if (seat < PLAYERS_MAX)
            wch[seat] = s;
    }
    for (uint32_t k = 0; k < m; k++)
    {
        memcpy(&wch_ex[k].rec, at, 2); at += 2;
        wch_ex[k].owner = *at++;
    }
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        game.world_ch_lost[p] = wch[p].lost;
    SYNCLOG("Champion: %lu keepers' Champions loaded, %lu turned ones", (unsigned long)n, (unsigned long)m);
    return true;
}

#ifdef __cplusplus
}
#endif
