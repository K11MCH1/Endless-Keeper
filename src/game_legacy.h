/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file game_legacy.h
 *     Header file for game_legacy.c.
 * @par Purpose:
 *     Game structure maintain functions.
 * @par Comment:
 *     Just a header file - #defines, typedefs, function prototypes etc.
 * @author   Tomasz Lis
 * @date     21 Oct 2009 - 23 Nov 2012
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/

#ifndef DK_GAMELEGACY_H
#define DK_GAMELEGACY_H

#include "bflib_basics.h"
#include "globals.h"

#include "player_data.h"
#include "config_campaigns.h"
#include "config_magic.h"
#include "config_trapdoor.h"
#include "config_objects.h"
#include "config_mods.h"
#include "config_cubes.h"
#include "config_powerhands.h"
#include "config_cubes.h"
#include "config_creature.h"
#include "config_crtrmodel.h"
#include "config_effects.h"
#include "config_objects.h"
#include "config_rules.h"
#include "config_players.h"
#include "config_slabsets.h"
#include "dungeon_data.h"
#include "thing_data.h"
#include "thing_traps.h"
#include "thing_doors.h"
#include "thing_objects.h"
#include "thing_creature.h"
#include "thing_list.h"
#include "room_data.h"
#include "slab_data.h"
#include "map_data.h"
#include "actionpt.h"
#include "creature_control.h"
#include "creature_battle.h"
#include "map_columns.h"
#include "map_events.h"
#include "lvl_script.h"
#include "gui_msgs.h"
#include "player_computer.h"
#include "player_complookup.h"
#include "power_process.h"
#include "net_game.h"
#include "packets.h"
#include "world_keeper_record.h"
#include "world_pentagram.h"
#include "world_social.h"
#include "world_trade.h"
#include "world_hellhound.h"
#include "world_game_rules.h"
#include "replay.h"
#include "sounds.h"
#include "game_lghtshdw.h"
#include "game_merge.h"
#include "lua_cfg_funcs.h"
#include "engine_textures.h"

#define BOOKMARKS_COUNT               5
#define GAME_FAST_FORWARD_MAX           512

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
enum GameKinds {
    GKind_Unset = 0,
    GKind_NonInteractiveState,
    GKind_LocalGame,
    GKind_LimitedState,
    GKind_UnusedSlot,
    GKind_MultiGame,
};

enum GameOperationFlags {
    GOF_Paused           = 0x01,
    GOF_SingleLevel      = 0x02, /**< Play single level and then exit. */
    GOF_WorldInfluence   = 0x80, /**< Input to the in-game world is allowed. */
};

enum GameNumfieldDFlags {
    GNFldD_CreatureViewMode = 0x01,
    GNFldD_unusedparam02 = 0x02,
    GNFldD_ComputerPlayerProcessing = 0x04,
    GNFldD_CreaturePasngr = 0x08, // Possessing a creature as a passenger (no direct control)
    GNFldD_WaitSleepMode = 0x10,
    GNFldD_StatusPanelDisplay = 0x20,
    GNFldD_RoomFlameProcessing = 0x40,
    GNFldD_unusedparam80 = 0x80,
};
/******************************************************************************/
#pragma pack(1)

struct CreaturePool {
  int32_t crtr_kind[CREATURE_TYPES_MAX];
  unsigned char is_empty;
};

struct PerExpLevelValues {
  unsigned char value[10];
};

struct Configs {
    struct SlabsConfig slab_conf;
    struct PowerHandConfig power_hand_conf;
    struct MagicConfig magic_conf;
    struct CubesConfig cube_conf;
    struct TrapDoorConfig trapdoor_conf;
    struct EffectsConfig effects_conf;
    struct CreatureConfig crtr_conf;
    struct ObjectsConfig object_conf;
    struct RulesConfig rules[PLAYERS_MAX];
    struct PlayerStateConfig plyr_conf;
    struct ColumnConfig column_conf;
    struct LuaFuncsConf lua;
};

