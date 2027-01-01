/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file game_loop.c
 *     Module which contains functions from the main game loop.
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kfx/renderer/RendererManager.h"
#include "keeperfx.hpp"

#include "bflib_math.h"
#include "bflib_keybrd.h"
#include "bflib_sound.h"
#include "thing_list.h"
#include "thing_data.h"
#include "game_lghtshdw.h"
#include "player_computer.h"
#include "thing_effects.h"
#include "thing_navigate.h"
#include "thing_objects.h"
#include "room_data.h"
#include "room_workshop.h"
#include "map_columns.h"
#include "creature_states.h"
#include "magic_powers.h"
#include "power_hand.h"
#include "game_merge.h"
#include "sounds.h"
#include "game_legacy.h"
#include "replay.h"
#include "replay_rewind.h"
#include "game_loop.h"
#include "test_highmem.h"
#include "lua_triggers.h"


#include "kjm_input.h"
#include "moonphase.h"
#include "vidmode.h"
#include "frontend.h"
#include "game_saves.h"
#include "bflib_mouse.h"
#include "front_simple.h"
#include "bflib_datetm.h"
#include "bflib_inputctrl.h"
#include "bflib_sndlib.h"
#include "vidfade.h"
#include "config_keeperfx.h"
#include "api.h"
#include "player_instances.h"
#include "net_game.h"
#include "lvl_filesdk1.h"
#include "config_sounds.h"
#include "lens_api.h"
#include "scrcapt.h"
#include "frontmenu_ingame_evnt.h"
#include "engine_redraw.h"
#include "engine_render.h"
#include "bflib_crash.h"
#include "gui_topmsg.h"
#include "front_easter.h"
#include "front_input.h"
#include "net_exchange_gameplay.h"
#include "net_spectator.h"
#include "packets.h"
#include "local_camera.h"
#include "roomspace_input.h"
#include "timer.h"

#include "kfx/save/SaveManager.h"
#include "world_stream.h"
#include "world_menu.h"
#include "world_info_shade.h"
#include "world_hand_predict.h"
#include "net_state.h"
#include "world_caretaker.h"
#include "lag_watch.h"
#include "kfx/platform/PlatformManager.h"
#include "builtin_server.h"
#include "world_rules.h"
#include "front_scenery.h"
#include "front_main.h"
#include "thing_creature.h"
#include "world_game_menu.h"
#include "world_attract.h"
#include "world_loading.h"
#include "world_curtain.h"
#include "world_faction_pick.h"
#include "dm_lobby.h"
#include "online_host.h"
#include "online_client.h"
#include "player_profile.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

extern void startup_network_game(CoroutineLoop *context, TbBool local);
extern void faststartup_network_game(CoroutineLoop *context);
extern CoroutineLoopState set_not_has_quit(CoroutineLoop *context);
void update_frontend_delta_time();
bool use_delta_time();

/******************************************************************************/
static short do_draw;
#define REWIND_TURNS_PER_SECOND 60
static int64_t next_rewind_step_ns;
static long double average_frame_draw_time = 1;

float interpolate_time = 0;

extern int32_t fps_limit_secondary;
extern long double process_frame_time;
extern long double time_since_last_draw;
extern long double multiplayer_clock_adjust;
extern long double host_packet_received;


/******************************************************************************/
/*
 *  Dungeon core destruction
 */
/******************************************************************************/

static void powerful_magic_breaking_sparks(struct Thing* breaktng)
{
    struct Coord3d pos;
    struct ObjectConfigStats* objst = get_object_model_stats(breaktng->model);
    pos.x.val = subtile_coord_center(breaktng->mappos.x.stl.num + GAME_RANDOM(11) - 5);
    pos.y.val = subtile_coord_center(breaktng->mappos.y.stl.num + GAME_RANDOM(11) - 5);
    pos.z.val = get_floor_height_at(&pos);
    draw_lightning(&breaktng->mappos, &pos, objst->effect.spacing, objst->effect.beam);
    if (!S3DEmitterIsPlayingSample(breaktng->snd_emitter_id, objst->effect.sound_idx)) {
        thing_play_sample(breaktng, objst->effect.sound_idx + SOUND_RANDOM(objst->effect.sound_range), NORMAL_PITCH, -1, 3, 1, 6, FULL_LOUDNESS);
    }
}

void initialise_devastate_dungeon_from_heart(PlayerNumber plyr_idx)
{
    lua_on_dungeon_destroyed(plyr_idx);

    struct Dungeon* dungeon;
    dungeon = get_dungeon(plyr_idx);
    if (dungeon->devastation_turn == 0)
    {
        struct Thing* heartng;
        heartng = get_player_soul_container(plyr_idx);
        if (thing_exists(heartng)) {
            dungeon->devastation_turn = 1;
            dungeon->devastation_centr_x = heartng->mappos.x.stl.num;
            dungeon->devastation_centr_y = heartng->mappos.y.stl.num;
        }
        else {
            dungeon->devastation_turn = 1;
            dungeon->devastation_centr_x = game.map_subtiles_x / 2;
            dungeon->devastation_centr_y = game.map_subtiles_y / 2;
        }
    }
}

