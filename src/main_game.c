/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file main_game.c
 * @author KeeperFX Team
 * @date 24 Sep 2021
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include <stdlib.h>
#include "kfx/renderer/RendererManager.h"
#include "keeperfx.hpp"

#include "bflib_coroutine.h"
#include "bflib_datetm.h"
#include "bflib_math.h"
#include "bflib_sound.h"

#include "ariadne_update.h"
#include "config_compp.h"
#include "config_settings.h"
#include "creature_states_combt.h"
#include "dungeon_data.h"
#include "engine_lenses.h"
#include "engine_redraw.h"
#include "engine_textures.h"
#include "frontend.h"
#include "front_network.h"
#include "frontmenu_ingame_tabs.h"
#include "frontmenu_ingame_map.h"
#include "game_heap.h"
#include "kfx_jobs.h"
#include "game_legacy.h"
#include "replay.h"
#include "game_merge.h"
#include "gui_topmsg.h"
#include "gui_soundmsgs.h"
#include "kjm_input.h"
#include "lens_api.h"
#include "config_sounds.h"
#include "lvl_filesdk1.h"
#include "map_columns.h"
#include "lua_base.h"
#include "lua_triggers.h"
#include "net_exchange_common.h"
#include "net_game.h"
#include "net_lobby.h"
#include "net_spectator.h"
#include "observer.h"
#include "frontmenu_ingame_evnt.h"
#include "net_resync.h"
#include "room_library.h"
#include "room_list.h"
#include "power_specials.h"
#include "player_data.h"
#include "player_instances.h"
#include "player_utils.h"
#include "vidfade.h"
#include "vidmode.h"
#include "custom_sprites.h"
#include "gui_boxmenu.h"
#include "sounds.h"
#include "api.h"
#include "net_resync.h"
#include "timer.h"

#ifdef FUNCTESTING
  #include "ftests/ftest.h"
#endif

#include "world_stream.h"
#include "world_game_rules.h"
#include "world_attract.h"
#include "local_ui.h"
#include "world_rules.h"
#include "world_text.h"
#include "post_inc.h"

extern TbBool force_player_num;
extern TbBool IMPRISON_BUTTON_DEFAULT;
extern TbBool FLEE_BUTTON_DEFAULT;
extern unsigned long features_enabled;

extern void setup_players_count();

CoroutineLoopState set_not_has_quit(CoroutineLoop *context);
TbBool luascript_loaded = false;
/**
 * Resets timers and flags of all players into default (zeroed) state.
 * Also enables spells which are always enabled by default.
 */
void reset_script_timers_and_flags(void)
{
    struct Dungeon *dungeon;
    int plyr_idx;
    int k;
    TbBool freeplay = is_map_pack();
    for (plyr_idx=0; plyr_idx < PLAYERS_COUNT; plyr_idx++)
    {
        add_power_to_player(PwrK_HAND, plyr_idx);
        add_power_to_player(PwrK_SLAP, plyr_idx);
        add_power_to_player(PwrK_POSSESS, plyr_idx);
        dungeon = get_dungeon(plyr_idx);
        for (k=0; k<TURN_TIMERS_COUNT; k++)
        {
            memset(&dungeon->turn_timers[k], 0, sizeof(struct TurnTimer));
            dungeon->turn_timers[k].state = 0;
        }
        for (k=0; k<SCRIPT_FLAGS_COUNT; k++)
        {
            dungeon->script_flags[k] = 0;
            if (freeplay && (plyr_idx < PLAYERS_FOR_CAMPAIGN_FLAGS) && (k < CAMPAIGN_FLAGS_PER_PLAYER))
            {
                intralvl.campaign_flags[plyr_idx][k] = 0;
            }
        }
    }
}

static void init_player_type(PlayerNumber plr_idx);

static void init_player_types()
{
    for (size_t plr_idx = 0; plr_idx < PLAYERS_COUNT; plr_idx++)
        init_player_type((PlayerNumber)plr_idx);
}

/** Players 10 to count-1 (and 9, never used) in use from now: set up as the level start set up the others (it cleared
 *  them with the others). Only an endless world, while its level loads, before the script's commands run. 16 is kept
 *  as 1 (what worlds from before more players stored). */