struct LogThingDesyncInfo {
    ThingIndex index;
    ThingClass class_id;
    ThingModel model;
    PlayerNumber owner;
    struct Coord3d mappos;
    HitPoints health;
    GameTurn creation_turn;
    uint32_t random_seed;
    unsigned short anim_sprite;
    short anim_speed;
    int32_t anim_time;
    unsigned char current_frame;
    unsigned char max_frames;
    unsigned char active_state;
    unsigned char continue_state;
    unsigned short movement_flags;
    short move_angle_xy;
    short move_angle_z;
    PlayerNumber holding_player;
    short parent_idx;
    unsigned char fall_acceleration;
    struct CoordDelta3d veloc_base;
    struct CoordDelta3d veloc_push_once;
    struct CoordDelta3d veloc_push_add;
    TbBool is_special_digger;
    struct Coord3d digger_moveto_pos;
    short digger_dragtng_idx;
    ThingIndex digger_arming_thing_id;
    ThingIndex digger_pickup_object_id;
    ThingIndex digger_pickup_creature_id;
    unsigned char digger_move_flags;
    int32_t digger_stack_update_turn;
    SubtlCodedCoords digger_working_stl;
    SubtlCodedCoords digger_task_stl;
    unsigned short digger_task_idx;
    unsigned char digger_consecutive_reinforcements;
    unsigned char digger_last_did_job;
    unsigned char digger_task_stack_pos;
    unsigned short digger_task_repeats;
    TbBigChecksum checksum;
};

struct LogUserDesyncInfo {
    NetUserId user;
    PlayerNumber player_id;
    struct Coord3d mappos;
    unsigned char instance_num;
    uint32_t instance_remain_turns;
    TbBigChecksum checksum;
};

struct LogRoomDesyncInfo {
    RoomIndex index;
    unsigned short slabs_count;
    MapSubtlCoord central_stl_x;
    MapSubtlCoord central_stl_y;
    unsigned short efficiency;
    unsigned short used_capacity;
    TbBigChecksum checksum;
};

struct DesyncChecksums {
    TbBigChecksum creatures;
    TbBigChecksum traps;
    TbBigChecksum shots;
    TbBigChecksum objects;
    TbBigChecksum effects;
    TbBigChecksum dead_creatures;
    TbBigChecksum effect_gens;
    TbBigChecksum doors;
    TbBigChecksum rooms;
    TbBigChecksum dig_tasks;
    TbBigChecksum users;
    TbBigChecksum action_seed;
    TbBigChecksum ai_seed;
    TbBigChecksum player_seed;
    GameTurn game_turn;
};

struct LogDetailedSnapshot {
    struct LogThingDesyncInfo things[SYNCED_THINGS_COUNT];
    int thing_count;
    struct LogUserDesyncInfo users[MAX_NET_USERS];
    int user_count;
    struct LogRoomDesyncInfo rooms[ROOMS_COUNT];
    int room_count;
    struct MapTask dig_tasks[DUNGEONS_MAX][MAPTASKS_COUNT];
    unsigned short dig_task_counts[DUNGEONS_MAX];
};

/* (2026-12-12) creature notices' texts in struct Game (world_misdeeds.c) */
#define WORLD_MD_NOTES 24
#define WORLD_MD_NOTE_TEXT 128
struct WorldMdNote {
    uint32_t serial;
    char text[WORLD_MD_NOTE_TEXT];
};

#define WCH_EXTRA_MAX 16 /* the Keeper's Champion: Champions turned from enemies (world_champion.c) */
/* (2026-12-15) Keepsakes: one slot of a keeper's Inventory (world_keepsake.c; the panel: world_inventory.c) */
#define WKS_SLOTS 56
struct WorldKeepsakeGem {
    uint32_t id;        /* 0: an empty slot; else the keeper's own count of the gems it has found (the order found) */
    uint8_t grade;      /* 1-9 normal grades, 10 Cursed */
    uint8_t flags;      /* WKSF_* */
    uint8_t stat[3];    /* enum WksStat (0: none) */
    uint8_t val[3];     /* each stat's value: flat, or percent (bit k of pct) */
    uint8_t pct;
    uint8_t passive;    /* enum WksPassive (0: none) */
    uint8_t pval;
    uint8_t passive2, pval2, curse, boss;
    uint8_t spell;      /* enum WksSpell: a daily spell (Grade II on; 0: none) */
    uint16_t found_day; /* the world day it was found */
    uint16_t holder;    /* (unused: a worn gem lies in its wearer's set, struct WorldKeepsakeSet) */
};
/* (2026-12-15, Grade II) the gems a creature wears (its Attunement): one set a creature, by its control's keepsake_set
   (1-based). A gem slotted is never taken out again; the set goes when its creature dies (held for a Monk's 10 s) */