void process_dungeon_destroy(struct Thing* heartng)
{
    if (heartng->owner == game.neutral_player_num)
        return;
    long plyr_idx = heartng->owner;
    struct Dungeon* dungeon = get_dungeon(plyr_idx);
    struct Thing* soultng = thing_get(dungeon->free_soul_idx);
    struct ObjectConfigStats* objst = get_object_model_stats(heartng->model);
    struct CreatureControl* sctrl;
    if (dungeon->heart_destroy_state == 0)
    {
        return;
    }
    if (heartng->index != dungeon->dnheart_idx)
    {
        return;
    }
    TbBool no_backup = !(dungeon->backup_heart_idx > 0);
    if (!no_backup)
    {
        struct Thing* backup = thing_get(dungeon->backup_heart_idx);
        if (!thing_is_dungeon_heart(backup))
        {
            ERRORLOG("%s had invalid backup heart %s during heart destruction", player_code_name(plyr_idx), thing_model_name(backup));
            dungeon->backup_heart_idx = 0;
            backup = find_players_backup_dungeon_heart(dungeon->owner);
            if (thing_is_dungeon_heart(backup))
            {
                dungeon->backup_heart_idx = backup->index;
            }
            else
            {
                no_backup = true;
            }
        }
    }
    powerful_magic_breaking_sparks(heartng);
    struct Coord3d* central_pos = &heartng->mappos;
    switch (dungeon->heart_destroy_state)
    {
    case 1:
        if (no_backup)
        {
            // A player who plays without a heart (HEARTREQUIRED off) loses only the heart: the dungeon doesn't crumble
            if (player_needs_heart(plyr_idx))
            {
                initialise_devastate_dungeon_from_heart(plyr_idx);
            } else
            if (dungeon->heart_destroy_turn == 0)
            {
                lua_on_dungeon_destroyed(plyr_idx);
            }
        }
        else
        {
            if ((dungeon->heart_destroy_turn == 10) && (dungeon->free_soul_idx == 0))
            {
                if (!thing_exists(soultng))
                {
                    soultng = create_creature(central_pos, get_players_spectator_model(plyr_idx), plyr_idx);
                }
                if (!thing_is_invalid(soultng))
                {
                    dungeon->num_active_creatrs--;
                    dungeon->owned_creatures_of_model[soultng->model]--;
                    sctrl = creature_control_get_from_thing(soultng);
                    set_flag(sctrl->creature_state_flags,TF2_Spectator);
                    dungeon->free_soul_idx = soultng->index;
                    short xplevel = 0;
                    if (dungeon->lvstats.player_score > 1000)
                    {
                        xplevel = min(((dungeon->lvstats.player_score - 1000) / 10), (CREATURE_MAX_LEVEL - 1));
                    }
                    set_creature_level(soultng, xplevel);
                    initialise_thing_state(soultng, CrSt_CreatureWantsAHome);
                }
            }
            else if (dungeon->heart_destroy_turn == 20)
            {
                // Sets soultng to be invisible for a short amount of time.
                sctrl = creature_control_get_from_thing(soultng);
                set_flag(sctrl->spell_flags, CSAfF_Invisibility);
                sctrl->force_visible = 0;
            }
            else if (dungeon->heart_destroy_turn == 25)
            {
                struct Thing* bheartng = thing_get(dungeon->backup_heart_idx);
                if (thing_is_creature_spectator(soultng))
                {
                    struct Coord3d movepos = bheartng->mappos;
                    movepos.z.val = get_ceiling_height_at(&movepos);
                    move_thing_in_map(soultng, &movepos);
                }
            }
            else if (dungeon->heart_destroy_turn == 28)
            {
                // Clears soultng invisibility.
                sctrl = creature_control_get_from_thing(soultng);
                clear_flag(sctrl->spell_flags, CSAfF_Invisibility);
                sctrl->force_visible = 0;
            }
            else if (dungeon->heart_destroy_turn == 30)
            {
                dungeon->free_soul_idx = 0;
                destroy_object(soultng);
            }
        }
        dungeon->heart_destroy_turn++;
        if (dungeon->heart_destroy_turn < 32)
        {
            if (GAME_RANDOM(96) < (dungeon->heart_destroy_turn << 6) / 32 + 32) {
                create_used_effect_or_element(central_pos, objst->effect.particle, plyr_idx, heartng->index);
            }
        }
        else
        { // Got to next phase
            dungeon->heart_destroy_state = 2;
            dungeon->heart_destroy_turn = 0;
        }
        break;
    case 2:
        dungeon->heart_destroy_turn++;
        if (dungeon->heart_destroy_turn < 32)
        {
            create_used_effect_or_element(central_pos, objst->effect.particle, plyr_idx, heartng->index);
        }
        else
        { // Got to next phase
            dungeon->heart_destroy_state = 3;
            dungeon->heart_destroy_turn = 0;
        }
        break;
    case 3:
        if (no_backup && player_needs_heart(plyr_idx) &&
            !(game.conf.rules[plyr_idx].gameplay.classic_bugs_flags & ClscBug_NoHandPurgeOnDefeat))
            release_hellhound_guest_hands(plyr_idx);
        // Drop all held things, by keeper
        if ((dungeon->num_things_in_hand > 0) && ((game.conf.rules[plyr_idx].gameplay.classic_bugs_flags & ClscBug_NoHandPurgeOnDefeat) == 0))
        {
            // A player who plays without a heart (HEARTREQUIRED off) keeps what is in its hand
            if (no_backup && player_needs_heart(plyr_idx))
                dump_all_held_things_on_map(plyr_idx, central_pos->x.stl.num, central_pos->y.stl.num);
        }
        // Drop all held things, by computer player
        struct Computer2* comp;
        comp = get_computer_player(plyr_idx);
        if (no_backup && player_needs_heart(plyr_idx))
            computer_force_dump_held_things_on_map(comp, central_pos);
        // Now if players things are still in hand - they must be kept by enemies
        // Got to next phase
        dungeon->heart_destroy_state = 4;
        dungeon->heart_destroy_turn = 0;
        break;
    case 4:
        // Final phase - destroy the heart, both pedestal room and container thing
    {
        struct Thing* efftng;
        efftng = create_used_effect_or_element(central_pos, objst->effect.explosion1, plyr_idx, heartng->index);
        if (!thing_is_invalid(efftng))
            efftng->shot_effect.hit_type = THit_HeartOnlyNotOwn;
        efftng = create_used_effect_or_element(central_pos, objst->effect.explosion2, plyr_idx, heartng->index);
        if (!thing_is_invalid(efftng))
            efftng->shot_effect.hit_type = THit_HeartOnlyNotOwn;
        destroy_dungeon_heart_room(plyr_idx, heartng);
        destroy_object(heartng);
    }
    { // If there is another heart owned by this player, set it to "working" heart
        struct PlayerInfo* player;
        player = get_player(plyr_idx);
        init_player_start(player, true);
        if (player_has_heart(plyr_idx) && (dungeon->heart_destroy_turn <= 0))
        {
            // If another heart was found, stop the process
            dungeon->devastation_turn = 0;
        }
        else
        {
            if (game.heart_lost_display_message)
            {
                if (is_my_player_number(dungeon->owner))
                {
                    const char* objective = (game.heart_lost_quick_message) ? game.quick_messages[game.heart_lost_message_id] : get_string(game.heart_lost_message_id);
                    process_objective(objective,dungeon->owner, game.heart_lost_message_target, 0, 0);
                }
            }
            // If this is the last heart the player had, finish him - unless he plays without a heart (HEARTREQUIRED off)
            if (player_needs_heart(plyr_idx))
            {
                setup_all_player_creatures_and_diggers_leave_or_die(plyr_idx);
                player->allied_players = pmask_of(player->id_number);
                /* not in endless worlds (2026-11-12): revealing every loaded chunk took 160 ms on a busy server, and a
                   fallen keeper starts again rather than watching; the fog of war stays the server's */
                if (world_rule_stock_multiplayer() && !world_mode_active()) /* (D71, a rule) */
                    reveal_whole_map(player);
            }
        }
    }
    dungeon->heart_destroy_state = 0;
    dungeon->heart_destroy_turn = 0;
    break;
    }
}

/******************************************************************************/





// Using Alt-F4, or similar operating system close requests
static void force_application_close()
{
    extern int frontend_menu_state;

    /* Time Stop discards packets. An OS close must leave through local
       shutdown, even for a spectator, without waiting for a game turn. */
    if (game.lion_scene) {
        SYNCLOG("Last Eclipse: local close during Time Stop");
        exit_keeper = 1;
        return;
    }
    TbBool network_paused = network_is_active() && flag_is_set(game.operation_flags, GOF_Paused);
    /* Endless world: a computer-controlled seat's packets are never processed, so its close request would be lost; in
       single player also a seat that no longer exists or isn't this user's (audit 2026-11-09) */
    const TbBool lost_request = world_mode_active() && (get_my_player() != INVALID_PLAYER) &&
        (flag_is_set(get_my_player()->allocflags, PlaF_CompCtrl) || world_local_input_lost());
    if ((frontend_menu_state == 0) && (get_my_player() != INVALID_PLAYER) && !network_paused && !lost_request) {
        set_players_packet_action(get_my_player(), PckA_ForceApplicationClose, 0, 0, 0, 0);
        return;
    }
    exit_keeper = 1;
}

static bool keeper_wait_for_screen_focus()
{
    do {
        if ( !poll_inputs() )
        {
          force_application_close();
          break;
        }
        if (LbIsActive())
          return true;
        if (!world_rule_focus_freeze()) /* (D53, a rule: one keeper's world stops, its built-in server with it) */
          return true;
        if (!freeze_game_on_focus_lost())
          return true;
        lag_watch_idle();
        LbSleepFor(50);
        update_gameplay_delta_time();
        local_state.process_turn_time = 1.0;
        time_since_last_draw = 1.0;
    } while ((!exit_keeper) && (!quit_game));
    return false;
}

static void find_frame_rate(void)
{
    static TbClockMSec prev_time2=0;
    static TbClockMSec cntr_time2=0;
    unsigned long curr_time;
    curr_time = LbTimerClock();
    cntr_time2++;
    if (curr_time-prev_time2 >= 1000)
    {
        double time_fdelta = 1000.0*((double)(cntr_time2))/(curr_time-prev_time2);
        prev_time2 = curr_time;
        local_state.time_delta = (uint32_t)(time_fdelta*256.0);
        cntr_time2 = 0;
    }
}

static void packet_load_find_frame_rate(unsigned long incr)
{
    static TbClockMSec start_time=0;
    static TbClockMSec extra_frames=0;
    TbClockMSec curr_time;
    curr_time = LbTimerClock();
    if ((curr_time-start_time) < 5000)
    {
        extra_frames += incr;
    } else
    {
        double time_fdelta = 1000.0*((double)(extra_frames+incr))/(curr_time-start_time);
        start_time = curr_time;
        local_state.time_delta = (uint32_t)(time_fdelta*256.0);
        extra_frames = 0;
    }
}

/**
 * Checks if the game screen needs redrawing.
 */
static short display_should_be_updated_this_turn(void)
{
    if ((game.operation_flags & GOF_Paused) != 0)
      return true;
    if ( (replay.turns_fastforward == 0) && (!replay.loading_in_progress) )
    {
      find_frame_rate();
      if ( (local_state.fast_forward == 0) || ((get_gameturn() % local_state.fast_forward) == 0) )
        return true;
    } else
    if ( ((get_gameturn() & 0x3F)==0) ||
         ((replay.loading_in_progress) && ((get_gameturn() & 7)==0)) )
    {
      packet_load_find_frame_rate(64);
      return true;
    }
    return false;
}