void players_extend(int count)
{
    if (game.players_extended)
        return;
    if (count > PLAYERS_MAX)
        count = PLAYERS_MAX;
    if (count <= STOCK_PLAYERS_COUNT)
        return;
    game.players_extended = (count == 16) ? 1 : (unsigned char)count;
    for (PlayerNumber p = STOCK_PLAYERS_COUNT; p < count; p++)
    {
        init_player_type(p);
        init_dungeon(p);
    }
    SYNCLOG("Players 10-%d are in use (player 9 stays ALL_PLAYERS)", count - 1);
}

static void init_player_type(PlayerNumber plr_idx)
{
    {
        struct PlayerInfo *player;
        player = get_player(plr_idx);
        switch (plr_idx)
        {
        case PLAYER_GOOD:
            player->allocflags |= PlaF_Allocated;
            player->allocflags |= PlaF_CompCtrl;
            player->player_type = PT_Roaming;
            player->id_number = plr_idx;
            break;
        case PLAYER_NEUTRAL:
            player->player_type = PT_Neutral;
            break;
        default:
            player->player_type = PT_Keeper;
            break;
        }
    }
}

static void init_keepers_map_exploration(void)
{
    struct PlayerInfo *player;
    int i;
    for (i=0; i < PLAYERS_COUNT; i++)
    {
      player = get_player(i);
      if (is_active_keeper(player) || player_is_roaming(i))
      {
          // Additional init - the main one is in init_player()
          if ((player->allocflags & PlaF_CompCtrl) != 0) {
              init_keeper_map_exploration_by_terrain(player);
              init_keeper_map_exploration_by_creatures(player);
          }
      }
    }
}

/******************************************************************************/