#define WKS_WORN_SLOTS 4
#define WKS_SETS 1024
struct WorldKeepsakeSet {
    uint16_t thing;      /* the wearer's thing index (0: frozen in a chunk's record, or held for a Monk) */
    uint8_t owner;       /* its keeper when last seen */
    uint8_t flags;       /* WKSS_* (0: a free set) */
    int32_t born;        /* the wearer's creation turn */
    uint16_t key;        /* counts the set's uses: a frozen record's number is checked by it */
    uint32_t lent;       /* bit s (enum WksSpell): that spell is lent to the creature now (its ability made available) */
    uint32_t rescue_day, frenzy_until, summon_until;
    uint8_t uses[WKS_WORN_SLOTS];     /* a gem's daily spell: casts used on use_day */
    uint16_t use_day[WKS_WORN_SLOTS];
    struct WorldKeepsakeGem gem[WKS_WORN_SLOTS]; /* id 0: an empty slot */
};
/* (2026-12-15) Monks' Resurrection (world_resurrect.c): an orb on its way to a corpse (map coordinates; the turns it
   left and arrives; caster/target thing indexes; 0 arrive: an empty place) and a risen creature's white shine */
#define WRES_ORBS 16
#define WRES_SHINES 16
struct WorldResOrb {
    uint16_t caster, target;
    int32_t sx, sy, sz, tx, ty, tz;
    uint32_t start, arrive;
};
struct WorldResShine {
    uint16_t thing;
    uint32_t start;
};

/* Active strongholds for land tooltips on every client. The server keeps the rosters. */
#define SH_INTEL 256
struct ShIntel {
    int32_t x, y;
    uint8_t half, family, tier, grade, guards, waiting, fighting, growing;
    uint8_t racks, blessing, swords, ritual, seconds, commander;
    uint32_t bell_turn;
};

