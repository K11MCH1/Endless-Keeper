/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_trade.c
 *     Endless Keeper: Player-to-player Trading System.
 *     - Social right-click "Trade" sends a trade invite to any online human player (Friend or Enemy).
 *     - Receiver gets a flashing Handshake falling icon in the event column next to the dungeon panel.
 *     - Clicking the Handshake icon opens "[player name] wants to trade." with Accept / Refuse.
 *     - Accepting opens the Trade Panel for both players:
 *       - Left side: tabs CREATURES / GEMS / PRISONERS showing the local player's available items
 *         (Creatures/Prisoners: head icon, name, level; Gems: gem icon + title).
 *       - Middle: 20 slots (4x5) for the local player's offered items + editable Gold box below.
 *       - Right: 20 slots (4x5) for the partner's offered items + read-only Gold display below.
 *       - Drag-and-drop items from the left list into own slots (right-click or drag out to remove).
 *       - Hover any offered item in slots for full Creature/Prisoner or Gem tooltip.
 *       - Both players click Accept (highlights when one clicks); once both accept, server validates
 *         amenities (Dungeon Heart, Prison, Inventory space, Gold) and atomically transfers items,
 *         clearing slots and gold boxes. Errors are shown to both players.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "world_trade.h"
#include "chat_box.h"
#include "world_trade_icons.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_keybrd.h"
#include "bflib_mouse.h"
#include "bflib_planar.h"
#include "bflib_sound.h"
#include "bflib_sprite.h"
#include "bflib_video.h"
#include "bflib_vidraw.h"
#include "config_creature.h"
#include "config_effects.h"
#include "config_strings.h"
#include "config_keeperfx.h"
#include "creature_control.h"
#include "creature_cube.h"
#include "world_game_rules.h"
#include "world_torture.h"
#include "world_progress.h"
#include "creature_graphics.h"
#include "creature_states.h"
#include "creature_states_prisn.h"
#include "custom_sprites.h"
#include "dungeon_data.h"
#include "front_simple.h"
#include "frontend.h"
#include "game_legacy.h"
#include "gui_frontmenu.h"
#include "gui_msgs.h"
#include "gui_soundmsgs.h"
#include "keeperfx.hpp"
#include "kjm_input.h"
#include "local_camera.h"
#include "gui_parchment.h"
#include "map_events.h"
#include "net_state.h"
#include "packets.h"
#include "player_data.h"
#include "player_utils.h"
#include "room_data.h"
#include "room_list.h"
#include "room_util.h"
#include "slab_data.h"
#include "sounds.h"
#include "sprites.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_effects.h"
#include "thing_list.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "thing_stats.h"
#include "ui_molten.h"
#include "ui_paint.h"
#include "ui_safe_area.h"
#include "world_keeper_panel.h"
#include "world_keepsake.h"
#include "world_side_panel.h"
#include "world_social.h"
#include "world_social_screen.h"
#include "world_seek.h"
#include "world_stream.h"
#include "world_hellhound.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

/******************************************************************************/
/* Constants & Helpers */

#define WT (game.world_trade)
#define WT_EVENT_BASE 0x54520000L /* 'TR' << 16 | inviter */
#define WT_EVENT_MASK 0xFFFF0000L

static int wt_icon = 0;

static void wt_send_pkt(int sub, uint32_t low24, uint32_t par2)
{
    const unsigned long par1 = ((unsigned long)WTrA_Packet << 28) | (((unsigned long)sub & 0xFUL) << 24) |
        (low24 & 0x00FFFFFFUL);
    set_players_packet_action(get_my_player(), PckA_WorldKeeperPanel, par1, (unsigned long)par2, 0, 0);
}

static const char *wt_player_name(PlayerNumber p)
{
    if ((p >= 0) && (p < PLAYERS_MAX))
    {
        const struct PlayerInfo *pl = get_player(p);
        if ((pl != NULL) && (pl->player_name[0] != '\0'))
            return pl->player_name;
    }
    return world_text("Keeper");
}

static TbBool wt_player_online(PlayerNumber p)
{
    if ((p < 0) || (p >= PLAYERS_MAX))
        return false;
    const struct PlayerInfo *pl = get_player(p);
    if (!player_exists(pl) || !world_player_is_human(p))
        return false;
    return (world_social_state()->seats[p].online != 0) || !netstate_thin_mode();
}

static struct WorldTradeSession *wt_find_session(PlayerNumber p, int *my_side_out)
{
    if ((p < 0) || (p >= PLAYERS_MAX))
        return NULL;
    for (int i = 0; i < WORLD_TRADE_SESSIONS; i++)
    {
        struct WorldTradeSession *s = &WT.sessions[i];
        if (!s->active)
            continue;
        if (s->side[0].plyr == p)
        {
            if (my_side_out != NULL) *my_side_out = 0;
            return s;
        }
        if (s->side[1].plyr == p)
        {
            if (my_side_out != NULL) *my_side_out = 1;
            return s;
        }
    }
    return NULL;
}

static void wt_delete_invite_event(PlayerNumber receiver, PlayerNumber inviter)
{
    const int32_t target = (int32_t)(WT_EVENT_BASE | ((uint32_t)inviter & 0xFF));
    for (EventIndex i = 1; i < EVENTS_COUNT; i++)
    {
        struct Event *ev = &game.event[i];
        if ((ev->kind == EvKind_Information) && (ev->owner == receiver) && (ev->target == target))
        {
            event_delete_event(receiver, i);
            break;
        }
    }
}

static void wt_create_invite_event(PlayerNumber receiver, PlayerNumber inviter)
{
    wt_delete_invite_event(receiver, inviter);
    const int32_t target = (int32_t)(WT_EVENT_BASE | ((uint32_t)inviter & 0xFF));
    struct Event *ev = event_create_event(0, 0, EvKind_Information, receiver, target);
    if (!event_is_invalid(ev) && (wt_icon > 0))
        ev->icon_idx = (short)wt_icon;
}

static void wt_slot_from_gem(struct WorldTradeSlot *dst, uint16_t inv_slot, const struct WorldKeepsakeGem *g)
{
    memset(dst, 0, sizeof(*dst));
    dst->kind = WTrK_Gem;
    dst->ref_id = inv_slot;
    dst->gem_grade = g->grade;
    dst->gem_id = g->id;
    dst->gem_flags = g->flags;
    dst->gem_stat[0] = g->stat[0];
    dst->gem_stat[1] = g->stat[1];
    dst->gem_val[0] = g->val[0];
    dst->gem_val[1] = g->val[1];
    dst->gem_pct = g->pct;
    dst->gem_passive = g->passive;
    dst->gem_pval = g->pval;
    dst->gem_spell = g->spell;
    dst->gem_stat[2] = g->stat[2];
    dst->gem_val[2] = g->val[2];
    dst->gem_passive2 = g->passive2;
    dst->gem_pval2 = g->pval2;
    dst->gem_curse = g->curse;
    dst->gem_boss = g->boss;
    dst->gem_found_day = g->found_day;
}

static void wt_gem_from_slot(struct WorldKeepsakeGem *dst, const struct WorldTradeSlot *src)
{
    memset(dst, 0, sizeof(*dst));
    dst->id = src->gem_id;
    dst->grade = src->gem_grade;
    dst->flags = src->gem_flags;
    dst->stat[0] = src->gem_stat[0];
    dst->stat[1] = src->gem_stat[1];
    dst->val[0] = src->gem_val[0];
    dst->val[1] = src->gem_val[1];
    dst->pct = src->gem_pct;
    dst->passive = src->gem_passive;
    dst->pval = src->gem_pval;
    dst->spell = src->gem_spell;
    dst->stat[2] = src->gem_stat[2];
    dst->val[2] = src->gem_val[2];
    dst->passive2 = src->gem_passive2;
    dst->pval2 = src->gem_pval2;
    dst->curse = src->gem_curse;
    dst->boss = src->gem_boss;
    dst->found_day = src->gem_found_day;
}

static TbBool wt_creature_valid_for_trade(PlayerNumber p, const struct Thing *t)
{
    if (!thing_exists(t) || (t->class_id != TCls_Creature) || (t->owner != p))
        return false;
    if (world_seek_model(t->model)) return false;
    if (is_gelatinous_cube(t) || creature_is_dying(t) || thing_is_creature_digger(t) || creature_is_kept_in_custody(t) ||
        creature_is_being_unconscious(t) || thing_is_picked_up(t))
        return false;
    if ((get_creature_model_flags(t) & CMF_IsSpectator) != 0)
        return false;
    return true;
}

static TbBool wt_prisoner_valid_for_trade(PlayerNumber p, const struct Thing *t)
{
    if (!thing_exists(t) || (t->class_id != TCls_Creature) || (t->owner == p))
        return false;
    if (is_gelatinous_cube(t) || is_earth_elemental(t) || creature_is_dying(t) || !creature_is_kept_in_prison(t) || thing_is_picked_up(t))
        return false;
    const struct Room *room = get_room_thing_is_on(t);
    return !room_is_invalid(room) && (room->owner == p) && room_role_matches(room->kind, RoRoF_Prison);
}

struct WtPrisonMove {
    struct Thing *thing;
    struct Room *room;
    struct Coord3d before, after;
    int capacity;
};

/* Reserve the entire batch before changing either dungeon. */
static TbBool wt_reserve_prison(PlayerNumber p, struct Thing *t, struct WtPrisonMove *moves, int count)
{
    const struct Dungeon *d = get_players_num_dungeon(p);
    if (dungeon_invalid(d)) return false;
    const int need = get_required_room_capacity_for_job(Job_CAPTIVITY, t->model);
    for (RoomKind kind = 1; kind < game.conf.slab_conf.room_types_count; ++kind)
    {
        if (!room_role_matches(kind, RoRoF_Prison)) continue;
        int guard = 0;
        for (RoomIndex id = d->room_list_start[kind]; id && ++guard <= ROOMS_COUNT; )
        {
            struct Room *room = room_get(id);
            if (room_is_invalid(room) || room->owner != p) break;
            id = room->next_of_owner;
            int used = room->used_capacity;
            for (int j = 0; j < count; ++j)
                if (moves[j].room == room) used += moves[j].capacity;
            if (used + need > room->total_capacity ||
                !room_initially_valid_as_type_for_thing(room, RoRoF_Prison, t)) continue;
            struct Coord3d pos;
            if (!find_random_valid_position_for_thing_in_room(t, room, &pos) || get_room_at_pos(&pos) != room)
                continue;
            moves[count] = (struct WtPrisonMove){t, room, t->mappos, pos, need};
            return true;
        }
    }
    return false;
}

static TbBool wt_move_prisoner(struct Thing *t, struct Coord3d *pos)
{
    cleanup_current_thing_state(t);
    move_thing_in_map(t, pos);
    reset_interpolation_of_thing(t);
    return creature_arrived_at_prison(t) != 0;
}

static void wt_changed(struct WorldTradeSession *s)
{
    s->side[0].accepted = s->side[1].accepted = 0;
    s->error = 0;
    if (++WT.next_revision == 0) ++WT.next_revision;
    s->revision = WT.next_revision;
    s->seq++;
}