static long double get_turn_start()
{
    if (builtin_server_direct() && !flag_is_set(game.operation_flags, GOF_Paused))
        return 1.0L - builtin_server_direct_lead(); /* (its own built-in server, D9: the input goes a round trip early) */
    if (game.input_lag_turns > 0 || ! network_is_active() || netstate_thin_mode())
        return 1.0;

    // Aim to exchange network packets before the turn ends.  If drawing
    // another frame could miss this deadline, skip it.
    // In a 3-4 player game, clients must be 2 frames early.
    const int frames = 1 + (netstate.my_id != SERVER_ID && game.human_players_count > 2);
    return 1.0 - frames * average_frame_draw_time * multiplayer_clock_adjust * max(local_state.fast_forward, 1);
}

static void update_multiplayer_clock_adjust(void)
{
    multiplayer_clock_adjust = 1.0;
    if (netstate_is_client()) { /* mp: D19 */
        if (netstate_remote_play()) {
            multiplayer_clock_adjust = netstate_playback_rate();
            return;
        }
        /* thin client: play the server's turns faster while they pile up; gently drain a 2-turn buffer down to 1
           so steady links don't stay parked 50-100 ms behind (2026-12-25) */
        const int queued = netstate_client_queued();
        if (queued > 2) {
            multiplayer_clock_adjust = min(10.0L, 1.0L + (queued - 2) * 0.5L);
        } else if (queued == 2) {
            multiplayer_clock_adjust = 1.04L;
        }
        return;
    }
    if (network_is_active() && network_user_is_spectator(netstate.my_id)) {
        if (network_spectator_is_catching_up()) {
            multiplayer_clock_adjust = 10.0;
        }
        return;
    }
    if (netstate.my_id == SERVER_ID || !network_is_active()) {
        return;
    }

    if (game.input_lag_turns == 0)
    {
        // Adjust the clock rate so that the host packet is received at
        // process_turn_time == 1.0 (on average).  If it is received later,
        // reduce the scaling factor (< 1.0) so that the next turn takes a
        // little longer in real time.  Vice-versa if it is early.
        multiplayer_clock_adjust = 1 + (1 - host_packet_received) / 20;
        host_packet_received = 1.0;
    }
    else
    {
        const long double tick_ns_one_turn = 1e9L / turns_per_second;
        const long double tick_ns_adjusted_turn = tick_ns_one_turn + multiplayer_speed_adjustment_ns;
        assert (tick_ns_adjusted_turn > 0);
        multiplayer_clock_adjust = tick_ns_one_turn / tick_ns_adjusted_turn;
    }
}

/* When a frame remains in flight at high speed, keep servicing inputs
 * and packets. Yield CPU to the renderer and limit how far offline play
 * runs ahead of a frozen picture. Never gate network simulation here. */
static int64_t test_present_until;
static int64_t busy_since;
static GameTurn busy_turn;
static TbBool busy_warned;

static TbBool gameplay_present_busy(void)
{
    const int64_t now=get_time_tick_ns();
    const TbBool busy=now<test_present_until || !RendererCanPresent();
    if (!busy || local_state.fast_forward<=1 || !world_mode_active())
    {
        if (busy_warned)
            SYNCLOG("Fast-forward display resumed after %ld ms, %lu turns elapsed",
                (long)((now-busy_since)/1000000),(unsigned long)(get_gameturn()-busy_turn));
        busy_since=0;
        busy_warned=false;
        return busy;
    }
    if (!busy_since) { busy_since=now; busy_turn=get_gameturn(); }
    const int64_t ms=(now-busy_since)/1000000;
    if (ms>=250 && !busy_warned)
    {
        WARNLOG("Fast-forward display busy for %ld ms at %ldx, %lu turns since first missed frame",
            (long)ms,(long)local_state.fast_forward,(unsigned long)(get_gameturn()-busy_turn));
        busy_warned=true;
    }
    if (ms>=75 && !network_is_active() && !replay.load_enable)
    {
        frametime_start_measurement(Frametime_Sleep);
        SDL_Delay(ms>=150 ? 10 : 1);
        frametime_end_measurement(Frametime_Sleep);
    }
    return true;
}

/* Sampling follows completed frames. Never let the render limiter's busy
 * loop replay the same click, or consume the CPU polling the UI. */
static TbBool frame_input_due;
static int64_t next_sample_ns;
static TbClockMSec last_input_sent;

/* The room tools restate their mode every poll. Only a change or an
 * actual button edge needs another immediate packet. The server still
 * receives held controls and the mode at the simulation cadence. */
static TbBool repeat_room_tool(const struct Packet *p)
{
    if ((p->action < PckA_SetRoomspaceAuto || p->action > PckA_SetRoomspaceHighlight)
        && p->action != PckA_SetRoomspaceDragPaint)
        return false;
    const struct Packet *last = netstate_client_last_input();
    return last && last->action == p->action && last->actn_par1 == p->actn_par1 &&
        last->actn_par2 == p->actn_par2 &&
        !(p->control_flags & (PCtr_LBtnClick | PCtr_RBtnClick | PCtr_LBtnRelease | PCtr_RBtnRelease));
}

// this one isn't static for now, because it's used in the network code
// if networking had its own thread, it wouldn't need the yield that calls this function, but for now it does
void gameplay_loop_draw()
{
    int64_t lag_draw_t0 = 0;
    if (network_is_active()) {
        netstate.sp->update(NULL);
    }
    if (use_delta_time())
        do_draw = true;

    update_gameplay_delta_time();
    if (local_state.rewinding)
        local_state.process_turn_time = 1.0;

    if (!game.lion_scene && (local_state.process_turn_time > 1.0 || local_state.fast_forward >= GAME_FAST_FORWARD_MAX)
        && time_since_last_draw < 1.0 && !netstate_remote_play())
        do_draw = false;
    builtin_server_child_turn(); /* (saves and stops when its owner or its game is gone) */
    if (builtin_server_child())
    {
        /* single player's built-in server: no window at all (builtin_server.c); with no frames to draw it sleeps until
           its next turn is due, as a frame limiter would (it spun a whole core before: 105% of one, 2026-12-07) */
        do_draw = false;
        builtin_server_child_clock(); /* (due when its owner's next input has come: the direct path, D9) */
        const long double turns_per_millisecond = turns_per_second * multiplayer_clock_adjust * max(local_state.fast_forward, 1) / 1000.L;
        if (local_state.process_turn_time + turns_per_millisecond < 1.0) {
            frametime_start_measurement(Frametime_Sleep);
            SDL_Delay(1);
            frametime_end_measurement(Frametime_Sleep);
        }
        return;
    }
    else if (netstate_dedicated() && network_is_active())
    {
        /* a dedicated server draws every 10 s: it is watched now and then, not played (a frame cost the game turn
           ~11 ms with 100 keepers: 2026-11-09 profile) */
        static TbClockMSec last_drawn = 0;
        const TbClockMSec now = LbTimerClock();
        if (now - last_drawn < 10000)
            do_draw = false;
        else if (do_draw)
            last_drawn = now;
    }

    const TbBool capped = fps_limit_current > 0 && process_frame_time < 1.0;
    const TbBool renderer_busy = do_draw && gameplay_present_busy();
    if (capped || renderer_busy) {
        const int64_t gate_start = get_time_tick_ns();
        do_draw = false;
        frametime_start_measurement(Frametime_Sleep);
        const long double turns_per_millisecond = turns_per_second * multiplayer_clock_adjust * max(local_state.fast_forward, 1) / 1000.L;
        if (local_state.process_turn_time + turns_per_millisecond < 1.0 ||
            (netstate_remote_play() && !netstate_client_queued())) {
            if (!SaveManager_PrimeIdle())
                SDL_Delay(1);
        }
        frametime_end_measurement(Frametime_Sleep);
        if (world_mode_active())
            world_info_gate(get_time_tick_ns() - gate_start, renderer_busy, capped);
        return;
    }

    // Floats are used a lot in the drawing related functions. But keep in mind integers are typically preferred for logic related functions.
    frametime_start_measurement(Frametime_Draw);

    /* Hold the exact last presented frame for a defeated player. Network
     * input and the remaining keepers' simulation continue independently. */
    if (quit_game || exit_keeper || dm_hold_frame()) {
        do_draw = false;
    }
    if ( do_draw ) {
        // Frame rate limiter
        if (fps_limit_current > 0) {
            process_frame_time = min(1.L, process_frame_time - 1.L);
        }
        // Update lights
        lag_draw_t0 = get_time_tick_ns();
        const int64_t world_prof_frame = world_prof_now();
        update_light_render_area();
        if (frametime_enabled())
            framerate_measurement_capture(Framerate_Draw);
        local_state.delta_time = min(time_since_last_draw, 1.L);
        time_since_last_draw = 0;
        interpolate_time = min(max(local_state.process_turn_time, 0.L), 1.L);
        keeper_screen_redraw();
        world_prof_add(WPS_Frame, world_prof_frame);
    }
    keeper_wait_for_screen_focus();
    // Direct information/error messages
    if (do_draw && RendererBeginFrame()) {
        perform_any_screen_capturing();
        if (!game.lion_scene && !world_faction_pick_open())
            draw_onscreen_direct_messages();
        RendererEndFrame();
    }
    // Move the graphics window to center of screen buffer and swap screen
    if ( do_draw ) {
        const int64_t lag_present_t0 = get_time_tick_ns();
        RendererPresentFrame();
        frame_input_due = true;
        const int64_t lag_present_t1 = get_time_tick_ns();
        lag_watch_frame(lag_present_t0 - lag_draw_t0, lag_present_t1 - lag_present_t0);
        if (world_mode_active()) world_info_frame(lag_present_t1, lag_present_t0-lag_draw_t0, lag_present_t1-lag_present_t0);
    }
    frametime_end_measurement(Frametime_Draw);

    if ( do_draw ) {
        update_gameplay_delta_time();
        const long double delta = time_since_last_draw - average_frame_draw_time;
        average_frame_draw_time += delta * max(average_frame_draw_time, .05L) / 20;
    }
}