static TbBool init_level(void)
{
    SYNCDBG(6,"Starting");
    struct IntralevelData transfer_mem;
    //memcpy(&transfer_mem,&game.intralvl.transferred_creature,sizeof(struct CreatureStorage));
    memcpy(&transfer_mem,&intralvl,sizeof(struct IntralevelData));
    game.flags_gui = GGUI_SoloChatEnabled;
    game.run_after_victory = false;
    free_swipe_graphic();
    game.loaded_swipe_idx = -1;
    game.play_gameturn = 0;
    game.paused_at_gameturn = false;
    game_flags2 &= (GF2_PERSISTENT_FLAGS | GF2_Timer);
    clear_game();
    reset_heap_manager();
    // GL's keeper-sprite atlas caches by draw_idx, stable only within one
    // sprite-heap generation -- clear it in lockstep with the heap reset
    // above. No-op on software / before GL is active.
    RendererClearKeeperSpriteAtlas();
    lens_mode = 0;
    reset_lens_failures();
    setup_heap_manager();

    wait_for_all_players();
    init_seeds();
    if (replay.load_enable) {
        game.timestamp = replay.head.timestamp;
        game.timestamp_tz = replay.head.timestamp_tz;
        game.timestamp_turn = replay.head.timestamp_turn;
    } else {
        take_game_timestamp();
    }
    sync_initial_network_seed();
    network_spectator_init_icons(initial_replay_seed);

    recheck_all_mod_exist();

    luascript_loaded = open_lua_script(get_selected_level_number());
    // Restore campaign-layer sounds before creature configs load, so creature cfg custom
    // sounds are added to the already-restored bank (not wiped afterwards).
    sound_restore_to_campaign_snapshot();
    // Load configs which may have per-campaign part, and can even be modified within a level
    level_load_time_phase(LevelLoadTime_Sprites);
    world_attract_mark("level");
    world_rules_level_loading(); /* (with the mods or without: world_rules.c) */
    init_custom_sprites(get_selected_level_number());
    level_load_time_phase(LevelLoadTime_Configs);
    world_attract_mark("level sprites");
    load_stats_files();
    world_attract_mark("level configs");
    level_load_time_phase(LevelLoadTime_GameSetup);
    check_and_auto_fix_stats();
    if (world_attract_active())
    {
        // init_keeper left these until the background had its level data.
        init_top_texture_to_cube_table();
        init_censorship();
    }
    // Config is fully loaded and fixed up here, and the level script hasn't run
    // any commands yet: this is the baseline the save-time config overlay diffs
    // against (save-format spec 5.3/13.1 P5.3).
    take_conf_baseline();

    // We should do this after 'load stats'
    update_room_tab_to_config();
    update_powers_tab_to_config();
    update_trap_tab_to_config();

    init_creature_scores();

    init_player_types();
    light_set_lights_on(1);
    start_rooms = &game.rooms[1];
    end_rooms = &game.rooms[ROOMS_COUNT];

    erstats_clear();
    init_dungeons();
    setup_panel_colors();
    init_map_size(get_selected_level_number());
    clear_messages();
    
    // Load the actual level files
    int level = get_selected_level_number();
    level_load_time_phase(LevelLoadTime_Data);
    world_level_end();
    TbBool script_preloaded = preload_script(level);
    if (!load_map_file(level)) {
        create_frontend_error_box("Map content is missing or incompatible.");
        JUSTMSG("Unable to load level %d from %s", level, campaign.name);
        return false;
    }
    level_load_time_phase(LevelLoadTime_GameSetup);
    if (!script_preloaded && !luascript_loaded) {
        show_onscreen_msg(200,world_text("%s: No Script %d"), get_string(GUIStr_Error), level);
        JUSTMSG("Unable to load script level %d from %s", level, campaign.name);
    }
    world_attract_mark("map");
    world_level_start();
    world_attract_mark("world");
    level_load_time_phase(LevelLoadTime_Navigation);
    init_navigation();
    level_load_time_phase(LevelLoadTime_GameSetup);
    snprintf(game.campaign_fname, sizeof(game.campaign_fname), "%s", campaign.fname);
    light_set_lights_on(1);
    {
        for (size_t i = 0; i < PLAYERS_COUNT; i++)
        {
            if(player_is_roaming(i))
            {
                struct PlayerInfo *player;
                player = get_player(i);
                init_player_start(player, false);
            }
        }
    }
    game.view_mode_flags |= GNFldD_ComputerPlayerProcessing;
    //memcpy(&game.intralvl.transferred_creature,&transfer_mem,sizeof(struct CreatureStorage));
    memcpy(&intralvl,&transfer_mem,sizeof(struct IntralevelData));
    event_initialise_all();
    battle_initialise();
    ambient_sound_prepare();
    zero_messages();
    render_onscreen_msg_time = 0;
    game.armageddon_cast_turn = 0;
    game.armageddon_over_turn = 0;
    clear_messages();
    show_ignored_fxdata_zip_messages();
    game.creatures_tend_imprison = 0;
    game.creatures_tend_flee = 0;
    memset(game.pay_day_progress, 0, sizeof(game.pay_day_progress));
    game.chosen_room_kind = 0;
    game.chosen_room_spridx = 0;
    game.chosen_room_tooltip = 0;
    set_chosen_power_none();
    game.manufactr_element = 0;
    game.manufactr_spridx = 0;
    game.manufactr_tooltip = 0;
    reset_postal_instance_cache();
    JUSTMSG("Started level %u from %s", get_selected_level_number(), campaign.name);

    api_event("GAME_STARTED");
    return true;
}

static void post_init_level(void)
{
    SYNCDBG(8,"Starting");
    if (!replay.save_enable && !replay.load_enable && (!network_is_active() || net_join_role != NetRole_Spectator)) {
        setup_auto_replay_save();
    }
    if (replay.save_enable)
        open_new_packet_file_for_save();
    calculate_dungeon_area_scores();
    init_animating_texture_maps();
    reset_creature_max_levels();
    clear_creature_pool();
    setup_computer_players2();
    load_script(get_loaded_level_number());
    lua_on_game_start();
    init_dungeons_research();
    init_dungeons_essential_position();
    // The level script has set the game rules by now. A player who plays without a heart (HEARTREQUIRED off)
    // and has none gets its starting camera moved from the missing heart to its dungeon.
    for (PlayerNumber plyr_idx = 0; plyr_idx < PLAYERS_COUNT; plyr_idx++)
    {
        struct PlayerInfo* player = get_player(plyr_idx);
        struct Coord3d pos;
        if (player_exists(player) && get_heartless_home_pos(plyr_idx, &pos))
            init_player_cameras(player);
    }
    if (!is_map_pack())
    {
        create_transferred_creatures_on_level();
    }
    update_dungeons_scores();
    update_dungeon_generation_speeds();
    init_traps();
    init_all_creature_states();
    init_keepers_map_exploration();
    SYNCDBG(9,"Finished");
}