static void wt_clear_session_offers(struct WorldTradeSession *s)
{
    for (int k = 0; k < 2; k++)
    {
        s->side[k].accepted = 0;
        s->side[k].gold = 0;
        memset(s->side[k].slots, 0, sizeof(s->side[k].slots));
    }
    wt_changed(s);
}

enum WtError {
    WtE_None, WtE_Unavailable, WtE_Funds, WtE_Creature, WtE_Prisoner, WtE_Gem, WtE_Heart,
    WtE_Prison, WtE_Treasury, WtE_Inventory, WtE_GoldCap, WtE_Army, WtE_Review
};

static const char *wt_error_text(int error)
{
    switch (error)
    {
    case WtE_Unavailable: return world_text("%s cannot trade right now.");
    case WtE_Funds: return world_text("%s does not have enough gold.");
    case WtE_Creature: return world_text("An offered creature is no longer available.");
    case WtE_Prisoner: return world_text("An offered prisoner is no longer available.");
    case WtE_Gem: return world_text("An offered gem is no longer in inventory.");
    case WtE_Heart: return world_text("%s has no Dungeon Heart to receive creatures.");
    case WtE_Prison: return world_text("%s needs more Prison space.");
    case WtE_Treasury: return world_text("%s has no Treasury to receive gold.");
    case WtE_Inventory: return world_text("%s does not have enough Inventory space for gems.");
    case WtE_GoldCap: return world_text("%s cannot hold that much gold.");
    case WtE_Army: return world_text("%s has no room for more creatures.");
    case WtE_Review: return world_text("Trade terms changed. Check both offers.");
    default: return "";
    }
}

static void wt_set_error(struct WorldTradeSession *s, int error, PlayerNumber p)
{
    wt_changed(s);
    s->error = error;
    s->error_player = p;
    s->err_turn = game.play_gameturn;
}

/* A slot can even be reused by the same creature model on the same turn. */
void world_trade_forget_creature(ThingIndex idx)
{
    if (!world_endless_active() || netstate_is_client()) /* mp: server */
        return;
    for (int i = 0; i < WORLD_TRADE_SESSIONS; ++i)
    {
        struct WorldTradeSession *s = &WT.sessions[i];
        if (!s->active) continue;
        for (int k = 0; k < 2; ++k)
            for (int j = 0; j < WORLD_TRADE_SLOTS; ++j)
            {
                struct WorldTradeSlot *sl = &s->side[k].slots[j];
                if (sl->ref_id != idx || (sl->kind != WTrK_Creature && sl->kind != WTrK_Prisoner)) continue;
                wt_set_error(s, sl->kind == WTrK_Creature ? WtE_Creature : WtE_Prisoner, PLAYER_NONE);
                memset(sl, 0, sizeof(*sl));
            }
    }
}

static TbBool wt_same_creature(const struct WorldTradeSlot *sl, const struct Thing *t)
{
    if (!thing_exists(t) || t->creation_turn != sl->creation_turn || t->model != sl->cr_model)
        return false;
    const struct CreatureControl *cc = creature_control_get_from_thing(t);
    return !creature_control_invalid(cc) && sl->cr_level == cc->exp_level + 1;
}

static void wt_snapshot_condition(struct WorldTradeSlot *sl, const struct Thing *t, const struct CreatureControl *cc)
{
    sl->cr_health = t->health;
    sl->cr_max_hp = cc->max_health;
    if (sl->kind == WTrK_Creature)
    {
        sl->paydays_owed = cc->paydays_owed;
        sl->paydays_advanced = cc->paydays_advanced;
    }
}

/* Refresh both sides together before either acceptance and during the trade.
 * Better health alone can update the tooltip without revoking consent. */
static TbBool wt_refresh_conditions(struct WorldTradeSession *s)
{
    TbBool review = false, healed = false;
    for (int k = 0; k < 2; k++)
    {
        const struct WorldTradeSide *side = &s->side[k];
        for (int i = 0; i < WORLD_TRADE_SLOTS; i++)
        {
            struct WorldTradeSlot *sl = &s->side[k].slots[i];
            if (sl->kind != WTrK_Creature && sl->kind != WTrK_Prisoner) continue;
            const struct Thing *t = thing_get(sl->ref_id);
            const TbBool captive = sl->kind == WTrK_Prisoner;
            if (!(captive ? wt_prisoner_valid_for_trade(side->plyr,t) : wt_creature_valid_for_trade(side->plyr,t)) ||
                !wt_same_creature(sl,t))
                continue; /* Final validation rejects these without exposing another creature's stats. */
            const struct CreatureControl *cc = creature_control_get_from_thing(t);
            if (t->health < sl->cr_health || cc->max_health != sl->cr_max_hp ||
                (!captive && (cc->paydays_owed != sl->paydays_owed || cc->paydays_advanced != sl->paydays_advanced)))
                review = true;
            else if (t->health > sl->cr_health)
                healed = true;
            else
                continue;
            wt_snapshot_condition(sl,t,cc);
        }
    }
    if (review) wt_set_error(s,WtE_Review,PLAYER_NONE);
    else if (healed) ++s->seq;
    return !review;
}

static void wt_execute_trade(struct WorldTradeSession *s)
{
    const PlayerNumber p0 = s->side[0].plyr;
    const PlayerNumber p1 = s->side[1].plyr;
    if ((p0 < 0) || (p0 >= PLAYERS_MAX) || (p1 < 0) || (p1 >= PLAYERS_MAX))
        return;

    struct WtPrisonMove moves[2 * WORLD_TRADE_SLOTS];
    int count = 0;
    /* 1. Validate both sides' items, gold, and receivers' amenities */
    int n_cr[2] = {0, 0}, n_gm[2] = {0, 0}, n_pr[2] = {0, 0};
    for (int k = 0; k < 2; k++)
    {
        const PlayerNumber from = s->side[k].plyr;
        const PlayerNumber to = s->side[1 - k].plyr;
        const struct Dungeon *d_from = get_players_num_dungeon(from);
        if (dungeon_invalid(d_from))
        {
            wt_set_error(s, WtE_Unavailable, from);
            return;
        }
        if ((long)s->side[k].gold > d_from->total_money_owned)
        {
            wt_set_error(s, WtE_Funds, from);
            return;
        }
        for (int i = 0; i < WORLD_TRADE_SLOTS; i++)
        {
            const struct WorldTradeSlot *sl = &s->side[k].slots[i];
            if (sl->kind == WTrK_None)
                continue;
            if (sl->kind == WTrK_Creature)
            {
                const struct Thing *t = thing_get(sl->ref_id);
                if (!wt_creature_valid_for_trade(from, t) || !wt_same_creature(sl, t))
                {
                    wt_set_error(s, WtE_Creature, PLAYER_NONE);
                    return;
                }
                n_cr[k]++;
            } else if (sl->kind == WTrK_Prisoner)
            {
                struct Thing *t = thing_get(sl->ref_id);
                if (!wt_prisoner_valid_for_trade(from, t) || !wt_same_creature(sl, t))
                {
                    wt_set_error(s, WtE_Prisoner, PLAYER_NONE);
                    return;
                }
                if (!wt_reserve_prison(to, t, moves, count))
                {
                    wt_set_error(s, WtE_Prison, to);
                    return;
                }
                count++;
                n_pr[k]++;
            } else if (sl->kind == WTrK_Gem)
            {
                if ((sl->ref_id >= WKS_SLOTS) || (game.world_keepsakes[from][sl->ref_id].flags & WKSF_Locked) || (game.world_keepsakes[from][sl->ref_id].id == 0) ||
                    (game.world_keepsakes[from][sl->ref_id].id != sl->gem_id))
                {
                    wt_set_error(s, WtE_Gem, PLAYER_NONE);
                    return;
                }
                n_gm[k]++;
            }
        }
        /* Receiver amenity checks */
        if ((n_cr[k] > 0) && !thing_exists(get_player_soul_container(to)))
        {
            wt_set_error(s, WtE_Heart, to);
            return;
        }
        if ((s->side[k].gold > s->side[1-k].gold) && !thing_exists(get_player_soul_container(to)) &&
            room_is_invalid(find_room_of_role_with_spare_capacity(to, RoRoF_GoldStorage, 1)))
        {
            wt_set_error(s, WtE_Treasury, to);
            return;
        }
    }
    /* Gem inventory capacity check (accounting for slots freed by gems each player is giving away) */
    for (int k = 0; k < 2; k++)
    {
        const PlayerNumber to = s->side[1 - k].plyr;
        const struct Dungeon *d = get_players_num_dungeon(to);
        const int incoming = n_cr[k] - n_cr[1 - k];
        if (incoming > 0 && (int)d->num_active_creatrs + incoming + world_torture_pending(to) >
            min(d->max_creatures_attracted, world_rules_creature_cap()))
        {
            wt_set_error(s, WtE_Army, to);
            return;
        }
        const int free_to = world_keepsake_capacity(to) - world_keepsake_count(to);
        if (n_gm[k] && free_to + n_gm[1 - k] < n_gm[k])
        {
            wt_set_error(s, WtE_Inventory, to);
            return;
        }
    }

    /* 2. Execute atomic swap */
    /* 2a. Gold */
    const uint32_t g0 = s->side[0].gold, g1 = s->side[1].gold;
    const PlayerNumber payer = g0 > g1 ? p0 : p1;
    const PlayerNumber payee = g0 > g1 ? p1 : p0;
    const GoldAmount net = (GoldAmount)(g0 > g1 ? g0 - g1 : g1 - g0);
    if (net > world_gold_room_left(payee))
    {
        wt_set_error(s, WtE_GoldCap, payee);
        return;
    }
    /* Finish fallible operations before committing the rest of the exchange. */
    int moved = 0;
    for (; moved < count; moved++)
    {
        if (!wt_move_prisoner(moves[moved].thing, &moves[moved].after))
        {
            wt_set_error(s, WtE_Prison, moves[moved].room->owner);
            moved++;
            goto undo_moves;
        }
    }
    if (net > 0)
    {
        if (take_money_from_dungeon(payer, net, true) != net)
        {
            wt_set_error(s, WtE_Funds, payer);
            goto undo_moves;
        }
        player_add_offmap_gold(payee, net);
    }

    /* 2b. Gems: snapshot both sides first, clear offered slots, then insert into receivers */
    struct WorldKeepsakeGem gems_from[2][WORLD_TRADE_SLOTS];
    int gems_n[2] = {0, 0};
    for (int k = 0; k < 2; k++)
    {
        const PlayerNumber from = s->side[k].plyr;
        for (int i = 0; i < WORLD_TRADE_SLOTS; i++)
        {
            const struct WorldTradeSlot *sl = &s->side[k].slots[i];
            if (sl->kind == WTrK_Gem && sl->ref_id < WKS_SLOTS)
            {
                gems_from[k][gems_n[k]++] = game.world_keepsakes[from][sl->ref_id];
                memset(&game.world_keepsakes[from][sl->ref_id], 0, sizeof(struct WorldKeepsakeGem));
            }
        }
    }
    for (int k = 0; k < 2; k++)
    {
        const PlayerNumber to = s->side[1 - k].plyr;
        for (int g = 0; g < gems_n[k]; g++)
        {
            for (int dst = 0; dst < WKS_SLOTS; dst++)
            {
                if (game.world_keepsakes[to][dst].id == 0)
                {
                    game.world_keepsakes[to][dst] = gems_from[k][g];
                    game.world_keepsakes[to][dst].id = ++game.world_keepsake_found[to];
                    game.world_keepsakes[to][dst].flags |= WKSF_New;
                    break;
                }
            }
        }
    }

    /* 2c. Creatures & Prisoners */
    for (int k = 0; k < 2; k++)
    {
        const PlayerNumber to = s->side[1 - k].plyr;
        const struct Thing *heart = get_player_soul_container(to);
        for (int i = 0; i < WORLD_TRADE_SLOTS; i++)
        {
            const struct WorldTradeSlot *sl = &s->side[k].slots[i];
            if (sl->kind == WTrK_Creature)
            {
                struct Thing *t = thing_get(sl->ref_id);
                if (thing_exists(t) && thing_exists(heart))
                {
                    cleanup_current_thing_state(t);
                    change_creature_owner(t, to);
                    /* Unlike conversion, a sale carries the disclosed pay
                     * balance with the creature, including any prepayment. */
                    struct CreatureControl *cc = creature_control_get_from_thing(t);
                    cc->paydays_owed = sl->paydays_owed;
                    cc->paydays_advanced = sl->paydays_advanced;
                    struct Coord3d pos = heart->mappos;
                    pos.x.val += (MapCoord)(((i * 97) % 513) - 256);
                    pos.y.val += (MapCoord)(((i * 131) % 513) - 256);
                    pos.z.val = get_thing_height_at(t, &pos);
                    move_thing_in_map(t, &pos);
                    reset_interpolation_of_thing(t);
                    set_start_state(t);
                    create_effect(&t->mappos, TngEff_RoomSparkeMedium, to);
                }
            }
        }
    }
    for (int i = 0; i < count; i++)
        create_effect(&moves[i].after, TngEff_RoomSparkeMedium, moves[i].room->owner);
    wt_clear_session_offers(s);
    s->active = 0; /* Both clients close on the same committed exchange. */
    SYNCLOG("World trade: completed trade between player %d and player %d (gold %lu/%lu, cr %d/%d, gm %d/%d, pr %d/%d)",
        (int)p0, (int)p1, (unsigned long)g0, (unsigned long)g1, n_cr[0], n_cr[1], n_gm[0], n_gm[1], n_pr[0], n_pr[1]);
    return;

undo_moves:
    while (moved > 0)
    {
        struct WtPrisonMove *m = &moves[--moved];
        if (!wt_move_prisoner(m->thing, &m->before))
            ERRORLOG("Could not return prisoner %d to original prison", (int)m->thing->index);
    }
}