void network_yield_waiting_gameplay_packets()
{
    lbBufferKeyPresses = true;
    if (!poll_inputs()) {
        exit_keeper = 1;
    }
    lbBufferKeyPresses = false;
    gameplay_loop_draw();
    update_gameplay_delta_time();
    // Reduce game speed during lag spikes.
    if (local_state.process_turn_time > 2.0)
        local_state.process_turn_time = 2.0;
}

/* Test hooks of the crash report and the lag watch (2026-11-21): KFX_CRASH_TEST="turn[,kind]" crashes at that turn
   (kind 0 a memory fault, 1 abort(), 2 a stack overflow); KFX_LAG_TEST="turn,ms" makes that turn take ms longer. */
static int crash_test_recurse(int n)
{
    volatile char pad[4096];
    pad[0] = (char)n;
    if (n < 0)
        return 0;
    return crash_test_recurse(n + 1) + pad[0];
}

static void crash_and_lag_tests(void)
{
    static long crash_at = -2, crash_kind = 0, lag_at = -1, lag_ms = 0;
    static long busy_at=-1, busy_ms=0;
    if (crash_at == -2)
    {
        crash_at = -1;
        const char *c = getenv("KFX_CRASH_TEST");
        if (c != NULL)
            sscanf(c, "%ld,%ld", &crash_at, &crash_kind);
        const char *b=getenv("KFX_PRESENT_BUSY_TEST");
        if (b) sscanf(b,"%ld,%ld",&busy_at,&busy_ms);
        const char *l = getenv("KFX_LAG_TEST");
        if (l != NULL)
            sscanf(l, "%ld,%ld", &lag_at, &lag_ms);
    }
    if (busy_at>=0 && (long)game.play_gameturn==busy_at && busy_ms>0 && !network_is_active())
    {
        busy_at=-1;
        test_present_until=get_time_tick_ns()+min(busy_ms,10000L)*1000000LL;
        SYNCLOG("Test display busy for %ld ms",busy_ms);
    }
    if ((lag_at >= 0) && ((long)game.play_gameturn == lag_at) && (lag_ms > 0))
        LbSleepFor(lag_ms);
    if ((crash_at >= 0) && ((long)game.play_gameturn == crash_at))
    {
        SYNCLOG("Test switch KFX_CRASH_TEST: crashing now (kind %ld)", crash_kind);
        if (crash_kind == 1)
            abort();
        if (crash_kind == 2)
            crash_test_recurse(1); /* a stack overflow */
        *(volatile int *)(intptr_t)crash_kind = 1; /* (address 0: a memory fault) */
    }
}

