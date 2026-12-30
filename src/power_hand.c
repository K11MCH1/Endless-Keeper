/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file power_hand.c
 *     power_hand support functions.
 * @par Purpose:
 *     Functions to power_hand.
 * @par Comment:
 *     None.
 * @author   Tomasz Lis
 * @date     11 Mar 2010 - 12 May 2010
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "kfx/renderer/RendererManager.h"
#include "power_hand.h"
#include "net_state.h"

#include "globals.h"
#include "bflib_basics.h"
#include "bflib_math.h"
#include "bflib_sprfnt.h"
#include "frontend.h"
#include "bflib_planar.h"
#include "bflib_vidraw.h"
#include "bflib_sound.h"
#include "config_sounds.h"
#include "custom_sprites.h"
#include "magic_powers.h"
#include "power_specials.h"
#include "power_process.h"
#include "player_data.h"
#include "dungeon_data.h"
#include "room_garden.h"
#include "thing_objects.h"
#include "thing_effects.h"
#include "thing_shots.h"
#include "thing_traps.h"
#include "thing_physics.h"
#include "thing_stats.h"
#include "thing_navigate.h"
#include "creature_graphics.h"
#include "creature_instances.h"
#include "creature_states.h"
#include "creature_states_mood.h"
#include "creature_states_combt.h"
#include "creature_states_tresr.h"
#include "creature_states_gardn.h"
#include "config_creature.h"
#include "config_terrain.h"
#include "config_effects.h"
#include "config_powerhands.h"
#include "player_instances.h"
#include "config_players.h"
#include "kjm_input.h"
#include "front_input.h"
#include "frontend.h"
#include "gui_draw.h"
#include "engine_render.h"
#include "sounds.h"
#include "game_legacy.h"
#include "sprites.h"
#include "frontmenu_ingame_tabs.h"

#include "keeperfx.hpp"
#include "local_camera.h"
#include "observer.h"
#include "world_colours.h"
#include "world_ruletest.h"
#include "light_data.h"
#include "front_simple.h"
#include "sprite_recolour.h"
#include "player_utils.h"
#include "world_stream.h"
#include "world_deathmatch.h"
#include "world_misdeeds.h"
#include "world_attract.h"
#include "world_boss.h"
#include "world_undead.h"
#include "world_seek.h"
#include "world_keepsake.h"
#include "world_hand.h"
#include "world_hellhound.h"
#include "world_migrate.h"
#include "world_rivals.h"
#include "world_reaper.h"
#include "world_debug_menu.h"
#include "world_pages.h"
#include "world_ice.h"
#include "world_hand_predict.h"
#include "world_consecrate.h"
#include "bflib_datetm.h"
#include "gui_msgs.h"
#include "world_splash.h"
#include "creature_cube.h"
#include "world_vault.h"
#include "world_ping.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
#ifdef __cplusplus
}
#endif
/******************************************************************************/
float global_hand_scale = 1.0;
float ally_hand_scale = 1.0f;

struct Thing *create_gold_for_hand_grab(struct Thing *thing, long owner)
{
    struct Thing *objtng;
    objtng = INVALID_THING;
    struct Dungeon *dungeon;
    dungeon = get_players_num_dungeon(owner);
    struct PlayerInfo* player = get_player(dungeon->owner);
    struct UserState* ustate = get_acting_user_state(player);
    TbBool pickup_all = !user_state_invalid(ustate) && ustate->pickup_all_gold;
    if (dungeon->gold_hoard_for_pickup != thing->index)
    {
        dungeon->gold_hoard_for_pickup = thing->index;
        GoldAmount gold_req;
        if (pickup_all)
        {
            gold_req = thing->valuable.gold_stored;
        }
        else
        {
            gold_req = thing->valuable.gold_stored / 4 + 1;
        }
        if (gold_req <= 100)
            gold_req = 100;
        dungeon->gold_pickup_amount = gold_req;
    }
    struct Coord3d pos;
    pos.x.val = thing->mappos.x.val;
    pos.y.val = thing->mappos.y.val;
    pos.z.val = thing->mappos.z.val;

    if (pickup_all)
    {
        dungeon->gold_pickup_amount = thing->valuable.gold_stored;
    }

    GoldAmount gold_picked;
    {
        struct Room *room;
        room = get_room_thing_is_on(thing);
        if (!room_is_invalid(room))
            gold_picked = remove_gold_from_hoarde(thing, room, dungeon->gold_pickup_amount);
        else
            gold_picked = 0;
    }
    if (gold_picked > 0)
    {
        objtng = create_object(&pos, ObjMdl_Goldl, game.neutral_player_num, -1);
        if (!thing_is_invalid(objtng))
        {
            objtng->valuable.gold_stored = gold_picked;
            pos.z.val += 128;
            struct Thing *efftng;
            efftng = create_effect_element(&pos, TngEffElm_Price, owner);
            if (!thing_is_invalid(efftng))
                efftng->price_effect.number = gold_picked;
        }
    }
    return objtng;
}

/**
 *
 * @param thing
 * @param plyr_idx
 */
TbBool object_is_pickable_by_hand_for_use(const struct Thing *thing, long plyr_idx)
{
    struct SlabMap *slb;
    if (thing_is_special_box(thing))
    {
        slb = get_slabmap_thing_is_on(thing);
        if ((slabmap_owner(slb) != plyr_idx) || thing_is_dragged_or_pulled(thing))
            return false;
        return true;
    }
    return false;
}


TbBool object_is_pickable_by_hand_to_hold(const struct Thing* thing)
{
    struct ObjectConfigStats* objst = get_object_model_stats(thing->model);
    return flag_is_set(objst->model_flags, OMF_HoldInHand);
}

/**
 * Returns true when object has OMF_HoldInHand flag and is laying on own ground.
 * @param thing
 * @param plyr_idx
 */
TbBool object_is_pickable_by_hand_to_hold_by_player(const struct Thing* thing, long plyr_idx)
{
    struct SlabMap* slb = get_slabmap_thing_is_on(thing);
    if ((slabmap_owner(slb) != plyr_idx) || thing_is_dragged_or_pulled(thing))
        return false;
    return object_is_pickable_by_hand_to_hold(thing);
}

/**
 * @param In a player hand or in limbo (out through hero gate)
  */
TbBool thing_is_picked_up(const struct Thing *thing)
{
    return (((thing->alloc_flags & TAlF_IsInLimbo) != 0) || ((thing->state_flags & TF1_InCtrldLimbo) != 0));
}

TbBool thing_is_picked_up_by_player(const struct Thing *thing, PlayerNumber plyr_idx)
{
    if ((thing->alloc_flags & TAlF_IsInLimbo) == 0)
        return false;
    if (thing_is_in_power_hand_list(thing, plyr_idx))
        return true;
    return thing_is_in_computer_power_hand_list(thing, plyr_idx);
}

TbBool thing_is_picked_up_by_enemy(const struct Thing *thing)
{
    if ((thing->alloc_flags & TAlF_IsInLimbo) == 0)
        return false;
    return !thing_is_in_power_hand_list(thing, thing->owner) && !thing_is_in_computer_power_hand_list(thing, thing->owner) && ((thing->state_flags & TF1_InCtrldLimbo) == 0);
}

/**
 * Returns if a thing can be picked up by players hand.
 * @see can_thing_be_picked_up_by_player()
 * @param player
 * @param thing
 * @return
 */
TbBool thing_is_pickable_by_hand(struct PlayerInfo *player, const struct Thing *thing)
{
    if (!thing_exists(thing))
        return false;
    return can_thing_be_picked_up_by_player(thing, player->id_number);
}

TbBool armageddon_blocks_creature_pickup(const struct Thing *thing, PlayerNumber plyr_idx)
{
    if ((game.armageddon_cast_turn != 0) && (game.conf.rules[game.armageddon_caster_idx].magic.armageddon_count_down + game.armageddon_cast_turn <= get_gameturn())) {
        return true;
    }
    return false;
}

long can_thing_be_picked_up_by_player(const struct Thing *thing, PlayerNumber plyr_idx)
{
    if (world_dormant(thing->owner)) return false;
    if (world_reaper_is(thing)) /* endless: the Heart's Reaper is never picked up */
        return false;
    if (world_consecrate_blocks_thing(plyr_idx, thing))
        return false; /* endless: inside an enemy Monk's Consecrated Ground (2026-12-12) */
    if (flag_is_set(thing->state_flags, TF1_FallingIntoAbyss)) {
        return false;
    }
    if (thing_is_creature(thing) && flag_is_set(get_creature_model_flags(thing), CMF_CannotPickUp)) {
        return false;
    }
    if (thing_is_creature(thing) && thing_pickup_is_blocked_by_hand_rule(thing, plyr_idx)) {
        return false;
    }
    if (thing_is_creature(thing) && creature_is_leaving_and_cannot_be_stopped(thing))
    {
        return false;
    }
    // Some things can be picked not to be placed in hand, but for direct use
    if (thing_is_object(thing))
    {
        if (world_mode_active() && world_seek_item(thing))
            return thing_revealed(thing,plyr_idx);
        const PlayerNumber reward = world_reward_owner(thing);
        if (reward != PLAYER_NONE)
        {
            const PlayerNumber ground = slabmap_owner(get_slabmap_thing_is_on(thing));
            return reward == plyr_idx && !thing_is_dragged_or_pulled(thing) && !thing_is_picked_up(thing) &&
                (ground == plyr_idx || players_are_mutual_allies(plyr_idx, ground)) &&
                subtile_revealed(thing->mappos.x.stl.num, thing->mappos.y.stl.num, plyr_idx);
        }
        if (world_mode_active() && world_keepsake_gem_grade(thing) > 0)
        {
            if (thing_is_dragged_or_pulled(thing) || thing_is_picked_up(thing) || world_boss_blocks_pickup(thing, plyr_idx))
                return false;
            /* Private arena prizes have no claimable ground. Ordinary gems
             * need the keeper's land even when the gem itself is neutral. */
            return world_boss_loot_owner(thing) == plyr_idx ||
                (slabmap_owner(get_slabmap_thing_is_on(thing)) == plyr_idx &&
                 subtile_revealed(thing->mappos.x.stl.num, thing->mappos.y.stl.num, plyr_idx) &&
                 (is_neutral_thing(thing) || thing->owner == plyr_idx));
        }
        if (world_mode_active() && world_boss_loot_owner(thing) != PLAYER_NONE)
            return world_boss_loot_owner(thing) == plyr_idx;
        if (object_is_pickable_by_hand_for_use(thing, plyr_idx))
            return true;
        if (object_is_pickable_by_hand_to_hold_by_player(thing, plyr_idx))
            return true;
        /* endless worlds (2026-11-10): a spellbook or a special box is picked up, or used, only where it lies on the
           player's own ground (claimed floor or a room). The hand's power would take the player's own ones wherever
           the player sees them: an ally's dungeon too, now that a party's allies see what each other sees. */
        if (world_mode_active() && (thing_is_spellbook(thing) || thing_is_special_box(thing)))
            return false;
    }
    // Other things are pickable only for placing in hand
    return can_cast_spell(plyr_idx, PwrK_HAND, thing->mappos.x.stl.num, thing->mappos.y.stl.num, thing, CastChk_Default);
}

/** endless worlds (2026-12-11, a player: "with these flies, I can pick one up but the other three can't"): the
 *  Creatures list's pick of a player's own creature on ground this machine doesn't hold. A joined game (single player's
 *  too, on its built-in server, since release 26) holds the map only round its view and its heart, so a creature
 *  scouting farther stood on ground "not revealed" here and the list skipped it. Such a creature passes every check but
 *  the ground's; the world's machine checks the pickup again with the whole map (PckA_UsePwrHandPick: use_power_hand,
 *  the power's final cast check). Where the ground is held, as on the world's machine always, this is false and the
 *  stock check alone decides. */
/* "Too far away" (2026-12-12, the user: "Give an error message if any creature is too far for possessing or picking
   up at the messages area, top screen. I noticed this is becoming a prevalent issue"): this machine remembers the last
   pickup and possession it asked the world for; when neither has happened a few seconds later and the creature stands
   where this machine holds no ground (or it is not on this machine at all), the top of the screen says why. */
#define WFAR_WAIT_MS 2500
static struct {
    ThingIndex idx;
    GameTurn born;
    int kind;                 /* 1 pick up, 2 possess */
    unsigned long at;         /* when asked (real time, ms) */
    ThingModel model;
} wfar;

static TbBool wfar_far(const struct Thing *thing)
{
    if (!thing_exists(thing))
        return true; /* (not on this machine at all) */
    return (wp_page_of_subtile(thing->mappos.x.stl.num, thing->mappos.y.stl.num) == NULL);
}

void world_far_ask(PlayerNumber plyr_idx, const struct Thing *thing, int kind)
{
    if (!world_mode_active() || netstate_dedicated() || !is_my_player_number(plyr_idx) || thing_is_invalid(thing))
        return;
    wfar.idx = thing->index;
    wfar.born = thing->creation_turn;
    wfar.kind = kind;
    wfar.at = (unsigned long)LbTimerClock();
    wfar.model = thing->model;
}

void world_far_ask_index(PlayerNumber plyr_idx, ThingIndex idx, int kind)
{
    const struct Thing *thing = thing_get(idx);
    if (!thing_is_invalid(thing) && thing_exists(thing))
    {
        world_far_ask(plyr_idx, thing, kind);
        return;
    }
    if (!world_mode_active() || netstate_dedicated() || !is_my_player_number(plyr_idx) || (idx == 0))
        return;
    /* (not on this machine: asked all the same, the world decides) */
    wfar.idx = idx;
    wfar.born = 0;
    wfar.kind = kind;
    wfar.at = (unsigned long)LbTimerClock();
    wfar.model = 0;
}