/******************************************************************************/
/* Server-side Registration, Reset, Turn & Packet Handling */

void world_trade_confirm(struct WorldTradeSession *s, int side, uint32_t revision)
{
    if (!s->active || side < 0 || side > 1 || s->revision != revision || !revision) return;
    if (!wt_refresh_conditions(s)) return;
    /* One party cannot dismiss the other player's warning by accepting first. */
    if (s->error != WtE_Review) s->error = 0;
    s->side[side].accepted = !s->side[side].accepted;
    s->seq++;
    if (s->side[0].accepted && s->side[1].accepted)
        wt_execute_trade(s);
}

void world_trade_register_icons(void)
{
    const unsigned char *pngs[3] = {wti_plain, wti_lit, wti_blink};
    const unsigned int lens[3] = {wti_plain_len, wti_lit_len, wti_blink_len};
    wt_icon = custom_sprites_add_builtin_icon("ENDLESS_TRADE_INVITE", pngs, lens, 3);
}

void world_trade_reset(void)
{
    memset(&WT, 0, sizeof(WT));
    world_trade_ui_close();
}

void world_trade_seat_freed(PlayerNumber p)
{
    if (p < 0 || p >= PLAYERS_MAX) return;
    for (PlayerNumber q = 0; q < PLAYERS_MAX; ++q)
    {
        if (pmask_has(WT.invites[q], p)) wt_delete_invite_event(q, p);
        if (pmask_has(WT.invites[p], q)) wt_delete_invite_event(p, q);
        pmask_del(&WT.invites[q], p);
    }
    memset(&WT.invites[p], 0, sizeof(WT.invites[p]));
    struct WorldTradeSession *s = wt_find_session(p, NULL);
    if (s) memset(s, 0, sizeof(*s));
}

void world_trade_turn(void)
{
    if (!world_endless_active() || netstate_is_client()) /* mp: server */
        return;
    if ((game.play_gameturn % 20) != 11)
        return;
    for (int i = 0; i < WORLD_TRADE_SESSIONS; i++)
    {
        struct WorldTradeSession *s = &WT.sessions[i];
        if (!s->active)
            continue;
        if (!wt_player_online(s->side[0].plyr) || !wt_player_online(s->side[1].plyr))
        {
            s->active = 0;
            s->seq++;
        }
        else
            wt_refresh_conditions(s);
    }
}

void world_trade_packet(PlayerNumber p, unsigned long par1, unsigned long par2)
{
    if (!world_endless_active() || netstate_is_client() || (p < 0) || (p >= PLAYERS_MAX) || !world_player_is_human(p)) /* mp: server */
        return;
    const int sub = (int)((par1 >> 24) & 0xFUL);
    switch (sub)
    {
    case WTrSub_Invite:
    {
        const PlayerNumber q = (PlayerNumber)par2;
        if ((q < 0) || (q >= PLAYERS_MAX) || (q == p) || !wt_player_online(q))
            return;
        if ((wt_find_session(p, NULL) != NULL) || (wt_find_session(q, NULL) != NULL))
            return;
        pmask_add(&WT.invites[q], p);
        wt_create_invite_event(q, p);
        SYNCLOG("World trade: player %d (%s) invited player %d (%s) to trade", (int)p, wt_player_name(p), (int)q, wt_player_name(q));
        return;
    }
    case WTrSub_RefuseInvite:
    {
        const PlayerNumber inviter = (PlayerNumber)par2;
        if ((inviter >= 0) && (inviter < PLAYERS_MAX))
        {
            pmask_del(&WT.invites[p], inviter);
            wt_delete_invite_event(p, inviter);
        }
        return;
    }
    case WTrSub_AcceptInvite:
    {
        const PlayerNumber inviter = (PlayerNumber)par2;
        if ((inviter < 0) || (inviter >= PLAYERS_MAX) || !pmask_has(WT.invites[p], inviter))
            return;
        pmask_del(&WT.invites[p], inviter);
        wt_delete_invite_event(p, inviter);
        if (!wt_player_online(inviter) || (wt_find_session(p, NULL) != NULL) || (wt_find_session(inviter, NULL) != NULL))
            return;
        for (int i = 0; i < WORLD_TRADE_SESSIONS; i++)
        {
            if (!WT.sessions[i].active)
            {
                struct WorldTradeSession *s = &WT.sessions[i];
                memset(s, 0, sizeof(*s));
                s->active = 1;
                wt_changed(s);
                s->side[0].plyr = (int8_t)inviter;
                s->side[1].plyr = (int8_t)p;
                SYNCLOG("World trade: session %d opened between player %d and player %d", i, (int)inviter, (int)p);
                return;
            }
        }
        return;
    }
    case WTrSub_SetSlot:
    {
        int my_idx = -1;
        struct WorldTradeSession *s = wt_find_session(p, &my_idx);
        if (s == NULL)
            return;
        const int slot = (int)(par1 & 0xFFUL);
        const int kind = (int)((par1 >> 8) & 0xFFUL);
        if ((slot < 0) || (slot >= WORLD_TRADE_SLOTS))
            return;
        struct WorldTradeSide *side = &s->side[my_idx];
        wt_changed(s);
        if (kind == WTrK_None)
        {
            memset(&side->slots[slot], 0, sizeof(side->slots[slot]));
            return;
        }
        /* Prevent offering the same item in two slots */
        for (int i = 0; i < WORLD_TRADE_SLOTS; i++)
        {
            if ((i != slot) && (side->slots[i].kind == (uint8_t)kind) && (side->slots[i].ref_id == (uint16_t)par2))
                memset(&side->slots[i], 0, sizeof(side->slots[i]));
        }
        if ((kind == WTrK_Creature) || (kind == WTrK_Prisoner))
        {
            const struct Thing *t = thing_get((ThingIndex)par2);
            const TbBool ok = (kind == WTrK_Creature) ? wt_creature_valid_for_trade(p, t) : wt_prisoner_valid_for_trade(p, t);
            if (!ok)
                return;
            const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
            if (creature_control_invalid(cctrl)) return;
            struct WorldTradeSlot *sl = &side->slots[slot];
            memset(sl, 0, sizeof(*sl));
            sl->kind = (uint8_t)kind;
            sl->creation_turn = t->creation_turn;
            sl->cr_model = t->model;
            sl->cr_level = (uint8_t)(cctrl->exp_level + 1);
            sl->ref_id = (uint16_t)t->index;
            wt_snapshot_condition(sl,t,cctrl);
        } else if (kind == WTrK_Gem)
        {
            const uint16_t gslot = (uint16_t)par2;
            if ((gslot >= WKS_SLOTS) || (game.world_keepsakes[p][gslot].flags & WKSF_Locked) || (game.world_keepsakes[p][gslot].id == 0))
                return;
            wt_slot_from_gem(&side->slots[slot], gslot, &game.world_keepsakes[p][gslot]);
        }
        return;
    }
    case WTrSub_SetGold:
    {
        int my_idx = -1;
        struct WorldTradeSession *s = wt_find_session(p, &my_idx);
        if (s == NULL)
            return;
        const struct Dungeon *d = get_players_num_dungeon(p);
        const uint32_t max_g = (!dungeon_invalid(d) && (d->total_money_owned > 0)) ? (uint32_t)d->total_money_owned : 0u;
        s->side[my_idx].gold = min((uint32_t)par2, max_g);
        wt_changed(s);
        return;
    }
    case WTrSub_Accept:
    {
        int my_idx = -1;
        struct WorldTradeSession *s = wt_find_session(p, &my_idx);
        if (s && wt_player_online(s->side[1-my_idx].plyr))
            world_trade_confirm(s, my_idx, (uint32_t)par2);
        return;
    }
    case WTrSub_Close:
    {
        int my_idx = -1;
        struct WorldTradeSession *s = wt_find_session(p, &my_idx);
        if (s != NULL)
        {
            s->active = 0;
            s->seq++;
        }
        return;
    }
    default:
        return;
    }
}

void world_trade_send_invite(PlayerNumber target)
{
    wt_send_pkt(WTrSub_Invite, 0, (uint32_t)target);
}

/******************************************************************************/
/* Event Hooks (Flashing Handshake Icon) */