static void gameplay_loop_logic()
{
    test_hooks_turn();
    if(flag_is_set(start_params.debug_flags, DFlg_PauseAtGameTurn))
    {
        static GameTurn previous_gameturn = 0;
        if(get_gameturn() >= start_params.pause_at_gameturn && get_gameturn() != previous_gameturn)
        {
            if(!game.paused_at_gameturn)
            {
                game.paused_at_gameturn = true;

                local_state.fast_forward = 0;
                if(replay.load_enable)
                {
                    disable_packet_mode();
                }
                set_packet_pause_toggle();
            }
        }
        previous_gameturn = get_gameturn();
    }

    const TbBool remote = !game.lion_scene && netstate_remote_play();
    if (use_delta_time())
        update_gameplay_delta_time();
    const TbBool turn_due = !use_delta_time() || local_state.process_turn_time >= get_turn_start();
    if (remote)
        netstate_service_tick();
    const int64_t now_ns = remote ? get_time_tick_ns() : 0;
    const TbBool sample = !remote || frame_input_due || now_ns >= next_sample_ns;
    if (!turn_due && !(remote && sample))
        return;
    uint32_t unsent_view = 0;
    if (remote && sample)
    {
        frame_input_due = false;
        next_sample_ns = now_ns + 25000000; /* keep servicing controls during renderer back pressure */
        /* Continuous controls are ORed by input(). A release between sends
           must replace the old movement, modifier and pointer samples. */
        struct Packet *p = get_local_packet();
        unsent_view = p->control_flags & (PCtr_ViewZoomIn | PCtr_ViewZoomOut | PCtr_ViewZoomPos |
            PCtr_ViewTiltUp | PCtr_ViewTiltDown | PCtr_ViewTiltReset);
        if (repeat_room_tool(p))
            p->action = PckA_None;
        /* Remote button edges are sent immediately on the poll that
           reads them. Never merge a prior turn's click into a new poll. */
        p->control_flags = 0;
        p->additional_packet_values = 0;
    }

#ifdef FUNCTESTING
    if(flag_is_set(start_params.functest_flags, FTF_Enabled))
    {
        FTestFrameworkState ftstate = ftest_update(NULL);
        if(ftstate == FTSt_InvalidState || ftstate == FTSt_TestsCompletedSuccessfully)
        {
            quit_game = true;
            exit_keeper = true;
            return;
        }
    }
#endif // FUNCTESTING
    do_draw = display_should_be_updated_this_turn() || (!LbIsActive());
    /* its own built-in server (D9): while this turn's input has gone and its turn is on the way, the input is not read
       again (it went into the next turn's input too): once a turn, as single player reads it */
    const TbBool input_held = !game.lion_scene && (!sample || builtin_server_direct_holds_input());
    if (!input_held)
    {
        const int64_t poll_start = get_time_tick_ns();
        const TbBool running = poll_inputs();
        if (game.lion_scene && !running) {
            force_application_close();
            return;
        }
        if (world_mode_active()) world_info_poll(get_time_tick_ns() - poll_start);
    }
    if (game.lion_scene) clear_packets();
    const TbBool rewind_held = !game.lion_scene && !input_held && is_game_key_pressed(Gkey_DumpToOldPos, false, true) && !a_menu_window_is_active()
        && !flag_is_set(get_local_user_state()->init_flags, UsrIF_NewMPMessage);
    local_state.rewinding = rewind_held && replay_rewind_available();
    if (local_state.rewinding)
    {
        const int64_t now = get_time_tick_ns();
        if (now >= next_rewind_step_ns)
        {
            next_rewind_step_ns = now + 1000000000 / REWIND_TURNS_PER_SECOND;
            replay_rewind_step();
        } else
            LbSleepFor(1);
        do_draw = true;
        return;
    }
    if (!dm_room.loading && !game.lion_scene && !input_held)
    {
        input_eastegg();
        input();
        if (!network_is_active() && (getenv("KFX_WORLD_CLIENTTEST") != NULL))
            world_client_test_input(); /* test hook KFX_WORLD_CLIENTTEST in single player too: its possession and walk */
        world_hand_predict_mouse_test(); /* test switch KFX_HANDPREDICT_MOUSETEST: the mouse picks up and drops an Imp */
    }
    if (netstate_is_client()) { /* mp: net */
        /* thin client: inputs go to the server once a turn's time; a turn is played when the server's has come */
        network_update(game.packets, sizeof(struct Packet));
        if (dm_room.active && !dm_room.loading) {
            dm_game_tick();
            if (dm_room.online && !dm_room.leaving && online_loopback() && getenv("KFX_ONLINE_TEST") &&
                getenv("KFX_ONLINE_FORFEIT") &&
                game.play_gameturn >= (GameTurn)atoi(getenv("KFX_ONLINE_FORFEIT")) && dm_leave_match())
                SYNCLOG("Online test: surrender requested through gameplay");
        }
        if (network_thin_client_server_gone())
            return;
        /* The server holds the turn until everyone has the first keyframe.
           The lobby must still tick while there are no more turns queued. */
        if (dm_room.loading) dm_loading_turn();
        if (!dm_room.loading && !game.lion_scene && !input_held)
            world_client_test_input(); /* test hook KFX_WORLD_CLIENTTEST: a dig drag's mouse */
        {
            static int logged = 0;
            if (logged++ == 0)
                SYNCLOG("Thin client: playing the server's turns (user %d, player %d)", (int)netstate.my_id, (int)my_player_number);
        }
        if (remote && sample)
        {
            local_camera_frame(get_local_packet(), now_ns);
            get_local_packet()->control_flags |= unsent_view;
        }
        const TbClockMSec now = LbTimerClock();
        const TbBool direct = builtin_server_direct(); /* (its own built-in server: once a turn, when due; D9) */
        /* discrete clicks/releases/actions go out on the frame they happen instead of waiting up to 50 ms for the
           next turn boundary; the server's netstate_server_take_input skips superseded idle packets (2026-12-25) */
        const TbBool event_due = !direct && (last_input_sent != 0) && netstate_packet_has_event(get_local_packet())
            && (!remote || !repeat_room_tool(get_local_packet()));
        if (sample && (direct ? builtin_server_direct_input_due(now) :
            (event_due || (last_input_sent == 0) || (now - last_input_sent >= (TbClockMSec)(1000 / max(turns_per_second, 1)))))) {
            const TbClockMSec period = 1000 / max(turns_per_second, 1);
            /* Preserve the fractional frame left over at 60/144 Hz. Do not
               send catch-up traffic after a long frame or a discrete edge. */
            last_input_sent = remote && !event_due && now - last_input_sent < 2*period
                ? last_input_sent + period : now;
            if (direct)
                builtin_server_direct_input_sent(now);
            prepare_local_packet_for_send();
            local_view_settings_sent(get_local_packet()); /* (its view settings, saved once they come back: D20) */
            const unsigned char action = get_local_packet()->action;
            netstate_client_send_input();
            if (remote)
                update_dig_prediction_cursor_preview();
            memset(get_local_packet(), 0, sizeof(struct Packet));
            if ((action == PckA_QuitToMainMenu) || (action == PckA_ForceApplicationClose)) {
                network_thin_client_leave(action == PckA_ForceApplicationClose);
                return;
            }
        }
        else if (remote && sample)
            preview_local_cursor(get_local_packet());
        if (!turn_due)
            return;
        if (netstate_client_queued() == 0) {
            if (!game.lion_scene) netstate_client_note_stall();
            if (!game.lion_scene && direct && !flag_is_set(game.operation_flags, GOF_Paused))
            {
                /* the direct path: its turn is on the way, due when it comes; the clock runs on meanwhile (frames wait
                   once it is due, as single player's when it is behind: gameplay_loop_draw), as far as a lag spike's */
                if (local_state.process_turn_time > 2.0)
                    local_state.process_turn_time = 2.0;
            }
            else if (remote) {
                /* Hold at the last authoritative endpoint. Repeated 0.95
                   rewinds made moving things oscillate during long stalls. */
                local_state.process_turn_time = 1.0L;
            }
            else if (local_state.process_turn_time > 0.95)
                local_state.process_turn_time = 0.95;
            if (!direct && builtin_server_playing() && (local_state.fast_forward > 0))
            {
                /* its own built-in server fast-forwarding sends a turn every 50 ms or so: this game waits for it
                   asleep, not spinning a core the server's turns could use (2026-12-11) */
                SDL_Delay(1);
            }
            return;
        }
        if (direct)
            builtin_server_direct_turn_came();
    } else if (exchange_packets() == PExR_Wait) {
        if (packets_take_spectator_wait())
            update_local_cameras(); /* a network spectator waiting for the next turn: its view still moves */
        return;
    }
    frametime_start_measurement(Frametime_Logic);
    if (frametime_enabled()) {
        framerate_measurement_capture(Framerate_Logic);
    }
    update_multiplayer_clock_adjust();
    update_gameplay_delta_time();
    if (!game.lion_scene && timer_enabled())
    {
        if (TimerGame)
        {
            TbBool won_level = (get_my_player()->victory_state == VicS_WonLevel);
            if (!won_level)
            {
                TimerTurns = get_gameturn();
            }
            if (TimerGameReal)
            {
                if (!won_level)
                {
                    if (TimerTurns != 0)
                    {
                        uint32_t turns = turns_per_second;
                        if (local_state.fast_forward > 0)
                        {
                            turns *= local_state.fast_forward;
                        }
                        if (TimerTurns % turns == 0)
                        {
                            update_game_time(&GameT, &GameSeconds);
                        }
                    }
                }
            }
        }
        else
        {
            if (!TimerFreeze)
            {
                update_time();
            }
        }
    }
    if (local_state.process_turn_time > turns_per_second + 1)
        local_state.process_turn_time = turns_per_second + 1;
    while (local_state.process_turn_time < 1.0)
    {
        gameplay_loop_draw();
        update_gameplay_delta_time();
    }
    local_state.process_turn_time -= 1.0;

    const int64_t lag_turn_t0 = get_time_tick_ns();
    if (netstate_is_client()) /* mp: net */
        update_thin_client();
    else if (netstate_is_server())
    {
        const int64_t sim_t0 = get_time_tick_ns();
        update();
        netstate_server_sim_time(get_time_tick_ns() - sim_t0);
    } else
        update();
    netstate_server_after_turn();
    crash_and_lag_tests();
    const int64_t elapsed_turn_ns=get_time_tick_ns()-lag_turn_t0;
    lag_watch_turn(elapsed_turn_ns, local_state.fast_forward == 0);
    if (world_mode_active()) world_info_turn(elapsed_turn_ns);

    frametime_end_measurement(Frametime_Logic);

    if(game.frame_step)
    {
        game.frame_step = false;
        set_packet_pause_toggle();
    }
}

static void gameplay_loop_network()
{
    if (! network_is_active())
        return;

    network_update(game.packets, sizeof(struct Packet));
}

static TbBool keeper_wait_for_next_turn(void)
{
    const long double tick_ns_one_sec = 1000000000.0;
    long double tick_ns_one_frame = -1;
    if ((game.view_mode_flags & GNFldD_WaitSleepMode) != 0)
    {
        // No idea when such situation occurs
        tick_ns_one_frame = tick_ns_one_sec;
    }
    if (local_state.fast_forward >= 0)
    {
        // Standard delaying system
        int32_t num_fps = turns_per_second;
        if (local_state.fast_forward > 0)
            num_fps *= local_state.fast_forward;

        tick_ns_one_frame = tick_ns_one_sec/num_fps;
    }

    if (tick_ns_one_frame >= 0) {
        static long double tick_ns_last_turn = 0;

        long double tick_ns_cur = get_time_tick_ns();
        long double tick_ns_used = tick_ns_cur - tick_ns_last_turn;
        long double tick_ns_delay = tick_ns_one_frame - tick_ns_used;
        if (multiplayer_speed_adjustment_ns != 0 && !network_user_is_spectator(netstate.my_id)) {
            tick_ns_delay += multiplayer_speed_adjustment_ns;
        }

        long double tick_ns_end = tick_ns_cur;
        // tick_ns_used: every level, initialized_time_point will be reset, so tick_ns_used may be less than 0 when enter level for the non-first time, Skip it directly to solve the problem.
        if (tick_ns_delay > 0 && tick_ns_used >= 0) {
            tick_ns_end = tick_ns_cur + tick_ns_delay;
            LbSleepUntilExt(tick_ns_end);
        }
        tick_ns_last_turn = tick_ns_end;
        return true;
    }

    return false;
}