struct Game {
    LevelNumber continue_level_number;
    TbBool run_after_victory;
    /** Flags which control how the game operates, mostly defined by command line. */
    unsigned char operation_flags;
    unsigned char view_mode_flags; //flags in enum GameNumfieldDFlags
    unsigned char flags_gui;
    unsigned char mode_flags;
    unsigned char eastegg01_cntr;
    unsigned char eastegg02_cntr;
    int8_t music_track; // cdrom / default music track to resume after load
    char music_fname[DISKPATH_SIZE]; // custom music file to resume after load
    int8_t save_game_slot;
    LevelNumber selected_level_number;
    struct PlayerInfo players[PLAYERS_MAX];
    struct UserState user_states[MAX_NET_USERS];
    struct Column columns_data[COLUMNS_COUNT];
    unsigned short slabset_num;
    struct SlabSet slabset[SLABSET_COUNT];
    unsigned short slabobjs_num;
    short slabobjs_idx[SLABSET_COUNT];
    struct SlabObj slabobjs[SLABOBJS_COUNT];
    unsigned char land_map_start;
    struct LightsShadows lish;
    struct CreatureControl cctrl_data[CREATURES_COUNT];
    struct Thing things_data[THINGS_COUNT];
    NavColour navigation_map[MAX_SUBTILES_X*MAX_SUBTILES_Y];
    struct MapRecord map[MAX_SUBTILES_X*MAX_SUBTILES_Y];
    struct ComputerTask computer_task[COMPUTER_TASKS_COUNT];
    struct Computer2 computer[PLAYERS_MAX];
    struct SlabMap slabmap[MAX_TILES_X*MAX_TILES_Y];
    struct Room rooms[ROOMS_COUNT];
    struct Dungeon dungeon[DUNGEONS_MAX];
    struct StructureList thing_lists[13];
    ColumnIndex unrevealed_column_idx;
    PlayerNumber local_plyr_idx;
    // Originally, save_catalogue was here.
    char campaign_fname[CAMPAIGN_FNAME_LEN];
    struct Event event[EVENTS_COUNT];
    uint32_t ceiling_height_max;
    uint32_t ceiling_height_min;
    uint32_t ceiling_dist;
    uint32_t ceiling_search_dist;
    uint32_t ceiling_step;
    short col_static_entries[18];
    short loaded_level_number;
    short texture_animation[TEXTURE_BLOCKS_ANIM_FRAMES*TEXTURE_BLOCKS_ANIM_COUNT];
    unsigned char texture_id;
    unsigned short synced_free_things[SYNCED_THINGS_COUNT];
    /** Number of available thing indices stored in synced_free_things array. When count is 0, no free things available. */
    ThingIndex synced_free_things_count;
    /** Free list for unsynced things (EffectElems, AmbientSnds, etc.) */
    unsigned short unsynced_free_things[UNSYNCED_THINGS_COUNT];
    /** Number of available thing indices stored in unsynced_free_things array. When count is 0, no free things available. */
    ThingIndex unsynced_free_things_count;
    GameTurn play_gameturn;
    /** Synchronized random seed. used for game actions, as it's always identical for clients of network game. */
    uint32_t action_random_seed;
    int64_t timestamp; // posix time of most recent timestamp (host's), 0 if unknown. Allows peers and replays to agree about current time.
    int32_t timestamp_tz; // seconds east of UTC (host)
    GameTurn timestamp_turn; // the game turn the timestamp was taken on
    uint32_t ai_random_seed;
    uint32_t player_random_seed;
    /** Local (unsynced) random seed for visual effects that don't affect game state */
    uint32_t unsync_random_seed;
    /** Sound-specific random seed for audio effects and sound variations */
    uint32_t sound_random_seed;
    int something_light_x;
    int something_light_y;
    short top_cube[TEXTURE_BLOCKS_COUNT];// if you ask for top cube on a column without cubes, it'll return the first cube it finds with said texture at the top
    unsigned char small_map_state;
    struct Coord3d mouse_light_pos;
    struct Packet packets[PACKETS_COUNT];
    int input_lag_turns;
    int8_t human_players_count;
    PlayerNumber neutral_player_num;
    struct GoldLookup gold_lookup[GOLD_LOOKUP_COUNT];
    unsigned short ambient_sound_thing_idx;
    HitPoints block_health[10];
    unsigned short entrance_room_id;
    unsigned short entrances_count;
    unsigned short nodungeon_creatr_list_start; /**< Linked list of creatures which have no dungeon (neutral and owned by nonexisting players) */
    enum GameKinds game_kind; /**< Kind of the game being played, from GameKinds enumeration. Originally was GameMode. */
    TbBool map_changed_for_navigation;
    struct PerExpLevelValues creature_scores[CREATURE_TYPES_MAX];
    struct Bookmark bookmark[BOOKMARKS_COUNT];
    struct CreaturePool pool;
    TbBool frame_step;
    TbBool paused_at_gameturn;
    GameTurnDelta pay_day_progress[PLAYERS_MAX];
    struct SoundSettings sound_settings;
    struct CreatureBattle battles[BATTLES_COUNT];
    char evntbox_text_objective[PLAYERS_MAX][MESSAGE_TEXT_LEN];
    char evntbox_text_buffer[MESSAGE_TEXT_LEN];
    struct TextScrollWindow evntbox_scroll_window;
    int32_t flash_button_index; /**< GUI Button Designation ID of a button which is supposed to flash, as part of tutorial. */
    float flash_button_time;
    int8_t loaded_swipe_idx;
    unsigned char active_messages_count;
    unsigned char active_script_var_count;
    int32_t bonus_time;
    struct Coord3d armageddon_mappos;
    GameTurn armageddon_cast_turn;
    GameTurn armageddon_over_turn;
    PlayerNumber armageddon_caster_idx;
    int8_t active_panel_mnu_idx; /**< The MenuID of currently active panel menu, or 0 if none. */
    /** The panel's tabs to rebuild (rooms, traps and doors, powers): counts game logic raises when a script, Lua or a
     *  cheat changes their configuration; every machine's screen layer, an observer's too, rebuilds its own tabs
     *  (local_ui.c; the layer split, 2026-12-07). Streamed, not saved. */
    uint8_t ui_tab_changes[3];
    /** The level script's music (SET_MUSIC, Lua's Set_music, PlayMusic and StopMusic; D39, 2026-12-07): a count raised at
     *  each change, the track (0: stopped, -1: the file named) and the file's name as the script gave it. Set where the
     *  script runs, which plays it itself; a joined machine plays it from here (sounds.c). Streamed, not saved. */
    uint16_t script_music_changes;
    int16_t script_music_track;
    char script_music_name[96];
    /** Imprisonment tendency variable. Used for GUI only; the real tendency is a flag inside Dungeon. */
    TbBool creatures_tend_imprison;
    /** Flee tendency variable. Used for GUI only; the real tendency is a flag inside Dungeon. */
    TbBool creatures_tend_flee;
    MapSubtlCoord hand_over_subtile_x;
    MapSubtlCoord hand_over_subtile_y;
    int chosen_room_kind;
    int chosen_room_spridx;
    int chosen_room_tooltip;
    int chosen_spell_type;
    int chosen_spell_spridx;
    int chosen_spell_tooltip;
    int manufactr_element;
    int manufactr_spridx;
    int manufactr_tooltip;
    struct Configs conf;
    GameTurn turn_last_checked_for_gold;
    unsigned short computer_chat_flags;
    char quick_messages[QUICK_MESSAGES_COUNT][MESSAGE_TEXT_LEN];
    struct GuiMessage messages[GUI_MESSAGES_COUNT];
    struct LightSystemState lightst;
    uint8_t               max_custom_box_kind;
    GameTurn         current_player_turn; // Actually it is a hack. We need to rewrite scripting for current player
    int                   script_current_player;
    struct Coord3d        triggered_object_location; //Position of `TRIGGERED_OBJECT`
    char                  box_tooltip[CUSTOM_BOX_COUNT][MESSAGE_TEXT_LEN];
    struct ScriptFxLine   fx_lines[FX_LINES_COUNT];
    int                   active_fx_lines;
    struct ActionPoint action_points[ACTN_POINTS_COUNT];
    LevelNumber last_level; // Used to restore custom sprites
    struct LevelScript script;
    PlayerNumber script_timer_player;
    unsigned char script_timer_id;
    uint32_t script_timer_limit;
    TbBool timer_real;
    struct ScriptVariable script_variables[DISPLAY_VARIABLES_LIMIT];   
    TbBool heart_lost_display_message;
    TbBool heart_lost_quick_message;
    uint32_t heart_lost_message_id;
    int32_t heart_lost_message_target;
    unsigned char slab_ext_data[MAX_TILES_X*MAX_TILES_Y];
    unsigned char slab_ext_data_initial[MAX_TILES_X*MAX_TILES_Y];
    MapSubtlCoord map_subtiles_x;
    MapSubtlCoord map_subtiles_y;
    MapSlabCoord map_tiles_x;
    MapSlabCoord map_tiles_y;
    int32_t navigation_map_size_x;
    int32_t navigation_map_size_y;
    int32_t around_map[AROUND_MAP_LENGTH];
    int32_t around_slab[AROUND_SLAB_LENGTH];
    int32_t around_slab_eight[AROUND_SLAB_EIGHT_LENGTH];
    int32_t small_around_slab[SMALL_AROUND_SLAB_LENGTH];