static TbBool wt_invite_popup_open = false;
static PlayerNumber wt_invite_from = PLAYER_NONE;

TbBool world_trade_is_event(const struct Event *event)
{
    return (event != NULL) && (event->kind == EvKind_Information) && world_endless_active() &&
        (((uint32_t)event->target & WT_EVENT_MASK) == (uint32_t)WT_EVENT_BASE);
}

TbBool world_trade_event_text(const struct Event *event, char *out, size_t len)
{
    if (!world_trade_is_event(event))
        return false;
    const PlayerNumber from = (PlayerNumber)((uint32_t)event->target & 0xFF);
    snprintf(out, len, world_text("%s wants to trade."), wt_player_name(from));
    return true;
}

TbBool world_trade_event_click(const struct Event *event)
{
    if (!world_trade_is_event(event))
        return false;
    const PlayerNumber from = (PlayerNumber)((uint32_t)event->target & 0xFF);
    if (my_player_number >= PLAYERS_MAX || from < 0 || from >= PLAYERS_MAX ||
        event->owner != my_player_number || !pmask_has(WT.invites[my_player_number], from) ||
        wt_find_session(my_player_number, NULL))
        return true; /* ignore an event still in transit after its invitation */
    wt_invite_from = from;
    wt_invite_popup_open = true;
    do_sound_menu_click();
    return true;
}

/******************************************************************************/
/* Client UI State & Layout */

enum WtTab { WtT_Creatures = 0, WtT_Gems = 1, WtT_Prisoners = 2 };

struct WtListItem {
    uint8_t kind;
    uint16_t cr_model;
    uint8_t cr_level;
    uint8_t gem_grade;
    uint16_t ref_id;
    uint32_t identity; /* creature creation turn or unique inventory gem ID */
};

static struct {
    struct UmHost host;
    float u;
    int sw, sh;
    /* Invite popup rects */
    float inv_win[4], inv_acc[4], inv_ref[4];
    /* Trade panel rects */
    float win[4];
    float tab_r[3][4];
    float list_r[4];
    float my_grid_r[4], other_grid_r[4];
    float my_slot_r[WORLD_TRADE_SLOTS][4];
    float other_slot_r[WORLD_TRADE_SLOTS][4];
    float my_gold_r[4], other_gold_r[4];
    float btn_acc[4], btn_close[4];
    int active_tab;
    int list_scroll;
    /* Drag state */
    TbBool dragging;
    struct WtListItem drag_item;
    int drag_from_slot; /* -1 if dragged from left list, 0..19 if dragged from own slot */
    /* Gold input state */
    TbBool gold_focus;
    char gold_buf[16];
    uint16_t last_seq;
    uint32_t displayed_revision;
    /* Input uses the list the player saw, even if the simulation advanced. */
    struct WtListItem items[CREATURES_COUNT > WKS_SLOTS ? CREATURES_COUNT : WKS_SLOTS];
    int item_count, list_tab, visible_rows;
    GameTurn list_turn;
    uint32_t list_revision, list_generation;
} wt_ui;

static TbBool wt_in(const float r[4], int x, int y)
{
    return (x >= (int)r[0]) && (x < (int)r[2]) && (y >= (int)r[1]) && (y < (int)r[3]);
}

static const struct WorldTradeSession *wt_my_session(int *my_side_out)
{
    const PlayerNumber me = my_player_number;
    if (!world_endless_active() || netstate_dedicated() || (me < 0) || (me >= PLAYERS_MAX))
        return NULL;
    for (int i = 0; i < WORLD_TRADE_SESSIONS; i++)
    {
        const struct WorldTradeSession *s = &WT.sessions[i];
        if (!s->active)
            continue;
        if (s->side[0].plyr == me)
        {
            if (my_side_out != NULL) *my_side_out = 0;
            return s;
        }
        if (s->side[1].plyr == me)
        {
            if (my_side_out != NULL) *my_side_out = 1;
            return s;
        }
    }
    return NULL;
}

TbBool world_trade_ui_open(void)
{
    if (!hh_local_allows(HH_Overseer)) return false;
    return wt_invite_popup_open || (wt_my_session(NULL) != NULL);
}

static void wt_reset_panel_inputs(void)
{
    if (wt_ui.displayed_revision) wt_ui.host.key[0] = 0;
    wt_ui.dragging = false;
    wt_ui.gold_focus = false;
    wt_ui.gold_buf[0] = 0;
    wt_ui.last_seq = 0;
    wt_ui.displayed_revision = 0;
    wt_ui.list_revision = 0;
    wt_ui.visible_rows = 0;
    wt_ui.list_scroll = 0;
}

void world_trade_ui_close(void)
{
    wt_invite_popup_open = false;
    wt_invite_from = PLAYER_NONE;
    wt_reset_panel_inputs();
}

void world_trade_ui_turn(void)
{
    const PlayerNumber me = my_player_number;
    if (wt_invite_popup_open)
    {
        if ((me < 0) || (me >= PLAYERS_MAX) || (wt_invite_from < 0) || (wt_invite_from >= PLAYERS_MAX) ||
            !pmask_has(WT.invites[me], wt_invite_from))
        {
            wt_invite_popup_open = false;
            wt_invite_from = PLAYER_NONE;
        }
    }
    int my_idx = -1;
    const struct WorldTradeSession *s = wt_my_session(&my_idx);
    if (s != NULL)
    {
        wt_invite_popup_open = false;
        wt_invite_from = PLAYER_NONE;
        if (wt_ui.last_seq != s->seq)
        {
            wt_ui.last_seq = s->seq;
            if (!wt_ui.gold_focus || (s->side[my_idx].gold == 0))
            {
                if (s->side[my_idx].gold == 0)
                    wt_ui.gold_buf[0] = '\0';
                else
                    snprintf(wt_ui.gold_buf, sizeof(wt_ui.gold_buf), "%lu", (unsigned long)s->side[my_idx].gold);
            }
        }
        if (world_social_screen_open())
            world_social_screen_close();
    } else
        wt_reset_panel_inputs();
}

static TbBool wt_item_in_own_slots(const struct WorldTradeSide *mine, uint8_t kind, uint16_t ref_id)
{
    for (int i = 0; i < WORLD_TRADE_SLOTS; i++)
        if ((mine->slots[i].kind == kind) && (mine->slots[i].ref_id == ref_id))
            return true;
    return false;
}

static void wt_append_item(struct WtListItem item)
{
    struct WtListItem *old = &wt_ui.items[wt_ui.item_count++];
    if (old->kind != item.kind || old->ref_id != item.ref_id || old->identity != item.identity ||
        old->cr_model != item.cr_model || old->cr_level != item.cr_level || old->gem_grade != item.gem_grade)
    {
        ++wt_ui.list_generation;
        *old = item;
    }
}

static void wt_populate_list(const struct WorldTradeSide *mine, uint32_t revision)
{
    if (wt_ui.list_turn == game.play_gameturn && wt_ui.list_revision == revision &&
        wt_ui.list_tab == wt_ui.active_tab) return;
    wt_ui.list_turn = game.play_gameturn;
    wt_ui.list_revision = revision;
    wt_ui.list_tab = wt_ui.active_tab;
    const int before = wt_ui.item_count;
    wt_ui.item_count = 0;
    const PlayerNumber me = my_player_number;
    if (wt_ui.active_tab == WtT_Gems)
    {
        for (int g = 0; g < WKS_SLOTS; g++)
        {
            const struct WorldKeepsakeGem *gem = &game.world_keepsakes[me][g];
            if (!gem->id || (gem->flags & WKSF_Locked) || wt_item_in_own_slots(mine,WTrK_Gem,g))
                continue;
            wt_append_item((struct WtListItem){.kind=WTrK_Gem, .gem_grade=gem->grade, .ref_id=g, .identity=gem->id});
        }
    }
    else
    {
        const TbBool captive = wt_ui.active_tab == WtT_Prisoners;
        const uint8_t kind = captive ? WTrK_Prisoner : WTrK_Creature;
        const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
        long i = slist->index, guard = 0;
        while (i > 0 && guard++ < THINGS_COUNT && wt_ui.item_count < CREATURES_COUNT)
        {
            const struct Thing *t = thing_get(i);
            if (thing_is_invalid(t)) break;
            i = t->next_of_class;
            if (!(captive ? wt_prisoner_valid_for_trade(me,t) : wt_creature_valid_for_trade(me,t)) ||
                wt_item_in_own_slots(mine,kind,t->index)) continue;
            const struct CreatureControl *cc = creature_control_get_from_thing(t);
            if (creature_control_invalid(cc)) continue;
            wt_append_item((struct WtListItem){.kind=kind, .cr_model=t->model, .cr_level=cc->exp_level+1,
                .ref_id=t->index, .identity=(uint32_t)t->creation_turn});
        }
    }
    if (wt_ui.item_count != before) ++wt_ui.list_generation;
}

/* A drag can span a creature death, custody change or inventory reordering.
 * Check the snapshot before sending. The server validates the offer again. */
static TbBool wt_drag_valid(const struct WorldTradeSide *mine)
{
    const struct WtListItem *it = &wt_ui.drag_item;
    if (wt_ui.drag_from_slot >= 0)
    {
        const struct WorldTradeSlot *sl = &mine->slots[wt_ui.drag_from_slot];
        if (sl->ref_id != it->ref_id || sl->kind != it->kind) return false;
    }
    if (it->kind == WTrK_Gem)
    {
        if (it->ref_id >= WKS_SLOTS) return false;
        const struct WorldKeepsakeGem *gem = &game.world_keepsakes[my_player_number][it->ref_id];
        return gem->id && gem->id == it->identity && !(gem->flags & WKSF_Locked);
    }
    const struct Thing *t = thing_get(it->ref_id);
    if (!thing_exists(t) || (uint32_t)t->creation_turn != it->identity || t->model != it->cr_model)
        return false;
    return it->kind == WTrK_Creature ? wt_creature_valid_for_trade(my_player_number,t) :
        wt_prisoner_valid_for_trade(my_player_number,t);
}

static void wt_layout_invite(void)
{
    const float u = world_side_hud_unit();
    wt_ui.u = u;
    wt_ui.sw = MyScreenWidth;
    wt_ui.sh = MyScreenHeight;
    const float w = min(420.0f * u, (float)wt_ui.sw - 24.0f);
    const float h = 152.0f * u;
    const float x = ((float)wt_ui.sw - w) * 0.5f;
    const float y = ((float)wt_ui.sh - h) * 0.5f;
    wt_ui.inv_win[0] = x; wt_ui.inv_win[1] = y; wt_ui.inv_win[2] = x + w; wt_ui.inv_win[3] = y + h;
    const float bw = 136.0f * u, bh = 40.0f * u, gap = 24.0f * u;
    const float bx = x + (w - (bw * 2.0f + gap)) * 0.5f;
    const float by = y + h - bh - 20.0f * u;
    wt_ui.inv_acc[0] = bx; wt_ui.inv_acc[1] = by; wt_ui.inv_acc[2] = bx + bw; wt_ui.inv_acc[3] = by + bh;
    wt_ui.inv_ref[0] = bx + bw + gap; wt_ui.inv_ref[1] = by; wt_ui.inv_ref[2] = bx + bw * 2.0f + gap; wt_ui.inv_ref[3] = by + bh;
}