static void gameplay_loop_timestep()
{
    if (! use_delta_time()) {
        frametime_start_measurement(Frametime_Sleep);
        // Make delay if the machine is too fast
        if (((!replay.load_enable) || (replay.turns_fastforward == 0)) && !local_state.rewinding) {
            keeper_wait_for_next_turn();
        }
        frametime_end_measurement(Frametime_Sleep);
    }
}

static void keeper_gameplay_loop(void)
{
    SYNCDBG(5,"Starting");
    busy_since=test_present_until=0;
    busy_warned=false;
    PaletteSetUserPalette(get_local_user(), engine_palette);
    if ((game.operation_flags & GOF_SingleLevel) != 0) {
        initialise_eye_lenses();
    }
    SYNCDBG(0,"Entering the gameplay loop for level %d",(int)get_loaded_level_number());
    LbErrorParachuteUpdate(); // For some reasone parachute keeps changing; Remove when won't be needed anymore

    SaveManager_PrimeSnapshot();
    frame_input_due = true;
    next_sample_ns = 0;
    last_input_sent = 0;
    initial_time_point();
    LbSleepExtInit();

    //the main gameplay loop starts
    while ((!quit_game) && (!exit_keeper))
    {
        frametime_start_measurement(Frametime_FullFrame);
        if (frametime_enabled())
            framerate_measurement_capture(Framerate_FullFrame);
        gameplay_loop_logic();
        if (online_host_enabled()) online_host_tick();
        profile_observe(false);
        gameplay_loop_draw();
        gameplay_loop_network();
        gameplay_loop_timestep();

        frametime_end_measurement(Frametime_FullFrame);
    } // end while
    profile_observe(true);
    profile_close();
    if (dm_room.returning) {
        turn_off_all_menus();
        free_swipe_graphic();
        network_dm_finish();
    }
    // A direct exit can bypass the next level's world_level_end. Join the
    // last writer and publish its outcome while the world and filesystem live.
    world_autosave_finish();
    SaveManager_DropSnapshot();
    engine_drop_fog_cache();
    SYNCDBG(0,"Gameplay loop finished after %lu turns",(unsigned long)get_gameturn());
    world_info_shade_reset();

    // Reset the game kind because we are not in a game anymore at this point
    game.game_kind = GKind_Unset;

    api_event("GAME_ENDED");
}


/* Endless (2026-12-08, "The Main Menu is lagging once again"): with VSYNC off nothing held the menus back, so they
   drew 2,000-4,500 frames a second (a whole screen each): a CPU core and the GPU busy for frames nobody sees, GPU time
   the main menu's live background (its hidden copy of the game) then lacked. The menus now draw at most at the
   screen's rate, or at FRAMES_PER_SECOND when that is a number, as the game itself does; with VSYNC (or a renderer
   that waits for the screen itself) the screen already holds them back. frame_start_ns: when this frame began. */
static void frontend_frame_cap(int64_t frame_start_ns)
{
    if (vsync_enabled || RendererPacesFramesItself())
        return;
    long limit = (fps_limit_main > 0) ? (long)fps_limit_main : (long)PlatformManager_GetDisplayRefreshRate();
    if (limit <= 0)
        limit = 60;
    if (limit < 30)
        limit = 30;
    const int64_t end = frame_start_ns + 1000000000LL / limit;
    const int64_t now = get_time_tick_ns();
    if (end > now)
        SDL_DelayPrecise((Uint64)(end - now));
}

static TbBool should_use_delta_time_on_menu()
{
    switch (frontend_menu_state) {
        case FeSt_MAIN_MENU:
        case FeSt_FELOAD_GAME:
        case FeSt_NET_SERVICE: /**< Network service selection, where player can select Serial/Modem/IPX/TCP IP/1 player. */
        case FeSt_NET_SESSION: /**< Network session selection screen, where list of games is displayed, with possibility to join or create own game. */
        case FeSt_NET_START: /**< Network game start screen (the menu with chat), when created new session or joined existing session. */
        case FeSt_LEVEL_STATS:
        case FeSt_HIGH_SCORES:
        case FeSt_FEDEFINE_KEYS:
        case FeSt_FEOPTIONS:
        case FeSt_LEVEL_SELECT:
        case FeSt_CAMPAIGN_SELECT:
        case FeSt_MAPPACK_SELECT:
        case FeSt_SKIRMISH_LOBBY:
        case FeSt_LAND_VIEW:
        case FeSt_NETLAND_VIEW:
        case FeSt_TORTURE:
        case FeSt_ENDLESS_MENU: /**< Endless Mode menus: at the screen's rate, as the stock menus */
        case FeSt_ENDLESS_LOAD:
        case FeSt_WORLD_LIST:
        case FeSt_SP_WORLDS: /* the main menu's pages (front_main.c) */
        case FeSt_SP_CREATE:
        case FeSt_MP_MENU:
            return true;
        default:
            return false;
    }
}

static TbBool faststartup_saved_packet_game(void)
{
    reenter_video_mode();
    if (!startup_saved_packet_game())
        return false;
    {
        struct PlayerInfo *player;
        player = get_my_player();
        player->display_flags &= ~PlaF6_PlyrHasQuit;
    }
    set_gui_visible(false);
    local_state.show_panel = false;
    return true;
}

static TbBool load_frontend_lists(void)
{
    /* Both background hosts request the same map pack. Keep the normal
       map-pack validation and fall back to the full catalogue on failure. */
    if (world_attract_active() && (start_params.operation_flags & GOF_SingleLevel) &&
        strcmp(start_params.selected_campaign, "levels/endless") == 0 &&
        init_campaigns_list_entries(&mappacks_list, 1) &&
        load_campaign_to_list("endless.cfg", &mappacks_list, FGrp_VarLevels))
        return true;

    // Make sure campaigns are loaded
    if (!load_campaigns_list(&campaigns_list ,FGrp_Campgn ,"campaigns","campgn_order.txt"))
    {
      ERRORLOG("No valid campaign files found");
      return false;
    }
    // Make sure mappacks are loaded
    if (!load_campaigns_list(&mappacks_list,FGrp_VarLevels,"mappacks","mappck_order.txt"))
    {
      WARNMSG("No valid mappack files found");
    }
    if (!load_campaigns_list(&mp_mappacks_list,FGrp_MpLevels,"multiplayer mappacks","mp_mappck_order.txt"))
    {
      WARNMSG("No valid multiplayer mappack files found");
    }
    return true;
}