/** Each frame: an unanswered pickup or possession of a far creature says so. */
void world_far_tick(void)
{
    /* (it runs with the dungeon view's inputs: a gap - in a creature, on the map - drops what was asked before it) */
    static unsigned long last_tick = 0;
    const unsigned long tick_now = (unsigned long)LbTimerClock();
    {
        /* test switch KFX_WORLD_FARTEST=T (2026-12-12): at T this machine asks to pick up a creature it doesn't hold (the
           last thing slot): the message should come 2.5 s later */
        static long far_at = -2;
        if (far_at == -2)
        {
            const char *v = getenv("KFX_WORLD_FARTEST");
            far_at = (v != NULL) ? atol(v) : -1;
        }
        if ((far_at >= 0) && ((long)game.play_gameturn >= far_at))
        {
            far_at = -1;
            last_tick = tick_now;
            world_far_ask_index(my_player_number, THINGS_COUNT - 1, 1);
            SYNCLOG("World: far test: asked to pick up thing %d (not here)", (int)(THINGS_COUNT - 1));
        }
    }
    if (tick_now - last_tick > 1000UL)
        wfar.idx = 0;
    last_tick = tick_now;
    if ((wfar.idx == 0) || !world_mode_active())
        return;
    const PlayerNumber me = my_player_number;
    struct Thing *thing = thing_get(wfar.idx);
    const TbBool same = !thing_is_invalid(thing) && thing_exists(thing) && ((wfar.born == 0) || (thing->creation_turn == wfar.born));
    TbBool done = false;
    if (wfar.kind == 1)
        done = same && power_hand_contains(thing, me);
    else
    {
        const struct PlayerInfo *player = get_my_player();
        done = (get_local_view_type() == PVT_CreatureContrl) ||
            ((player != NULL) && (get_acting_user_state(player)->controlled_thing_idx == wfar.idx));
    }
    if (done)
    {
        wfar.idx = 0;
        return;
    }
    if ((unsigned long)LbTimerClock() - wfar.at < WFAR_WAIT_MS)
        return;
    const TbBool far = !same || wfar_far(thing);
    if (far)
    {
        const ThingModel model = same ? thing->model : wfar.model;
        char subject[192], text[512];
        if (model > 0)
            snprintf(subject, sizeof(subject), world_text("Your %s"), world_misdeeds_kind_name(model));
        else
            snprintf(subject, sizeof(subject), "%s", world_text("That creature"));
        snprintf(text, sizeof(text), (wfar.kind == 1)
            ? world_text("%s is too far away to pick up. Move your view closer to it first.")
            : world_text("%s is too far away to possess. Move your view closer to it first."), subject);
        message_add(MsgType_Blank, 0, text);
        SYNCLOG("World: the %s asked for (index %d) is too far away to %s here", (model > 0) ? creature_code_name(model) : "creature",
            (int)wfar.idx, (wfar.kind == 1) ? "pick up" : "possess");
    }
    wfar.idx = 0;
}

TbBool world_pick_own_creature_off_map(const struct Thing *thing, PlayerNumber plyr_idx)
{
    if (!world_mode_active() || !thing_is_creature(thing) || (thing->owner != plyr_idx))
        return false;
    if (wp_page_of_subtile(thing->mappos.x.stl.num, thing->mappos.y.stl.num) != NULL)
        return false; /* (its ground is here: the stock check decided) */
    if (world_reaper_is(thing) || flag_is_set(thing->state_flags, TF1_FallingIntoAbyss) ||
        flag_is_set(get_creature_model_flags(thing), CMF_CannotPickUp) || thing_pickup_is_blocked_by_hand_rule(thing, plyr_idx) ||
        creature_is_leaving_and_cannot_be_stopped(thing))
        return false;
    return is_power_available(plyr_idx, PwrK_HAND) && can_cast_power_on_thing(plyr_idx, thing, PwrK_HAND);
}

TbBool can_thing_be_picked_up2_by_player(const struct Thing *thing, PlayerNumber plyr_idx)
{
    unsigned char state;

    if(!thing_is_creature(thing))
    {
        return (thing_is_object(thing) && object_is_pickable_by_hand_for_use(thing, plyr_idx));
    }
    if ( (game.armageddon_cast_turn > 0) && ( (game.conf.rules[game.armageddon_caster_idx].magic.armageddon_count_down + game.armageddon_cast_turn) <= get_gameturn()) )
    {
        return false;
    }
    if ( (thing->active_state == CrSt_CreatureUnconscious) || ((thing->alloc_flags & TAlF_IsInLimbo) != 0) || ((thing->state_flags & TF1_InCtrldLimbo) != 0) || (thing->health <= 0) )
    {
        return false;
    }

    if (thing->active_state == CrSt_MoveToPosition)
    {
        state = thing->continue_state;
    }
    else
    {
        state = thing->active_state;
    }

    if ( (state == CrSt_CreatureSacrifice) || (state == CrSt_CreatureBeingSacrificed)
        || (state == CrSt_CreatureBeingSummoned) || (state == CrSt_LeavesBecauseOwnerLost))
    {
        return false;
    }
    else
    {
        return (thing->owner == plyr_idx);
    }
}

struct Thing *process_object_being_picked_up(struct Thing *thing, PlayerNumber plyr_idx)
{
    struct Thing *picktng = INVALID_THING;
    struct Coord3d pos;
    struct PowerConfigStats *powerst;
    long i;