    unsigned short skip_initial_input_turns;
    /** Players 9-15 are in use (an endless world that needed them): PLAYERS_COUNT is PLAYERS_MAX. */
    unsigned char players_extended;

    struct DesyncChecksums host_checksums;
    struct LogDetailedSnapshot log_snapshot;
    /** Endless worlds: each player's XP (player levels; saved with the world). Here, not with the rewindable
     *  statics, so that a thin client on another platform gets it too (2026-11-08). */
    uint32_t world_player_xp[PLAYERS_MAX];
    /** Endless worlds (2026-11-27): each seat's Pentagram (the skill web, world_pentagram.c). Here for the same
     *  reason as the XP: a thin client sees its web and every keeper's effects as the server has them. */
    struct WorldPentagram world_pentagram[PLAYERS_MAX];
    /** Endless worlds (2026-11-19): each player's lifetime record (the Keeper panel's Profile; world_progress.c) and
     *  its Heart's migration (Move The Heart; world_migrate.c). Here for the same reason as the XP. */
    struct WorldPlayerStats world_player_record[PLAYERS_MAX];
    struct WorldMigration world_migration[PLAYERS_MAX];
    /** Endless worlds (2026-11-19): the Fill room's marks (world_fill.c), and per keeper the fills done since its
     *  marks were last all done (the panel's meter). Here so that a thin client draws the marks. */
    struct WorldFillMark world_fill[WORLD_FILL_MAX];
    uint16_t world_fill_done[PLAYERS_MAX];
    /** Endless worlds (2026-11-21): the Expedition spell's expeditions and the places they found (world_expedition.c).
     *  Here so that a thin client draws the dots, the ping and the question marks. */
    struct WorldExpedition world_expedition[PLAYERS_MAX][WORLD_EXPEDITIONS_MAX];
    struct WorldExpeditionMark world_expedition_mark[PLAYERS_MAX][WORLD_EXPEDITION_MARKS];
    /** Endless worlds (2026-11-09): each player's rooms and spells with levels (Lair, Hatchery, Library, Training Room;
     *  Create Imp, Sight of Evil, Speed Monster, Conceal Monster, Heal, Lightning Strike, Protect Monster): the level
     *  researched and the level duplicate books allow (0 counts as 1; saved with the world's progress, PRG1). */
    uint8_t world_room_level[PLAYERS_MAX][32];   /* (24 before the Workshop's doors and Alarm Trap, 2026-12-01) */
    uint8_t world_room_allowed[PLAYERS_MAX][32];
    uint8_t world_room_researching[PLAYERS_MAX]; /* 1 + the entry whose next level the Library researches now, 0 none */
    uint16_t world_room_xp[PLAYERS_MAX][32];     /* Amenity Mastery: each entry's bar (here so that thin clients get it) */
    uint8_t world_workshop_researching[PLAYERS_MAX]; /* 1 + the trap or door entry the Workshop levels (its window), 0 none */
    uint8_t world_level_off[PLAYERS_MAX]; /* the windows' upgrading switches (2026-12-05): bit 0 the Library's off, bit 1 the
                                             Workshop's (saved in AMX1; here so thin clients get it) */
    uint8_t world_workshop_classic;  /* 1: traps and doors the stock way (the launcher's Gameplay option off; set by the
                                        host or the single player each turn, world_workshop.c; here so thin clients get it) */
    uint8_t world_virtue_event;      /* 1: a creature's new virtue comes as an Information event (the launcher's Gameplay
                                        option VIRTUE_NOTICES; set by the host or the single player each turn, world_misdeeds.c) */
    /** Endless worlds (2026-12-10): the world's own Game Rules (world_game_rules.c), set each turn by the machine that runs
     *  the world; here so that a thin client's dial and windows follow the server's days. All zero: Endless Keeper's. */
    struct WorldGameRules world_game_rules;
    struct GraveAttraction grave_attraction[PLAYERS_MAX][Ur_Count];
    uint8_t grave_deferred[PLAYERS_MAX]; /* transient, one generation cycle */
    /* Misdeeds: the records live on the server. For each player, the record of the creature their query panel shows
       (0: none), copied here by the server so that a thin client's Rap Sheet has it. */
    uint16_t world_misdeed_view_thing[PLAYERS_MAX];
    uint8_t world_misdeed_view[PLAYERS_MAX][128];
    /** Endless worlds (2026-12-01): the Social list (world_social.c): the players who came in, the computer keepers each
     *  met, friends and Friend Requests, the seats' numbers. Here so that a thin client's Social screen has them. */
    struct WorldSocial world_social;
    /** Endless worlds: player-to-player Trading System (world_trade.c). */
    struct WorldTrade world_trade;
    /** World Bosses (world_boss.c): the phase (WorldBossPhase), the turn it ends (0: not scheduled yet), which fight,
     *  the boss's kind and health in percent, and who joined: every machine's timer and window read them. */
    uint8_t world_boss_phase;
    uint8_t world_boss_kind;
    uint8_t world_boss_health;
    uint32_t world_boss_until;
#define WORLD_BOSS_COUNT 3
    uint32_t world_boss_cooldown[WORLD_BOSS_COUNT]; /* turns remaining per encounter, 0 ready */
    uint32_t world_boss_number;
    uint8_t world_boss_joined[PLAYERS_MAX];
    int32_t world_boss_arena_x, world_boss_arena_y; /* the arena's middle, world slabs (0,0: none yet) */
    uint16_t world_boss_loot[PLAYERS_MAX][8]; /* each player's loot lying in the arena (things; 0: none; 8 since
                                                 2026-12-12: gold, up to 4 books and 2 boxes) */
    /** The boss while its fight is on (its thing; 0: none), its health and its full health: every machine draws the
     *  health bar at the top of the screen from them and leaves the boss's health flower off. */
    uint16_t world_boss_thing;
    int32_t world_boss_hp, world_boss_hp_max;
    /** While an event is ready: how many keepers it counts on, those who are ready and those who could still be (the
     *  window's "Players ready: 2 of 4"; the last of them to click Ready starts the fight). */
    uint8_t world_boss_wanted;
    /** The event's lobby (2026-12-12, world_boss.c): how many creatures each keeper has ticked in its window (0: not in
     *  the Players list) and of them how many of each role (enum WorldBossRole), the turn the 10 second start ends once
     *  every keeper in the list is ready (0: not all ready), the Battle Report's numbers and grade (1 F .. 7 S; 0: none)
     *  and whether each keeper has closed it, and the keepers whose creatures all fell (1: the "Defeated" screen, 2:
     *  Return to Dungeon clicked). Not saved: an event in its lobby starts again with an empty list. */
    uint8_t world_boss_lobby[PLAYERS_MAX];
    uint8_t world_boss_lobby_roles[PLAYERS_MAX][6];
    uint32_t world_boss_go;
    int32_t world_boss_rep_dmg[PLAYERS_MAX];
    int32_t world_boss_rep_assist[PLAYERS_MAX];
    int32_t world_boss_rep_heal[PLAYERS_MAX];
    uint16_t world_boss_rep_deaths[PLAYERS_MAX];
    uint8_t world_boss_rep_grade[PLAYERS_MAX];
    uint8_t world_boss_rep_closed[PLAYERS_MAX];
    uint8_t world_boss_defeated[PLAYERS_MAX];
    /** Past Lives (2026-12-12, world_misdeeds.c, world_pastlives.c): each keeper's reincarnation offer - its level 30
     *  creature held on the Temple's pool (0: none), the kinds it may come back as (0: an empty place), the one picked
     *  (1-3; 0: none), the rerolls bought, the abilities and vices it may take along (0: an empty place) and the ones
     *  picked (1-4; 0: none; 255: it has none to take), its past lives (4: its last life) and the keeper's answer (1
     *  Reincarnate, 2 Sacrifice, 3 Cancel). And the creatures with past lives, for their petals (refreshed by the
     *  world's machine). Not saved: a held creature is offered again after a load. */
    uint16_t world_pl_thing[PLAYERS_MAX];
    uint16_t world_pl_cand[PLAYERS_MAX][3];
    uint8_t world_pl_pick[PLAYERS_MAX];
    uint8_t world_pl_rerolls[PLAYERS_MAX];
    uint16_t world_pl_spells[PLAYERS_MAX][4];
    uint8_t world_pl_spell[PLAYERS_MAX];
    uint8_t world_pl_vices[PLAYERS_MAX][4];
    uint8_t world_pl_vice[PLAYERS_MAX];
    uint8_t world_pl_lives[PLAYERS_MAX];
    uint8_t world_pl_answer[PLAYERS_MAX];
    uint16_t world_pl_petal_thing[128];
    uint8_t world_pl_petal_lives[128];
    /** The Keeper's Champion (2026-12-12, world_champion.c): each keeper's as every machine shows it (the crown, the
     *  Champion page, the K key) - its thing (0: none), kind, trained level, the keeper's levels on top, its bar to the
     *  next level (0-255), the turn it became the Champion, the turn a fallen one wakes (0: up), its kills, its falls,
     *  the world machine's clock when it was named (one change a week) and its given name. Kept by the world's machine
     *  (its own save, "CHM1"). */
    uint16_t world_ch_thing[PLAYERS_MAX];
    uint16_t world_ch_model[PLAYERS_MAX];
    uint8_t world_ch_level[PLAYERS_MAX];
    uint8_t world_ch_bonus[PLAYERS_MAX];
    uint8_t world_ch_xp[PLAYERS_MAX];
    uint32_t world_ch_since[PLAYERS_MAX];
    uint32_t world_ch_out_until[PLAYERS_MAX];
    uint32_t world_ch_heroes[PLAYERS_MAX];
    uint32_t world_ch_creatures[PLAYERS_MAX];
    uint32_t world_ch_felled[PLAYERS_MAX];
    int64_t world_ch_changed[PLAYERS_MAX];
    char world_ch_name[PLAYERS_MAX][24];
    /** (2026-12-12, the user's rules) the keeper's Champion is held or was turned by an enemy: its keeper's creatures
     *  strike at half until it is free again or the keeper names another; and the Champions keepers turned from their
     *  enemies (each wears its new keeper's crown: +5%, the aura; 0: an empty place). */
    uint8_t world_ch_lost[PLAYERS_MAX];
    uint16_t world_ch_extra_thing[WCH_EXTRA_MAX];
    uint8_t world_ch_extra_owner[WCH_EXTRA_MAX];
    /** (2026-12-12, the user: "Mixed platforms ... fix it") what the players' games show of the world machine's own
     *  state, here so that a joined game on another platform gets it too (the rewindable statics are laid out by each
     *  build's compiler and linker, and a PC's can't be applied on a phone): the creature notices' texts (the
     *  Information events name their place), the Portal Level's renown and best level (Alumni), and the kinds each
     *  keeper has had (the portraits; 128 kinds, a bit each). */
    struct WorldMdNote world_md_notes[WORLD_MD_NOTES];
    uint32_t world_md_note_serial;
    int32_t world_md_renown[PLAYERS_MAX];
    int32_t world_md_best_level[PLAYERS_MAX];
    uint8_t world_rec_kinds[PLAYERS_MAX][16];
    /** Defectors (world_defectors.c): the line on the Rap Sheet of the creature each player looks at, if it came
     *  over from another keeper, and that creature (written by the server: a joined player's sheet shows it too). */
    char world_defector_line[PLAYERS_MAX][48];
    uint16_t world_defector_line_thing[PLAYERS_MAX];
    /** Keepsakes (2026-12-15, world_keepsake.c): each keeper's Inventory (up to 56 slots) and its count of gems found. Kept by
     *  the world's machine (its own save, "KSK1"); here so that every keeper's game shows its own Inventory. */
    struct WorldKeepsakeGem world_keepsakes[PLAYERS_MAX][WKS_SLOTS];
    uint32_t world_keepsake_found[PLAYERS_MAX];
    /** ... and the gems creatures wear (Attunement, 2026-12-15): a creature's set by its control's keepsake_set; streamed
     *  so that a joined keeper's creature window shows them. Saved in the same extra ("KSK2"). */
    struct WorldKeepsakeSet world_keepsake_sets[WKS_SETS];
    /** Monks' Resurrection (2026-12-15, world_resurrect.c): the orbs in flight and the risen's white shine, for every
     *  machine to draw (the world's machine keeps them). */
    struct WorldResOrb world_res_orbs[WRES_ORBS];
    struct WorldResShine world_res_shine[WRES_SHINES];
    /* Last Eclipse. One frozen turn, then a permanent, non-blocking landmark.
       Engine coordinates are rebound from SPS1 when the world window moves. */
    int32_t lion_x, lion_y, lion_z;
    uint8_t lion_scene, lion_rift;
    /** The wind shots' lists of the creatures they pushed (thing_data.h; they were in every thing). wind_nodes_used:
     *  the highest node ever handed out; wind_free_head: the chain of nodes given back (0: none). All zero is empty. */
    struct WindNode wind_nodes[WIND_NODES_COUNT];
    uint16_t wind_nodes_used;
    uint16_t wind_free_head;
    uint16_t sh_reports;
    struct ShIntel sh_intel[SH_INTEL];
    /** Per-player faction override in online worlds (0: inherit world_game_rules.faction; 1: Keeper; 2: Undead). */
    uint8_t world_player_faction[PLAYERS_MAX];
    /* Lobby membership is ephemeral. The saved Hand owner is Keeper + 1
       (zero = unused), so mid-grab saves can return all guests' items. */
    /* The roster belongs to world seats, never to a transient connection.
       Seat authentication stays in the server's private world records. */
    uint8_t hh_dungeon[PLAYERS_MAX]; /* dungeon seat + 1 for each member's home */
    uint8_t hh_role[PLAYERS_MAX];
    struct HellhoundMember hh_members[MAX_NET_USERS];
    uint8_t hh_owner[PLAYERS_MAX];
    uint8_t hh_keeper[MAX_NET_USERS];
    ThingIndex hh_items[MAX_NET_USERS][MAX_THINGS_IN_HAND];
    uint8_t hh_count[MAX_NET_USERS];
    struct RoomSpace hh_build[MAX_NET_USERS];
};

#pragma pack()
/******************************************************************************/
#ifdef ENDLESS_WIN_WRITE_WATCH
extern struct Game *ek_live_game;
#define game (*ek_live_game)
#else
extern struct Game game;
#endif
/** Heap copy of game.conf taken once per level, right after config files are
 *  loaded and fixed up and before the level script can change anything
 *  (save-format spec 5.3/13.1 P5.3): the config overlay diffs against this. */
extern struct Configs *conf_baseline;
void take_conf_baseline(void);
extern int32_t turns_per_second;

extern int32_t fps_limit_current;
extern int32_t fps_limit_main;
extern int32_t fps_limit_secondary;

extern unsigned char local_system_flags;

// True if this is an active multiplayer session.
// Note that this is always false when watching a replay.
// To determine canonical multiplayer game status in a way compatible with replay playback,
// check game.game_kind instead.
TbBool network_is_active(void);
void take_game_timestamp(void);

/******************************************************************************/
#ifdef __cplusplus
}
#endif
#endif