static TbBool wait_at_frontend(void)
{
    static char failed_load_campaign[DISKPATH_SIZE];
    struct PlayerInfo *player;
    // This is an improvised coroutine-like stuff
    CoroutineLoop loop;
    memset(&loop, 0, sizeof(loop));

    SYNCDBG(0,"Falling into frontend menu.");
    // Moon phase calculation
    calculate_moon_phase(true,false);
    update_extra_levels_visibility();
    // Returning from Demo Mode
    if (game.mode_flags & MFlg_IsDemoMode)
    {
      close_packet_file();
      replay.load_enable = 0;
    }
    game.save_game_slot = -1;
    if (!load_frontend_lists())
    {
        exit_keeper = 1;
        return true;
    }
    //Set level number and campaign (for single level mode: GOF_SingleLevel)
    if ((start_params.operation_flags & GOF_SingleLevel) != 0)
    {
        TbBool result = false;
        if (start_params.selected_campaign[0] != '\0')
        {
            result = change_campaign(CampgnT_Default, start_params.selected_campaign);
        }
        if (!result) {
            if (!change_campaign(CampgnT_Default,"")) {
                WARNMSG("Unable to load default campaign for the specified level CMD Line parameter");
            }
            else if (start_params.selected_campaign[0] != '\0') { // only show this log message if the user actually specified a campaign
                WARNMSG("Unable to load campaign associated with the specified level CMD Line parameter, default loaded.");
            }
            else {
                JUSTLOG("No campaign specified. Default campaign loaded for selected level (%u).", start_params.selected_level_number);
            }
        }
        set_selected_level_number(start_params.selected_level_number);
        //game.selected_level_number = start_params.selected_level_number;
    }
    else
    {
        set_selected_level_number(first_singleplayer_level());
    }
    // A background process never opens the load/save catalogue.
    if (!world_attract_active())
        SaveManager_InitialiseSlots();

    #ifdef FUNCTESTING
    if(flag_is_set(start_params.functest_flags, FTF_Enabled)) //override for functional tests
    {
        FTestFrameworkState ft_prev_state = FTSt_InvalidState;
        FTestFrameworkState ft_current_state = ftest_update(&ft_prev_state);

        TbBool user_aborted_tests = ft_prev_state == FTSt_TestIsProcessingActions && ft_current_state == FTSt_TestIsProcessingActions;
        if(user_aborted_tests)
        {
            FTEST_FAIL_TEST("User aborted tests");
        }

        if(ft_current_state == FTSt_InvalidState || ft_current_state == FTSt_TestsCompletedSuccessfully || user_aborted_tests)
        {
            quit_game = true;
            exit_keeper = true;
            return true;
        }
        faststartup_network_game(&loop);
        coroutine_process(&loop);
        if (loop.error)
            exit_keeper = true;
        return true;
    }
    #endif

    // Prepare to enter PacketLoad game
    if (replay.load_enable)
    {
      if (!faststartup_saved_packet_game())
          exit_keeper = true;
      return true;
    }
    // Load single-player level directly from command line arguments (-server and -connect bypass this, autoloading a multiplayer map is handled elsewhere)
    if ((game.operation_flags & GOF_SingleLevel) != 0 && !(game_flags2 & (GF2_Connect | GF2_Server)))
    {
      faststartup_network_game(&loop);
      coroutine_process(&loop);
      if (loop.error)
          exit_keeper = true;
      return true;
    }

    if ( !setup_screen_mode_minimal(get_frontend_vidmode()) )
    {
      FatalError = 1;
      exit_keeper = 1;
      return true;
    }
    /* endless (2026-12-09): the start's loading picture stays (the mode set drew it again): this black frame was the
       flicker the user saw "after clicking Play on the Launcher" */
    if (!world_loading_screen_kept())
    {
      RendererClearScreen(0);
      RendererPresentFrame();
    }
    if (frontend_load_data() != Lb_SUCCESS)
    {
      ERRORLOG("Unable to load frontend data");
      exit_keeper = 1;
      return true;
    }
    memset(scratch, 0, PALETTE_SIZE);
    RendererPaletteSet(scratch);
    FrontendMenuState startup_state = get_startup_menu_state();
    /* Return an Online player to the account that made the assignment. */
    if (online.joined) startup_state = FeSt_MAIN_MENU;
    if (failed_load_campaign[0] != '\0') {
        if (SaveManager_ResumeCampaign(failed_load_campaign)) {
            startup_state = FeSt_LAND_VIEW;
        }
        failed_load_campaign[0] = '\0';
    }
    if (dm_room.returning) {
        dm_room.returning = false;
        if (!dm_room.online) {
            front_dm_resume();
            startup_state = FeSt_SP_CREATE;
        }
    }
    frontend_set_state(startup_state);
    front_main_prepare_title(); /* scale the title under the curtain, before the first interactive frame */

    // Once the Mouse Sprite initialization is complete, the sprite's position needs to be reset because it defaults to (0, 0).
    // Note that we cannot use LbMoveGameCursorToHostCursor for this, because the buffer position may remain unchanged.
    LbMouseSetPositionInitial(lbDisplay.MMouseX, lbDisplay.MMouseY);

    try_restore_frontend_error_box();

    memset(lbKeyPressed, 0, sizeof(lbKeyPressed));
    poll_inputs();
    clear_mouse_pressed_lrbutton();

    short finish_menu = 0;
    clear_flag(game.mode_flags, MFlg_DemoMode);
    // TODO move to separate function
    // Begin the frontend loop
    long fe_last_loop_time = LbTimerClock();
    if (dm_room.active) dm_leave();
    world_loading_stop("back in the menus"); /* (endless: a world's loading screen never outlives its start) */
    do
    {
      const int64_t fe_now = get_time_tick_ns();
      int64_t fe_draw_ns = 0, fe_present_ns = 0;
      if (!poll_inputs())
      {
        force_application_close();
        SYNCDBG(0,"Windows Control exit condition invoked");
        break;
      }
      update_mouse();
      update_key_modifiers();
      old_mouse_over_button = frontend_mouse_over_button;
      frontend_mouse_over_button = 0;

      frontend_input();
      if ( exit_keeper )
      {
        SYNCDBG(0,"Frontend Input exit condition invoked");
        break; // end while
      }

      frontend_update(&finish_menu);
      if ( exit_keeper )
      {
        SYNCDBG(0,"Frontend Update exit condition invoked");
        break; // end while
      }

      const TbBool fe_free_rate = is_feature_on(Ft_DeltaTime) && should_use_delta_time_on_menu();
      if ((!finish_menu) && (LbIsActive() || !freeze_game_on_focus_lost()))
      {
        const int64_t fe_d0 = get_time_tick_ns();
        frontend_draw();
        const int64_t fe_d1 = get_time_tick_ns();
        RendererPresentFrame();
        fe_draw_ns = fe_d1 - fe_d0;
        fe_present_ns = get_time_tick_ns() - fe_d1;
      }

      if (!SoundDisabled)
      {
        process_3d_sounds();
        MonitorStreamedSoundTrack();
        front_main_music_tick(); /* endless (2026-12-08): the menus' music, the next one when one ends */
      }

      if (fade_palette_in)
      {
        /* endless (2026-12-10): under the menus' loading picture no fade: its frames show the bare screen under the
           picture, brightening for a fifth of a second (a brown blink, back from a world on a phone) */
        if (front_main_holding())
            RendererPaletteSet(frontend_palette);
        else
            fade_in();
        fade_palette_in = 0;
      } else {
        if (is_feature_on(Ft_DeltaTime) == true && should_use_delta_time_on_menu()) {
          frontend_frame_cap(fe_now); /* endless: no more frames than the screen shows */
          update_frontend_delta_time();
        } else {
          int32_t frame_time;
          frame_time = max(1, 1000 / turns_per_second);
          local_state.delta_time = 1;
          LbSleepUntil(fe_last_loop_time + frame_time);
        }
      }
      fe_last_loop_time = LbTimerClock();

      api_update_server();
      lag_watch_menu_frame(fe_now, fe_draw_ns, fe_present_ns, (int)frontend_menu_state, !fe_free_rate);

    } while (!finish_menu);
    front_scenery_stop(); /* endless: the main menu's live background ends with the menus (front_scenery.c) */
    front_main_music_leave(); /* endless (2026-12-08): and their music fades out (the world plays its own) */

    if (world_loading_on())
    {
        /* endless (2026-12-09): the world's loading screen stays up to the world (world_loading.c): no fade to black
           and no black frame (the palette goes black at once, as the fade's end would have it) */
        world_loading_step(0.60f, 0.62f, WlW_Load);
        LbPaletteDataFillBlack(palette_buf);
        RendererPaletteSet(palette_buf);
        world_loading_frame();
    } else
    {
        LbPaletteFade(0, 8, Lb_PALETTE_FADE_CLOSED);
        RendererClearScreen(0);
        RendererPresentFrame();
    }
    FrontendMenuState prev_state;
    prev_state = frontend_menu_state;
    frontend_set_state(FeSt_INITIAL);
    if (exit_keeper)
    {
      player = get_my_player();
      player->display_flags &= ~PlaF6_PlyrHasQuit;
      return true;
    }
    reenter_video_mode();

    level_load_time_phase(LevelLoadTime_EngineStartup);
    display_loading_screen();

    short flgmem;
    switch (prev_state)
    {
    case FeSt_START_KPRLEVEL:
          my_player_number = default_loc_player;
          game.game_kind = GKind_LocalGame;
          clear_flag(local_system_flags, GSF_NetworkActive);
          startup_network_game(&loop, true);
          break;
    case FeSt_START_MPLEVEL:
          memset(&intralvl, 0, sizeof(struct IntralevelData));
          set_flag(local_system_flags, GSF_NetworkActive);
          skip_high_score_screen = 1;
          game.game_kind = GKind_MultiGame;
          startup_network_game(&loop, false);
          break;
    case FeSt_LOAD_GAME:
          flgmem = game.save_game_slot;
          clear_flag(local_system_flags, GSF_NetworkActive);
          RendererClearScreen(0);
          RendererPresentFrame();
          level_load_time_phase(LevelLoadTime_Data);
          {
              enum SaveCheckResult why;
              if (SaveManager_Load(game.save_game_slot, &why) != SvLoad_Done)
              {
                  frontend_load_game_failed(SaveManager_CheckMessage(why));
                  game.save_game_slot = flgmem;
                  return false;
              }
          }
          level_load_time_phase(LevelLoadTime_GameSetup);
          game.save_game_slot = flgmem;
          network_after_save_loaded(); /* a world saved while it served plays on in single player */
          break;
    case FeSt_PACKET_DEMO:
          game.mode_flags |= MFlg_IsDemoMode;
          if (!startup_saved_packet_game())
              coroutine_clear(&loop, true);
          else {
              set_gui_visible(false);
              local_state.show_panel = false;
          }
          break;
    }

    if (!loop.error)
        coroutine_add(&loop, &set_not_has_quit);
    coroutine_process(&loop);
    if (loop.error)
    {
        frontend_set_state(FeSt_INITIAL);
        return false;
    }
    return true;
}