static void wt_layout_panel(void)
{
    const float u = world_side_hud_unit();
    wt_ui.u = u;
    wt_ui.sw = MyScreenWidth;
    wt_ui.sh = MyScreenHeight;
    const float w = min(980.0f * u, (float)wt_ui.sw - 32.0f);
    const float h = min(580.0f * u, (float)wt_ui.sh - 32.0f);
    const float x = ((float)wt_ui.sw - w) * 0.5f;
    const float y = ((float)wt_ui.sh - h) * 0.5f;
    wt_ui.win[0] = x; wt_ui.win[1] = y; wt_ui.win[2] = x + w; wt_ui.win[3] = y + h;

    const float pad = 18.0f * u;
    const float top_y = y + 58.0f * u;
    const float left_w = 270.0f * u;
    const float tab_h = 34.0f * u;
    for (int t = 0; t < 3; t++)
    {
        const float tw = left_w / 3.0f;
        wt_ui.tab_r[t][0] = x + pad + (float)t * tw;
        wt_ui.tab_r[t][1] = top_y;
        wt_ui.tab_r[t][2] = x + pad + (float)(t + 1) * tw - 2.0f * u;
        wt_ui.tab_r[t][3] = top_y + tab_h;
    }
    wt_ui.list_r[0] = x + pad;
    wt_ui.list_r[1] = top_y + tab_h + 4.0f * u;
    wt_ui.list_r[2] = x + pad + left_w;
    wt_ui.list_r[3] = y + h - pad;

    const float grids_x0 = wt_ui.list_r[2] + 22.0f * u;
    const float grids_avail = (x + w - pad) - grids_x0;
    const float grid_gap = 24.0f * u;
    const float grid_w = (grids_avail - grid_gap) * 0.5f;
    const float grid_h = 340.0f * u;
    const float grid_y0 = top_y + 24.0f * u;

    wt_ui.my_grid_r[0] = grids_x0;
    wt_ui.my_grid_r[1] = grid_y0;
    wt_ui.my_grid_r[2] = grids_x0 + grid_w;
    wt_ui.my_grid_r[3] = grid_y0 + grid_h;

    wt_ui.other_grid_r[0] = grids_x0 + grid_w + grid_gap;
    wt_ui.other_grid_r[1] = grid_y0;
    wt_ui.other_grid_r[2] = grids_x0 + grid_w * 2.0f + grid_gap;
    wt_ui.other_grid_r[3] = grid_y0 + grid_h;

    const float sp = 10.0f * u;
    const float cell_w = (grid_w - sp * 5.0f) / 4.0f;
    const float cell_h = (grid_h - sp * 6.0f) / 5.0f;
    for (int i = 0; i < WORLD_TRADE_SLOTS; i++)
    {
        const int col = i % 4, row = i / 4;
        const float cx = sp + (float)col * (cell_w + sp);
        const float cy = sp + (float)row * (cell_h + sp);
        wt_ui.my_slot_r[i][0] = wt_ui.my_grid_r[0] + cx;
        wt_ui.my_slot_r[i][1] = wt_ui.my_grid_r[1] + cy;
        wt_ui.my_slot_r[i][2] = wt_ui.my_grid_r[0] + cx + cell_w;
        wt_ui.my_slot_r[i][3] = wt_ui.my_grid_r[1] + cy + cell_h;

        wt_ui.other_slot_r[i][0] = wt_ui.other_grid_r[0] + cx;
        wt_ui.other_slot_r[i][1] = wt_ui.other_grid_r[1] + cy;
        wt_ui.other_slot_r[i][2] = wt_ui.other_grid_r[0] + cx + cell_w;
        wt_ui.other_slot_r[i][3] = wt_ui.other_grid_r[1] + cy + cell_h;
    }

    const float gold_y = grid_y0 + grid_h + 14.0f * u;
    const float gold_h = 34.0f * u;
    const float gold_w = grid_w - 70.0f * u;
    wt_ui.my_gold_r[0] = wt_ui.my_grid_r[0];
    wt_ui.my_gold_r[1] = gold_y;
    wt_ui.my_gold_r[2] = wt_ui.my_grid_r[0] + gold_w;
    wt_ui.my_gold_r[3] = gold_y + gold_h;

    wt_ui.other_gold_r[0] = wt_ui.other_grid_r[0];
    wt_ui.other_gold_r[1] = gold_y;
    wt_ui.other_gold_r[2] = wt_ui.other_grid_r[0] + gold_w;
    wt_ui.other_gold_r[3] = gold_y + gold_h;

    const float bw = 156.0f * u, bh = 42.0f * u;
    const float by = y + h - bh - 18.0f * u;
    const float mid_x = (wt_ui.my_grid_r[0] + wt_ui.other_grid_r[2]) * 0.5f;
    wt_ui.btn_acc[0] = mid_x - bw - 16.0f * u;
    wt_ui.btn_acc[1] = by;
    wt_ui.btn_acc[2] = mid_x - 16.0f * u;
    wt_ui.btn_acc[3] = by + bh;

    wt_ui.btn_close[0] = mid_x + 16.0f * u;
    wt_ui.btn_close[1] = by;
    wt_ui.btn_close[2] = mid_x + bw + 16.0f * u;
    wt_ui.btn_close[3] = by + bh;
}

static UiColour wt_gem_colour(uint8_t grade)
{
    switch (grade)
    {
    case 1: return UIC(228, 228, 232, 255); /* White */
    case 2: return UIC(96, 172, 255, 255);  /* Blue */
    case 3: return UIC(88, 224, 128, 255);  /* Green */
    case 4: return UIC(248, 220, 88, 255);  /* Yellow */
    case 5: return UIC(255, 152, 64, 255);  /* Orange */
    case 6: return UIC(240, 76, 76, 255);   /* Red */
    case 7: return UIC(196, 112, 255, 255); /* Purple */
    default: return UIC(160, 150, 170, 255);
    }
}

static void wt_draw_gem_diamond(struct UiCanvas *c, float cx, float cy, float r, uint8_t grade)
{
    const UiColour col = wt_gem_colour(grade);
    const UiColour rim = UIC(255, 235, 185, 220);
    /* Simple faceted diamond made from nested rounded rects/boxes */
    ui_fill_rrect(c, cx - r * 0.65f, cy - r * 0.85f, cx + r * 0.65f, cy + r * 0.85f, r * 0.45f, col,
        UIC((col & 0xFF) / 2, ((col >> 8) & 0xFF) / 2, ((col >> 16) & 0xFF) / 2, 255), false);
    ui_stroke_rrect(c, cx - r * 0.65f, cy - r * 0.85f, cx + r * 0.65f, cy + r * 0.85f, r * 0.45f, max(1.0f, r * 0.14f), rim);
}

static void wt_draw_slot_content(struct UiCanvas *c, const struct WorldTradeSlot *sl, const float r[4], float ox, float oy, float u)
{
    const float x0 = r[0] - ox, y0 = r[1] - oy, x1 = r[2] - ox, y1 = r[3] - oy;
    if ((sl->kind == WTrK_Creature) || (sl->kind == WTrK_Prisoner))
    {
        const long spr = get_creature_model_graphics(sl->cr_model, CGI_HandSymbol);
        if (spr > 0)
            um_icon_draw(c, spr, x0 + 4.0f * u, y0 + 2.0f * u, x1 - 4.0f * u, y1 - 14.0f * u, 0.92f, 1.0f);
        char lv[16];
        snprintf(lv, sizeof(lv), "%d", (int)sl->cr_level);
        ui_text_box(c, UiF_Body, 11.5f * u, x0, y1 - 16.0f * u, x1 - x0, 15.0f * u, 1,
            (sl->kind == WTrK_Prisoner) ? UIC(255, 160, 130, 255) : UM_GOLD, 0.0f, true, lv);
    } else if (sl->kind == WTrK_Gem)
    {
        wt_draw_gem_diamond(c, (x0 + x1) * 0.5f, (y0 + y1) * 0.5f, min(x1 - x0, y1 - y0) * 0.36f, sl->gem_grade);
    }
}

/******************************************************************************/
/* Drawing */

static int wt_list_row(int mx, int my, int rows)
{
    const float u = wt_ui.u;
    const float height = 38.0f * u;
    const int row = (int)floorf((my - wt_ui.list_r[1] - 4.0f*u) / height);
    if (row < 0 || row >= rows || wt_ui.list_scroll + row >= wt_ui.item_count) return -1;
    const float top = wt_ui.list_r[1] + 4.0f*u + row*height;
    const float rect[4] = {wt_ui.list_r[0]+6.0f*u, top, wt_ui.list_r[2]-6.0f*u, top+height-3.0f*u};
    return wt_in(rect,mx,my) ? row : -1;
}

/* Only a floating icon or tooltip tracks every pixel of cursor movement. */
static int wt_hover(const struct WorldTradeSide *mine, const struct WorldTradeSide *other,
    int mx, int my, TbBool *follows)
{
    if (wt_in(wt_ui.btn_acc,mx,my)) return 1;
    if (wt_in(wt_ui.btn_close,mx,my)) return 2;
    for (int i = 0; i < 3; i++)
        if (wt_in(wt_ui.tab_r[i],mx,my)) return 3+i;
    for (int i = 0; i < WORLD_TRADE_SLOTS; i++)
    {
        if (wt_in(wt_ui.my_slot_r[i],mx,my))
        {
            *follows |= mine->slots[i].kind != WTrK_None;
            return 6+i;
        }
        if (wt_in(wt_ui.other_slot_r[i],mx,my))
        {
            *follows |= other->slots[i].kind != WTrK_None;
            return 6+WORLD_TRADE_SLOTS+i;
        }
    }
    const int row = wt_list_row(mx,my,wt_ui.visible_rows);
    return row >= 0 ? 6+2*WORLD_TRADE_SLOTS+row : 0;
}