/******************************************************************************/

TbBool startup_saved_packet_game(void)
{
    struct CatalogueEntry centry;
    clear_packets();
    if (!open_packet_file_for_load(replay.fname,&centry))
    {
        ERRORLOG("Cannot replay \"%s\": unreadable, or written by an incompatible version",
            replay.fname);
        return false;
    }
    if (!change_campaign(CampgnT_Default, centry.campaign_fname))
    {
        ERRORLOG("Unable to load campaign associated with packet file");
    }
    set_selected_level_number(replay.head.level_num);
    /* an endless world plays the seed the replay was recorded with (a New Run's random seed) */
    replay.head.world_seed[sizeof(replay.head.world_seed) - 1] = '\0';
    world_set_next_seed((replay.head.world_seed[0] != '\0') ? replay.head.world_seed : NULL);
    /* Older replay schemas default the new byte to zero. Preserve the
     * eight original combinations of the packed Gen7, Gen8 and Gen9 bits. */
    static const uint8_t legacy_generators[8] = {6, 7, 8, 12, 9, 13, 10, 11};
    unsigned legacy = (replay.head.flags & (PSHF_WorldGen7 | PSHF_WorldGen8 | PSHF_WorldGen9)) >> 3;
    world_set_next_gen_version(replay.head.world_generator_version ? replay.head.world_generator_version :
        legacy_generators[legacy]);
    if (replay.head.world_options[0])
    {
        replay.head.world_options[sizeof(replay.head.world_options)-1] = 0;
        world_game_rules_set_next_text(replay.head.world_options);
    }
    RendererSetDrawColour(colours[15][15][15]);
    replay.pckt_gameturn = 0;
#if (BFDEBUG_LEVEL > 0)
    SYNCDBG(0,"Initialising level %d", (int)get_selected_level_number());
    SYNCMSG("Packet Loading Active (File contains %u turns)", replay.turns_stored);
    SYNCMSG("Packet Checksum Verification %s",replay.checksum_verify ? "Enabled" : "Disabled");
    SYNCMSG("Fast Forward through %u game turns", replay.turns_fastforward);
    if (replay.turns_packetoff != -1)
        SYNCMSG("Packet Quit at %u", replay.turns_packetoff);
    if (replay.load_enable)
    {
      if (replay.log_things_end_turn != replay.log_things_start_turn)
        SYNCMSG("Logging things, game turns %u -> %u", replay.log_things_start_turn, replay.log_things_end_turn);
    }
    SYNCMSG("Packet file prepared on KeeperFX %d.%d.%d.%d",(int)replay.head.game_ver_major,(int)replay.head.game_ver_minor,
        (int)replay.head.game_ver_release,(int)replay.head.game_ver_build);
#endif
    if ((replay.head.game_ver_major != VER_MAJOR) || (replay.head.game_ver_minor != VER_MINOR)
        || (replay.head.game_ver_release != VER_RELEASE) || (replay.head.game_ver_build != VER_BUILD)) {
        WARNLOG("Packet file was created with different version of the game; this rarely works");
    }
    game.game_kind = flag_is_set(replay.head.flags, PSHF_MultiGame) ? GKind_MultiGame : GKind_LocalGame;
    {
        PlayerNumber view_plyr = -1;
        NetUserId rec_user = replay.head.recording_user;
        if (!force_player_num && (rec_user >= 0) && (rec_user < MAX_NET_USERS))
            view_plyr = replay.head.user_players[rec_user];
        if (view_plyr < 0)
            view_plyr = game.local_plyr_idx;
        if (!pmask_has(replay.head.players_exist, view_plyr)
            || pmask_has(replay.head.players_comp, view_plyr))
            my_player_number = 0;
        else
            my_player_number = view_plyr;
    }
    if (!init_level())
        return false;
    if (!verify_replay_map_checksums())
        ERRORLOG("Replay \"%s\": level on disk differs from original", replay.fname);
    setup_zombie_players();
    restore_users_from_packet_save();
    for (NetUserId user = 0; user < MAX_NET_USERS; user++)
    {
        if ((get_net_user_player_number(user) >= 0) && (replay.head.user_players[user] >= 0))
            apply_user_preferences(user, replay.head.user_prefs[user], UPF_NewGame);
    }
    init_players();
    local_ui_level_start(); /* this machine's keeper's panel, GUI and palette */
    for (NetUserId user = 0; user < MAX_NET_USERS; user++)
    {
        if ((get_net_user_player_number(user) >= 0) && (replay.head.user_players[user] >= 0))
            apply_user_start_tendencies(user);
    }
    frontend_alliances = replay.head.frontend_alliances;
    setup_alliances();
    if (replay.turns_stored < replay.turns_fastforward)
        replay.turns_fastforward = replay.turns_stored;
    post_init_level();
    post_init_players();
    set_selected_level_number(0);
    if ((game.mode_flags & MFlg_IsDemoMode) == 0) {
        observer_init(my_player_number);
    }
    update_local_view(get_my_user(), false);
    return true;
}