static TbBool user_skips_heart_zoom(NetUserId user)
{
    const struct UserState *host = get_user_state(SERVER_ID);
    const struct UserState *ustate = get_user_state(user);
    if (user_state_invalid(ustate))
        ustate = host;
    return world_rule_heart_zoom_skippable() && (host->prefs[UPref_SkipHeartZoom] != 0) && (ustate->prefs[UPref_SkipHeartZoom] != 0); /* (D21, a rule) */
}

// The level opens with a zoom out of the player's Dungeon Heart, unless skipped or there is no heart (HEARTREQUIRED off)
// (also a keeper's who joins a running world: world_stream.c seats_joined)
TbBool user_has_heart_zoom(NetUserId user)
{
    if (world_attract_active())
        return false; /* (the main menu's scenery: its white fade came in as a flash on the menu, 2026-12-07; the
                         launcher's background too: the zoom fought its first battle's camera and went white, 2026-12-08) */
    /* A joining spectator has no dungeon until join_seat installs the player. */
    const PlayerNumber seat = get_net_user_player_number(user);
    return seat >= 0 && seat < PLAYERS_COUNT && !user_skips_heart_zoom(user) && player_has_heart(seat);
}

void game_loop(void)
{
#if (BFDEBUG_LEVEL > 0)
    unsigned long playtime = 0;
#endif
    SYNCDBG(0,"Entering gameplay loop.");
    test_highmem_report();

    while ( !exit_keeper )
    {
      update_mouse();
      while (!wait_at_frontend())
      {
          if (exit_keeper)
              break;
      }
      if ( exit_keeper )
        break;

      int32_t mspos_x_bak = lbDisplay.MMouseX;
      int32_t mspos_y_bak = lbDisplay.MMouseY;

      if (((game.game_kind != GKind_LocalGame) || (game.save_game_slot == -1)) && (!network_is_active() || net_join_role != NetRole_Spectator)) {
          for (NetUserId user = 0; user < MAX_NET_USERS; user++) {
              if (!user_present(user))
                  continue;
              if ((user == SERVER_ID) && netstate_dedicated())
                  continue; /* a dedicated server's own user plays no keeper (2026-12-09), as world_stream.c seats_joined:
                               its zoom's floating spirit stayed with the world's first keeper once the host watched
                               (network_host_become_observer), one of that keeper's creatures for good: raids took the
                               dungeon for one with an army and came at once with two Tunnellers (world_threat.c).
                               Single player's built-in server is a dedicated server. Only the zoom is skipped here;
                               user_has_heart_zoom stays as it was for the server's own status menu and timer. */
              struct PlayerInfo *player = get_user_player(user);
              if (!dm_room.loading && player_exists(player) && ((player->allocflags & PlaF_CompCtrl) == 0) && user_has_heart_zoom(user)) {
                  set_user_instance(user, PI_HeartZoom, 0);
              }
          }
          if (!user_has_heart_zoom(get_my_user()) && !replay.load_enable) {
              toggle_status_menu(1); // Required when skipping PI_HeartZoom
          }
      } else
      {
          game.save_game_slot = -1;
      }

      // Try to keep the mouse position unchanged when entering the level.
      // The main considerations are:
      // 1. SKIP_HEART_ZOOM: the mouse icon position will be reset to the top-left corner (0, 0), but the actual mouse position remains unchanged.
      // 2. PI_HeartZoom: the mouse will be moved to the center of the screen.
      if ((mspos_x_bak == 0) && (mspos_y_bak == 0) && world_mode_active())
      {
          // A level started straight from the command line: the pointer was never moved, and at the corner it
          // would scroll the view away. It starts in the middle instead (the host cursor isn't moved).
          LbMouseSetPositionInitial(RendererPhysicalWidth()/2, lbDisplay.PhysicalScreenHeight/2);
      } else
      LbMouseSetPosition(mspos_x_bak, mspos_y_bak);

      unsigned long starttime;
#if (BFDEBUG_LEVEL > 0)
      unsigned long endtime;
#endif
      struct Dungeon *dungeon;
      // get_my_dungeon() can't be used here because players are not initialized yet
      dungeon = get_dungeon(my_player_number);
      starttime = LbTimerClock();
      if (!network_is_active() || net_join_role != NetRole_Spectator) {
          dungeon->lvstats.start_time = starttime;
          dungeon->lvstats.end_time = starttime;
      }
      GameSeconds = 0;
      GameT.Seconds = 0;
      GameT.Minutes = 0;
      GameT.Hours = 0;
      if (!TimerNoReset)
      {
          if (!user_has_heart_zoom(get_my_user()))
          {
              timerstarttime = starttime;
          }
          else
          {
              TimerFreeze = true;
          }
          memset(&Timer, 0, sizeof(Timer));
      }
      /* endless (2026-12-09): the world's loading screen stays up till the world's first frame (world_loading.c): this
         black frame was the last flicker between Create World and the world */
      if (!world_loading_frame())
      {
          RendererClearScreen(0);
          RendererPresentFrame();
      }
      local_state.fast_forward = 0;
      keeper_gameplay_loop();
      set_pointer_graphic_none();
      /* endless (2026-12-10): back to the menus: the loading picture from here to the menus' loading screen (it was a
         black frame, the picture for a frame, black again for the menus' setup, then the picture: a blink, seen on a
         phone's recording) */
      if (exit_keeper || !front_main_modern() || !world_curtain_picture_show())
      {
          RendererClearScreen(0);
          RendererPresentFrame();
      }
      stop_atmos_sounds();
      ambient_sound_stop();
      stop_music(true);
      stop_streamed_samples();
      free_level_strings_data();
      turn_off_all_menus();
      if (online.joined) {
          /* An Online client never continues this simulation locally. A final
           * report may arrive without all of the server's last map blocks and
           * light slots. Discard those indexes together instead of unlinking
           * individual objects from a partial view of the world. */
          for (int i = 1; i < THINGS_COUNT; ++i)
              game.things_data[i].alloc_flags &= ~TAlF_IsInMapWho;
          clear_light_system(&game.lish);
          memset(&game.thing_lists[TngList_StaticLights],0,sizeof(struct StructureList));
          memset(&game.thing_lists[TngList_DynamLights],0,sizeof(struct StructureList));
      }
      delete_all_structures();
      clear_mapwho();
      // Reset sounds back to the fxdata baseline so the main menu (and any
      // subsequent campaign/freeplay selection) hears unmodified defaults.
      sound_reset_to_fxdata_baseline();
#if (BFDEBUG_LEVEL > 0)
      endtime = LbTimerClock();
#endif
      quit_game = 0;
      if ((game.operation_flags & GOF_SingleLevel) != 0)
          exit_keeper=true;
#if (BFDEBUG_LEVEL > 0)
      playtime += endtime-starttime;
#endif
      SYNCDBG(0,"Play time is %lu seconds",playtime>>10);
      reset_eye_lenses();
      close_packet_file();
      replay.load_enable = false;
      replay.save_enable = false;
    } // end while

    // Stop the movie recording if it's on
    if ((local_system_flags & GSF_CaptureMovie) != 0) {
        movie_record_stop();
    }
    ShutDownSDLAudio();
    SYNCDBG(7,"Done");
}



/******************************************************************************/
#ifdef __cplusplus
}
#endif
/******************************************************************************/
/******************************************************************************/