void world_trade_ui_draw(void)
{
    if (!world_trade_ui_open() || netstate_dedicated())
        return;

    const float u = world_side_hud_unit();
    const TbBool flat = um_host_flat();
    const struct UmStyle st = {u, flat};
    const int mx = GetMouseX(), my = GetMouseY();
    if (wt_ui.host.name == NULL)
    {
        wt_ui.host.name = "trade";
        wt_ui.host.slot = UmSl_Trade;
    }

    /* 1. Trade Invite Popup */
    if (wt_invite_popup_open && (wt_my_session(NULL) == NULL))
    {
        wt_layout_invite();
        const int x0 = max(0, (int)floorf(wt_ui.inv_win[0] - 12.0f * u));
        const int y0 = max(0, (int)floorf(wt_ui.inv_win[1] - 12.0f * u));
        const int cw = min(wt_ui.sw - x0, (int)ceilf((wt_ui.inv_win[2] - wt_ui.inv_win[0]) + 24.0f * u));
        const int ch = min(wt_ui.sh - y0, (int)ceilf((wt_ui.inv_win[3] - wt_ui.inv_win[1]) + 24.0f * u));
        char key[128];
        snprintf(key, sizeof(key), "inv %d %d %d %d %.5f %s", (int)wt_invite_from,
            wt_in(wt_ui.inv_acc,mx,my), wt_in(wt_ui.inv_ref,mx,my), (int)install_info.lang_id, u,
            wt_player_name(wt_invite_from));
        if (um_host_begin(&wt_ui.host, cw, ch, key))
        {
            const unsigned long t0 = LbTimerClock();
            struct UiCanvas *c = &wt_ui.host.canvas;
            const float ox = (float)x0, oy = (float)y0;
            ui_canvas_clear(c);
            um_window(c, &st, wt_ui.inv_win[0] - ox, wt_ui.inv_win[1] - oy, wt_ui.inv_win[2] - ox, wt_ui.inv_win[3] - oy);
            char msg[128];
            snprintf(msg, sizeof(msg), world_text("%s wants to trade."), wt_player_name(wt_invite_from));
            ui_text_box(c, UiF_Head, 18.0f * u, wt_ui.inv_win[0] - ox + 16.0f * u, wt_ui.inv_win[1] - oy + 24.0f * u,
                (wt_ui.inv_win[2] - wt_ui.inv_win[0]) - 32.0f * u, 44.0f * u, 1, UM_BRIGHT, 0.0f, true, msg);
            um_button(c, &st, wt_ui.inv_acc[0] - ox, wt_ui.inv_acc[1] - oy, wt_ui.inv_acc[2] - ox, wt_ui.inv_acc[3] - oy,
                UmB_Primary, wt_in(wt_ui.inv_acc, mx, my) ? UmS_Hot : UmS_Normal, 15.0f * u, world_text("Accept"));
            um_button(c, &st, wt_ui.inv_ref[0] - ox, wt_ui.inv_ref[1] - oy, wt_ui.inv_ref[2] - ox, wt_ui.inv_ref[3] - oy,
                UmB_Normal, wt_in(wt_ui.inv_ref, mx, my) ? UmS_Hot : UmS_Normal, 15.0f * u, world_text("Refuse"));
            um_host_painted(&wt_ui.host, t0);
        }
        um_host_show(&wt_ui.host, x0, y0);
        return;
    }

    /* 2. Full Trade Panel */
    int my_idx = -1;
    const struct WorldTradeSession *s = wt_my_session(&my_idx);
    if (s == NULL)
        return;
    const struct WorldTradeSide *mine = &s->side[my_idx];
    const struct WorldTradeSide *other = &s->side[1 - my_idx];
    wt_layout_panel();
    wt_populate_list(mine,s->revision);
    const float row_h = 38.0f * u;
    const int vis_rows = max(1, (int)((wt_ui.list_r[3] - wt_ui.list_r[1] - 8.0f * u) / row_h));
    wt_ui.list_scroll = clamp(wt_ui.list_scroll, 0, max(0, wt_ui.item_count - vis_rows));
    wt_ui.visible_rows = vis_rows;
    const TbBool caret = wt_ui.gold_focus && (((LbTimerClock() / 500) % 2) == 0);
    TbBool follows = wt_ui.dragging;
    const int hover = wt_hover(mine,other,mx,my,&follows);
    const int cw = wt_ui.sw, ch = wt_ui.sh;
    char key[512];
    snprintf(key, sizeof(key), "tr %u %u %u %d %d %d %d %d %d %d %d %d %.5f %s %s|%s",
        (unsigned)s->seq, (unsigned)s->revision, (unsigned)wt_ui.list_generation, wt_ui.active_tab,
        wt_ui.list_scroll, wt_ui.gold_focus, caret, wt_ui.dragging, hover, follows ? mx : 0,
        follows ? my : 0, (int)install_info.lang_id, u, wt_ui.gold_buf, wt_player_name(mine->plyr),
        wt_player_name(other->plyr));
    if (!um_host_begin(&wt_ui.host, cw, ch, key))
    {
        um_host_show(&wt_ui.host, 0, 0);
        return;
    }
    const unsigned long t0 = LbTimerClock();
    struct UiCanvas *c = &wt_ui.host.canvas;
    ui_canvas_clear(c);

    /* Main window backdrop */
    um_window(c, &st, wt_ui.win[0], wt_ui.win[1], wt_ui.win[2], wt_ui.win[3]);
    ui_text_box(c, UiF_Head, 24.0f * u, wt_ui.win[0], wt_ui.win[1] + 12.0f * u,
        wt_ui.win[2] - wt_ui.win[0], 36.0f * u, 1, UM_GOLD, 0.0f, true, world_text("Trade"));

    /* Left tabs: CREATURES | GEMS | PRISONERS */
    const char *tab_names[3] = { world_text("Creatures"), world_text("Gems"), world_text("Prisoners") };
    for (int t = 0; t < 3; t++)
    {
        const TbBool active = (wt_ui.active_tab == t);
        const TbBool hot = wt_in(wt_ui.tab_r[t], mx, my);
        ui_fill_rrect(c, wt_ui.tab_r[t][0], wt_ui.tab_r[t][1], wt_ui.tab_r[t][2], wt_ui.tab_r[t][3], 6.0f * u,
            active ? UIC(96, 52, 24, 240) : (hot ? UIC(56, 34, 22, 220) : UIC(28, 18, 14, 210)),
            active ? UIC(58, 28, 14, 240) : UIC(16, 10, 8, 220), false);
        ui_stroke_rrect(c, wt_ui.tab_r[t][0], wt_ui.tab_r[t][1], wt_ui.tab_r[t][2], wt_ui.tab_r[t][3], 6.0f * u,
            max(1.0f, u), active ? UIC(255, 200, 110, 210) : UIC(160, 118, 82, 110));
        ui_text_box(c, UiF_Body, 11.5f * u, wt_ui.tab_r[t][0], wt_ui.tab_r[t][1],
            wt_ui.tab_r[t][2] - wt_ui.tab_r[t][0], wt_ui.tab_r[t][3] - wt_ui.tab_r[t][1], 1,
            active ? UM_BRIGHT : UM_SOFT, 0.0f, true, tab_names[t]);
    }

    /* Left item list container */
    ui_fill_rrect(c, wt_ui.list_r[0], wt_ui.list_r[1], wt_ui.list_r[2], wt_ui.list_r[3], 8.0f * u,
        UIC(14, 10, 8, 225), UIC(10, 7, 6, 235), false);
    ui_stroke_rrect(c, wt_ui.list_r[0], wt_ui.list_r[1], wt_ui.list_r[2], wt_ui.list_r[3], 8.0f * u,
        max(1.0f, u), UIC(180, 134, 92, 110));

    ui_canvas_clip(c, (int)wt_ui.list_r[0] + 2, (int)wt_ui.list_r[1] + 2, (int)wt_ui.list_r[2] - 2, (int)wt_ui.list_r[3] - 2);
    for (int r = 0; r < vis_rows; r++)
    {
        const int idx = wt_ui.list_scroll + r;
        if (idx >= wt_ui.item_count)
            break;
        const struct WtListItem *it = &wt_ui.items[idx];
        char label[64];
        const float rx0 = wt_ui.list_r[0] + 6.0f * u;
        const float ry0 = wt_ui.list_r[1] + 4.0f * u + (float)r * row_h;
        const float rx1 = wt_ui.list_r[2] - 6.0f * u;
        const float ry1 = ry0 + row_h - 3.0f * u;
        const float rr[4] = {rx0, ry0, rx1, ry1};
        const TbBool hot = wt_in(rr, mx, my);
        ui_fill_rrect(c, rx0, ry0, rx1, ry1, 5.0f * u,
            hot ? UIC(72, 42, 24, 210) : UIC(30, 20, 15, 175), UIC(20, 14, 10, 195), false);
        if ((it->kind == WTrK_Creature) || (it->kind == WTrK_Prisoner))
        {
            const struct CreatureModelConfig *crconf = creature_stats_get(it->cr_model);
            const char *name = crconf ? get_string(crconf->namestr_idx) : thing_model_name(thing_get(it->ref_id));
            snprintf(label, sizeof(label), "%s  (%d)", name, (int)it->cr_level);
            const long spr = get_creature_model_graphics(it->cr_model, CGI_HandSymbol);
            if (spr > 0)
                um_icon_draw(c, spr, rx0 + 4.0f * u, ry0 + 2.0f * u, rx0 + 34.0f * u, ry1 - 2.0f * u, 0.9f, 1.0f);
            ui_text_box(c, UiF_Body, 13.0f * u, rx0 + 38.0f * u, ry0, rx1 - rx0 - 42.0f * u, ry1 - ry0, 0,
                UM_TEXT, 0.0f, true, label);
        } else if (it->kind == WTrK_Gem)
        {
            world_keepsake_display_name(&game.world_keepsakes[my_player_number][it->ref_id], label, sizeof(label));
            wt_draw_gem_diamond(c, rx0 + 18.0f * u, (ry0 + ry1) * 0.5f, 11.0f * u, it->gem_grade);
            ui_text_box(c, UiF_Body, 12.5f * u, rx0 + 36.0f * u, ry0, rx1 - rx0 - 40.0f * u, ry1 - ry0, 0,
                wt_gem_colour(it->gem_grade), 0.0f, true, label);
        }
    }
    ui_canvas_unclip(c);

    /* Column labels above the two 20-slot grids */
    char my_hdr[64], other_hdr[64];
    snprintf(my_hdr, sizeof(my_hdr), "%s", wt_player_name(mine->plyr));
    snprintf(other_hdr, sizeof(other_hdr), "%s", wt_player_name(other->plyr));
    ui_text_box(c, UiF_Body, 14.0f * u, wt_ui.my_grid_r[0], wt_ui.my_grid_r[1] - 24.0f * u,
        wt_ui.my_grid_r[2] - wt_ui.my_grid_r[0], 22.0f * u, 1,
        mine->accepted ? UIC(130, 240, 140, 255) : UM_GOLD, 0.0f, true, my_hdr);
    ui_text_box(c, UiF_Body, 14.0f * u, wt_ui.other_grid_r[0], wt_ui.other_grid_r[1] - 24.0f * u,
        wt_ui.other_grid_r[2] - wt_ui.other_grid_r[0], 22.0f * u, 1,
        other->accepted ? UIC(130, 240, 140, 255) : UM_SOFT, 0.0f, true, other_hdr);

    /* Two 20-slot containers */
    ui_fill_rrect(c, wt_ui.my_grid_r[0], wt_ui.my_grid_r[1], wt_ui.my_grid_r[2], wt_ui.my_grid_r[3], 8.0f * u,
        UIC(14, 10, 8, 225), UIC(10, 7, 6, 235), false);
    ui_stroke_rrect(c, wt_ui.my_grid_r[0], wt_ui.my_grid_r[1], wt_ui.my_grid_r[2], wt_ui.my_grid_r[3], 8.0f * u,
        max(1.0f, u), mine->accepted ? UIC(110, 230, 120, 200) : UIC(180, 134, 92, 120));

    ui_fill_rrect(c, wt_ui.other_grid_r[0], wt_ui.other_grid_r[1], wt_ui.other_grid_r[2], wt_ui.other_grid_r[3], 8.0f * u,
        UIC(14, 10, 8, 225), UIC(10, 7, 6, 235), false);
    ui_stroke_rrect(c, wt_ui.other_grid_r[0], wt_ui.other_grid_r[1], wt_ui.other_grid_r[2], wt_ui.other_grid_r[3], 8.0f * u,
        max(1.0f, u), other->accepted ? UIC(110, 230, 120, 200) : UIC(180, 134, 92, 120));

    /* Draw 20 slots each + track hovered slot for tooltip */
    const struct WorldTradeSlot *hover_slot = NULL;
    for (int i = 0; i < WORLD_TRADE_SLOTS; i++)
    {
        const TbBool hot_m = wt_in(wt_ui.my_slot_r[i], mx, my);
        ui_fill_rrect(c, wt_ui.my_slot_r[i][0], wt_ui.my_slot_r[i][1], wt_ui.my_slot_r[i][2], wt_ui.my_slot_r[i][3], 6.0f * u,
            hot_m ? UIC(64, 38, 22, 220) : UIC(28, 19, 14, 210), UIC(18, 12, 9, 220), false);
        ui_stroke_rrect(c, wt_ui.my_slot_r[i][0], wt_ui.my_slot_r[i][1], wt_ui.my_slot_r[i][2], wt_ui.my_slot_r[i][3], 6.0f * u,
            max(1.0f, u), (wt_ui.dragging && hot_m) ? UIC(255, 215, 110, 230) : UIC(145, 106, 72, 115));
        if (mine->slots[i].kind != WTrK_None)
        {
            wt_draw_slot_content(c, &mine->slots[i], wt_ui.my_slot_r[i], 0.0f, 0.0f, u);
            if (hot_m) hover_slot = &mine->slots[i];
        }

        const TbBool hot_o = wt_in(wt_ui.other_slot_r[i], mx, my);
        ui_fill_rrect(c, wt_ui.other_slot_r[i][0], wt_ui.other_slot_r[i][1], wt_ui.other_slot_r[i][2], wt_ui.other_slot_r[i][3], 6.0f * u,
            hot_o ? UIC(56, 36, 22, 215) : UIC(28, 19, 14, 210), UIC(18, 12, 9, 220), false);
        ui_stroke_rrect(c, wt_ui.other_slot_r[i][0], wt_ui.other_slot_r[i][1], wt_ui.other_slot_r[i][2], wt_ui.other_slot_r[i][3], 6.0f * u,
            max(1.0f, u), UIC(145, 106, 72, 115));
        if (other->slots[i].kind != WTrK_None)
        {
            wt_draw_slot_content(c, &other->slots[i], wt_ui.other_slot_r[i], 0.0f, 0.0f, u);
            if (hot_o) hover_slot = &other->slots[i];
        }
    }

    /* Gold boxes under each grid */
    ui_fill_rrect(c, wt_ui.my_gold_r[0], wt_ui.my_gold_r[1], wt_ui.my_gold_r[2], wt_ui.my_gold_r[3], 6.0f * u,
        UIC(22, 15, 11, 230), UIC(14, 9, 7, 235), false);
    ui_stroke_rrect(c, wt_ui.my_gold_r[0], wt_ui.my_gold_r[1], wt_ui.my_gold_r[2], wt_ui.my_gold_r[3], 6.0f * u,
        max(1.0f, u), wt_ui.gold_focus ? UIC(255, 210, 110, 230) : UIC(165, 124, 84, 130));
    char my_gtxt[32];
    snprintf(my_gtxt, sizeof(my_gtxt), "%s%s", (wt_ui.gold_buf[0] != '\0') ? wt_ui.gold_buf : (wt_ui.gold_focus ? "" : "0"), caret ? "_" : "");
    ui_text_box(c, UiF_Body, 15.0f * u, wt_ui.my_gold_r[0] + 10.0f * u, wt_ui.my_gold_r[1],
        (wt_ui.my_gold_r[2] - wt_ui.my_gold_r[0]) - 20.0f * u, wt_ui.my_gold_r[3] - wt_ui.my_gold_r[1], 0,
        UM_BRIGHT, 0.0f, true, my_gtxt);
    ui_text_box(c, UiF_Head, 14.0f * u, wt_ui.my_gold_r[2] + 8.0f * u, wt_ui.my_gold_r[1],
        62.0f * u, wt_ui.my_gold_r[3] - wt_ui.my_gold_r[1], 0, UM_GOLD, 0.0f, true, world_text("Gold"));

    ui_fill_rrect(c, wt_ui.other_gold_r[0], wt_ui.other_gold_r[1], wt_ui.other_gold_r[2], wt_ui.other_gold_r[3], 6.0f * u,
        UIC(20, 14, 10, 210), UIC(12, 8, 6, 220), false);
    ui_stroke_rrect(c, wt_ui.other_gold_r[0], wt_ui.other_gold_r[1], wt_ui.other_gold_r[2], wt_ui.other_gold_r[3], 6.0f * u,
        max(1.0f, u), UIC(140, 105, 72, 110));
    char oth_gtxt[32];
    snprintf(oth_gtxt, sizeof(oth_gtxt), "%lu", (unsigned long)other->gold);
    ui_text_box(c, UiF_Body, 15.0f * u, wt_ui.other_gold_r[0] + 10.0f * u, wt_ui.other_gold_r[1],
        (wt_ui.other_gold_r[2] - wt_ui.other_gold_r[0]) - 20.0f * u, wt_ui.other_gold_r[3] - wt_ui.other_gold_r[1], 0,
        UM_TEXT, 0.0f, true, oth_gtxt);
    ui_text_box(c, UiF_Head, 14.0f * u, wt_ui.other_gold_r[2] + 8.0f * u, wt_ui.other_gold_r[1],
        62.0f * u, wt_ui.other_gold_r[3] - wt_ui.other_gold_r[1], 0, UM_GOLD, 0.0f, true, world_text("Gold"));

    /* Error message banner (shown to both players if amenity check fails) */
    if (s->error != WtE_None)
    {
        char msg[256];
        snprintf(msg, sizeof(msg), wt_error_text(s->error), wt_player_name(s->error_player));
        ui_text_box(c, UiF_Body, 13.5f * u, wt_ui.my_grid_r[0], wt_ui.btn_acc[1] - 28.0f * u,
            wt_ui.other_grid_r[2] - wt_ui.my_grid_r[0], 24.0f * u, 1, UIC(255, 110, 96, 255), 0.0f, true, msg);
    }

    /* Bottom buttons: ACCEPT (highlighted when local player accepted) and CLOSE */
    um_button(c, &st, wt_ui.btn_acc[0], wt_ui.btn_acc[1], wt_ui.btn_acc[2], wt_ui.btn_acc[3],
        mine->accepted ? UmB_Primary : UmB_Normal,
        mine->accepted ? UmS_Armed : (wt_in(wt_ui.btn_acc, mx, my) ? UmS_Hot : UmS_Normal),
        16.0f * u, mine->accepted ? world_text("Accepted") : world_text("Accept"));
    if (mine->accepted)
    {
        ui_stroke_rrect(c, wt_ui.btn_acc[0], wt_ui.btn_acc[1], wt_ui.btn_acc[2], wt_ui.btn_acc[3],
            8.0f * u, max(2.0f, 2.0f * u), UIC(140, 255, 150, 230));
    }
    um_button(c, &st, wt_ui.btn_close[0], wt_ui.btn_close[1], wt_ui.btn_close[2], wt_ui.btn_close[3],
        UmB_Normal, wt_in(wt_ui.btn_close, mx, my) ? UmS_Hot : UmS_Normal, 16.0f * u, world_text("Close"));

    /* Dragged item floating under cursor */
    if (wt_ui.dragging)
    {
        const float fx = (float)mx - 24.0f * u, fy = (float)my - 24.0f * u;
        if ((wt_ui.drag_item.kind == WTrK_Creature) || (wt_ui.drag_item.kind == WTrK_Prisoner))
        {
            const long spr = get_creature_model_graphics(wt_ui.drag_item.cr_model, CGI_HandSymbol);
            if (spr > 0)
                um_icon_draw(c, spr, fx, fy, fx + 48.0f * u, fy + 48.0f * u, 0.95f, 1.1f);
        } else if (wt_ui.drag_item.kind == WTrK_Gem)
        {
            wt_draw_gem_diamond(c, (float)mx, (float)my, 18.0f * u, wt_ui.drag_item.gem_grade);
        }
    }

    /* Hover tooltip over any offered slot */
    if ((hover_slot != NULL) && !wt_ui.dragging)
    {
        char lines[10][WKS_LINE_BYTES];
        int nlines = 0;
        if ((hover_slot->kind == WTrK_Creature) || (hover_slot->kind == WTrK_Prisoner))
        {
            const struct CreatureModelConfig *crconf = creature_stats_get(hover_slot->cr_model);
            const char *cname = (crconf != NULL) ? get_string(crconf->namestr_idx) : world_text("Creature");
            snprintf(lines[nlines++], WKS_LINE_BYTES, "%s", cname);
            if (hover_slot->kind == WTrK_Prisoner)
                snprintf(lines[nlines++], WKS_LINE_BYTES, "%s", world_text("Prisoner"));
            snprintf(lines[nlines++], WKS_LINE_BYTES, world_text("Level %d"), (int)hover_slot->cr_level);
            snprintf(lines[nlines++], WKS_LINE_BYTES, "%s  %ld / %ld", world_text("Health"),
                (long)hover_slot->cr_health, (long)hover_slot->cr_max_hp);
            const int outstanding = (int)hover_slot->paydays_owed - hover_slot->paydays_advanced;
            if (hover_slot->kind == WTrK_Creature && outstanding)
                snprintf(lines[nlines++], WKS_LINE_BYTES, "%s  %d",
                    outstanding > 0 ? world_text("Unpaid paydays") : world_text("Prepaid paydays"), abs(outstanding));
        } else if (hover_slot->kind == WTrK_Gem)
        {
            struct WorldKeepsakeGem g;
            wt_gem_from_slot(&g, hover_slot);
            world_keepsake_display_name(&g, lines[nlines++], WKS_LINE_BYTES);
            nlines += world_keepsake_lines(&g, &lines[nlines], 10 - nlines);
        }
        if (nlines > 0)
        {
            float tw = 160.0f * u;
            for (int k = 0; k < nlines; k++)
                tw = max(tw, ui_text_width(UiF_Body, (k == 0) ? 14.0f * u : 12.5f * u, 0.0f, lines[k]) + 24.0f * u);
            const float lh = 20.0f * u;
            const float th = 16.0f * u + (float)nlines * lh;
            float tx = (float)mx + 18.0f * u;
            float ty = (float)my + 18.0f * u;
            if (tx + tw > (float)wt_ui.sw - 8.0f) tx = (float)mx - tw - 12.0f * u;
            if (ty + th > (float)wt_ui.sh - 8.0f) ty = (float)wt_ui.sh - th - 8.0f;
            ui_fill_rrect(c, tx, ty, tx + tw, ty + th, 7.0f * u, UIC(18, 12, 9, 244), UIC(10, 7, 5, 248), false);
            ui_stroke_rrect(c, tx, ty, tx + tw, ty + th, 7.0f * u, max(1.0f, u), UIC(230, 180, 110, 200));
            for (int k = 0; k < nlines; k++)
            {
                const UiColour col = (k == 0) ? ((hover_slot->kind == WTrK_Gem) ? wt_gem_colour(hover_slot->gem_grade) : UM_GOLD) : UM_TEXT;
                ui_text_box(c, UiF_Body, (k == 0) ? 14.0f * u : 12.5f * u, tx + 10.0f * u, ty + 8.0f * u + (float)k * lh,
                    tw - 20.0f * u, lh, 0, col, 0.0f, true, lines[k]);
            }
        }
    }

    um_host_painted(&wt_ui.host, t0);
    um_host_show(&wt_ui.host, 0, 0);
    wt_ui.displayed_revision = s->revision;
}