static CoroutineLoopState startup_network_game_tail(CoroutineLoop *context);

void startup_network_game(CoroutineLoop *context, TbBool local)
{
    SYNCDBG(0,"Starting up network game");
    stop_streamed_samples();
    setup_count_players();
    if (local && (campaign.human_player >= 0) && (!force_player_num))
    {
        default_loc_player = campaign.human_player;
        game.local_plyr_idx = default_loc_player;
        my_player_number = default_loc_player;
    }
    net_lobby_empty_seats = pmask_none();
    if (!init_level()) {
        coroutine_clear(context, true);
        return;
    }
    //if (game.flagfield_14EA4A == 2) //was wrong because init_level sets this to 2. global variables are evil (though perhaps that's why they were chosen for DK? ;-))
    TbBool ShouldAssignCpuKeepers = 0;
    if (local)
    {
        game.game_kind = GKind_LocalGame;
        frontnet_skirmish_resolve_seats();
        init_players_local_game();
        local_ui_level_start(); /* this machine's keeper's panel, GUI and palette */
        if (AssignCpuKeepers || campaign.assignCpuKeepers) {
            ShouldAssignCpuKeepers = 1;
        }
    } else
    {
        game.game_kind = GKind_MultiGame;
        if (!init_players_network_game()) {
            clear_flag(game.operation_flags, GOF_SingleLevel);
            coroutine_clear(context, true);
            return;
        }
        local_ui_level_start(); /* this machine's keeper's panel, GUI and palette */
    }
    setup_count_players(); // It is reset by init_level
    int args[COROUTINE_ARGS] = {ShouldAssignCpuKeepers, 0};
    coroutine_add_args(context, &startup_network_game_tail, args);
}

static CoroutineLoopState startup_network_game_tail(CoroutineLoop *context)
{
    if (net_join_role == NetRole_Spectator && network_is_active()) {
        setup_zombie_players();
        post_init_level();
        if (!network_spectator_start()) {
            LbNetwork_Stop();
            coroutine_clear(context, true);
            return CLS_CONTINUE;
        }
        set_selected_level_number(0);
        return CLS_CONTINUE;
    }
    TbBool ShouldAssignCpuKeepers = coroutine_args(context)[0];
    if (fe_computer_players || ShouldAssignCpuKeepers)
    {
        SYNCDBG(5,"Setting up uninitialized players as computer players");
        setup_computer_players(net_lobby_empty_seats);
    } else
    {
        SYNCDBG(5,"Setting up uninitialized players as zombie players");
        setup_zombie_players();
    }
    setup_alliances();
    post_init_level();
    post_init_players();
    post_init_packets();
    if (game.game_kind == GKind_MultiGame && network_is_active()) {
        network_game_started();
    }
    set_selected_level_number(0);

#ifdef FUNCTESTING
    set_flag(start_params.functest_flags, FTF_LevelLoaded);
#endif

    return CLS_CONTINUE;
}

/******************************************************************************/

void faststartup_network_game(CoroutineLoop *context)
{
    SYNCDBG(3,"Starting");
    reenter_video_mode();
    my_player_number = default_loc_player;
    game.game_kind = GKind_LocalGame;
    if (!is_campaign_loaded())
    {
        if (!change_campaign(CampgnT_Default,""))
            ERRORLOG("Unable to load campaign");
    }
    startup_network_game(context, true);
    if (!context->error)
        coroutine_add(context, &set_not_has_quit);
}