    if (object_is_gold_pile(thing))
    {
        i = thing->valuable.gold_stored;
        if (i != 0)
        {
            pos.x.val = thing->mappos.x.val;
            pos.y.val = thing->mappos.y.val;
            pos.z.val = thing->mappos.z.val + 128;
            create_price_effect(&pos, thing->owner, i);
        }
        powerst = get_power_model_stats(PwrK_PICKUPGOLD);
        thing_play_sample(thing, powerst->select_sound_idx, NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
        picktng = thing;
    }
    else if (thing_is_mature_food(thing))
    {
        i = UNSYNC_RANDOM(3);
        powerst = get_power_model_stats(PwrK_PICKUPFOOD);
        thing_play_sample(thing, powerst->select_sound_idx + i, NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
        set_thing_draw(thing, 122, 256, -1, -1, 0, ODC_Default);
        remove_food_from_food_room_if_possible(thing);
        picktng = thing;
    }
    else if (object_is_gold_hoard(thing))
    {
        picktng = create_gold_for_hand_grab(thing, plyr_idx);
    }
    else if (object_is_pickable_by_hand_to_hold(thing))
    {
            picktng = thing;
    }
    else
    {
        ERRORLOG("Picking up invalid object");
    }
    return picktng;
}

void set_power_hand_graphic(NetUserId user, long HandAnimationID)
{
    struct UserState *ustate = get_user_state(user);
    if (user_state_invalid(ustate)) {
        // (computer keepers have no hand animation)
        return;
    }
    if (ustate->hand_animation_until_turn >= get_gameturn())
    {
        if ((HandAnimationID == HndA_Slap) || (HandAnimationID == HndA_SideSlap))
          ustate->hand_animation_until_turn = 0;
    }
    if (ustate->hand_animation_until_turn < get_gameturn())
    {
        if ((ustate->hand_animationId != HandAnimationID) || (HandAnimationID == HndA_Pickup))
        {
            ustate->hand_animationId = HandAnimationID;
            struct Thing *thing = thing_get(ustate->hand_thing_idx);
            const struct PlayerInfo *player = get_user_player(user);
            int32_t anim_idx = game.conf.power_hand_conf.pwrhnd_cfg_stats[player->hand_idx].anim_idx[HandAnimationID];
            short anim_speed = game.conf.power_hand_conf.pwrhnd_cfg_stats[player->hand_idx].anim_speed[HandAnimationID];
            if ((HandAnimationID == HndA_Hover) || (HandAnimationID == HndA_HoldGold))
            {
                set_thing_draw(thing, anim_idx, anim_speed, game.conf.crtr_conf.sprite_size, 0, 0, ODC_Default);
            }
            else
            {
                set_thing_draw(thing, anim_idx, anim_speed, game.conf.crtr_conf.sprite_size, 1, 0, ODC_Default);
            }
        }
    }
}

/* The original Hand stays in Dungeon, including its save fields. Only a shared
 * Keeper has a second one. Commands and drawing use one Hand. Creature lifetime
 * (death, a change of model, Armageddon) must look in both. */
struct HandSlots {
    ThingIndex *items;
    unsigned char *count;
};

static struct HandSlots keeper_hand(PlayerNumber p)
{
    struct Dungeon *dungeon = get_dungeon(p);
    return (struct HandSlots){dungeon->things_in_hand, &dungeon->num_things_in_hand};
}

static struct HandSlots partner_hand(NetUserId user)
{
    return (struct HandSlots){game.hh_items[user], &game.hh_count[user]};
}

static struct HandSlots active_hand(PlayerNumber p)
{
    if (hh_shared(p)) {
        const NetUserId user = get_acting_user(get_player(p));
        if (hh_guest(user))
            return partner_hand(user);
    }
    return keeper_hand(p);
}

int power_hand_count(PlayerNumber plyr_idx)
{
    return *active_hand(plyr_idx).count;
}

ThingIndex power_hand_item(PlayerNumber plyr_idx, int slot)
{
    const struct HandSlots hand = active_hand(plyr_idx);
    return (slot >= 0 && slot < *hand.count && slot < MAX_THINGS_IN_HAND) ? hand.items[slot] : 0;
}

TbBool power_hand_is_empty(const struct PlayerInfo *player)
{
    return power_hand_count(player->id_number) == 0;
}

TbBool power_hand_is_hovering(NetUserId user)
{
    return get_user_thing_under_hand(user) > 0;
}

/** How many things the keeper's Hand can hold now (endless worlds: it grows with the player level). */
static int hand_capacity(PlayerNumber plyr_idx)
{
    return world_hand_capacity(plyr_idx, game.conf.rules[plyr_idx].gameplay.max_things_in_hand);
}

/** How far the hand list is walked when taking things out of it: in endless worlds the whole list, so things held
 *  while the Hand was bigger (before a "Start again") are never lost track of. */
static int hand_list_limit(PlayerNumber plyr_idx)
{
    return world_mode_active() ? MAX_THINGS_IN_HAND : hand_capacity(plyr_idx);
}

TbBool power_hand_is_full(const struct PlayerInfo *player)
{
    return power_hand_count(player->id_number) >= hand_capacity(player->id_number);
}

struct Thing *get_first_thing_in_power_hand(const struct PlayerInfo *player)
{
    return thing_get(power_hand_item(player->id_number, 0));
}

static int hand_index(struct HandSlots hand, ThingIndex idx)
{
    for (int i = 0; i < *hand.count && i < MAX_THINGS_IN_HAND; ++i)
        if (hand.items[i] == idx)
            return i;
    return -1;
}

static TbBool remove_hand_slot(struct HandSlots hand, PlayerNumber p, int slot)
{
    int n = min(*hand.count, hand_list_limit(p));
    if (slot < 0 || slot >= n)
        return false;
    for (int i = slot; i < n - 1; ++i)
        hand.items[i] = hand.items[i + 1];
    hand.items[n - 1] = 0;
    *hand.count = n - 1;
    return true;
}

TbBool remove_first_thing_from_power_hand_list(PlayerNumber plyr_idx)
{
    return remove_hand_slot(active_hand(plyr_idx), plyr_idx, 0);
}

static struct HandSlots holding_hand(PlayerNumber p, ThingIndex idx)
{
    if (hh_shared(p))
        for (NetUserId u = 1; u < MAX_NET_USERS; ++u)
            if (game.hh_keeper[u] == p + 1 && hand_index(partner_hand(u), idx) >= 0)
                return partner_hand(u);
    return keeper_hand(p);
}

TbBool remove_thing_from_power_hand_list(struct Thing *thing, PlayerNumber plyr_idx)
{
    const struct HandSlots hand = holding_hand(plyr_idx, thing->index);
    return remove_hand_slot(hand, plyr_idx, hand_index(hand, thing->index));
}

/** Puts a thing into player's power hand list without any further processing.
 * Originally was named dump_thing_in_power_hand().
 * @param thing
 * @param plyr_idx
 * @return
 */
TbBool insert_thing_into_power_hand_list(struct Thing *thing, PlayerNumber plyr_idx)
{
    const struct HandSlots hand = active_hand(plyr_idx);
    long i;
    struct PowerConfigStats *powerst;
    if (*hand.count >= hand_capacity(plyr_idx) || (hh_shared(plyr_idx) && thing_is_in_power_hand_list(thing, plyr_idx)))
      return false;
    // Move all things in list up, to free position 0
    for (i = hand_capacity(plyr_idx)-1; i > 0; i--)
    {
      hand.items[i] = hand.items[i-1];
    }
    (*hand.count)++;
    hand.items[0] = thing->index;
    powerst = get_power_model_stats(PwrK_HAND);
    thing_play_sample(thing, powerst->select_sound_idx, NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
    if (thing->class_id == TCls_Creature) {
        remove_all_traces_of_combat(thing);
    }
    if (thing->class_id == TCls_Creature)
    {
        powerst = get_power_model_stats(PwrK_PICKUPCRTR);
        thing_play_sample(thing, powerst->select_sound_idx, NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
        play_player_creature_sound(plyr_idx, thing, CrSnd_Hang, 3, 1, false); /* D26: the keeper's own machine, online too */
    }
    thing->holding_player = plyr_idx;
    return true;
}

TbBool power_hand_contains(const struct Thing *thing, PlayerNumber plyr_idx)
{
    return hand_index(active_hand(plyr_idx), thing->index) >= 0;
}

TbBool thing_is_in_power_hand_list(const struct Thing *thing, PlayerNumber plyr_idx)
{
    return hand_index(holding_hand(plyr_idx, thing->index), thing->index) >= 0;
}

void replace_held_thing(const struct Thing *old, ThingIndex replacement, PlayerNumber plyr_idx)
{
    const struct HandSlots hand = holding_hand(plyr_idx, old->index);
    const int slot = hand_index(hand, old->index);
    if (slot >= 0)
        hand.items[slot] = replacement;
}

void place_thing_in_limbo(struct Thing *thing)
{
    remove_thing_from_mapwho(thing);
    if (thing->light_id != 0)
    {
        light_delete_light(thing->light_id);
        thing->light_id = 0;
    }
    thing->rendering_flags |= TRF_Invisible;
    thing->alloc_flags |= TAlF_IsInLimbo;
}

void remove_thing_from_limbo(struct Thing *thing)
{
    thing->alloc_flags &= ~TAlF_IsInLimbo;
    thing->rendering_flags &= ~TRF_Invisible;
    place_thing_in_mapwho(thing);
}

static void draw_gripped_creature(struct Thing *held, int32_t cursor_x, int32_t cursor_y,
    long spr, long frame, long size, float scale)
{
    struct PickedUpOffset *pickoffs = get_creature_picked_up_offset(held);
    const int32_t inputpos_x = cursor_x + scale_ui_value(pickoffs->delta_x*scale);
    const int32_t inputpos_y = cursor_y + scale_ui_value(pickoffs->delta_y*scale);
    struct CreatureModelConfig* crconf = creature_stats_get(held->model);
    if (crconf->transparency_flags == TRF_Transpar_8)
    {
        RendererAddDrawFlags(Lb_SPRITE_TRANSPAR8);
        RendererClearDrawFlags(Lb_SPRITE_REMAP);
    }
    else if (crconf->transparency_flags == TRF_Transpar_4)
    {
        RendererAddDrawFlags(Lb_SPRITE_TRANSPAR4);
        RendererClearDrawFlags(Lb_SPRITE_REMAP);
    }
    else if (crconf->transparency_flags == TRF_Transpar_Alpha)
    {
        EngineSpriteDrawUsingAlpha = 1;
        RendererAddDrawFlags(Lb_SPRITE_ALPHA_ADDITIVE);
        RendererClearDrawFlags(Lb_SPRITE_REMAP);
    }
    else if (world_creature_skin_remap(held, 32) != NULL)
    {
        RendererAddDrawFlags(Lb_SPRITE_REMAP); /* endless: the Sahuagin's blue-grey skin */
        lbSpriteReMapPtr = (unsigned char *)world_creature_skin_remap(held, 32);
    }
    if (!creature_model_draw_held(held, inputpos_x / pixel_size, inputpos_y / pixel_size, size))
        draw_held_creature_sprite(held, inputpos_x / pixel_size, inputpos_y / pixel_size,
                (unsigned short)spr, (unsigned char)frame, size);
}

/** A joined game: the Hand as this machine predicts it right after a pick-up or a drop (world_hand_predict.c), drawn as
 *  the real Hand draws a held creature (or an empty Hand). False: draw the real Hand. */
static TbBool draw_power_hand_predicted(const struct PlayerInfo *player, const struct UserState *ustate,
    int32_t cursor_x, int32_t cursor_y)
{
    struct Thing *held = NULL;
    long spr = 0, frame = 0, age_ms = 0;
    if (!world_hand_predict_hand(&held, &spr, &frame, &age_ms) || (ustate->work_state != PSt_CtrlDungeon))
        return false;
    const long size = scale_ui_value(64*global_hand_scale);
    const struct PowerHandConfigStats *hcfg = &game.conf.power_hand_conf.pwrhnd_cfg_stats[player->hand_idx];
    /* the Hand's picture (the server may not have made the Hand's own thing yet: it does when the Hand is over
       something): only its sprite and frame are taken from this */
    struct Thing hand;
    memset(&hand, 0, sizeof(hand));
    if (held == NULL)
    {
        /* the last thing just left the Hand: the open Hand */
        set_thing_draw(&hand, hcfg->anim_idx[HndA_Hover], hcfg->anim_speed[HndA_Hover], -1, 0, 0, ODC_Default);
        if (hand.max_frames > 0)
            hand.current_frame = (unsigned char)((age_ms / 50) % hand.max_frames);
        RendererSubmitKeeperHandSprite(cursor_x+scale_ui_value(60*global_hand_scale), cursor_y+scale_ui_value(40*global_hand_scale),
              hand.anim_sprite, 0, hand.current_frame, size, RendererGetDrawFlags());
        return true;
    }
    if (!thing_is_creature(held) || creature_under_spell_effect(held, CSAfF_Chicken))
        return false; /* (gold, food, a chicken: the real Hand) */
    if (age_ms < WORLD_HAND_PREDICT_GRAB_MS)
    {
        /* first the grab, played once, where single player draws it (the creature still on the floor beneath) */
        set_thing_draw(&hand, hcfg->anim_idx[HndA_Pickup], hcfg->anim_speed[HndA_Pickup], -1, 1, 0, ODC_Default);
        if (hand.max_frames > 0)
            hand.current_frame = (unsigned char)min((long)hand.max_frames - 1, age_ms / 50);
        RendererSubmitKeeperHandSprite(cursor_x+scale_ui_value(60*global_hand_scale), cursor_y+scale_ui_value(40*global_hand_scale),
              hand.anim_sprite, 0, hand.current_frame, size, RendererGetDrawFlags());
        draw_mini_things_in_hand(cursor_x+scale_ui_value(60*global_hand_scale), cursor_y);
        return true;
    }
    age_ms -= WORLD_HAND_PREDICT_GRAB_MS; /* (the hold's animation from its start) */
    draw_gripped_creature(held,cursor_x,cursor_y,spr,frame,size,global_hand_scale);
    RendererSetDrawFlags(observer_watched_cursor_draw_flags());
    EngineSpriteDrawUsingAlpha = 0;
    /* the Hand closed round it (the stock hold, played once) */
    set_thing_draw(&hand, hcfg->anim_idx[HndA_Hold], hcfg->anim_speed[HndA_Hold], -1, 1, 0, ODC_Default);
    if (hand.max_frames > 0)
        hand.current_frame = (unsigned char)min((long)hand.max_frames - 1, age_ms / 50);
    RendererSubmitKeeperHandSprite(cursor_x+scale_ui_value(58*global_hand_scale), cursor_y+scale_ui_value(6*global_hand_scale),
            hand.anim_sprite, 0, hand.current_frame, size, RendererGetDrawFlags());
    draw_mini_things_in_hand(cursor_x+scale_ui_value(60*global_hand_scale), cursor_y);
    return true;
}

/* The renderer retains RGB rows. Share immutable rows between allies with
 * the same display shade, including after switching worlds or viewers. */
static unsigned char *allied_hand_remap(PlayerNumber owner)
{
    static struct HandTint {
        uint8_t tint[3], remap[256], rgb[768];
    } rows[PLAYERS_MAX + COLOURS_COUNT];
    static int count = COLOURS_COUNT; /* one guaranteed slot per family across world changes */
    uint8_t tint[3];
    if (!world_display_colour_rgb(owner,tint,tint+1,tint+2))
        return NULL;
    const int family = world_display_colour(owner);
    for (int j = 0; j < count; ++j)
        if (!memcmp(rows[j].tint,tint,3))
            return rows[j].remap;
    if (count >= PLAYERS_MAX + COLOURS_COUNT && rows[family].remap[0])
        return rows[family].remap;
    const int slot = rows[family].remap[0] ? count++ : family;
    struct HandTint *row = &rows[slot];
    memcpy(row->tint,tint,3);
    uint8_t mask[256] = {0};
    for (int i = 1; i < 256; ++i)
    {
        const unsigned char *src = engine_palette + 3*i;
        const int value = max(src[0],max(src[1],src[2]));
        const int shine = min(src[0],min(src[1],src[2]));
        unsigned char *dst = row->rgb + 3*i;
        for (int k = 0; k < 3; ++k)
            dst[k] = (tint[k] * value + (255-tint[k]) * shine / 2) / 63;
        row->remap[i] = LbPaletteFindColour(engine_palette,dst[0]/4,dst[1]/4,dst[2]/4);
        mask[i] = 1;
    }
    row->remap[0] = 0x80 + slot; /* transparent index distinguishes similar palette tables */
    sprite_recolour_register_rgb(row->remap,mask,row->rgb);
    return row->remap;
}

/* Keep the collection on screen even when the pointer is against an edge.
 * Held objects do not contribute to the creature count. */
static int draw_allied_creatures(struct HandSlots slots, int x, int y, int size, int cell, int *icons)
{
    ThingModel models[MAX_THINGS_IN_HAND];
    int count = 0;
    for (int i=0; i<min(*slots.count,MAX_THINGS_IN_HAND); ++i) {
        struct Thing *t = thing_get(slots.items[i]);
        if (thing_exists(t) && thing_is_creature(t) && (t->alloc_flags & TAlF_IsInLimbo))
            models[count++] = t->model;
    }
    if (!count) return 0;
    const int cols = min(8,count), rows = (count+cols-1)/cols;
    const int width = (cols+2)*cell;
    /* Only position follows the Hand. Above its knuckles, or beside it
     * when there isn't enough room between the cursor and the top edge. */
    int left = x+size/2-cols*cell/2, top = y-size*4/5-rows*cell;
    if (top<0) {
        left = x+size+cell/2;
        if (left+width>MyScreenWidth) left = x-size/2-width;
        top = y;
    }
    left = clamp(left,0,MyScreenWidth-width);
    top = clamp(top,0,MyScreenHeight-rows*cell);
    for (int i=0; i<count; ++i) {
        /* The tiny Hand symbols have wide transparent borders. Use the
         * creature panel portraits so the face fills its HUD slot. */
        const long portrait = get_creature_model_graphics(models[i],CGI_QuerySymbol);
        const struct TbSprite *icon = portrait>0 ? get_button_sprite_for_player(portrait,my_player_number) : NULL;
        if (!icon || !icon->SWidth || !icon->SHeight) {
            const long symbol = get_creature_model_graphics(models[i],CGI_HandSymbol);
            if (symbol<=0) continue;
            icon = get_panel_sprite(symbol);
        }
        if (!icon || !icon->SWidth || !icon->SHeight) continue;
        const int w = max(1,icon->SWidth), h = max(1,icon->SHeight);
        const int dw = max(1,(cell-2)*w/max(w,h)), dh = max(1,(cell-2)*h/max(w,h));
        LbSpriteDrawScaled(left+(i%cols)*cell+(cell-dw)/2,top+(i/cols)*cell+(cell-dh)/2,icon,dw,dh);
        ++*icons;
    }
    const struct TbSpriteSheet *font = lbFontPtr;
    LbTextSetFont(winfont);
    const int units = max(1,16*cell/max(1,LbTextLineHeight()));
    LbTextDrawResizedFmt(left+cols*cell+cell/8,top,units,"%d",count);
    LbTextSetFont(font);
    return count;
}

void draw_allied_hands(void)
{
    if (!world_mode_active() || !engine_palette || netstate_dedicated() || world_attract_active() || observer_is_active() ||
        get_local_view_type() != PVT_DungeonTop || game.small_map_state == 2 || local_state.display_needs_update ||
        my_player_number >= PLAYERS_COUNT || a_menu_window_is_active())
        return;
    const struct Camera *cam = get_local_active_camera();
    if (!cam) return;
    for (NetUserId user = 0; user < MAX_NET_USERS; ++user)
    {
        const struct UserState *u = &game.user_states[user];
        const PlayerNumber p = u->player_id;
        const struct HellhoundMember *m = &game.hh_members[user];
        const TbBool teammate = p == my_player_number && user != get_local_user() && m->state == HH_Playing &&
            hh_in_team(get_local_user()) && m->session == game.hh_members[get_local_user()].session;
        if (p < 0 || p >= PLAYERS_COUNT || !u->mouse_on_map || u->view_type != PVT_DungeonTop ||
            (!teammate && (p == my_player_number || !players_are_mutual_allies(my_player_number,p))))
            continue;
        const struct PlayerInfo *player = get_player(p);
        if (!player_exists(player) || player_is_placeholder(player) || (player->allocflags & PlaF_CompCtrl) ||
            player->hand_idx >= NUM_VARIANTS || !light_is_light_allocated(u->cursor_light_idx))
            continue;
        /* Cursor lights carry full world coordinates, including height.
         * A friend can point into our fog before we have the terrain page. */
        const struct Light *light = &game.lish.lights[u->cursor_light_idx];
        struct Coord3d pos = light->mappos;
        if (!(light->flags & LgtF_CanTurnOff) || !(light->flags & LgtF_NeverCached) ||
            abs(pos.x.val - cam->mappos.x.val) > 256 * COORD_PER_SLB ||
            abs(pos.y.val - cam->mappos.y.val) > 256 * COORD_PER_SLB)
            continue;
        const int dx = light->previous_mappos.x.val - pos.x.val;
        const int dy = light->previous_mappos.y.val - pos.y.val;
        if (!light->reset_interpolation && abs(dx) < 8 * COORD_PER_SLB && abs(dy) < 8 * COORD_PER_SLB)
        {
            pos.x.val += (int)interpolate(dx,0);
            pos.y.val += (int)interpolate(dy,0);
            pos.z.val = (int)interpolate(light->previous_mappos.z.val,pos.z.val);
        }
        int32_t x,y;
        if (!map_to_screen(&pos,&x,&y)) continue;
        const struct PowerHandConfigStats *skin = &game.conf.power_hand_conf.pwrhnd_cfg_stats[player->hand_idx];
        const struct Thing *hand = thing_get(u->hand_thing_idx);
        const TbBool live = thing_exists(hand) && hand->owner == p && hand->class_id == TCls_Object &&
            hand->model == ObjMdl_PowerHand && u->hand_animationId >= 0 && u->hand_animationId < NUM_ANIMS_PER_VARIANT;
        /* A shared Keeper can have several cursors, each holding different creatures. */
        const struct HandSlots slots = hh_guest(user) ? partner_hand(user) : keeper_hand(p);
        const int pose = live ? u->hand_animationId : (*slots.count ? HndA_Hold : HndA_Hover);
        const unsigned short anim = skin->anim_idx[pose];
        const int frames = keepersprite_frames(anim);
        if (!frames) continue;
        const int frame = live && hand->anim_sprite == anim ? hand->current_frame % frames :
            (pose == HndA_Hold ? frames-1 : (int)((get_gameturn() * (unsigned)max(1,skin->anim_speed[pose]) / 256) % frames));
        unsigned char *saved = lbSpriteReMapPtr;
        const TbDrawFlagsMask flags = RendererGetDrawFlags();
        unsigned char *remap = allied_hand_remap(teammate ? m->home : p);
        if (!remap) continue;
        const long size = scale_ui_value(64 * ally_hand_scale);
        struct Thing *held = thing_get(*slots.count ? slots.items[0] : 0);
        const TbBool creature = *slots.count && thing_exists(held) && thing_is_creature(held) &&
            (held->alloc_flags & TAlF_IsInLimbo);
        if (creature) {
            RendererSetDrawFlags(0);
            if (creature_under_spell_effect(held,CSAfF_Chicken))
                RendererSubmitKeeperHandSprite((x+scale_ui_value(11*ally_hand_scale))/pixel_size,
                    (y+scale_ui_value(56*ally_hand_scale))/pixel_size,held->anim_sprite,0,held->current_frame,size,0);
            else
                draw_gripped_creature(held,x,y,held->anim_sprite,held->current_frame,size,ally_hand_scale);
            EngineSpriteDrawUsingAlpha = 0;
        }
        lbSpriteReMapPtr = remap;
        RendererSetDrawFlags(Lb_SPRITE_REMAP);
        /* Scale the hotspot offsets with the sprite so the fingertip stays on the same tile. */
        const int sx = x + scale_ui_value(60 * ally_hand_scale);
        const int sy = y + scale_ui_value((pose == HndA_Hold ? 6 : 40) * ally_hand_scale);
        RendererSubmitKeeperHandSprite(sx,sy,anim,0,frame,size,Lb_SPRITE_REMAP);
        lbSpriteReMapPtr = saved;
        RendererSetDrawFlags(0);
        int icons = 0;
        /* Use the same unit as other HUD symbols, independent of either Hand slider. */
        const int cell = clamp(scale_ui_value(40),24,min(MyScreenWidth,MyScreenHeight)/10);
        /* Teammates already have the creature and count in their role label. */
        const int count = teammate ? 0 : draw_allied_creatures(slots,x,y,size,cell,&icons);
        if (world_ruletest_on())
            world_ruletest_allied_hand(p,x,y,size,remap,creature,count,icons,cell);
        RendererSetDrawFlags(flags);
        if (teammate) hh_hand_label(user, sx, sy, size, anim, frame);
    }
}

void draw_power_hand(void)
{
    if (world_ping_open()) return;
    if (world_attract_active())
        return; /* the launcher's background: no keeper's hand over the picture */
    SYNCDBG(17,"Starting");
    const struct PlayerInfo *player = get_displayed_player();
    struct PickedUpOffset *pickoffs;
    struct Thing *thing;
    struct Thing *picktng;
    struct Room *room;
    struct RoomConfigStats* roomst;
    const struct UserState *ustate = get_user_state_prediction(get_displayed_user());
    int32_t cursor_x;
    int32_t cursor_y;
    if (!get_gameplay_cursor_position(&cursor_x, &cursor_y)) {
        return;
    }
    if (local_state.display_needs_update)
        return;
    if (game.small_map_state == 2)
        return;
    if (is_observer_camera_active())
        return;
    RendererSetDrawFlags(observer_watched_cursor_draw_flags());
    if (get_user_view_type(get_displayed_user()) != PVT_DungeonTop)
        return;
    // Color rendering array pointers used by draw_keepersprite()
    render_fade_tables = pixmap.fade_tables;
    render_ghost = pixmap.ghost;
    render_alpha = (unsigned char *)&alpha_sprite_table;
    // Scale factor
    int ps_units_per_px;
    {
        const struct TbSprite *spr = get_panel_sprite(GPS_trapdoor_bonus_box_std_s); // Use dungeon special box as reference
        ps_units_per_px = calculate_relative_upp(46, units_per_pixel_ui, spr->SHeight);
    }
    // Now draw
    if (is_my_player(player) && local_state.show_gui && game.small_map_state != 2
     && mouse_is_over_panel_map(local_state.minimap_pos_x, local_state.minimap_pos_y)) {
        MapSubtlCoord stl_x;
        MapSubtlCoord stl_y;
        stl_x = game.hand_over_subtile_x;
        stl_y = game.hand_over_subtile_y;
        SYNCDBG(7,"Drawing over pannel map");
        room = subtile_room_get(stl_x,stl_y);
        if ((!room_is_invalid(room)) && (subtile_revealed(stl_x, stl_y, player->id_number)))
        {
            roomst = get_room_kind_stats(room->kind);

            draw_gui_panel_sprite_centered(cursor_x+scale_ui_value(24*global_hand_scale), cursor_y+scale_ui_value(32*global_hand_scale), ps_units_per_px, roomst->medsym_sprite_idx, 0);
        }
        if ((!power_hand_is_empty(player)) && (game.small_map_state == 1))
        {
            draw_mini_things_in_hand(cursor_x+scale_ui_value(10*global_hand_scale), cursor_y+scale_ui_value(10*global_hand_scale));
        }
        return;
    }
    if (!gameplay_cursor_is_over_gui() && world_migrate_draw_hand(cursor_x, cursor_y))
        return; /* endless worlds: placing the Soul Container (Move The Heart) */
    if (!gameplay_cursor_is_over_gui() && world_reaper_draw_hand(cursor_x, cursor_y))
        return; /* endless worlds: placing the Reaper: his icon is the hand */
    if (!gameplay_cursor_is_over_gui() && world_debug_menu_draw_hand(cursor_x, cursor_y))
        return; /* the debug menu's creature placer (cheats on) */
    if (gameplay_cursor_is_over_gui()) {
        SYNCDBG(7,"Drawing while GUI busy");
        draw_mini_things_in_hand(cursor_x+scale_ui_value(10*global_hand_scale), cursor_y+scale_ui_value(10*global_hand_scale));
        return;
    }
    if (is_my_player(player) && draw_power_hand_predicted(player, ustate, cursor_x, cursor_y))
        return; /* a joined game: a pick-up or drop the server hasn't confirmed yet */
    TbBool hover_hand = power_hand_is_hovering(get_displayed_user());
    thing = thing_get(ustate->hand_thing_idx);
    struct Thing stand_in;
    if (!thing_exists(thing) && netstate_is_client() && is_my_player(player) && !power_hand_is_empty(player) /* mp: D23 */
        && (ustate->work_state == PSt_CtrlDungeon)
        && ((ustate->secondary_cursor_state == CSt_DefaultArrow) || (ustate->secondary_cursor_state == CSt_PowerHand)))
    {
        /* a joined game holding things while the server's Hand thing is not here (it makes it when the Hand is over
           something, and it takes a turn or more to come): the closed Hand, from the Hand's own pictures, instead of
           nothing but the drop box (2026-12-07) */
        const struct PowerHandConfigStats *hcfg = &game.conf.power_hand_conf.pwrhnd_cfg_stats[player->hand_idx];
        memset(&stand_in, 0, sizeof(stand_in));
        set_thing_draw(&stand_in, hcfg->anim_idx[HndA_Hold], hcfg->anim_speed[HndA_Hold], -1, 1, 0, ODC_Default);
        stand_in.current_frame = (stand_in.max_frames > 0) ? (unsigned char)(stand_in.max_frames - 1) : 0;
        thing = &stand_in;
    } else
    if (!thing_exists(thing)) {
        if (hover_hand && ustate->work_state == PSt_CtrlDungeon) {
            RendererSubmitKeeperHandSprite(cursor_x+scale_ui_value(60*global_hand_scale), cursor_y+scale_ui_value(40*global_hand_scale),
                  game.conf.power_hand_conf.pwrhnd_cfg_stats[player->hand_idx].anim_idx[HndA_Hover], 0, 0, scale_ui_value(64*global_hand_scale), RendererGetDrawFlags());
        }
        return;
    }
    if (ustate->hand_animation_until_turn > get_gameturn())
    {
        SYNCDBG(7,"Drawing hand %s index %d, busy state", thing_model_name(thing), (int)thing->index);
        RendererSubmitKeeperHandSprite(cursor_x+scale_ui_value(60*global_hand_scale), cursor_y+scale_ui_value(40*global_hand_scale),
              thing->anim_sprite, 0, thing->current_frame, scale_ui_value(64*global_hand_scale), RendererGetDrawFlags());
        draw_mini_things_in_hand(cursor_x+scale_ui_value(60*global_hand_scale), cursor_y);
        return;
    }
    SYNCDBG(7,"Drawing hand %s index %d", thing_model_name(thing), (int)thing->index);
    if ((ustate->additional_flags & UsrAF_ChosenSubTileIsHigh) != 0)
    {
        draw_mini_things_in_hand(cursor_x+scale_ui_value(18*global_hand_scale), cursor_y);
        return;
    }
    if (ustate->work_state != PSt_HoldInHand) {
      TbBool draw_hand = hover_hand;
      if ((ustate->work_state == PSt_CtrlDungeon) && !power_hand_is_empty(player)) {
        draw_hand = (ustate->primary_cursor_state != CSt_DoorKey) && (ustate->secondary_cursor_state != CSt_DoorKey);
      }
      if ((ustate->work_state != PSt_CtrlDungeon) || !draw_hand)
      {
        if (ustate->instance_num != PI_Grab && ustate->instance_num != PI_Drop && ustate->instance_num != PI_Whip && ustate->instance_num != PI_WhipEnd)
        {
          if (ustate->work_state == PSt_Slap)
          {
            RendererSubmitKeeperHandSprite(cursor_x + scale_ui_value(70*global_hand_scale), cursor_y + scale_ui_value(46*global_hand_scale),
                    thing->anim_sprite, 0, thing->current_frame, scale_ui_value(64*global_hand_scale), RendererGetDrawFlags());
          } else
          if (ustate->work_state == PSt_CtrlDungeon)
          {
            if ((ustate->secondary_cursor_state == CSt_DoorKey) || (ustate->primary_cursor_state == CSt_DoorKey))
            {
              draw_mini_things_in_hand(cursor_x+scale_ui_value(18*global_hand_scale), cursor_y);
            }
          }
          return;
        }
      }
    }
    int32_t inputpos_x;
    int32_t inputpos_y;
    picktng = get_first_thing_in_power_hand(player);
    if ((thing_exists(picktng)) && ((picktng->rendering_flags & TRF_Invisible) == 0))
    {
        SYNCDBG(7,"Holding %s",thing_model_name(picktng));
        switch (picktng->class_id)
        {
        case TCls_Creature:
            if (!creature_under_spell_effect(picktng, CSAfF_Chicken))
            {
                pickoffs = get_creature_picked_up_offset(picktng);
                inputpos_x = cursor_x + scale_ui_value(pickoffs->delta_x*global_hand_scale);
                inputpos_y = cursor_y + scale_ui_value(pickoffs->delta_y*global_hand_scale);
                struct CreatureModelConfig* crconf = creature_stats_get(picktng->model);
                if (crconf->transparency_flags == TRF_Transpar_8)
                {
                    RendererAddDrawFlags(Lb_SPRITE_TRANSPAR8);
                    RendererClearDrawFlags(Lb_SPRITE_REMAP);
                }
                else if (crconf->transparency_flags == TRF_Transpar_4)
                {
                    RendererAddDrawFlags(Lb_SPRITE_TRANSPAR4);
                    RendererClearDrawFlags(Lb_SPRITE_REMAP);
                }
                else if(crconf->transparency_flags == TRF_Transpar_Alpha)
                {
                    EngineSpriteDrawUsingAlpha = 1;
                    RendererAddDrawFlags(Lb_SPRITE_ALPHA_ADDITIVE);
                    RendererClearDrawFlags(Lb_SPRITE_REMAP);
                }
                else if (world_creature_skin_remap(picktng, 32) != NULL)
                {
                    RendererAddDrawFlags(Lb_SPRITE_REMAP); /* endless: the Sahuagin's blue-grey skin */
                    lbSpriteReMapPtr = (unsigned char *)world_creature_skin_remap(picktng, 32);
                }

                /* Endless Keeper: a creature with a 3D model dangles as it (CREATURE_MODELS) */
                if (!creature_model_draw_held(picktng, inputpos_x / pixel_size, inputpos_y / pixel_size,
                                              scale_ui_value(64*global_hand_scale)))
                    draw_held_creature_sprite(picktng, inputpos_x / pixel_size, inputpos_y / pixel_size,
                            picktng->anim_sprite, picktng->current_frame, scale_ui_value(64*global_hand_scale));
                RendererSetDrawFlags(observer_watched_cursor_draw_flags());
                EngineSpriteDrawUsingAlpha = 0;
            } else
            {
                inputpos_x = cursor_x + scale_ui_value(11*global_hand_scale);
                inputpos_y = cursor_y + scale_ui_value(56*global_hand_scale);
                RendererSubmitKeeperHandSprite(inputpos_x / pixel_size, inputpos_y / pixel_size,
                        picktng->anim_sprite, 0, picktng->current_frame, scale_ui_value(64*global_hand_scale), RendererGetDrawFlags());
            }
            break;
        case TCls_Object:
            if (object_is_mature_food(picktng))
            {
              inputpos_x = cursor_x + scale_ui_value(11*global_hand_scale);
              inputpos_y = cursor_y + scale_ui_value(56*global_hand_scale);
              RendererSubmitKeeperHandSprite(inputpos_x / pixel_size, inputpos_y / pixel_size,
                      picktng->anim_sprite, 0, picktng->current_frame, scale_ui_value(64*global_hand_scale), RendererGetDrawFlags());
              break;
            } else
            if ((picktng->class_id == TCls_Object) && object_is_gold_pile(picktng))
            {
                break;
            }
            else
            {
                pickoffs = get_object_picked_up_offset(picktng);
                inputpos_x = cursor_x + scale_ui_value(pickoffs->delta_x * global_hand_scale);
                inputpos_y = cursor_y + scale_ui_value(pickoffs->delta_y * global_hand_scale);
                RendererSubmitKeeperHandSprite(inputpos_x / pixel_size, inputpos_y / pixel_size,
                        picktng->anim_sprite, 0, picktng->current_frame, scale_ui_value(64 * global_hand_scale), RendererGetDrawFlags());
            }
            break;
        default:
            inputpos_x = cursor_x;
            inputpos_y = cursor_y;
            RendererSubmitKeeperHandSprite(inputpos_x / pixel_size, inputpos_y / pixel_size,
                    picktng->anim_sprite, 0, picktng->current_frame, scale_ui_value(64*global_hand_scale), RendererGetDrawFlags());
            break;
        }
    }
    if (ustate->hand_animationId == HndA_Hold)
    {
        inputpos_x = cursor_x + scale_ui_value(58*global_hand_scale);
        inputpos_y = cursor_y +  scale_ui_value(6*global_hand_scale);
        RendererSubmitKeeperHandSprite(inputpos_x / pixel_size, inputpos_y / pixel_size,
                thing->anim_sprite, 0, thing->current_frame, scale_ui_value(64*global_hand_scale), RendererGetDrawFlags());
        draw_mini_things_in_hand(cursor_x+scale_ui_value(60*global_hand_scale), cursor_y);
    } else
    {
        inputpos_x = cursor_x + scale_ui_value(60*global_hand_scale);
        inputpos_y = cursor_y + scale_ui_value(40*global_hand_scale);
        RendererSubmitKeeperHandSprite(inputpos_x / pixel_size, inputpos_y / pixel_size,
                thing->anim_sprite, 0, thing->current_frame, scale_ui_value(64*global_hand_scale), RendererGetDrawFlags());
        draw_mini_things_in_hand(cursor_x+scale_ui_value(60*global_hand_scale), cursor_y);
    }
}

TbBool object_is_slappable(const struct Thing* thing)
{
    struct ObjectConfigStats* objst = get_object_model_stats(thing->model);
    return vault_object(thing,VoStatue) || ((objst->model_flags & OMF_Slappable) != 0);
}

TbBool object_is_slappable_by_player(const struct Thing *thing, PlayerNumber plyr_idx)
{
    if (vault_object(thing,VoStatue)) return true;
    if (thing->owner == plyr_idx)
    {
        return object_is_slappable(thing);
    }
    return false;
}

/** An object with the CLICKABLE property (objects.cfg) that its owner points at with an empty Hand: the Hand opens over
 *  it as over a creature, and a click on it is the game's to answer (Endless Keeper: the Soul Container opens the
 *  Keeper panel). It is never picked up or slapped for that. */
TbBool object_is_clickable_by_player(const struct Thing *thing, PlayerNumber plyr_idx)
{
    if ((thing->class_id != TCls_Object) || (thing->owner != plyr_idx))
        return false;
    const struct ObjectConfigStats *objst = get_object_model_stats(thing->model);
    if (dm_classic_active() && thing_is_dungeon_heart(thing))
        return false;
    if ((objst->model_flags & OMF_Clickable) == 0)
        return false;
    return power_hand_is_empty(get_player(plyr_idx));
}

/*void get_nearest_thing_for_hand_or_slap_on_map_block(int32_t *near_distance, struct Thing **near_thing,struct Map *mapblk, long plyr_idx, long x, long y)
{
  struct Thing *thing;
  long i;
  unsigned long k;
  k = 0;
  i = get_mapwho_thing_index(mapblk);
  while (i != 0)
  {
    thing = thing_get(i);
    if (thing_is_invalid(thing))
    {
      ERRORLOG("Jump to invalid thing detected");
      break;
    }
    i = thing->next_on_mapblk;
    // Begin per-loop code
    if (((thing->alloc_flags & TAlF_IsInLimbo) == 0) && ((thing->state_flags & TF1_InCtrldLimbo) == 0) && (thing->continue_state != 67))
    {
      if (can_thing_be_picked_up_by_player(thing, plyr_idx) || thing_slappable(thing, plyr_idx))
      {
        if (*near_distance > 2 * abs(y-thing->mappos.y.stl.pos))
        {
          *near_distance = 2 * abs(y-thing->mappos.y.stl.pos);
          *near_thing = thing;
        }
      }
    }
    // End of per-loop code
    k++;
    if (k > THINGS_COUNT)
    {
      ERRORLOG("Infinite loop detected when sweeping things list");
      break_mapwho_infinite_chain(mapblk);
      break;
    }
  }
}*/

long near_map_block_thing_filter_ready_for_hand_or_slap(const struct Thing *thing, MaxTngFilterParam param, long maximizer)
{
    long dist_x;
    long dist_y;
    if (!thing_is_picked_up(thing)
        && (thing->active_state != CrSt_CreatureUnconscious)
        && !world_hand_predict_hidden(thing)) /* (a joined game: just picked up here, on its way to the Hand) */
    {
      if (can_thing_be_picked_up_by_player(thing, param->plyr_idx) || thing_slappable(thing, param->plyr_idx) ||
          object_is_clickable_by_player(thing, param->plyr_idx))
      {
          // note that abs() is not required because we're computing square of the values
          dist_x = param->primary_number-(MapCoord)thing->mappos.x.val;
          dist_y = param->secondary_number-(MapCoord)thing->mappos.y.val;
          // This function should return max value when the distance is minimal, so:
          return INT32_MAX-(dist_x*dist_x + dist_y*dist_y);
      }
    }
    // If conditions are not met, return -1 to be sure thing will not be returned.
    return -1;
}

TbBool thing_slappable(const struct Thing *thing, PlayerNumber plyr_idx)
{
    switch (thing->class_id)
    {
    case TCls_Object:
        return object_is_slappable_by_player(thing, plyr_idx);
    case TCls_Shot:
        return shot_is_slappable_by_player(thing, plyr_idx);
    case TCls_Creature:
        if (world_consecrate_blocks_thing(plyr_idx, thing))
            return false; /* endless: inside an enemy Monk's Consecrated Ground (2026-12-12) */
        return creature_is_slappable(thing, plyr_idx);
    case TCls_Trap:
        return trap_is_slappable_by_player(thing, plyr_idx);
    default:
        return false;
    }
}

struct Thing *get_nearest_thing_for_hand_or_slap(PlayerNumber plyr_idx, MapCoord pos_x, MapCoord pos_y)
{
    Thing_Maximizer_Filter filter;
    struct CompoundTngFilterParam param;
    SYNCDBG(19,"Starting");
    filter = near_map_block_thing_filter_ready_for_hand_or_slap;
    param.plyr_idx = plyr_idx;
    param.primary_number = pos_x;
    param.secondary_number = pos_y;
    return get_thing_near_revealed_map_block_with_filter(pos_x, pos_y, filter, &param);
}

void drop_gold_coins(const struct Coord3d *pos, long value, long plyr_idx)
{
    struct Coord3d locpos;
    int i;
    locpos.z.val = get_ceiling_height_at(pos) - PLAYER_RANDOM(plyr_idx, 128);
    for (i = 0; i < 8; i++)
    {
        if (i > 0)
        {
            long angle;
            angle = PLAYER_RANDOM(plyr_idx, DEGREES_360);
            locpos.x.val = pos->x.val + distance_with_angle_to_coord_x(127, angle);
            locpos.y.val = pos->y.val + distance_with_angle_to_coord_y(127, angle);
        } else
        {
            locpos.x.val = pos->x.val;
            locpos.y.val = pos->y.val;
        }
        struct Thing *thing;
        thing = create_object(&locpos, ObjMdl_SpinningCoin, plyr_idx, -1);
        if (thing_is_invalid(thing))
            break;
        if (i > 0)
        {
            thing->fall_acceleration += PLAYER_RANDOM(plyr_idx, thing->fall_acceleration) - thing->fall_acceleration / 2;
            thing->valuable.gold_stored = 0;
        } else
        {
            thing->valuable.gold_stored = value;
        }
    }
    struct PlayerInfo *player;
    player = get_player(plyr_idx);
    if (player_exists(player)) {
        const NetUserId user = get_acting_user(player);
        set_power_hand_graphic(user, HndA_Hover);
        struct UserState *ustate = get_user_state(user);
        if (!user_state_invalid(ustate))
            ustate->hand_animation_until_turn = get_gameturn() + 16;
    }
}

long gold_being_dropped_on_creature(long plyr_idx, struct Thing *goldtng, struct Thing *creatng)
{
    struct CreatureControl *cctrl;
    struct Coord3d pos;
    TbBool taking_salary;
    taking_salary = false;
    pos.x.val = creatng->mappos.x.val;
    pos.y.val = creatng->mappos.y.val;
    pos.z.val = creatng->mappos.z.val;
    pos.z.val = get_ceiling_height_at(&pos);
    if (creature_is_taking_salary_activity(creatng))
    {
        cctrl = creature_control_get_from_thing(creatng);
        if (cctrl->paydays_owed > 0)
            cctrl->paydays_owed--;
        set_start_state(creatng);
        taking_salary = true;
    }
    GoldAmount salary;
    salary = calculate_correct_creature_pay(creatng);
    if (salary < 1)
    {
        /* endless: Contracts (a creature without a wage measures a tribute against the wage it gave up; measured
           against 1, a single coin calmed the fury of a day without a kill) */
        salary = calculate_correct_creature_pay_base(creatng);
    }
    if (salary < 1) // we devide by this number later on
    {
        salary = 1;
    }
    long tribute;
    tribute = goldtng->valuable.gold_stored;
    drop_gold_coins(&pos, 0, plyr_idx);
    if (tribute >= salary)
    {
        thing_play_sample(creatng, snd_salary_full, NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
    }
    else if ((tribute * 2) >= salary)
    {
        thing_play_sample(creatng, snd_salary_partial, NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
    }
    else
    {
        thing_play_sample(creatng, snd_salary_tiny, NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS/2);
    }
    if ( !taking_salary )
    {
        cctrl = creature_control_get_from_thing(creatng);
        if (cctrl->paydays_advanced < SCHAR_MAX) {
            cctrl->paydays_advanced++;
        }
    }
    struct CreatureModelConfig *crconf;
    crconf = creature_stats_get_from_thing(creatng);
    anger_apply_anger_to_creature_all_types(creatng, (crconf->annoy_got_wage * tribute / salary * 2));
    if (game.conf.rules[plyr_idx].gameplay.classic_bugs_flags & ClscBug_FullyHappyWithGold)
    {
        anger_set_creature_anger_all_types(creatng, 0);
    }
    if (can_change_from_state_to(creatng, get_creature_state_besides_interruptions(creatng), CrSt_CreatureBeHappy))
    {
        if (external_set_thing_state(creatng, CrSt_CreatureBeHappy)) {
            cctrl = creature_control_get_from_thing(creatng);
            cctrl->countdown = 50;
        }
    }
    return 1;
}

/**
 * Low level function which unconditionally drops creature held in hand.
 *
 * @param dungeon
 * @param droptng
 * @param dstpos
 */
void drop_held_thing_on_ground(struct Dungeon *dungeon, struct Thing *droptng, const struct Coord3d *dstpos)
{
    droptng->mappos.x.val = dstpos->x.val;
    droptng->mappos.y.val = dstpos->y.val;
    long ceiling_height = get_ceiling_height_at(&droptng->mappos);
    long floor_height = get_floor_height_at(&droptng->mappos);
    long fall_dist = ceiling_height - floor_height;
    if (fall_dist < 0) {
        fall_dist = 0;
    } else
    if (fall_dist > subtile_coord(3,0)) {
        fall_dist = subtile_coord(3,0);
    }
    long max_height = ceiling_height - droptng->clipbox_size_z;
    droptng->mappos.z.val = fall_dist + floor_height;
    if (droptng->mappos.z.val > max_height)
    {
        droptng->mappos.z.val = max_height;
    }
    remove_thing_from_limbo(droptng);
    if (thing_is_creature(droptng))
    {
        if (game.conf.rules[droptng->owner].creature.instance_delay_on_drop > 0) {
            delay_instances_on_drop(droptng);
        }
        initialise_thing_state(droptng, CrSt_CreatureBeingDropped);
        creature_control_get_from_thing(droptng)->creature_control_flags &= ~CCFlg_AssistTraining;
        stop_creature_sound(droptng, 5);
        play_player_creature_sound(dungeon->owner, droptng, CrSnd_Drop, 3, 0, true); /* D26: the keeper's own machine, online too */
        dungeon->last_creature_dropped_gameturn = get_gameturn();
        struct CreatureModelConfig* crconf = creature_stats_get(droptng->model);
        if ((crconf->illuminated) || (creature_under_spell_effect(droptng, CSAfF_Light)))
        {
            illuminate_creature(droptng);
        }
        if ((droptng->alloc_flags & TAlF_IsControlled) && hh_shared(droptng->owner)) {
            const NetUserId rider = get_user_controlling_thing(droptng, UCT_Direct);
            if (rider > SERVER_ID && rider < MAX_NET_USERS) {
                game.hh_members[rider].carrier = 0;
                droptng->rendering_flags |= TRF_Invisible;
                if (!droptng->light_id && !crconf->illuminated && !creature_under_spell_effect(droptng, CSAfF_Light))
                    create_light_for_possession(droptng);
                SYNCLOG("Hellhound: released user %d in creature %d", rider, droptng->index);
            }
        }
    } else
    if (thing_is_object(droptng))
    {
        if (object_is_mature_food(droptng)) {
            set_thing_draw(droptng, 819, 256, -1, -1, 0, ODC_Default);
        }
        else
        {
            struct ObjectConfigStats* objst = get_object_model_stats(droptng->model);
            set_thing_draw(droptng, objst->sprite_anim_idx, objst->anim_speed, -1, -1, 0, ODC_Default); //return to normal after sprite_anim_idx_in_hand
        }
        droptng->continue_state = droptng->active_state;
        droptng->active_state = ObSt_BeingDropped;
    }

    reset_interpolation_of_thing(droptng);
}

short dump_first_held_thing_on_map(PlayerNumber plyr_idx, MapSubtlCoord stl_x, MapSubtlCoord stl_y, TbBool update_hand)
{
    struct PlayerInfo *player = get_player(plyr_idx);
    struct UserState* ustate = get_acting_user_state(player);
    struct Dungeon *dungeon = get_players_dungeon(player);
    const struct HandSlots hand = active_hand(plyr_idx);
    // If nothing in hand - nothing to do
    if (*hand.count < 1) {
        return 0;
    }
    // Check if drop position is allowed
    struct Thing *droptng = thing_get(hand.items[0]);
    /* endless: Strays (a chicken for a wild creature or a stray, where a keeper may not drop otherwise) */
    const int stray_fed = world_misdeeds_stray_feed(plyr_idx, droptng, thing_get(ustate->thing_under_hand));
    if (stray_fed < 0)
    {
        /* the stray refused it: the chicken stays in the hand, as any refused drop */
        play_player_sample(plyr_idx, snd_refusal);
        return 0;
    }
    if (stray_fed > 0)
    {
        if (*hand.count == 1) {
            set_user_instance(get_acting_user(player), PI_Drop, 0);
        }
        remove_first_thing_from_power_hand_list(plyr_idx);
        return 1;
    }
    if (!can_drop_thing_here(stl_x, stl_y, plyr_idx, is_creature_droppable_on_path(droptng))) {
        // Make a rejection sound
        play_player_sample(plyr_idx, snd_refusal);
        return 0;
    }
    // Check if object will fit into that position
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(stl_x);
    pos.y.val = subtile_coord_center(stl_y);
    pos.z.val = get_thing_height_at(droptng, &pos);
    if (thing_in_wall_at(droptng, &pos)) {
        return 0;
    }
    struct Thing *overtng = thing_get(ustate->thing_under_hand);
    if (object_is_gold_pile(droptng))
    {
        if (thing_is_creature(overtng) && creature_able_to_get_salary(overtng))
        {
            gold_being_dropped_on_creature(plyr_idx, droptng, overtng);
        } else
        {
            drop_gold_coins(&pos, droptng->valuable.gold_stored, plyr_idx);
            play_player_sample(plyr_idx, snd_coin_drop);
        }
        destroy_object(droptng);
    } else
    if (thing_is_object(droptng) && object_is_mature_food(droptng))
    {
        if (thing_is_creature(overtng) && creature_able_to_eat(overtng))
        {
            food_eaten_by_creature(droptng, overtng);
        } else
        {
            drop_held_thing_on_ground(dungeon, droptng, &pos);
        }
    } else
    {
        drop_held_thing_on_ground(dungeon, droptng, &pos);
    }
    if (*hand.count == 1) {
        set_user_instance(get_acting_user(player), PI_Drop, 0);
    }
    remove_first_thing_from_power_hand_list(plyr_idx);
    return 1;
}

/** A keeper with a dungeon that exists, or NULL. */
static struct Dungeon *dump_dungeon_of(PlayerNumber plyr_idx)
{
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_COUNT) || !player_exists(get_player(plyr_idx)))
        return NULL;
    struct Dungeon *dungeon = get_players_num_dungeon(plyr_idx);
    return dungeon_invalid(dungeon) ? NULL : dungeon;
}

void dump_thing_held_by_any_player(struct Thing *thing)
{
    /* Put down ONCE (Endless Keeper, audit 2026-11-28): the thing was put down at every keeper's place in turn. The first
       drop placed it in the map there, the later ones only moved its position (place_thing_in_mapwho returns at once for
       a thing already placed), so it lay in one map block with its position in another; when it went, that other block's
       thing list was overwritten - on ground not loaded, the one shared block every unloaded subtile reads. With 104 seats
       an Endless Expedition's Imps (out of the map, so "picked up") did it whenever their keeper's Heart fell.
       Now: where it is held (a hand or a computer's hand), else its owner's place, else the first keeper's. */
    struct Dungeon *at = NULL;
    for (PlayerNumber i = 0; (i < PLAYERS_COUNT) && (at == NULL); i++)
    {
        struct Dungeon *dungeon = dump_dungeon_of(i);
        if ((dungeon != NULL) && (thing_is_in_power_hand_list(thing, i) || (get_computer_player(i)->held_thing_idx == thing->index)))
            at = dungeon;
    }
    if (at == NULL)
        at = dump_dungeon_of(thing->owner);
    for (PlayerNumber i = 0; (i < PLAYERS_COUNT) && (at == NULL); i++)
        at = dump_dungeon_of(i);
    if (at == NULL)
        return;
    if ((thing->state_flags & TF1_InCtrldLimbo) != 0)
    {
        /* out of the map in a creature's own limbo (not a hand): back where it waits */
        remove_thing_from_creature_controlled_limbo(thing);
    } else
        drop_held_thing_on_ground(at, thing, &at->essential_pos);
    for (PlayerNumber i = 0; i < PLAYERS_COUNT; i++)
    {
        struct Dungeon *dungeon = dump_dungeon_of(i);
        if (dungeon == NULL)
            continue;
        // Remove from human player hand
        remove_thing_from_power_hand_list(thing, dungeon->owner);
        // Remove from computer player hand (put down above)
        struct Computer2 *comp = get_computer_player(dungeon->owner);
        if (comp->held_thing_idx == thing->index)
            comp->held_thing_idx = 0;
    }
}

int dump_all_held_things_on_map(PlayerNumber plyr_idx, MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    int k;
    // Dump all things
    k = 0;
    while (dump_first_held_thing_on_map(plyr_idx, stl_x, stl_y, 0) == 1) {
        k++;
    }
    return k;
}

/* On departure or load, put back
 * everything still in limbo without paying, feeding or casting at a cursor. */
static void return_shared_hand(PlayerNumber plyr_idx, const struct HandSlots hand)
{
    if (plyr_idx < 0 || plyr_idx >= PLAYERS_COUNT || !world_mode_active() || netstate_is_client()) /* mp: server */
        return;
    struct Dungeon *dungeon = get_dungeon(plyr_idx);
    if (dungeon_invalid(dungeon))
        return;
    while (*hand.count > 0)
    {
        struct Thing *thing = thing_get(hand.items[0]);
        if (!remove_hand_slot(hand, plyr_idx, 0))
            break;
        if (thing_exists(thing) && thing_is_picked_up(thing) && thing->holding_player == plyr_idx)
        {
            SYNCLOG("Hellhound: returning thing %d to Keeper %d", (int)thing->index, (int)plyr_idx);
            drop_held_thing_on_ground(dungeon, thing, &dungeon->essential_pos);
        }
    }
}

void release_partner_hand(NetUserId user)
{
    if (hh_guest(user))
        return_shared_hand(game.hh_keeper[user] - 1, partner_hand(user));
}

void release_hellhound_guest_hands(PlayerNumber player)
{
    if (!hh_shared(player))
        return;
    for (NetUserId u = 1; u < MAX_NET_USERS; ++u)
        if (game.hh_keeper[u] == player + 1)
            release_partner_hand(u);
}

void release_hellhound_owner_hand(PlayerNumber player)
{
    return_shared_hand(player, keeper_hand(player));
}

void clear_things_in_hand(struct PlayerInfo *player)
{
  struct Dungeon *dungeon;
  long i;
  dungeon = get_dungeon(player->id_number);
  for (i=0; i < hand_list_limit(player->id_number); i++)
    dungeon->things_in_hand[i] = 0;
}

/**
 * Processes a thing in players power hand.
 * @param dungeon The dungeon owned by target player.
 * @param thing Thing to be processed.
 * @return True if thing was processed, false if it was removed from hand.
 */
TbBool process_creature_in_dungeon_hand(struct Dungeon *dungeon, struct Thing *thing)
{
    struct CreatureControl *cctrl;
    cctrl = creature_control_get_from_thing(thing);
    //TODO CLEANUP would be nice to integrate this with process_armageddon_influencing_creature()
    if (game.armageddon_cast_turn != 0)
    {
        // If Armageddon is on, teleport creature to its position
        if ((cctrl->armageddon_teleport_turn != 0) && (cctrl->armageddon_teleport_turn <= get_gameturn()))
        {
            cctrl->armageddon_teleport_turn = 0;
            if (remove_thing_from_power_hand(thing, dungeon->owner))
            {
                teleport_armageddon_influenced_creature(thing);
                return false;
            }
        }
    }
    struct CreatureModelConfig *crconf;
    crconf = creature_stats_get_from_thing(thing);
    anger_apply_anger_to_creature(thing, crconf->annoy_in_hand, AngR_Other, 1);
    process_thing_spell_effects_while_blocked(thing);
    update_creature_levels(thing);
    return true;
}

static void process_held_creatures(struct Dungeon *dungeon, struct HandSlots hand)
{
    for (int i = 0; i < *hand.count && i < MAX_THINGS_IN_HAND; ++i)
    {
        struct Thing *thing = thing_get(hand.items[i]);
        if (thing_is_creature(thing) && !process_creature_in_dungeon_hand(dungeon, thing))
            --i; /* removed, so process this slot again */
    }
}

void process_things_in_dungeon_hand(void)
{
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; ++p)
    {
        struct PlayerInfo *player = get_player(p);
        struct Dungeon *dungeon = get_players_dungeon(player);
        if (is_active_keeper(player) && !dungeon_invalid(dungeon))
        {
            process_held_creatures(dungeon, keeper_hand(p));
            if (hh_shared(p))
                for (NetUserId u = 1; u < MAX_NET_USERS; ++u)
                    if (game.hh_keeper[u] == p + 1)
                        process_held_creatures(dungeon, partner_hand(u));
        }
    }
}

void draw_mini_things_in_hand(long x, long y)
{
    SYNCDBG(7,"Starting");
    const struct HandSlots hand = active_hand(my_player_number);
    int i;
    int expshift_x;
    // Scale factor
    int ps_units_per_px;
    {
        const struct TbSprite *spr = get_panel_sprite(GPS_trapdoor_bonus_box_std_s); // Use dungeon special box as reference
        ps_units_per_px = calculate_relative_upp(46, units_per_pixel_ui, spr->SHeight);
    }
    unsigned long spr_idx;
    // Hand slots use the stock Imp hand symbol's box, independent of the worker's mod art.
    const struct TbSprite *slot = get_panel_sprite(222);
    const int slot_w = (slot->SWidth * ps_units_per_px + 8) / 16;
    const int slot_h = (slot->SHeight * ps_units_per_px + 8) / 16;
    long scrbase_x = x;
    long scrbase_y = y - scale_ui_value(58);
    expshift_x = (slot_w - (get_button_sprite(GBS_creature_flower_level_01)->SWidth * ps_units_per_px + 8) / 16) / 2;
    for (i = *hand.count-1; i >= 0; i--)
    {
        unsigned char ratio = (hand_capacity(my_player_number) / 2);
        if (hand_capacity(my_player_number) % 2)
        {
            ratio ++;
        }
        int icol = i % ratio;
        int irow = i / ratio;
        struct Thing *thing = thing_get(hand.items[i]);
        if (!thing_exists(thing)) {
            continue;
        }
        int scrpos_x;
        int scrpos_y;
        int shift_y;
        if (thing->class_id == TCls_Creature)
        {
            spr_idx = get_creature_model_graphics(thing->model, CGI_HandSymbol);
            if (spr_idx > 0)
            {
                struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
                if (irow > 0)
                    shift_y = 40;
                else
                    shift_y = 6;
                scrpos_x = scrbase_x + scale_ui_value(16) * icol;
                scrpos_y = scrbase_y + scale_ui_value(18) * irow;
                // Match each custom symbol to the same baseline and preserve its aspect.
                if (world_mode_active() && is_custom_icon(spr_idx))
                {
                    const struct TbSprite *icon = get_panel_sprite(spr_idx);
                    const int w = max(1,icon->SWidth), h = max(1,icon->SHeight);
                    int dw = min(slot_w,slot_h*w/h), dh = min(slot_h,slot_w*h/w);
                    LbSpriteDrawScaled(scrpos_x+(slot_w-dw)/2,scrpos_y+(slot_h-dh)/2,icon,dw,dh);
                }
                else
                    draw_gui_panel_sprite_left(scrpos_x, scrpos_y, ps_units_per_px, spr_idx);
                char ownshift_y;
                if (MyScreenHeight < 400)
                {
                    char expshift_y = (irow > 0) ? 32 : -6;
                    draw_level_flower_left(scrpos_x, scrpos_y + scale_ui_value(expshift_y), ps_units_per_px, cctrl->exp_level);
                    if (thing->owner != my_player_number)
                    {
                        ownshift_y = (irow == 0) ? 1 : 56;
                        UIRenderer_SubmitCircle(scrpos_x + scale_ui_value(16), scrpos_y + scale_ui_value(ownshift_y), ps_units_per_px / 16, world_display_path_colour(thing->owner));
                    }
                }
                else
                {
                    ownshift_y = (irow > 0) ? 44 : 10;
                    if (thing->owner != my_player_number)
                    {
                        long relative_window_a = RendererScreenWidth();
                        long relative_window_b = RendererScreenHeight();
                        short n = min(scale_ui_value(1),4);
                        ScreenCoord coord_y = scrpos_y + scale_ui_value(ownshift_y);
                        ScreenCoord draw_y;
                        ScreenCoord draw_x;
                        for (int p = 0; p < (n*n); p++)
                        {
                            draw_y = coord_y + draw_square[p].delta_y;
                            if (draw_y >= 0)
                            {
                                draw_x = scrpos_x + ((expshift_x * 3)) + draw_square[p].delta_x;
                                // Draw the pixel if it's within the bounds of the window
                                if ((draw_x >= 0) && (draw_x < relative_window_a) && (draw_y < relative_window_b))
                                {
                                    UIRenderer_SubmitSolidBox(draw_x, draw_y, 1, 1, world_display_flash_colour(thing->owner));
                                }
                            }
                        }
                        for (int p = (n * n); p < (n * n)+(4 * n + 4); p++)
                        {
                            draw_y = coord_y + draw_square[p].delta_y;
                            if (draw_y >= 0)
                            {
                                draw_x = scrpos_x + ((expshift_x * 3)) + draw_square[p].delta_x;
                                // Draw the pixel if it's within the bounds of the window
                                if ((draw_x >= 0) && (draw_x < relative_window_a) && (draw_y < relative_window_b))
                                {
                                    UIRenderer_SubmitSolidBox(draw_x, draw_y, 1, 1, world_display_path_colour(thing->owner));
                                }
                            }
                        }
                    }
                    // Draw exp level
                    draw_level_flower_left(scrpos_x + expshift_x, scrpos_y + scale_ui_value(shift_y), ps_units_per_px, cctrl->exp_level);
                }
            }
        } else
        if (thing->class_id == TCls_DeadCreature)
        {
            spr_idx = GPS_room_graveyard_std_s;
            if (irow > 0)
                shift_y = 20;
            else
                shift_y = 0;
            scrpos_x = scrbase_x + scale_ui_value(16) * icol;
            scrpos_y = scrbase_y + scale_ui_value(14) * irow;
            draw_gui_panel_sprite_left(scrpos_x - 2, scrpos_y + scale_ui_value(shift_y), ps_units_per_px, spr_idx);
        } else
        if ((thing->class_id == TCls_Object))
        {
            spr_idx = get_object_model_stats(thing->model)->hand_icon;
            if (irow > 0)
                shift_y = 20;
            else
                shift_y = 0;
            scrpos_x = scrbase_x + scale_ui_value(16) * icol;
            scrpos_y = scrbase_y + scale_ui_value(14) * irow;
            draw_gui_panel_sprite_left(scrpos_x - 2, scrpos_y + scale_ui_value(shift_y), ps_units_per_px, spr_idx);
        } else
        {
            spr_idx = GPS_room_hatchery_std_s;
            if (irow > 0)
                shift_y = 20;
            else
                shift_y = 0;
            scrpos_x = scrbase_x + scale_ui_value(16) * icol;
            scrpos_y = scrbase_y + scale_ui_value(14) * irow;
            draw_gui_panel_sprite_left(scrpos_x - 2, scrpos_y + scale_ui_value(shift_y), ps_units_per_px, spr_idx);
        }
    }
}

struct Thing *create_power_hand(NetUserId user)
{
    struct UserState *ustate = get_user_state(user);
    if (user_state_invalid(ustate)) {
        return INVALID_THING;
    }
    PlayerNumber owner = get_net_user_player_number(user);
    if (owner < 0) {
        return INVALID_THING;
    }
    struct PlayerInfo *player;
    struct Thing *thing;
    struct Thing *grabtng;
    struct Coord3d pos;
    pos.x.val = 0;
    pos.y.val = 0;
    pos.z.val = 0;
    thing = create_object(&pos, ObjMdl_PowerHand, owner, -1);
    player = get_player(owner);
    if (thing_is_invalid(thing)) {
        ustate->hand_thing_idx = 0;
        return INVALID_THING;
    }
    ustate->hand_thing_idx = thing->index;
    ustate->hand_animationId = 0;
    grabtng = get_first_thing_in_power_hand(player);
    if (thing_is_invalid(thing))
    {
      set_power_hand_graphic(user, HndA_Hover);
    } else
    if ((grabtng->class_id == TCls_Object) && object_is_gold_pile(grabtng))
    {
        set_power_hand_graphic(user, HndA_HoldGold);
    } else
    {
        set_power_hand_graphic(user, HndA_Pickup);
    }
    place_thing_in_limbo(thing);
    return thing;
}

void delete_power_hand(NetUserId user)
{
    struct UserState *ustate = get_user_state(user);
    struct Thing *thing;
    long hand_idx;
    hand_idx = ustate->hand_thing_idx;
    if (hand_idx == 0)
        return;
    ustate->hand_thing_idx = 0;
    thing = thing_get(hand_idx);
    delete_thing_structure(thing, 0);
}

long prepare_thing_for_power_hand(unsigned short tng_idx, PlayerNumber plyr_idx)
{
    struct PlayerInfo *player;
    player = get_player(plyr_idx);
    NetUserId user = get_acting_user(player);
    struct UserState *ustate = get_user_state(user);
    if (!user_state_invalid(ustate) && (ustate->hand_thing_idx == 0)) {
        create_power_hand(user);
    }
    if (power_hand_is_full(player)) {
      return 0;
    }
    struct Thing *thing;
    thing = thing_get(tng_idx);
    if (!user_state_invalid(ustate)) {
        ustate->influenced_thing_idx = thing->index;
        ustate->influenced_thing_creation = thing->creation_turn;
    }
    set_user_instance(user, PI_Grab, 0);
    if (thing_is_creature(thing)) {
        clear_creature_instance(thing);
    }
    return 1;
}

void add_creature_to_sacrifice_list(PlayerNumber plyr_idx, long model, CrtrExpLevel exp_level)
{
  struct Dungeon *dungeon;
  SYNCDBG(7, "Player %d sacrificed %s exp level %d", (int)plyr_idx, thing_class_and_model_name(TCls_Creature, model), (int)exp_level);
  if ((plyr_idx < 0) || (plyr_idx >= DUNGEONS_COUNT))
  {
    ERRORLOG("Player %d cannot sacrifice %s", (int)plyr_idx, thing_class_and_model_name(TCls_Creature, model));
    return;
  }
  if ((model < 0) || (model >= game.conf.crtr_conf.model_count))
  {
    ERRORLOG("Tried to sacrifice invalid creature model %d",(int)model);
    return;
  }
  dungeon = get_dungeon(plyr_idx);
  dungeon->creature_sacrifice[model]++;
  dungeon->creature_sacrifice_exp[model] += exp_level+1;
  dungeon->lvstats.creatures_sacrificed++;
}

TbBool place_thing_in_power_hand(struct Thing *thing, PlayerNumber plyr_idx)
{
    struct PlayerInfo *player = get_player(plyr_idx);
    int32_t i;
    if (!thing_is_pickable_by_hand(player, thing)) {
        ERRORLOG("The %s owned by player %d is not pickable by player %d",thing_model_name(thing),(int)thing->owner,(int)plyr_idx);
        return false;
    }
    if (thing_is_picked_up(thing)) {
        ERRORLOG("The %s is already picked up",thing_model_name(thing));
        return false;
    }
    if (thing_is_creature(thing))
    {
        reset_creature_if_affected_by_cta(thing);
        clear_creature_instance(thing);
        if (!external_set_thing_state(thing, CrSt_InPowerHand)) {
            return false;
        }
        //Removing combat is called in insert_thing_into_power_hand_list(), so we don't have to do it here
        if (creature_under_spell_effect(thing, CSAfF_Chicken))
        {
            i = 122; // Hardcoded value, 122 is grabbed chicken.
        }
        else
        {
            i = get_creature_anim(thing, CGI_PowerGrab);
        }
        set_thing_draw(thing, i, 256, -1, -1, 0, ODC_Default);
    } else
    if (thing_is_object(thing))
    {
        thing = process_object_being_picked_up(thing, plyr_idx);
        if (thing_is_invalid(thing)) {
            return false;
        }
        struct ObjectConfigStats* objst = get_object_model_stats(thing->model);
        if (objst->sprite_anim_idx_in_hand != 0)
            i = objst->sprite_anim_idx_in_hand;
        else
            i = objst->sprite_anim_idx;
        set_thing_draw(thing, i, objst->anim_speed, -1, -1, 0, ODC_Default);
    }
    if (!insert_thing_into_power_hand_list(thing, plyr_idx))
        return false;
    if (hh_shared(plyr_idx) && thing_is_creature(thing) && (thing->alloc_flags & TAlF_IsControlled)) {
        const NetUserId rider = get_user_controlling_thing(thing, UCT_Direct);
        if (rider > SERVER_ID && rider < MAX_NET_USERS) {
            struct HellhoundMember *m = &game.hh_members[rider];
            m->carrier = get_acting_user(player);
            m->hand_x = thing->mappos.x.val;
            m->hand_y = thing->mappos.y.val;
            SYNCLOG("Hellhound: user %d carries user %d in creature %d", m->carrier, rider, thing->index);
        }
    }
    clear_thing_velocity(thing);
    place_thing_in_limbo(thing);
    return true;
}

TbBool remove_thing_from_power_hand(struct Thing *thing, PlayerNumber plyr_idx)
{
    if (!thing_is_in_power_hand_list(thing, plyr_idx)) {
        return false;
    }
    if (thing_is_creature(thing))
    {
        set_start_state(thing);
    }
    remove_thing_from_limbo(thing);
    return remove_thing_from_power_hand_list(thing, plyr_idx);;
}

TbResult use_power_hand(PlayerNumber plyr_idx, MapSubtlCoord stl_x, MapSubtlCoord stl_y, unsigned short tng_idx)
{
    struct PlayerInfo *player;
    struct Thing *thing;
    player = get_player(plyr_idx);
    if (power_hand_is_full(player)) {
        return Lb_FAIL;
    }
    thing = thing_get(tng_idx);
    if (!thing_exists(thing))
    {
        thing = INVALID_THING;
    } else
    if (!can_thing_be_picked_up_by_player(thing, plyr_idx))
    {
        thing = INVALID_THING;
    }
    if (thing_is_invalid(thing))
    {
        const short under_hand = get_acting_user_state(player)->thing_under_hand;
        if (under_hand > 0)
            thing = thing_get(under_hand);
    }
    if (!thing_exists(thing)) {
        return Lb_FAIL;
    }
    /* Map clicks resolve the Hand target here, without a pick-up packet. */
    if (hh_shared(plyr_idx) && !hh_require_role(get_acting_user(player), hh_power_role(PwrK_HAND, thing)))
        return Lb_FAIL;
    if (!can_thing_be_picked_up_by_player(thing, plyr_idx))
    {
        return Lb_FAIL;
    }
    if (world_mode_active() && world_seek_item(thing))
        return is_power_available(plyr_idx,PwrK_HAND) && world_seek_click(plyr_idx,thing) ? Lb_SUCCESS : Lb_FAIL;
    /* Hero-coloured courtyard slabs reject the normal gold power.
     * A private arena pile is already validated by the Hand above. */
    if (world_mode_active() && world_boss_loot_owner(thing) == plyr_idx && object_is_gold_pile(thing))
        return world_boss_take_gold(thing, plyr_idx) ? Lb_SUCCESS : Lb_FAIL;
    if (world_mode_active() && world_keepsake_gem_grade(thing) > 0)
    {
        if (!is_power_available(plyr_idx, PwrK_HAND))
            return Lb_FAIL;
        if (world_boss_loot_owner(thing) == plyr_idx)
            return world_boss_collect(thing, plyr_idx) ? Lb_SUCCESS : Lb_FAIL;
        return world_keepsake_take(plyr_idx, thing) ? Lb_SUCCESS : Lb_FAIL;
    }
    if (thing_is_special_box(thing))
    {
        activate_dungeon_special(thing, player);

        return Lb_OK;
    }
    if (!is_power_available(plyr_idx, PwrK_HAND)) {
        return Lb_FAIL;
    }
    prepare_thing_for_power_hand(thing->index, plyr_idx);
    return Lb_SUCCESS;
}

void stop_creatures_around_hand(PlayerNumber plyr_idx, MapSubtlCoord stl_x,  MapSubtlCoord stl_y)
{

    for ( size_t i = 0; i < MID_AROUND_LENGTH; ++i )
    {
        struct Map* mapblk = get_map_block_at(stl_x + mid_around[i].delta_x, stl_y + mid_around[i].delta_y);
        if(mapblk == INVALID_MAP_BLOCK)
            continue;

        unsigned long k = 0;
        long j = get_mapwho_thing_index(mapblk);
        while (j != 0)
        {
            struct Thing* thing = thing_get(j);
            TRACE_THING(thing);
            if (thing_is_invalid(thing))
            {
                ERRORLOG("Jump to invalid thing detected");
                break;
            }
            j = thing->next_on_mapblk;
            // Per thing code start
                if ( thing_is_creature(thing) && can_thing_be_picked_up_by_player(thing, plyr_idx) && thing->owner == plyr_idx )
                {
                    struct CreatureControl  *cctrl = creature_control_get_from_thing(thing);
                    cctrl->stopped_for_hand_turns = 20;
                }
            // Per thing code end
            k++;
            if (k > THINGS_COUNT)
            {
                ERRORLOG("Infinite loop detected when sweeping things list");
                break_mapwho_infinite_chain(mapblk);
                break;
            }
        }
    }
}

#define HAND_TO_OBJECT_SLAP_DAMAGE 10
TbBool slap_object(struct Thing *thing)
{
  if (vault_object(thing,VoStatue)) return vault_use(thing,VoStatue);
  if (object_is_slappable(thing))
  {
      apply_damage_to_thing(thing, HAND_TO_OBJECT_SLAP_DAMAGE, thing->owner);
      return true;
  }
  return false;
}

TbBool is_dangerous_drop_subtile(MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    if (subtile_has_sacrificial_on_top(stl_x, stl_y)) {
        return true;
    }
    struct Room* droproom = (subtile_room_get(stl_x, stl_y));
    if (room_role_matches(droproom->kind, RoRoF_CrPoolLeave))
    {
        return true;
    }
    return false;
}

TbBool can_drop_thing_here(MapSubtlCoord stl_x, MapSubtlCoord stl_y, PlayerNumber plyr_idx, unsigned long allow_unclaimed)
{
    /* (a creature in the hand can go on the ground of a party's ally; anything else only on the player's own) */
    return can_drop_thing_here_as(stl_x, stl_y, plyr_idx, allow_unclaimed,
        thing_is_creature(get_first_thing_in_power_hand(get_player(plyr_idx))));
}

TbBool can_drop_thing_here_as(MapSubtlCoord stl_x, MapSubtlCoord stl_y, PlayerNumber plyr_idx, unsigned long allow_unclaimed,
    TbBool creature)
{
    struct Map *mapblk;
    mapblk = get_map_block_at(stl_x, stl_y);
    if (!map_block_revealed(mapblk, plyr_idx))
        return false;
    if (((mapblk->flags & SlbAtFlg_Blocking) != 0) || ((mapblk->flags & SlbAtFlg_IsDoor) != 0))
        return false;
    if (creature && (forest_obstacle_at(stl_x, stl_y) || bloody_fountain_at(stl_x, stl_y))) return false;
    if (creature && world_consecrate_blocks_keeper(plyr_idx, stl_x, stl_y))
        return false; /* endless: no creature dropped inside an enemy Monk's Consecrated Ground (2026-12-12) */
    struct SlabMap *slb;
    slb = get_slabmap_for_subtile(stl_x, stl_y);
    if (world_dormant(slabmap_owner(slb))) return false;
    if (game.conf.rules[plyr_idx].gameplay.allies_share_drop)
    {
        for (PlayerNumber i = 0; i < PLAYERS_COUNT; i++)
        {
            if (players_are_mutual_allies(plyr_idx, i))
            {
                if (slabmap_owner(slb) == i)
                {
                    return true;
                }
            }
        }
    }
    else
    {
        if (slabmap_owner(slb) == plyr_idx)
            return true;
        /* endless worlds: allied keepers (co-op party or online allies) can drop creatures on each other's claimed land */
        if (creature && world_mode_active() && (slabmap_owner(slb) != plyr_idx) &&
            players_are_mutual_allies(plyr_idx, slabmap_owner(slb)))
            return true;
        /* endless worlds: a rival pair's keeper in a truce drops its creatures on its rival's ground (world_rivals.c; a
           computer keeper's Hand holds its creature outside the player's hand list, so not by the creature flag) */
        if (world_rivals_truce_ground(plyr_idx, slabmap_owner(slb)))
            return true;
    }
    if (allow_unclaimed && slabmap_owner(slb) == game.neutral_player_num && slab_kind_is_unowned_floor(slb->kind)) /* path or ice */
        return true;
    return false;
}

short can_place_thing_here(struct Thing *thing, long stl_x, long stl_y, long dngn_idx)
{
    struct Coord3d pos;
    TbBool allow_unclaimed_path;
    allow_unclaimed_path = is_creature_droppable_on_path(thing);
    if (!can_drop_thing_here(stl_x, stl_y, dngn_idx, allow_unclaimed_path)) {
      return false;
    }
    pos.x.val = subtile_coord_center(stl_x);
    pos.y.val = subtile_coord_center(stl_y);
    pos.z.val = get_thing_height_at(thing, &pos);
    return !thing_in_wall_at(thing, &pos);
}

static TbBool hand_rule_unset(struct HandRule *hand_rule, const struct Thing *thing)
{
    return false;
}

static TbBool hand_rule_always(struct HandRule *hand_rule, const struct Thing *thing)
{
    return !hand_rule->allow;
}

static TbBool hand_rule_age_lower(struct HandRule *hand_rule, const struct Thing *thing)
{
    return (get_gameturn() - thing->creation_turn < hand_rule->param) ? !hand_rule->allow : !!hand_rule->allow;
}

static TbBool hand_rule_age_higher(struct HandRule *hand_rule, const struct Thing *thing)
{
    return (get_gameturn() - thing->creation_turn >= hand_rule->param) ? !hand_rule->allow : !!hand_rule->allow;
}

static TbBool hand_rule_dropped_time_lower(struct HandRule* hand_rule, const struct Thing* thing)
{
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    return (((get_gameturn() - cctrl->dropped_turn) <= hand_rule->param) && (cctrl->dropped_turn != 0)) ? !hand_rule->allow : !!hand_rule->allow;
}

static TbBool hand_rule_dropped_time_higher(struct HandRule* hand_rule, const struct Thing* thing)
{
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    return ((get_gameturn() - cctrl->dropped_turn) >= hand_rule->param) ? !hand_rule->allow : !!hand_rule->allow;
}

static TbBool hand_rule_lvl_lower(struct HandRule *hand_rule, const struct Thing *thing)
{
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    return (cctrl->exp_level + 1 < hand_rule->param) ? !hand_rule->allow : !!hand_rule->allow;
}

static TbBool hand_rule_lvl_higher(struct HandRule *hand_rule, const struct Thing *thing)
{
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    return (cctrl->exp_level + 1 > hand_rule->param) ? !hand_rule->allow : !!hand_rule->allow;
}

static TbBool hand_rule_at_action_point(struct HandRule *hand_rule, const struct Thing *thing)
{
    struct ActionPoint* apt = action_point_get(action_point_number_to_index(hand_rule->param));
    struct Coord3d refpos;
    refpos.x.val = apt->mappos.x.val;
    refpos.y.val = apt->mappos.y.val;
    refpos.z.val = 0;
    MapCoordDelta dist = get_2d_distance(&thing->mappos, &refpos);
    return (dist <= apt->range) ? !hand_rule->allow : !!hand_rule->allow;
}

static TbBool hand_rule_affected_by(struct HandRule *hand_rule, const struct Thing *thing)
{
    struct SpellConfig *spconf = get_spell_config(hand_rule->param);
    return (creature_under_spell_effect(thing, spconf->spell_flags)) ? !hand_rule->allow : !!hand_rule->allow;
}

static TbBool hand_rule_wandering(struct HandRule *hand_rule, const struct Thing *thing)
{
    return (get_creature_gui_job(thing) == CrGUIJob_Wandering) ? !hand_rule->allow : !!hand_rule->allow;
}

static TbBool hand_rule_working(struct HandRule *hand_rule, const struct Thing *thing)
{
    return (get_creature_gui_job(thing) == CrGUIJob_Working) ? !hand_rule->allow : !!hand_rule->allow;
}

static TbBool hand_rule_fighting(struct HandRule *hand_rule, const struct Thing *thing)
{
    return (get_creature_gui_job(thing) == CrGUIJob_Fighting) ? !hand_rule->allow : !!hand_rule->allow;
}

static TbBool hand_rule_block_pickup(struct HandRule* hand_rule, const struct Thing* thing)
{
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    return ((cctrl->hand_blocked_turns == 0) || hand_rule->allow);
}

typedef TbBool (*HandTestFn) (struct HandRule *rule, const struct Thing *thing);
static HandTestFn hand_rule_test_fns[] = {
    hand_rule_unset,
    hand_rule_always,
    hand_rule_age_lower,
    hand_rule_age_higher,
    hand_rule_lvl_lower,
    hand_rule_lvl_higher,
    hand_rule_at_action_point,
    hand_rule_affected_by,
    hand_rule_wandering,
    hand_rule_working,
    hand_rule_fighting,
    hand_rule_dropped_time_higher,
    hand_rule_dropped_time_lower,
    hand_rule_block_pickup,
};

TbBool eval_hand_rule_for_thing(struct HandRule *rule, const struct Thing *thing_to_pick)
{
    return hand_rule_test_fns[(int)rule->type](rule, thing_to_pick);
}

TbBool thing_pickup_is_blocked_by_hand_rule(const struct Thing *thing_to_pick, PlayerNumber plyr_idx) {
    if (cube_bound(thing_to_pick)) return true;
    struct Dungeon* dungeon = get_dungeon(plyr_idx);
    if (dungeon_invalid(dungeon))
    {
        ERRORLOG("Invalid dungeon for player %d, creature index %d model %d owner %d",
            (int)plyr_idx, (int)thing_to_pick->index, (int)thing_to_pick->model, (int)thing_to_pick->owner);
        return false;
    }
    if (thing_is_creature(thing_to_pick))
    {
        if (thing_to_pick->model < 0 || thing_to_pick->model >= CREATURE_TYPES_MAX)
        {
            ERRORLOG("Creature index %d has out-of-range model %d (max %d), class_id %d, owner %d, alloc_flags 0x%02x",
                (int)thing_to_pick->index, (int)thing_to_pick->model, (int)CREATURE_TYPES_MAX,
                (int)thing_to_pick->class_id, (int)thing_to_pick->owner, (unsigned)thing_to_pick->alloc_flags);
            return false;
        }
        struct HandRule hand_rule;
        TbBool overwrite_default_block = false;
        for (int i = HAND_RULE_SLOTS_COUNT - 1; i >= 0; i--)
        {
            hand_rule = dungeon->hand_rules[thing_to_pick->model][i];
            if (hand_rule.enabled
                && hand_rule.type != HandRule_Unset
                && eval_hand_rule_for_thing(&hand_rule, thing_to_pick))
            {
                if (hand_rule.type == HandRule_BlockedPickup)
                {
                    overwrite_default_block = true;
                }

                return true;
            }
        }
        if (overwrite_default_block == false)
        {
            struct CreatureControl* cctrl = creature_control_get_from_thing(thing_to_pick);
            return (cctrl->hand_blocked_turns != 0);
        }
    }
    return false;
}

void reset_hand_rules(void)
{
    struct Dungeon* dungeon;
    for (int i = 0; i < DUNGEONS_COUNT; i++)
    {
        dungeon = get_dungeon(i);
        memset(dungeon->hand_rules, 0, sizeof(dungeon->hand_rules));
    }
}

void script_set_hand_rule(PlayerNumber plyr_idx, long crtr_id,long hand_rule_action,long hand_rule_slot,long hand_rule_type,long param)
{
    long crtr_id_start = ((crtr_id == CREATURE_ANY) || (crtr_id == CREATURE_NOT_A_DIGGER)) ? 0 : crtr_id;
    long crtr_id_end = ((crtr_id == CREATURE_ANY) || (crtr_id == CREATURE_NOT_A_DIGGER)) ? CREATURE_TYPES_MAX : crtr_id + 1;

    struct Dungeon* dungeon;

    for (int ci = crtr_id_start; ci < crtr_id_end; ci++)
    {

        //todo maybe should use creature_model_matches_model somewhere?
        if (crtr_id == CREATURE_NOT_A_DIGGER)
        {
            if (creature_kind_is_for_dungeon_diggers_list(plyr_idx,ci))
            {
                continue;
            }
        }
        dungeon = get_dungeon(plyr_idx);
        if (hand_rule_action == HandRuleAction_Allow || hand_rule_action == HandRuleAction_Deny)
        {
            dungeon->hand_rules[ci][hand_rule_slot].enabled = 1;
            dungeon->hand_rules[ci][hand_rule_slot].type = hand_rule_type;
            dungeon->hand_rules[ci][hand_rule_slot].allow = hand_rule_action;
            dungeon->hand_rules[ci][hand_rule_slot].param = param;
        } else
        {
            dungeon->hand_rules[ci][hand_rule_slot].enabled = hand_rule_action == HandRuleAction_Enable;
        }
    }
}

/******************************************************************************/