/******************************************************************************/
/* Input Handling */

static void wt_commit_gold(void)
{
    const unsigned long val = (wt_ui.gold_buf[0] != '\0') ? strtoul(wt_ui.gold_buf, NULL, 10) : 0UL;
    const struct Dungeon *d = get_my_dungeon();
    const unsigned long max_g = (!dungeon_invalid(d) && (d->total_money_owned > 0)) ? (unsigned long)d->total_money_owned : 0UL;
    const unsigned long clamped = min(val, max_g);
    if (clamped == 0)
        wt_ui.gold_buf[0] = '\0';
    else
        snprintf(wt_ui.gold_buf, sizeof(wt_ui.gold_buf), "%lu", clamped);
    wt_send_pkt(WTrSub_SetGold, 0, (uint32_t)clamped);
}

TbBool world_trade_ui_inputs(void)
{
    if (!world_trade_ui_open() || netstate_dedicated() ||
        get_local_view_type() == PVT_MapScreen || get_local_map_fade() != PVT_None)
        return false;

    const int mx = GetMouseX(), my = GetMouseY();

    /* Enter while editing an offer belongs to gold. Chat takes subsequent
     * keystrokes before any panel, including Escape and the send key. */
    if (!wt_ui.dragging && !wt_ui.gold_focus && chat_box_trade_inputs())
        return true;

    /* 1. Trade Invite Popup */
    if (wt_invite_popup_open && (wt_my_session(NULL) == NULL))
    {
        wt_layout_invite();
        if (is_key_pressed(KC_ESCAPE, KMod_DONTCARE))
        {
            clear_key_pressed(KC_ESCAPE);
            wt_send_pkt(WTrSub_RefuseInvite, 0, (uint32_t)wt_invite_from);
            wt_invite_popup_open = false;
            return true;
        }
        if (left_button_clicked)
        {
            left_button_clicked = 0;
            if (wt_in(wt_ui.inv_acc, mx, my))
            {
                do_sound_menu_click();
                wt_send_pkt(WTrSub_AcceptInvite, 0, (uint32_t)wt_invite_from);
                wt_invite_popup_open = false;
            } else if (wt_in(wt_ui.inv_ref, mx, my))
            {
                do_sound_menu_click();
                wt_send_pkt(WTrSub_RefuseInvite, 0, (uint32_t)wt_invite_from);
                wt_invite_popup_open = false;
            }
        }
        left_button_released = 0;
        right_button_clicked = 0;
        right_button_released = 0;
        return true;
    }

    /* 2. Full Trade Panel */
    int my_idx = -1;
    const struct WorldTradeSession *s = wt_my_session(&my_idx);
    if (s == NULL)
        return false;
    const struct WorldTradeSide *mine = &s->side[my_idx];
    wt_layout_panel();

    if (is_key_pressed(KC_ESCAPE, KMod_DONTCARE))
    {
        clear_key_pressed(KC_ESCAPE);
        if (wt_ui.gold_focus)
        {
            wt_ui.gold_focus = false;
            return true;
        }
        do_sound_menu_click();
        wt_send_pkt(WTrSub_Close, 0, 0);
        return true;
    }

    /* Gold keyboard input */
    if (wt_ui.gold_focus)
    {
        TbBool changed = false;
        if (is_key_pressed(KC_BACK, KMod_DONTCARE))
        {
            clear_key_pressed(KC_BACK);
            const size_t len = strlen(wt_ui.gold_buf);
            if (len > 0) { wt_ui.gold_buf[len - 1] = '\0'; changed = true; }
        }
        if (is_key_pressed(KC_RETURN, KMod_DONTCARE) || is_key_pressed(KC_NUMPADENTER, KMod_DONTCARE))
        {
            clear_key_pressed(KC_RETURN);
            clear_key_pressed(KC_NUMPADENTER);
            wt_ui.gold_focus = false;
        }
        static const unsigned char digit_keys[10] = {KC_0, KC_1, KC_2, KC_3, KC_4, KC_5, KC_6, KC_7, KC_8, KC_9};
        static const unsigned char numpad_keys[10] = {KC_NUMPAD0, KC_NUMPAD1, KC_NUMPAD2, KC_NUMPAD3, KC_NUMPAD4,
                                                      KC_NUMPAD5, KC_NUMPAD6, KC_NUMPAD7, KC_NUMPAD8, KC_NUMPAD9};
        for (int d = 0; d < 10; d++)
        {
            if (is_key_pressed(digit_keys[d], KMod_NONE) || is_key_pressed(numpad_keys[d], KMod_NONE))
            {
                clear_key_pressed(digit_keys[d]);
                clear_key_pressed(numpad_keys[d]);
                const size_t len = strlen(wt_ui.gold_buf);
                if (len < 9)
                {
                    wt_ui.gold_buf[len] = (char)('0' + d);
                    wt_ui.gold_buf[len + 1] = '\0';
                    changed = true;
                }
            }
        }
        if (changed)
            wt_commit_gold();
    }

    /* Scroll wheel on left list */
    if ((wheel_scrolled_up || wheel_scrolled_down) && wt_in(wt_ui.list_r, mx, my))
    {
        wt_ui.list_scroll += wheel_scrolled_up ? -2 : 2;
        wt_ui.visible_rows = 0; /* Ignore clicks until the new rows have been drawn. */
        wheel_scrolled_up = false;
        wheel_scrolled_down = false;
        clear_key_pressed(KC_MOUSEWHEEL_UP);
        clear_key_pressed(KC_MOUSEWHEEL_DOWN);
    }

    /* Right-click on own slot removes item */
    if (right_button_clicked)
    {
        right_button_clicked = 0;
        for (int i = 0; i < WORLD_TRADE_SLOTS; i++)
        {
            if (wt_in(wt_ui.my_slot_r[i], mx, my) && (mine->slots[i].kind != WTrK_None))
            {
                do_sound_menu_click();
                wt_send_pkt(WTrSub_SetSlot, (uint32_t)i | ((uint32_t)WTrK_None << 8), 0);
                break;
            }
        }
    }

    /* Left click: buttons, tabs, gold box focus, or begin drag */
    if (left_button_clicked)
    {
        left_button_clicked = 0;
        wt_ui.gold_focus = wt_in(wt_ui.my_gold_r, mx, my);
        if (wt_in(wt_ui.btn_acc, mx, my))
        {
            do_sound_menu_click();
            /* An edit can still be in flight when the player clicks Accept. */
            if (strtoul(wt_ui.gold_buf, NULL, 10) != mine->gold)
                wt_commit_gold();
            else if (wt_ui.displayed_revision == s->revision)
                wt_send_pkt(WTrSub_Accept, 0, wt_ui.displayed_revision);
        } else if (wt_in(wt_ui.btn_close, mx, my))
        {
            do_sound_menu_click();
            wt_send_pkt(WTrSub_Close, 0, 0);
        } else
        {
            for (int t = 0; t < 3; t++)
            {
                if (wt_in(wt_ui.tab_r[t], mx, my))
                {
                    do_sound_menu_click();
                    wt_ui.active_tab = t;
                    wt_ui.list_scroll = 0;
                    break;
                }
            }
            /* Begin drag from left list */
            if (wt_in(wt_ui.list_r, mx, my) && wt_ui.list_revision == s->revision &&
                wt_ui.list_tab == wt_ui.active_tab)
            {
                const int r = wt_list_row(mx,my,wt_ui.visible_rows);
                const int idx = wt_ui.list_scroll + r;
                if (r >= 0 && idx < wt_ui.item_count)
                {
                    wt_ui.dragging = true;
                    wt_ui.drag_item = wt_ui.items[idx];
                    wt_ui.drag_from_slot = -1;
                }
            }
            /* Or begin drag from an occupied own slot */
            for (int i = 0; i < WORLD_TRADE_SLOTS; i++)
            {
                if (wt_in(wt_ui.my_slot_r[i], mx, my) && (mine->slots[i].kind != WTrK_None))
                {
                    wt_ui.dragging = true;
                    wt_ui.drag_from_slot = i;
                    wt_ui.drag_item.kind = mine->slots[i].kind;
                    wt_ui.drag_item.cr_model = mine->slots[i].cr_model;
                    wt_ui.drag_item.cr_level = mine->slots[i].cr_level;
                    wt_ui.drag_item.gem_grade = mine->slots[i].gem_grade;
                    wt_ui.drag_item.ref_id = mine->slots[i].ref_id;
                    wt_ui.drag_item.identity = mine->slots[i].kind == WTrK_Gem ? mine->slots[i].gem_id :
                        (uint32_t)mine->slots[i].creation_turn;
                    break;
                }
            }
        }
    }

    /* Left release: drop dragged item onto own slot (or remove if dragged out) */
    if (left_button_released || (!left_button_held && wt_ui.dragging))
    {
        left_button_released = 0;
        if (wt_ui.dragging)
        {
            int dst_slot = -1;
            for (int i = 0; i < WORLD_TRADE_SLOTS; i++)
            {
                if (wt_in(wt_ui.my_slot_r[i], mx, my))
                {
                    dst_slot = i;
                    break;
                }
            }
            if (dst_slot >= 0 && wt_drag_valid(mine))
            {
                do_sound_menu_click();
                wt_send_pkt(WTrSub_SetSlot, (uint32_t)dst_slot | ((uint32_t)wt_ui.drag_item.kind << 8),
                    (uint32_t)wt_ui.drag_item.ref_id);
            } else if (dst_slot < 0 && wt_ui.drag_from_slot >= 0 &&
                wt_ui.displayed_revision == s->revision)
            {
                do_sound_menu_click();
                wt_send_pkt(WTrSub_SetSlot, (uint32_t)wt_ui.drag_from_slot | ((uint32_t)WTrK_None << 8), 0);
            }
            wt_ui.dragging = false;
            wt_ui.drag_from_slot = -1;
        }
    }
    right_button_released = 0;
    return true;
}

#ifdef __cplusplus
}
#endif