CoroutineLoopState set_not_has_quit(CoroutineLoop *context)
{
    level_load_time_phase(LevelLoadTime_Total);
    get_my_player()->display_flags &= ~PlaF6_PlyrHasQuit;
    return CLS_CONTINUE;
}

/******************************************************************************/

/* Zeroing Game faults in over 100 MiB at startup. Give the existing
 * workers disjoint one-MiB ranges before any game data is published. */
#define GAME_CLEAR_BLOCK (1024u * 1024u)
static void clear_game_blocks(uint32_t start, uint32_t end, uint32_t thread, void *args)
{
    (void)thread;
    (void)args;
    const size_t first = (size_t)start * GAME_CLEAR_BLOCK;
    const size_t limit = min(sizeof(game), (size_t)end * GAME_CLEAR_BLOCK);
    memset((unsigned char *)&game + first, 0, limit - first);
}

/**
 * Clears the Game structure completely, and copies startup parameters
 * from start_params structure.
 */
void clear_complete_game(void)
{
    kfx_parallel_for((sizeof(game) + GAME_CLEAR_BLOCK - 1) / GAME_CLEAR_BLOCK, 1, clear_game_blocks, NULL);
    local_state.fast_forward = 0;
    local_state.process_turn_time = 0;
    local_state.delta_time = 0;
    local_state.time_delta = 0;
    local_state.show_gui = false;
    local_state.show_panel = false;
    for (NetUserId user = 0; user < MAX_NET_USERS; user++) {
        game.user_states[user].player_id = PLAYER_NONE;
    }
    memset(&intralvl, 0, sizeof(struct IntralevelData));
    replay.turns_packetoff = -1;
    game.local_plyr_idx = default_loc_player;
    replay.checksum_verify = start_params.packet_checksum_verify;
    // Set levels to 0, as we may not have the campaign loaded yet
    set_continue_level_number(first_singleplayer_level());
    if ((start_params.operation_flags & GOF_SingleLevel) != 0)
        set_selected_level_number(start_params.selected_level_number);
    else
        set_selected_level_number(first_singleplayer_level());
    turns_per_second = start_params.num_fps;
    fps_limit_current = 0;
    fps_limit_main = start_params.num_fps_draw_main;
    fps_limit_secondary = start_params.num_fps_draw_secondary;
    game.mode_flags = start_params.mode_flags;
    set_flag_value(local_system_flags, GSF_AllowOnePlayer, start_params.one_player);
    game.computer_chat_flags = start_params.computer_chat_flags;
    game.operation_flags = start_params.operation_flags;
    snprintf(replay.fname, sizeof(replay.fname), "%s", start_params.packet_fname);
    replay.save_enable = start_params.packet_save_enable;
    replay.load_enable = start_params.packet_load_enable;
    my_player_number = default_loc_player;
    world_rules_level_start(); /* (single player's or multiplayer's rules: world_rules.c) */
}

void init_seeds()
{
#if FUNCTESTING
    if (flag_is_set(start_params.functest_flags, FTF_Enabled))
    {
        ftest_srand();
    }
    else
#endif
    {
        // Unsynced seeds - these values will be different per-player in multiplayer
        unsigned long calender_time = (unsigned long)LbTimeSec();
        {
            /* test hook KFX_TEST_SEED=n: the random seeds from n, not the clock (two runs then play alike) */
            const char *test_seed = getenv("KFX_TEST_SEED");
            if (test_seed != NULL)
                calender_time = strtoul(test_seed, NULL, 10);
        }
        game.unsync_random_seed = calender_time * 9007 + 9011;  // Use prime multipliers for different seeds
        game.sound_random_seed = calender_time * 7919 + 7927;

        // If doing -packetload then use the replay's stored seed
        if ((replay.head.action_seed != 0) && (replay.load_enable == true)) {
            game.action_random_seed = replay.head.action_seed;
        } else {
            game.action_random_seed = calender_time * 9311 + 9319;
        }

        game.ai_random_seed = game.action_random_seed * 9377 + 9391;
        game.player_random_seed = game.action_random_seed * 9473 + 9479;
        
        initial_replay_seed = game.action_random_seed;
    }
}
