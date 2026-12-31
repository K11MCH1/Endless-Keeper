/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file packets.c
 *     Packet processing routines.
 * @par Purpose:
 *     Functions for creating and executing packets.
 * @par Comment:
 *     None.
 * @author   Tomasz Lis
 * @date     30 Jan 2009 - 11 Oct 2012
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "packets.h"
#include "replay.h"
#include "net_input_lag.h"
#include "net_checksums.h"
#include "net_lobby.h"

#include <math.h>

#include "globals.h"
#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_math.h"
#include "bflib_video.h"
#include "bflib_sprite.h"
#include "bflib_keybrd.h"
#include "bflib_vidraw.h"
#include "bflib_fileio.h"
#include "bflib_planar.h"
#include "bflib_dernc.h"
#include "net_exchange_gameplay.h"
#include "net_input_lag.h"
#include "bflib_sound.h"
#include "config_sounds.h"
#include "bflib_sndlib.h"
#include "bflib_sprfnt.h"
#include "bflib_inputctrl.h"

#include "kjm_input.h"
#include "front_input.h"
#include "front_simple.h"
#include "front_landview.h"
#include "front_network.h"
#include "frontmenu_net.h"
#include "frontend.h"
#include "vidmode.h"
#include "config.h"
#include "config_creature.h"
#include "config_crtrmodel.h"
#include "config_effects.h"
#include "config_terrain.h"
#include "config_settings.h"
#include "config_keeperfx.h"
#include "player_instances.h"
#include "player_data.h"
#include "config_players.h"
#include "player_utils.h"
#include "engine_camera.h"
#include "engine_render.h"
#include "local_camera.h"
#include "local_possession.h"
#include "thing_physics.h"
#include "thing_doors.h"
#include "thing_effects.h"
#include "thing_objects.h"
#include "thing_navigate.h"
#include "thing_creature.h"
#include "creature_states.h"
#include "creature_instances.h"
#include "creature_groups.h"
#include "console_cmd.h"
#include "dungeon_data.h"
#include "tasks_list.h"
#include "power_specials.h"
#include "power_hand.h"
#include "room_util.h"
#include "roomspace_input.h"
#include "room_workshop.h"
#include "room_data.h"
#include "thing_stats.h"
#include "thing_traps.h"
#include "magic_powers.h"
#include "map_blocks.h"
#include "map_utils.h"
#include "light_data.h"
#include "gui_draw.h"
#include "gui_frontmenu.h"
#include "gui_soundmsgs.h"
#include "gui_parchment.h"
#include "gui_msgs.h"
#include "net_game.h"
#include "net_resync.h"
#include "net_spectator.h"
#include "observer.h"
#include "game_legacy.h"
#include "engine_redraw.h"
#include "frontmenu_ingame_tabs.h"
#include "vidfade.h"
#include "spdigger_stack.h"
#include "frontmenu_ingame_map.h"
#include "lua_triggers.h"

#include "keeperfx.hpp"
#include "world_stream.h"
#include "world_deathmatch.h"
#include "world_menu.h"
#include "world_progress.h"
#include "world_misdeeds.h"
#include "world_pages.h"
#include "net_state.h"
#include "world_boss.h"
#include "world_boss_roles.h"
#include "world_watchfire.h"
#include "world_keeper_panel.h"
#include "world_fill.h"
#include "world_expedition.h"
#include "world_pentagram.h"
#include "world_reaper.h"
#include "world_debug_menu.h"
#include "world_social.h"
#include "builtin_server.h"
#include "world_rules.h"
#include "world_keepsake.h"
#include "post_inc.h"

/* the double-click arrays (frontend.h) are indexed by user: one for every packet */
_Static_assert(FRONTEND_CLICK_USERS >= PACKETS_COUNT, "packet_left_button_* need an entry for every user");

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
#ifdef __cplusplus
}
#endif
/******************************************************************************/
extern TbBool process_user_global_cheats_packet_action(NetUserId user, struct Packet* pckt);
extern TbBool process_user_dungeon_control_cheats_packet_action(NetUserId user, struct Packet* pckt);
/******************************************************************************/
TbBool unpausing_in_progress = 0;
/******************************************************************************/
#define RESYNC_LIMIT_BEFORE_COOLDOWN 5
#define CREATURE_ASCEND_ANGLE 227
#define CREATURE_DESCEND_ANGLE 1820

void set_packet_action(struct Packet *pckt, unsigned char pcktype, long par1, long par2, unsigned short par3, unsigned short par4)
{
    // only packets with no camera position are able to use par3/par4.
    if (((par3 != 0) || (par4 != 0)) && packet_action_has_camera_position(pcktype))
    {
        ERRORLOG("Packet action %d carries a camera position, so it can't use par3/par4; dropping them", (int)pcktype);
        par3 = 0;
        par4 = 0;
    }
    if (((pckt->action == PckA_QuitToMainMenu) || (pckt->action == PckA_ForceApplicationClose)) && (pcktype != pckt->action))
    {
        /* (2026-12-16: a player's Quit To Main Menu never reached the world's server twice and wasn't reproduced; if
           anything replaces a quit before it goes, the log says what) */
        SYNCLOG("Packets: the quit (action %d) was replaced by action %d before it was sent", (int)pckt->action, (int)pcktype);
    }

    pckt->actn_par1 = par1;
    pckt->actn_par2 = par2;
    pckt->actn_par3 = par3;
    pckt->actn_par4 = par4;
    pckt->action = pcktype;
}

TbBool is_packet_empty(const struct Packet *pckt) {
    if (pckt->turn != 0 ||
        pckt->checksum != 0 ||
        pckt->action != 0 ||
        pckt->actn_par1 != 0 ||
        pckt->actn_par2 != 0 ||
        pckt->pos_x != 0 ||
        pckt->pos_y != 0 ||
        pckt->control_flags != 0 ||
        pckt->additional_packet_values != 0 ||
        pckt->actn_par3 != 0 ||
        pckt->actn_par4 != 0 ||
        pckt->input_lag_turns != 0) {
        return false;
    }
    return true;
}

void update_double_click_detection(NetUserId user)
{
    struct Packet* pckt = get_packet(user);
    if ((pckt->control_flags & PCtr_LBtnRelease) != 0)
    {
        if (packet_left_button_click_space_count[user] < 5)
            packet_left_button_double_clicked[user] = 1;
        packet_left_button_click_space_count[user] = 0;
  }
  if ((pckt->control_flags & (PCtr_LBtnClick|PCtr_LBtnHeld)) == 0)
  {
    if (packet_left_button_click_space_count[user] < INT32_MAX)
      packet_left_button_click_space_count[user]++;
  }
}

struct Room *keeper_build_room(NetUserId user,long stl_x,long stl_y,long plyr_idx,long rkind)
{
    struct PlayerInfo* player = get_player(plyr_idx);
    struct UserState* ustate = get_user_state(user);
    struct Dungeon* dungeon = get_players_dungeon(player);
    struct RoomConfigStats* roomst = get_room_kind_stats(rkind);
    // Take top left subtile on single subtile boundbox, take center subtile on full slab boundbox
    MapCoord x = ((ustate->full_slab_cursor == 0) ? slab_subtile(subtile_slab(stl_x), 0) : slab_subtile_center(subtile_slab(stl_x)));
    MapCoord y = ((ustate->full_slab_cursor == 0) ? slab_subtile(subtile_slab(stl_y), 0) : slab_subtile_center(subtile_slab(stl_y)));
    if (world_fill_is_kind(rkind))
    {
        /* endless worlds: the Fill room marks the slab instead (world_fill.c); the rest as a room's */
        if (world_fill_place(user, plyr_idx, subtile_slab(stl_x), subtile_slab(stl_y)))
        {
            if (ustate->boxsize > 0)
                ustate->boxsize--;
            dungeon->camera_deviate_jump = (ustate->boxsize > 1) ? 240 : 192;
            struct Coord3d pos;
            set_coords_to_slab_center(&pos, subtile_slab(stl_x), subtile_slab(stl_y));
            create_price_effect(&pos, plyr_idx, world_pentagram_fill_cost(plyr_idx, roomst->cost));
        }
        return INVALID_ROOM;
    }
    struct Room* room = player_build_room_at(x, y, plyr_idx, rkind, ustate->boxsize);
    if (!room_is_invalid(room))
    {
        if (ustate->boxsize > 0)
            ustate->boxsize--;
        if (ustate->boxsize > 1)
        {
            dungeon->camera_deviate_jump = 240;
        }
        else
        {
            dungeon->camera_deviate_jump = 192;
        }
        struct Coord3d pos;
        set_coords_to_slab_center(&pos, subtile_slab(stl_x), subtile_slab(stl_y));
        create_price_effect(&pos, plyr_idx, world_pentagram_room_cost(plyr_idx, rkind, roomst->cost));
    }
    return room;
}

TbBool process_dungeon_control_packet_spell_overcharge(NetUserId user)
{
    struct PlayerInfo* player = get_player(get_net_user_player_number(user));
    struct UserState* ustate = get_user_state(user);
    const PlayerNumber plyr_idx = player->id_number;
    struct Dungeon* dungeon = get_players_dungeon(player);
    SYNCDBG(6,"Starting for player %d state %s",(int)plyr_idx,player_state_code_name(ustate->work_state));
    struct Packet* pckt = get_packet(user);

    while (game.conf.rules[plyr_idx].magic.allow_instant_charge_up && (pckt->additional_packet_values & PCAdV_AlternatePressed))
    {
        struct PowerConfigStats *powerst = get_power_model_stats(ustate->chosen_power_kind);

        if (powerst->overcharge_check_idx == OcC_CallToArms_expand
            || powerst->overcharge_check_idx == OcC_SightOfEvil_expand
            || powerst->overcharge_check_idx == OcC_General_expand)
        {
            if (powerst->overcharge_check_idx == OcC_CallToArms_expand && player_uses_power_call_to_arms(plyr_idx))
                break;

            while(update_power_overcharge(user, ustate->chosen_power_kind))
            {}

            return true;
        }
        break;
    }

    if (flag_is_set(pckt->control_flags, PCtr_LBtnHeld) && !flag_is_set(pckt->control_flags, PCtr_Gui)) {
        struct PowerConfigStats *powerst = get_power_model_stats(ustate->chosen_power_kind);

        switch (powerst->overcharge_check_idx)
        {
            case OcC_CallToArms_expand:
                if (player_uses_power_call_to_arms(plyr_idx))
                    ustate->cast_expand_level = (dungeon->cta_power_level << 2);
                else
                    update_power_overcharge(user, ustate->chosen_power_kind);
                break;
            case OcC_SightOfEvil_expand:
            case OcC_General_expand:
                update_power_overcharge(user, ustate->chosen_power_kind);
                break;
            case OcC_do_not_expand:
            case OcC_Null:
            default:
                ustate->cast_expand_level++;
                break;
        }
        return true;
    }
    if ((pckt->control_flags & PCtr_LBtnRelease) == 0)
    {
        ustate->cast_expand_level = 0;
        return false;
    }
    return false;
}

static int32_t resync_attempt_count = 0;

TbBool is_desync_warning_active(void)
{
    return resync_attempt_count >= RESYNC_LIMIT_BEFORE_COOLDOWN && (local_system_flags & (GSF_NetGameNoSync | GSF_NetSeedNoSync)) != 0;
}

static TbBool resync_game_allowed(void)
{
    static TbClockMSec resync_cooldown_end = 0;
    static GameTurn resync_last_turn = 0;
    TbClockMSec now = LbTimerClock();
    GameTurn turn = get_gameturn();

    if (turn < resync_last_turn) {
        resync_attempt_count = 0;
        resync_cooldown_end = 0;
    }
    resync_last_turn = turn;

    if (resync_attempt_count >= RESYNC_LIMIT_BEFORE_COOLDOWN && (int32_t)(now - resync_cooldown_end) < 0) {
        return false;
    }

    if (resync_attempt_count < RESYNC_LIMIT_BEFORE_COOLDOWN) {
        resync_attempt_count += 1;
    }
    resync_cooldown_end = now + RESYNC_COOLDOWN_MS;
    return true;
}

TbBool player_sell_room_at_subtile(long plyr_idx, long stl_x, long stl_y)
{
    struct Room* room = subtile_room_get(stl_x, stl_y);
    if (room_is_invalid(room))
    {
        ERRORLOG("No room to delete at subtile (%d,%d)",(int)stl_x,(int)stl_y);
        return false;
    }
    struct RoomConfigStats* roomst = get_room_kind_stats(room->kind);
    long revenue = world_pentagram_room_sale(plyr_idx, room->kind, roomst->cost, game.conf.rules[plyr_idx].gameplay.room_sale_percent); /* endless: Gilded Halls */
    if (room->owner != game.neutral_player_num)
    {
        struct Dungeon* dungeon = get_players_num_dungeon(room->owner);
        dungeon->rooms_destroyed++;
        dungeon->camera_deviate_jump = 192;
    }
    delete_room_slab(subtile_slab(stl_x), subtile_slab(stl_y), 0);
    play_player_sample(plyr_idx, snd_tile_sell);
    if (revenue != 0)
    {
        struct Coord3d pos;
        set_coords_to_slab_center(&pos, subtile_slab(stl_x), subtile_slab(stl_y));
        create_price_effect(&pos, plyr_idx, revenue);
        player_add_offmap_gold(plyr_idx, revenue);
    }
    return true;
}


void process_pause_packet(long curr_pause, long new_pause)
{
  struct PlayerInfo *player;
  TbBool can = true;
  for (NetUserId user = 0; user < MAX_NET_USERS; user++)
  {
    if (!user_present(user))
        continue; /* an empty user slot has no player (it logged an error for each) */
    player = get_user_player(user);
    if (is_active_keeper(player) && (player->allocflags & PlaF_CompCtrl) == 0)
    {
        const unsigned char inum = get_user_state(user)->instance_num;
        if (inum == PI_CrCtrlFade || inum == PI_DirctCtrl || inum == PI_PsngrCtrl
         || inum == PI_DirctCtLeave || inum == PI_PsngrCtLeave)
        {
            can = false;
            if (netstate_thin_mode())
                SYNCLOG("Pause: not changed while user %d is in a possession (instance %d)", (int)user, (int)inum);
            break;
        }
    }
  }
  if ( can )
  {
      player = get_my_player();
      const TbBool was_paused = flag_is_set(game.operation_flags, GOF_Paused);
      set_flag_value(game.operation_flags, GOF_Paused, curr_pause);
      if (was_paused != (curr_pause != 0))
          builtin_server_pause_changed(curr_pause != 0); /* (a thin-client server tells its players: B2) */
      if (was_paused && !curr_pause && (get_local_user() == SERVER_ID) && !replay.load_enable)
          request_timestamp_packet();
      if ((game.operation_flags & GOF_Paused) != 0) {
          set_flag_value(game.operation_flags, GOF_WorldInfluence, new_pause);
          if (network_is_active()) {
              game.skip_initial_input_turns = game.input_lag_turns + 1;
          }
      }
      if ( !SoundDisabled )
      {
        if ((game.operation_flags & GOF_Paused) != 0)
        {
          SetSoundMasterVolume(settings.sound_volume >> 1);
          set_music_volume(settings.music_volume >> 1);
        } else
        {
          SetSoundMasterVolume(settings.sound_volume);
          set_music_volume(settings.music_volume);
        }
      }
      /* (the lightning's palette while paused: local_ui.c) */
  }
}

int32_t camera_move_rate(const struct Camera* cam, const struct UserState *ustate, TbBool speedup)
{
    int32_t inter_val;
    const TbBool drag_paint = ustate->roomspace_drag_paint_mode == 1;
    int scroll_speed = cam->zoom;
    if (scroll_speed <= 0)
        scroll_speed = 1;
    if (cam->view_mode == PVM_FrontView)
    {
        if (drag_paint && scroll_speed < 16384)
            scroll_speed = 16384;
        inter_val = 12800000 / scroll_speed;
    } else
    {
        if (drag_paint && scroll_speed < 4100)
            scroll_speed = 4100;
        inter_val = 2560000 / scroll_speed;
    }
    if (speedup)
      inter_val *= 3;
    return inter_val;
}

unsigned char packet_camera_context(const struct Packet *pckt)
{
    return pckt->control_flags & PCtr_CameraContext;
}

void packet_set_camera_context(struct Packet *pckt, unsigned char cam_idx)
{
    pckt->control_flags = (pckt->control_flags & ~PCtr_CameraContext) | (cam_idx & PCtr_CameraContext);
}

TbBool packet_action_has_camera_position(enum TbPacketAction action)
{
    // Some packets require an additional par3 or par4, replacing the usual camera coordinates sent on that turn.
    // (This is fine so long as such packets are occasional, the camera coordinates don't need to be exact.)
    
    switch (action)
    {
    case PckA_ApplyRoomspaceDigTag:
    case PckA_SetTimestamp:
    case PckA_ZoomFromMap:
    case PckA_WorldBossJoin: /* (endless: par3 carries the combat roles of the piece's three creatures, 2026-11-30) */
    case PckA_WorldDebug:    /* (the debug menu's creature: par3 its kind and level, par4 its team; 2026-12-05) */
        return false;
    default:
        return true;
    }
}


// shift that fits camera position in 16 bits.
static int camera_position_shift(void)
{
    const int32_t max_coord = max(MAX_SUBTILES_X, MAX_SUBTILES_Y) * COORD_PER_STL - 1;
    int shift = 0;
    while ((max_coord >> shift) >= UINT16_MAX)
        shift++;
    return shift;
}

/* The paged world's map coordinates don't fit 16 bits: there the fields carry them modulo PAGED_CAM_PERIOD, in
 * 2-unit steps, and the reader takes the value nearest the camera it updates. */
#define PAGED_CAM_PERIOD 0xFFFF

static uint16_t wrap_paged_camera_coord(MapCoord v)
{
    return (uint16_t)((((uint32_t)max(v, 0)) >> 1) % PAGED_CAM_PERIOD + 1);
}

static MapCoord unwrap_paged_camera_coord(uint16_t v, MapCoord ref)
{
    const int64_t low = (int64_t)v - 1;
    const int64_t num = ((int64_t)max(ref, 0) >> 1) - low + PAGED_CAM_PERIOD / 2;
    const int64_t k = (num >= 0) ? (num / PAGED_CAM_PERIOD) : -((-num + PAGED_CAM_PERIOD - 1) / PAGED_CAM_PERIOD);
    return (MapCoord)(((low + k * PAGED_CAM_PERIOD) << 1) + 1);
}

void packet_set_camera_position(struct Packet *pckt, MapCoord x, MapCoord y)
{
    if (!packet_action_has_camera_position(pckt->action))
        return;
    if (world_paged)
    {
        pckt->cam_x = wrap_paged_camera_coord(x);
        pckt->cam_y = wrap_paged_camera_coord(y);
        netstate_client_sent_camera(x, y);
        return;
    }
    const int shift = camera_position_shift();
    pckt->cam_x = (uint16_t)((max(x, 0) >> shift) + 1);
    pckt->cam_y = (uint16_t)((max(y, 0) >> shift) + 1);
}

void packet_clear_camera_position(struct Packet *pckt)
{
    if (!packet_action_has_camera_position(pckt->action))
        return;
    pckt->cam_x = 0;
    pckt->cam_y = 0;
}

TbBool packet_get_camera_position(const struct Packet *pckt, MapCoord *x, MapCoord *y)
{
    if (!packet_action_has_camera_position(pckt->action))
        return false;
    if (pckt->cam_x == 0 || pckt->cam_y == 0)
        return false;
    if (world_paged)
    {
        *x = unwrap_paged_camera_coord(pckt->cam_x, *x);
        *y = unwrap_paged_camera_coord(pckt->cam_y, *y);
        return true;
    }
    const int shift = camera_position_shift();
    const MapCoord half = (1 << shift) >> 1;
    *x = (((MapCoord)pckt->cam_x - 1) << shift) + half;
    *y = (((MapCoord)pckt->cam_y - 1) << shift) + half;
    return true;
}

void packet_set_possession_target(struct Packet *pckt, ThingIndex target_idx)
{
    if (!packet_action_has_camera_position(pckt->action)) {
        return;
    }
    pckt->cam_x = target_idx + 1;
    pckt->cam_y = 0;
}

TbBool packet_get_possession_target(const struct Packet *pckt, ThingIndex *target_idx)
{
    if ((packet_camera_context(pckt) != CamIV_FirstPerson) || !packet_action_has_camera_position(pckt->action)
     || (pckt->cam_x == 0) || (pckt->cam_x > THINGS_COUNT)) {
        return false;
    }
    *target_idx = pckt->cam_x - 1;
    return true;
}

void process_camera_view_controls(struct Camera* cam, const struct Packet* pckt, const struct UserState *ustate)
{
    if ((pckt->control_flags & PCtr_ViewTiltUp) != 0)
    {
        switch (cam->view_mode)
        {
        case PVM_IsoWibbleView:
        case PVM_IsoStraightView:
            view_set_camera_tilt(cam, 1);
            break;
        }
    }
    if ((pckt->control_flags & PCtr_ViewTiltDown) != 0)
    {
        switch (cam->view_mode)
        {
        case PVM_IsoWibbleView:
        case PVM_IsoStraightView:
            view_set_camera_tilt(cam, 2);
            break;
        }
    }
    if ((pckt->control_flags & PCtr_ViewTiltReset) != 0)
    {
        switch (cam->view_mode)
        {
        case PVM_IsoWibbleView:
        case PVM_IsoStraightView:
            view_set_camera_tilt(cam, 0);
            break;
        }
    }
    const int32_t zoom_min = user_zoom_min(ustate, cam->view_mode == PVM_FrontView);
    const int32_t zoom_max = CAMERA_ZOOM_MAX;
    const TbBool use_zoom_pos = flag_is_set(pckt->control_flags, PCtr_ViewZoomPos | PCtr_MapCoordsValid);
    const MapCoord zoom_x = use_zoom_pos ? pckt->pos_x : -1;
    const MapCoord zoom_y = use_zoom_pos ? pckt->pos_y : -1;
    if (pckt->control_flags & PCtr_ViewZoomIn)
    {
        switch (cam->view_mode)
        {
        case PVM_IsoWibbleView:
        case PVM_IsoStraightView:
            view_zoom_camera_in_to(cam, zoom_max, zoom_min, zoom_x, zoom_y);
            cam->zoom = clamp(cam->zoom, zoom_min, zoom_max);
            break;
        default:
            view_zoom_camera_in_to(cam, zoom_max, zoom_min, zoom_x, zoom_y);
            break;
        }
    }
    if (pckt->control_flags & PCtr_ViewZoomOut)
    {
        switch (cam->view_mode)
        {
        case PVM_IsoWibbleView:
        case PVM_IsoStraightView:
            view_zoom_camera_out_from(cam, zoom_max, zoom_min, zoom_x, zoom_y);
            cam->zoom = clamp(cam->zoom, zoom_min, zoom_max);
            break;
        default:
            view_zoom_camera_out_from(cam, zoom_max, zoom_min, zoom_x, zoom_y);
            break;
        }
    }
}

/**
 * Applies a packet's camera controls to the user's dungeon camera.
 * Rotation is local-only; the dungeon camera's angle catches up through PckA_SetMapRotation.
 * Everything applies to the user's current dungeon view, even with a view switch in flight.
 */
static TbBool is_dungeon_camera_index(unsigned char cam_idx)
{
    return (cam_idx == CamIV_Isometric) || (cam_idx == CamIV_FrontView);
}

static void process_dungeon_camera_controls(NetUserId user, const struct Packet *pckt)
{
    struct UserState *ustate = get_user_state(user);
    struct DungeonCamera *dcam = &ustate->dungeon_camera;
    const unsigned char view_mode = get_dungeon_view_mode(ustate);
    const TbBool front_view = ustate->prefs[UPref_FrontView] != 0;
    MapCoord x = dcam->x; /* the reference for the paged world's wrapped packet positions */
    MapCoord y = dcam->y;
    // Iso and front share a position; any other camera's position isn't the dungeon camera's.
    if (is_dungeon_camera_index(packet_camera_context(pckt)) && is_dungeon_camera_index(get_user_active_camera_index(user))
     && !player_instance_controls_camera(ustate->instance_num) && packet_get_camera_position(pckt, &x, &y))
    {
        if (world_paged && netstate_is_server())
        {
            const long jump = labs((long)x - (long)dcam->x) + labs((long)y - (long)dcam->y);
            if (jump > 12 * STL_PER_SLB * COORD_PER_STL)
                SYNCLOG("Server: user %d's camera moves %ld slabs in one packet, slab (%d,%d) to (%d,%d) (action %d, flags 0x%lx, cam %u,%u)",
                    (int)user, jump / (STL_PER_SLB * COORD_PER_STL), (int)coord_slab(dcam->x), (int)coord_slab(dcam->y),
                    (int)coord_slab(x), (int)coord_slab(y), (int)pckt->action, (unsigned long)pckt->control_flags,
                    (unsigned)pckt->cam_x, (unsigned)pckt->cam_y);
        }
        set_view_position(&dcam->x, &dcam->y, x, y);
    }
    if (!front_view)
    {
        const TbBool ext_tilt = (ustate->prefs[UPref_ExtendedCameraTilt] != 0);
        if ((pckt->control_flags & PCtr_ViewTiltUp) != 0)
            dcam->pitch = tilt_step_for(dcam->pitch, 1, ext_tilt);
        if ((pckt->control_flags & PCtr_ViewTiltDown) != 0)
            dcam->pitch = tilt_step_for(dcam->pitch, 2, ext_tilt);
        if ((pckt->control_flags & PCtr_ViewTiltReset) != 0)
            dcam->pitch = tilt_step_for(dcam->pitch, 0, ext_tilt);
    }
    const int32_t zoom_min = user_zoom_min(ustate, front_view);
    const int32_t zoom_max = CAMERA_ZOOM_MAX;
    const TbBool use_zoom_pos = flag_is_set(pckt->control_flags, PCtr_ViewZoomPos | PCtr_MapCoordsValid);
    const MapCoord zoom_x = use_zoom_pos ? pckt->pos_x : -1;
    const MapCoord zoom_y = use_zoom_pos ? pckt->pos_y : -1;
    if ((pckt->control_flags & PCtr_ViewZoomIn) != 0)
    {
        const int32_t old_zoom = dcam->zoom[front_view];
        dcam->zoom[front_view] = zoom_in_for_view(old_zoom, view_mode, zoom_max, zoom_min);
        shift_view_position_for_zoom(&dcam->x, &dcam->y, old_zoom, dcam->zoom[front_view], zoom_x, zoom_y);
    }
    if ((pckt->control_flags & PCtr_ViewZoomOut) != 0)
    {
        const int32_t old_zoom = dcam->zoom[front_view];
        dcam->zoom[front_view] = zoom_out_for_view(old_zoom, view_mode, zoom_max, zoom_min);
        shift_view_position_for_zoom(&dcam->x, &dcam->y, old_zoom, dcam->zoom[front_view], zoom_x, zoom_y);
    }
}

void process_user_dungeon_control_packet_control(NetUserId user)
{
    struct Packet* pckt = get_packet(user);
    SYNCDBG(6,"Processing user %d action %d",(int)user,(int)pckt->action);
    // A parchment map jump's controls were made on the parchment, not for the dungeon camera it jumps.
    if (pckt->action != PckA_ZoomFromMap)
        process_dungeon_camera_controls(user, pckt);
    // update settings (unless replay)
    if (user == get_local_user() && !replay.load_enable) {
        const struct UserState *ustate = get_user_state(user);
        TbBool settings_changed = false;
        if ((pckt->control_flags & (PCtr_ViewTiltUp | PCtr_ViewTiltDown | PCtr_ViewTiltReset)) != 0) {
            settings.isometric_tilt = ustate->dungeon_camera.pitch;
            settings_changed = true;
        }
        if ((pckt->control_flags & (PCtr_ViewZoomIn | PCtr_ViewZoomOut)) != 0) {
            if (ustate->prefs[UPref_FrontView] != 0) {
                settings.frontview_zoom_level = ustate->dungeon_camera.zoom[true];
            } else {
                settings.isometric_view_zoom_level = ustate->dungeon_camera.zoom[false];
            }
            settings_changed = true;
        }
        if (settings_changed) {
            save_settings();
        }
    }
    process_dungeon_control_packet_clicks(user);
    update_mouse_light(user);
}

/* D20 (2026-12-07): a joined machine's own view settings, as the packet processing above saves single player's: its
   tilt, zoom and highlight input is noted as it is sent, and the server's values are saved once they have come back and
   settled (the server keeps zoom and tilt keys held 10 turns after the input stops: D9) */
#define VIEW_SETTINGS_SETTLE_TURNS 30
static int view_settings_wait = 0; /* applied turns until the streamed values are taken (0: nothing waits) */
static TbBool view_settings_tilt = false;
static TbBool view_settings_zoom = false;

void local_view_settings_sent(const struct Packet *pckt)
{
    if (replay.load_enable)
        return;
    if ((pckt->control_flags & (PCtr_ViewTiltUp | PCtr_ViewTiltDown | PCtr_ViewTiltReset)) != 0) {
        view_settings_tilt = true;
        view_settings_wait = VIEW_SETTINGS_SETTLE_TURNS;
    }
    if (((pckt->control_flags & (PCtr_ViewZoomIn | PCtr_ViewZoomOut)) != 0)
        || (pckt->action == PckA_SetMapZoom)) {
        view_settings_zoom = true;
        view_settings_wait = VIEW_SETTINGS_SETTLE_TURNS;
    }
    if (pckt->action == PckA_RoomspaceHighlightToggle) {
        settings.highlight_mode = pckt->actn_par1;
        if (default_tag_mode == 3)
            save_settings();
    }
}

void local_view_settings_turn(int applied)
{
    if ((view_settings_wait <= 0) || (applied <= 0))
        return;
    view_settings_wait -= applied;
    if (view_settings_wait > 0)
        return;
    view_settings_wait = 0;
    const struct UserState *ustate = get_user_state(get_my_user());
    if (user_state_invalid(ustate))
        return;
    if (view_settings_tilt)
        settings.isometric_tilt = ustate->dungeon_camera.pitch;
    if (view_settings_zoom) {
        if (ustate->prefs[UPref_FrontView] != 0) {
            settings.frontview_zoom_level = ustate->dungeon_camera.zoom[true];
        } else {
            settings.isometric_view_zoom_level = ustate->dungeon_camera.zoom[false];
        }
    }
    view_settings_tilt = false;
    view_settings_zoom = false;
    save_settings();
}

static void set_all_cameras_position(struct Camera cams[], int32_t pos_x, int32_t pos_y)
{
    cams[CamIV_Parchment].mappos.x.val = pos_x;
    cams[CamIV_FrontView].mappos.x.val = pos_x;
    cams[CamIV_Isometric].mappos.x.val = pos_x;
    cams[CamIV_Parchment].mappos.y.val = pos_y;
    cams[CamIV_FrontView].mappos.y.val = pos_y;
    cams[CamIV_Isometric].mappos.y.val = pos_y;
}

static void set_all_cameras_rotation(struct Camera cams[], int32_t angle)
{
    cams[CamIV_Parchment].rotation_angle_x = angle;
    cams[CamIV_FrontView].rotation_angle_x = angle;
    cams[CamIV_Isometric].rotation_angle_x = angle;
    cams[CamIV_Isometric].velocity_rotation = 0;
}

void process_camera_action(struct Camera cams[], const struct Packet *pckt)
{
    switch (pckt->action)
    {
    case PckA_BookmarkLoad:
        set_all_cameras_position(cams, pckt->actn_par1, pckt->actn_par2);
        break;

    case PckA_SetMapRotation:
        if (packet_camera_context(pckt) == CamIV_FrontView) {
            cams[CamIV_FrontView].rotation_angle_x = pckt->actn_par1 & ANGLE_MASK;
        } else if (packet_camera_context(pckt) == CamIV_Isometric) {
            cams[CamIV_Isometric].rotation_angle_x = pckt->actn_par1 & ANGLE_MASK;
            cams[CamIV_Isometric].velocity_rotation = 0;
        }
        break;

    case PckA_ZoomFromMap:
        set_all_cameras_position(cams, subtile_coord_center(pckt->actn_par1), subtile_coord_center(pckt->actn_par2));
        set_all_cameras_rotation(cams, 0);
        for (int i = 0; i < CamIV_EndList; i++) {
            cams[i].velocity_x = 0;
            cams[i].velocity_y = 0;
            cams[i].velocity_rotation = 0;
        }
        break;
    }
}

static void process_dungeon_camera_action(NetUserId user, const struct Packet *pckt)
{
    struct DungeonCamera *dcam = &get_user_state(user)->dungeon_camera;
    switch (pckt->action)
    {
    case PckA_BookmarkLoad:
        dcam->x = pckt->actn_par1;
        dcam->y = pckt->actn_par2;
        break;
    case PckA_SetMapRotation:
        if (is_dungeon_camera_index(packet_camera_context(pckt)))
            dcam->yaw[packet_camera_context(pckt) == CamIV_FrontView] = pckt->actn_par1 & ANGLE_MASK;
        break;
    case PckA_SetMapZoom:
        /* a touch pinch's zoom (sent only by touch builds) */
        if (is_dungeon_camera_index(packet_camera_context(pckt)) && (pckt->actn_par1 > 0) && (pckt->actn_par1 <= 0x100000)) {
            const TbBool front_view = (packet_camera_context(pckt) == CamIV_FrontView);
            dcam->zoom[front_view] = pckt->actn_par1;
            if ((user == get_local_user()) && !replay.load_enable) {
                if (front_view) {
                    settings.frontview_zoom_level = clamp((unsigned long)pckt->actn_par1, FRONTVIEW_CAMERA_ZOOM_MIN, FRONTVIEW_CAMERA_ZOOM_MAX);
                } else {
                    settings.isometric_view_zoom_level = clamp((unsigned long)pckt->actn_par1, CAMERA_ZOOM_MIN, CAMERA_ZOOM_MAX);
                }
                save_settings();
            }
        }
        break;
    case PckA_ZoomFromMap:
        dcam->x = subtile_coord_center(pckt->actn_par1);
        dcam->y = subtile_coord_center(pckt->actn_par2);
        dcam->yaw[false] = 0;
        dcam->yaw[true] = 0;
        break;
    }
}

void apply_user_pref_packet_action(struct UserState *ustate, const struct Packet *pckt)
{
    if ((pckt->action == PckA_SetUserPref) && (pckt->actn_par1 >= 0) && (pckt->actn_par1 < UPref_Count)) {
        ustate->prefs[pckt->actn_par1] = pckt->actn_par2;
    }
}

void apply_creature_input_packet_values(struct UserState *ustate, const struct Packet *pckt)
{
    ustate->input_crtr_control = ((pckt->additional_packet_values & PCAdV_CrtrContrlPressed) != 0);
    ustate->input_crtr_query = ((pckt->additional_packet_values & PCAdV_CrtrQueryPressed) != 0);
}

void apply_first_person_packet_action(struct UserState *ustate, const struct Packet *pckt)
{
    switch (pckt->action) {
    case PckA_SetFirstPersonDigMode:
        ustate->first_person_dig_claim_mode = pckt->actn_par1;
        break;
    case PckA_SwitchTeleportDest:
        ustate->teleport_destination = pckt->actn_par1;
        break;
    case PckA_SelectFPPickup:
        ustate->selected_fp_thing_pickup = pckt->actn_par1;
        break;
    case PckA_SetNearestTeleport:
        ustate->nearest_teleport = pckt->actn_par1;
        break;
    }
}

static TbBool process_local_packet_action(struct UserState *ustate, const struct Packet *pckt)
{
    switch (pckt->action) {
    case PckA_PlyrMsgEnd:
        return false;
    case PckA_PlyrMsgClear:
        ustate->init_flags &= ~UsrIF_NewMPMessage;
        LbStopTextInput();
        if (ustate == get_local_user_state())
            memset(local_state.mp_message_text, 0, PLAYER_MP_MESSAGE_LEN);
        return false;
    case PckA_SetUserPref:
        apply_user_pref_packet_action(ustate, pckt);
        return false;
    default:
        return true;
    }
}

/* this machine's own user's game ends here (Quit, closing the game, a finished game): this machine's menus and the
   swipe's picture go. Only for the local user (check_layers.sh LOCAL_ONLY): a joined client's own quit is
   network_thin_client_leave, never the server's packet */
static void local_user_game_ends(const char *autosave_why, TbBool close_app)
{
    if (autosave_why != NULL)
        world_autosave(autosave_why); // Endless Mode: the run's autosave slot
    turn_off_all_menus();
    if (autosave_why != NULL)
        frontend_save_continue_game(true);
    free_swipe_graphic();
    if (close_app)
        exit_keeper = 1;
}

static TbBool process_observer_global_packet_action(void)
{
    const struct Packet *pckt = get_local_packet();
    switch (pckt->action) {
    case PckA_QuitToMainMenu:
    case PckA_ForceApplicationClose:
    case PckA_FinishGame:
        turn_off_all_menus();
        free_swipe_graphic();
        if (pckt->action == PckA_ForceApplicationClose) {
            exit_keeper = 1;
        }
        process_user_leave_game_packet(get_local_user());
        return true;
    default:
        if (observer_process_packet_action(pckt)) {
            return true;
        }
        return process_local_packet_action(get_local_user_state(), pckt);
    }
}

TbBool process_user_global_packet_action(NetUserId user)
{
  if (network_is_active() && user == netstate.my_id && network_user_is_spectator(user)) {
      return process_observer_global_packet_action();
  }
  //TODO PACKET add commands from beta
  PlayerNumber plyr_idx = get_net_user_player_number(user);
  struct PlayerInfo *player = get_player(plyr_idx);
  struct UserState *ustate = get_user_state(user);
  struct Packet *pckt = get_packet(user);
  struct UserState* local_ustate = get_local_user_state();
  SYNCDBG(6,"Processing user %d action %d",(int)user,(int)pckt->action);
  struct Dungeon *dungeon;
  struct Thing *thing;
  int i;

  if (replay.load_enable && user == replay.head.recording_user
   && (pckt->action == PckA_QuitToMainMenu || pckt->action == PckA_ForceApplicationClose)) {
      quit_game = 1;
      return 1;
  }

  // Endless world: a click on the full-screen map outside the loaded window moves the window there first
  if (pckt->action == PckA_ZoomFromMap)
      world_zoom_from_map(user, &pckt->actn_par1, &pckt->actn_par2);
  process_dungeon_camera_action(user, pckt);
  if (pckt->action == PckA_ZoomFromMap)
      world_after_zoom_from_map(user);

  if (hh_shared(plyr_idx) && !hh_allow_packet(user, pckt))
      return true;
  if ((pckt->action == PckA_WorldDelete && hh_request_dungeon(user, HH_Delete)) ||
      (pckt->action == PckA_WorldRespawn && hh_request_dungeon(user, HH_Restart)))
      return true;

  switch (pckt->action) {
  case PckA_WorldRespawn:
      /* "Start again": game state, so the thin-client server (or every machine of a lockstep game) does it */
      if (!netstate_thin_mode() || network_is_host())
          world_seat_respawn(plyr_idx);
      return 1;
  case PckA_WorldDelete:
      /* !delete dungeon (the player said Yes): a thin-client server deletes the dungeon and sends the player back */
      if (netstate_thin_mode() && network_is_host())
          world_seat_delete_by_player(plyr_idx);
      return 1;
  case PckA_WorldMisdeedName:
      /* game state: the thin-client server (or every machine of a lockstep game) does it */
      if (!netstate_thin_mode() || network_is_host())
          world_misdeeds_packet_rename(plyr_idx, (uint32_t)pckt->actn_par1, (uint32_t)pckt->actn_par2);
      return 1;
  case PckA_WorldWatchfire:
      if (!netstate_thin_mode() || network_is_host())
          world_watchfire_place(plyr_idx, (MapSubtlCoord)pckt->actn_par1, (MapSubtlCoord)pckt->actn_par2);
      return 1;
  case PckA_WorldMisdeedPick:
      if (!netstate_thin_mode() || network_is_host())
          world_misdeeds_packet_pick(plyr_idx, (ThingIndex)pckt->actn_par1, (int)pckt->actn_par2);
      return 1;
  case PckA_WorldExpedition:
      if (!netstate_thin_mode() || network_is_host())
          world_expedition_packet(plyr_idx, (int32_t)pckt->actn_par1, (int32_t)pckt->actn_par2);
      return 1;
  case PckA_WorldLevelFocus:
      if (!netstate_thin_mode() || network_is_host())
          world_level_focus_packet(plyr_idx, (int)pckt->actn_par1);
      return 1;
  case PckA_WorldPentagramLearn:
  case PckA_WorldPentagramReset:
      if (!netstate_thin_mode() || network_is_host())
          world_pentagram_packet(plyr_idx, pckt->action, (uint32_t)pckt->actn_par1, (uint32_t)pckt->actn_par2);
      return 1;
  case PckA_WorldReaperSummon:
      if (!netstate_thin_mode() || network_is_host())
          world_reaper_summon_packet(plyr_idx, (MapSubtlCoord)pckt->actn_par1, (MapSubtlCoord)pckt->actn_par2);
      return 1;
  case PckA_WorldKeepsake:
      if (!netstate_thin_mode() || network_is_host())
          world_keepsake_packet(plyr_idx, (uint32_t)pckt->actn_par1, (uint32_t)pckt->actn_par2);
      return 1;
  case PckA_WorldDebug:
      /* the debug menu: gold, the World Boss now, a creature, the fog (refused without cheats: world_debug_menu.c) */
      if (!netstate_thin_mode() || network_is_host())
          world_debug_menu_packet(user, plyr_idx, (unsigned long)(uint32_t)pckt->actn_par1,
              (unsigned long)(uint32_t)pckt->actn_par2, (unsigned short)pckt->actn_par3, (unsigned short)pckt->actn_par4);
      return 1;
  case PckA_Hellhound:
      if (netstate_is_server() && world_mode_active())
          hh_packet(user, (uint32_t)pckt->actn_par1, (uint32_t)pckt->actn_par2);
      return 1;
  case PckA_UndoDigTag:
      if (!netstate_thin_mode() || network_is_host())
          roomspace_dig_undo_apply(plyr_idx);
      return 1;
  case PckA_WorldKeeperPanel:
      /* the Keeper panel: migrate, call it off, portrait, reset (game state: the server, or every lockstep machine) */
      if (!netstate_thin_mode() || network_is_host())
          world_keeper_panel_packet(plyr_idx, (unsigned long)pckt->actn_par1, (unsigned long)pckt->actn_par2);
      return 1;
  case PckA_WorldBossJoin:
      if (!netstate_thin_mode() || network_is_host())
          world_boss_packet_join(plyr_idx, (uint32_t)pckt->actn_par1, (uint32_t)pckt->actn_par2, (uint16_t)pckt->actn_par3);
      return 1;
  case PckA_QuitToMainMenu:
      if ((user == get_local_user()) && !replay.load_enable)
      {
        local_user_game_ends("quit", false);
      }
      if (!hh_shared(plyr_idx))
          player->display_flags |= PlaF6_PlyrHasQuit;
      process_user_leave_game_packet(user);
      return 1;
  case PckA_ForceApplicationClose:
      {
        if ((user == get_local_user()) && !replay.load_enable)
        {
          local_user_game_ends("close", true);
        }
        else
        {
          if (!hh_shared(plyr_idx))
              player->display_flags |= PlaF6_PlyrHasQuit;
          process_user_leave_game_packet(user);
        }
        return 1;
      }
  case PckA_NoOperation:
      return 1;
  case PckA_FinishGame:
      {
      if (netstate_thin_mode() && !is_local_user(user)) {
          /* an endless world's server: a client can neither end nor win the world for everyone (the "Start again"
             box is a defeated player's way on) (audit 2026-11-09) */
          return 0;
      }
      TbBool my_player = is_my_player(player);
      int32_t victory_state = pckt->actn_par1;
      if (my_player) {
        local_user_game_ends(NULL, false);
      }
      if (!world_rule_finish_level()) { /* (D57, a rule) */
        if (victory_state == VicS_WonLevel) {
          player->victory_state = VicS_WonLevel;
          if (game.conf.rules[player->id_number].gameplay.winner_tortures_loser) {
              local_ustate->additional_flags |= UsrAF_UnlockedLordTorture;
          } else {
              local_ustate->additional_flags &= ~UsrAF_UnlockedLordTorture;
          }
          quit_game = 1;
          return 0;
        }
        TbBool host_packet = user == SERVER_ID;
        if (!my_player) {
          if (host_packet && (player->victory_state != VicS_LostLevel)) {
            local_ustate->additional_flags &= ~UsrAF_UnlockedLordTorture;
            quit_game = 1;
          }
          return 0;
        } else if (host_packet && (victory_state == VicS_LostLevel) && network_human_contenders_remain()) {
          return 0;
        }
      }
      switch (victory_state)
      {
      case VicS_WonLevel:
          complete_level(player);
          break;
      case VicS_LostLevel:
          lose_level(player);
          break;
      default:
          resign_level(player);
          break;
      }
      player->allocflags &= ~PlaF_Allocated;
      if (my_player) {
        frontend_save_continue_game(false);
      }
      return 0;
      }
  case PckA_PlyrMsgEnd:
  case PckA_PlyrMsgClear:
  case PckA_SetUserPref:
      return process_local_packet_action(ustate, pckt);
  case PckA_ToggleLights:
      if (is_local_user(user) || (world_rule_keeper_runs_world() && (user == builtin_server_owner_user()))) /* (D41) */
      {
          light_set_lights_on(game.lish.light_enabled == 0);
      }
      return 1;
  case PckA_TogglePause:
      if (netstate_thin_mode() && !is_local_user(user) && !(world_rule_keeper_runs_world() && (user == builtin_server_owner_user())))
          return 1; /* an endless world's server: one player can't pause the world for everyone (single player's
                       built-in server's owner can: D51) */
      process_pause_packet(pckt->actn_par1, 0);
      return 1;
  case PckA_SetPlyrState:
      set_user_work_state(user, pckt->actn_par1, pckt->actn_par2);
      return 0;
  case PckA_SwitchView:
      set_user_dungeon_view(user, pckt->actn_par1 != 0, pckt->actn_par2 != 0);
      return 0;
  case PckA_SetTimestamp:
      if (user != SERVER_ID) {
          WARNLOG("Ignoring timestamp from user %d; only the host may set it", (int)user);
          return 0;
      }
      game.timestamp = (int64_t)(((uint64_t)((uint32_t)pckt->actn_par2 & 0x1FFFFF) << 32) | (uint32_t)pckt->actn_par1);
      const int32_t tz_minutes = (int32_t)((uint32_t)pckt->actn_par2 >> 21);
      game.timestamp_tz = ((tz_minutes >= 1024) ? tz_minutes - 2048 : tz_minutes) * 60;
      game.timestamp_turn = ((GameTurn)(uint16_t)pckt->actn_par4 << 16) | (uint16_t)pckt->actn_par3;
      return 0;
  case PckA_WorldSetTendency:
  case PckA_ToggleTendency:
      /* mp: server */
      if (netstate_is_client())
          return 0;
      if (pckt->action == PckA_WorldSetTendency)
      {
          if (!world_mode_active() || (pckt->actn_par1 != CrTend_Imprison && pckt->actn_par1 != CrTend_Flee) ||
              (pckt->actn_par2 != 0 && pckt->actn_par2 != 1))
              return 0;
          if (!set_creature_tendencies(player, pckt->actn_par1, pckt->actn_par2))
              return 0;
      }
      else if (!toggle_creature_tendencies(player, pckt->actn_par1))
          return 0;
      dungeon = get_players_dungeon(player);
      if (world_mode_active() && !dungeon_invalid(dungeon))
          dungeon->creature_tendencies |= CrTend_Chosen; /* (seat_network_user leaves it as its player set it) */
      if (!user_state_invalid(ustate) && !dungeon_invalid(dungeon))
          ustate->prefs[UPref_StartingTendencies] = dungeon->creature_tendencies & (CrTend_Imprison | CrTend_Flee);
      if (is_my_player(player)) {
          game.creatures_tend_imprison = ((dungeon->creature_tendencies & CrTend_Imprison) != 0);
          game.creatures_tend_flee = ((dungeon->creature_tendencies & CrTend_Flee) != 0);
      }
      return 0;
  case PckA_CheatUnusedPlaceholder065:
      //TODO: remake from beta
      return 0;
  case PckA_CheatUnusedPlaceholder068:
      //TODO: remake from beta
      return 0;
  case PckA_CheatUnusedPlaceholder069:
      //TODO: remake from beta
      return 0;
  case PckA_SetViewType:
      set_user_view_type(user, pckt->actn_par1);
      return 0;
  case PckA_ZoomFromMap:
      set_user_view_type(user, PVT_DungeonTop);
      return 0;
  case PckA_BuiltinSpeed:
      /* single player's built-in server (Option B): its owner's fast-forward is the world's speed, as single player's
         is the game's; anyone else's is not taken */
      if (world_rule_keeper_runs_world() && (user == builtin_server_owner_user()) && (pckt->actn_par1 >= 0) &&
          (pckt->actn_par1 <= GAME_FAST_FORWARD_MAX)) {
          local_state.fast_forward = (int)pckt->actn_par1;
          SYNCLOG("Built-in server: the owner's speed x%d", local_state.fast_forward);
      }
      return 1;
  case PckA_UpdatePause:
      if (netstate_thin_mode() && !is_local_user(user) && !(world_rule_keeper_runs_world() && (user == builtin_server_owner_user())))
          return 1;
      process_pause_packet(pckt->actn_par1, pckt->actn_par2);
      return 1;
  case PckA_ZoomToEvent:
      if (ustate->work_state == PSt_CreatrInfo)
        turn_off_query(user);
      event_move_user_towards_event(user, pckt->actn_par1);
      return 0;
  case PckA_ZoomToRoom:
  {
      if (ustate->instance_num == PI_ZoomToPos) {
          return 0;
      }
      if (ustate->work_state == PSt_CreatrInfo)
          turn_off_query(user);
      struct Room* room = room_get(pckt->actn_par1);
      ustate->zoom_to_pos_x = subtile_coord_center(room->central_stl_x);
      ustate->zoom_to_pos_y = subtile_coord_center(room->central_stl_y);
      set_user_instance(user, PI_ZoomToPos, 0);
      if (ustate->work_state == PSt_BuildRoom) {
          set_user_work_state(user, PSt_BuildRoom, room->kind);
      }
      return 0;
  }
  case PckA_ZoomToTrap:
      if (ustate->instance_num == PI_ZoomToPos) {
          return 0;
      }
      if (ustate->work_state == PSt_CreatrInfo)
        turn_off_query(user);
      thing = thing_get(pckt->actn_par1);
      ustate->zoom_to_pos_x = thing->mappos.x.val;
      ustate->zoom_to_pos_y = thing->mappos.y.val;
      set_user_instance(user, PI_ZoomToPos, 0);
      if ((ustate->work_state == PSt_PlaceTrap) || (ustate->work_state == PSt_PlaceDoor)) {
          set_user_work_state(user, PSt_PlaceTrap, thing->model);
      }
      return 0;
  case PckA_ZoomToDoor:
      if (ustate->instance_num == PI_ZoomToPos) {
          return 0;
      }
      if (ustate->work_state == PSt_CreatrInfo)
        turn_off_query(user);
      thing = thing_get(pckt->actn_par1);
      ustate->zoom_to_pos_x = thing->mappos.x.val;
      ustate->zoom_to_pos_y = thing->mappos.y.val;
      set_user_instance(user, PI_ZoomToPos, 0);
      if ((ustate->work_state == PSt_PlaceTrap) || (ustate->work_state == PSt_PlaceDoor)) {
          set_user_work_state(user, PSt_PlaceDoor, thing->model);
      }
      return 0;
  case PckA_ZoomToPosition:
      if (ustate->instance_num == PI_ZoomToPos) {
          return 0;
      }
      if (ustate->work_state == PSt_CreatrInfo)
        turn_off_query(user);
      ustate->zoom_to_pos_x = pckt->actn_par1;
      ustate->zoom_to_pos_y = pckt->actn_par2;
      set_user_instance(user, PI_ZoomToPos, 0);
      return 0;
  case PckA_ToggleComputerProcessing:
      game.view_mode_flags ^= GNFldD_ComputerPlayerProcessing;
      return 0;
  case PckA_PwrCTADis:
      turn_off_power_call_to_arms(plyr_idx);
      return 0;
  case PckA_UsePwrHandPick:
      thing = thing_get(pckt->actn_par1);
      if ((pckt->control_flags & PCtr_Gui) != 0 && world_boss_loot_owner(thing) == PLAYER_NONE) {
          magic_use_available_power_on_thing(plyr_idx, PwrK_HAND, 0, thing->mappos.x.stl.num, thing->mappos.y.stl.num, thing, PwMod_Default);
      } else {
          use_power_hand(plyr_idx, thing->mappos.x.stl.num, thing->mappos.y.stl.num, pckt->actn_par1);
      }
      return 0;
  case PckA_UsePwrHandDrop:
      dump_first_held_thing_on_map(plyr_idx, pckt->actn_par1, pckt->actn_par2, 1);
      return 0;
  case PckA_EventBoxTurnOff:
      if ((pckt->actn_par1 >= 0) && (pckt->actn_par1 < EVENTS_COUNT) && (game.event[pckt->actn_par1].kind != EvKind_Objective)) {
          event_delete_event(plyr_idx, pckt->actn_par1);
      }
      return 0;
  case PckA_EventBoxActivate:
  case PckA_EventBoxClose:
      return false;
  case PckA_GenericLevelPower:
      magic_use_available_power_on_level(plyr_idx, pckt->actn_par2, 0, PwMod_Default);
      return 0;
  case PckA_UsePwrObey:
      magic_use_available_power_on_level(plyr_idx, PwrK_OBEY, 0, PwMod_Default);
      return 0;
  case PckA_UsePwrArmageddon:
      magic_use_available_power_on_level(plyr_idx, PwrK_ARMAGEDDON, 0, PwMod_Default);
      return 0;
  case PckA_TurnOffQuery:
      turn_off_query(user);
      return 0;
  case PckA_ZoomToBattle:
      if (ustate->work_state == PSt_CreatrInfo)
        turn_off_query(user);
      battle_move_user_towards_battle(user, pckt->actn_par1);
      return 0;
  case PckA_ZoomToSpell:
      if (ustate->work_state == PSt_CreatrInfo)
        turn_off_query(user);
      {
          struct Coord3d locpos;
          if (find_power_cast_place(plyr_idx, pckt->actn_par1, &locpos))
          {
              ustate->zoom_to_pos_x = locpos.x.val;
              ustate->zoom_to_pos_y = locpos.y.val;
              set_user_instance(user, PI_ZoomToPos, 0);
          }
      }
      if (!power_is_instinctive(pckt->actn_par1))
      {
          const struct PowerConfigStats *powerst;
          powerst = get_power_model_stats(pckt->actn_par1);
          i = get_power_index_for_work_state(ustate->work_state);
          if (i > 0)
            set_user_work_state(user, powerst->work_state, pckt->actn_par1);
      }
      return 0;
  case PckA_PlyrFastMsg:
      //show_onscreen_msg(game.num_fps, "Message from player %d", plyr_idx);
      output_message(SMsg_EnemyHarassments+pckt->actn_par1, 0);
      /* taunts (2026-12-07): every keeper hears it on its own machine, as every machine of a stock network game does
         (a thin-client server's keepers run no packets); one a player every 2 seconds at most */
      if ((pckt->actn_par1 >= 0) && (pckt->actn_par1 < 8) && (plyr_idx >= 0) && (plyr_idx < PLAYERS_MAX))
      {
          static GameTurn fast_msg_turn[PLAYERS_MAX];
          if ((game.play_gameturn < fast_msg_turn[plyr_idx]) || (game.play_gameturn >= fast_msg_turn[plyr_idx] + 40))
          {
              fast_msg_turn[plyr_idx] = game.play_gameturn;
              for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
              {
                  if (netstate_player_gets_events(p))
                      netstate_event_player_message(p, SMsg_EnemyHarassments + pckt->actn_par1, 0);
              }
          }
      }
      return 0;
  case PckA_SetComputerKind:
      if (dm_match_active() && !computer_assistant_allowed()) return 0;
      if (pckt->actn_par1 < 1 || pckt->actn_par1 > COMPUTER_ASSIST_TYPES_COUNT)
          return 0;
      set_autopilot_type(plyr_idx, pckt->actn_par1);
      if (!user_state_invalid(ustate))
          ustate->prefs[UPref_StartingComputerAssistantKind] = pckt->actn_par1;
      return 0;
  case PckA_GoSpectator:
      level_lost_go_first_person(user);
      return 0;
  case PckA_DumpHeldThingToOldPos:
      dungeon = get_players_num_dungeon(plyr_idx);
      if (!power_hand_is_empty(player))
      {
          thing = get_first_thing_in_power_hand(player);
          dump_first_held_thing_on_map(plyr_idx, thing->mappos.x.stl.num, thing->mappos.y.stl.num, 1);
      }
      return false;
  case PckA_PwrSOEDis:
      turn_off_power_sight_of_evil(plyr_idx);
      return false;
  case PckA_UsePwrOnThing:
      i = get_power_overcharge_level(user);
      directly_cast_spell_on_thing(plyr_idx, pckt->actn_par1, pckt->actn_par2, i);
      return 0;
  case PckA_PlyrToggleAlly:
      /* (endless: friends of the Social list stay allied until one removes the other there: world_social.c) */
      if (!is_player_ally_locked(plyr_idx, pckt->actn_par1) && !world_social_friends(plyr_idx, (PlayerNumber)pckt->actn_par1))
      {
         toggle_ally_with_player(plyr_idx, pckt->actn_par1);
         if (game.conf.rules[plyr_idx].gameplay.allies_share_vision)
         {
            panel_map_update(0, 0, game.map_subtiles_x+1, game.map_subtiles_y+1);
         }
        update_navigation_around_all_doors();
      }
      return false;
  case PckA_SaveViewType:
      set_user_view_type(user, pckt->actn_par1);
      return false;
  case PckA_LoadViewType:
      set_user_view_type(user, pckt->actn_par1);
      return false;
    case PckA_RoomspaceHighlightToggle:
    {
        get_user_state(user)->prefs[UPref_StartingHighlightMode] = pckt->actn_par1;
        if ((user == get_local_user()) && !replay.load_enable)
        {
            settings.highlight_mode = pckt->actn_par1;
            if (default_tag_mode == 3)
            {
                save_settings();
            }
        }
    }
    // fall through
    case PckA_ApplyRoomspaceDigTag:
    case PckA_SetRoomspaceHighlight:
    case PckA_SetRoomspaceAuto:
    case PckA_SetRoomspaceMan:
    case PckA_SetRoomspaceDragPaint:
    case PckA_SetRoomspaceDrag:
    case PckA_SetRoomspaceDefault:
    case PckA_SetRoomspaceWholeRoom:
    case PckA_SetRoomspaceSubtile:
        apply_roomspace_packet_action(user, pckt);
        return false;
    case PckA_PlyrQueryCreature:
    {
        query_creature(user, pckt->actn_par1, (pckt->actn_par2 & 0x01) != 0, (pckt->actn_par2 & 0x02) != 0);
        return false;
    }
    default:
      return process_user_global_cheats_packet_action(user, pckt);
  }
}

void process_user_map_packet_control(NetUserId user)
{
    SYNCDBG(6,"Starting");
    process_map_packet_clicks(user);
    update_mouse_light(user);
    SYNCDBG(8,"Finished");
}

void process_map_packet_clicks(NetUserId user)
{
    SYNCDBG(7,"Starting");
    packet_left_button_double_clicked[user] = 0;
    struct Packet* pckt = get_packet(user);
    if ((pckt->control_flags & PCtr_Gui) == 0)
    {
        update_double_click_detection(user);
    }
    SYNCDBG(8,"Finished");
}

/**
 * Process packet with input commands for given player.
 * @param user User to process packet for.
 */
void process_user_packet(NetUserId user)
{
    struct Packet* pckt = get_packet(user);
    if (is_packet_empty(pckt))
    {
        MULTIPLAYER_LOG("process_user_packet: Skipping empty packet for user %d", user);
        return;
    }
    const NetUserId previous = set_acting_user(user);
    SYNCDBG(6, "Processing user %d packet of type %d.", user, (int)pckt->action);
    if (flag_is_set(game.operation_flags, GOF_Paused))
        replay_record_paused_action(user, pckt);
    struct UserState* ustate = get_user_state(user);
    apply_creature_input_packet_values(ustate, pckt);

    if (hh_shared(ustate->player_id))
        hh_track_hand(user, pckt);
  if (!process_user_global_packet_action(user) && !network_user_is_spectator(user)) {
      // Different changes to the game are possible for different views.
      // For each there can be a control change (which is view change or mouse event not translated to action),
      // and action perform (which does specific action set in packet).
      switch (ustate->view_type)
      {
          case PVT_DungeonTop:
            process_user_dungeon_control_packet_control(user);
            process_user_dungeon_control_packet_action(user);
            break;
          case PVT_CreatureContrl:
            process_user_creature_control_packet_control(user);
            process_user_creature_control_packet_action(user);
            break;
          case PVT_CreaturePasngr:
            //process_user_creature_passenger_packet_control(user); -- there are no control changes in passenger mode
            process_user_creature_passenger_packet_action(user);
            break;
          case PVT_MapScreen:
            process_user_map_packet_control(user);
            //process_user_map_packet_action(user); -- there are no actions to perform from map screen
            break;
          default:
            break;
      }
  }
  set_acting_user(previous);
  SYNCDBG(8,"Finished");
}

void process_user_creature_passenger_packet_action(NetUserId user)
{
    struct Packet* pckt = get_packet(user);
    SYNCDBG(6,"Processing user %d action %d",(int)user,(int)pckt->action);
    if (pckt->action == PckA_PasngrCtrlExit)
    {
        struct UserState* ustate = get_user_state(user);
        ustate->influenced_thing_idx = pckt->actn_par1;
        ustate->influenced_thing_creation = pckt->actn_par2;
        set_user_instance(user, PI_PsngrCtLeave, 0);
    }
    SYNCDBG(8,"Finished");
}

TbBool process_user_dungeon_control_packet_action(NetUserId user)
{
    const PlayerNumber plyr_idx = get_net_user_player_number(user);
    struct PlayerInfo* player = get_player(plyr_idx);
    struct Packet* pckt = get_packet(user);
    SYNCDBG(6,"Processing player %d action %d",(int)plyr_idx,(int)pckt->action);
    switch (pckt->action)
    {
    case PckA_HoldAudience:
        magic_use_available_power_on_level(plyr_idx, PwrK_HOLDAUDNC, 0, PwMod_Default);
        break;
    case PckA_UseSpecialBox:
        activate_dungeon_special(thing_get(pckt->actn_par1), player);
        break;
    case PckA_ResurrectCrtr:
        resurrect_creature(thing_get(pckt->actn_par1), (pckt->actn_par2) & 0x0F, (pckt->actn_par2 >> 4) & 0xFF,
            (pckt->actn_par2 >> 12) & 0x0F);
        break;
    case PckA_TransferCreatr:
        transfer_creature(thing_get(pckt->actn_par1), thing_get(pckt->actn_par2), plyr_idx);
        break;
    case PckA_ToggleComputer:
        if (computer_assistant_allowed()) {
            /* endless (2026-12-01): a seat made while the world ran has no computer keeper behind it ("Computer player N
               has invalid dungeon" every turn): one of the kind its player chose is set up first */
            struct Dungeon *tdungeon = get_players_num_dungeon(plyr_idx);
            struct Computer2 *tcomp = get_computer_player(plyr_idx);
            /* (2026-12-09, audit 05-1) nor is an assistant behind it when it is another kind's computer: single player's
               caretaker (world_caretaker.c) set up a skirmish computer while the world waited for its owner, and the
               button switched that one back on (an empty computer: no assist mode, nothing done) */
            TbBool assist_model = false;
            if (!computer_player_invalid(tcomp))
                for (int m = 0; m < COMPUTER_ASSIST_TYPES_COUNT; m++)
                    if (comp_player_conf.computer_assist_types[m] == tcomp->model)
                        assist_model = true;
            if (world_mode_active() && !dungeon_invalid(tdungeon) && ((tdungeon->computer_enabled & 0x01) == 0) &&
                (computer_player_invalid(tcomp) || dungeon_invalid(tcomp->dungeon) || !assist_model))
                set_autopilot_type(plyr_idx, user_state_invalid(get_user_state(user)) ? DEFAULT_COMPUTER_ASSIST :
                    get_user_state(user)->prefs[UPref_StartingComputerAssistantKind]);
            toggle_computer_player(plyr_idx);
        }
        break;
    default:
        return process_user_dungeon_control_cheats_packet_action(user, pckt);
    }
    return true;
}

static int32_t first_person_max_turn(const struct Thing *thing)
{
    const struct CreatureModelConfig* crconf = creature_stats_get_from_thing(thing);
    return max((int32_t)crconf->max_turning_speed, 1);
}

static int32_t clamp_first_person_pitch(int32_t pitch)
{
    pitch &= ANGLE_MASK;
    const int32_t lower_limit = ANGLE_MASK - 227;
    const int32_t upper_limit = 227;
    if (pitch > upper_limit && pitch < lower_limit) {
        if (abs(pitch - upper_limit) < abs(pitch - lower_limit)) {
            pitch = upper_limit;
        } else {
            pitch = lower_limit;
        }
    }
    return pitch;
}

void process_first_person_look(struct Thing *thing, int32_t turn_x, int32_t turn_y, int32_t current_horizontal, int32_t current_vertical, int32_t *out_horizontal, int32_t *out_vertical, int32_t *out_roll)
{
    const int32_t max_turn = first_person_max_turn(thing);
    turn_x = clamp(turn_x, -max_turn, max_turn);
    turn_y = clamp(turn_y, -max_turn, max_turn);
    *out_vertical = clamp_first_person_pitch(current_vertical + turn_y);
    *out_horizontal = (current_horizontal + turn_x) & ANGLE_MASK;
    *out_roll = 170 * turn_x / max_turn;
}

// creature looks in the direction that the packet indicates
// (sanitized to clamp turn rate to creature's max turn rate)
static void apply_first_person_look(struct Thing *thing, struct CreatureControl *cctrl, const struct Packet *pckt)
{
    const int32_t max_turn = first_person_max_turn(thing);
    const int32_t turn_x = clamp(get_angle_signed_difference(thing->move_angle_xy, pckt->pos_x & ANGLE_MASK), -max_turn, max_turn);
    const int32_t turn_y = clamp(get_angle_signed_difference(thing->move_angle_z, clamp_first_person_pitch(pckt->pos_y)), -max_turn, max_turn);
    thing->move_angle_xy = (thing->move_angle_xy + turn_x) & ANGLE_MASK;
    thing->move_angle_z = clamp_first_person_pitch(thing->move_angle_z + turn_y);
    cctrl->roll = 170 * turn_x / max_turn;
}

TbBool can_process_creature_input(struct Thing *thing)
{
    if (thing->class_id != TCls_Creature) {
        return false;
    }
    if (creature_is_dying(thing)) {
        return false;
    }
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    if ((cctrl->stateblock_flags != 0) || (thing->active_state == CrSt_CreatureUnconscious)) {
        return false;
    }
    return true;
}

static void apply_creature_vertical_control(struct Thing *thing, struct CreatureControl *cctrl, int32_t speed_limit, int32_t angle)
{
    // We want increase here, not decrease, because we don't want it angle-dependent
    cctrl->vertical_speed = compute_controlled_speed_increase(cctrl->vertical_speed, speed_limit);
    cctrl->creature_control_flags |= CCFlg_MoveZ;
    if (cctrl->vertical_speed == 0) {
        return;
    }
    MapCoord floor_height;
    MapCoord ceiling_height;
    get_floor_and_ceiling_height_under_thing_at(thing, &thing->mappos, &floor_height, &ceiling_height);
    if ((thing->mappos.z.val >= floor_height) && (thing->mappos.z.val <= ceiling_height)) {
        cctrl->moveaccel.z.val = distance_with_angle_to_coord_z(cctrl->vertical_speed, angle);
    } else {
        cctrl->moveaccel.z.val = 0;
    }
}

void apply_creature_movement_controls(struct Thing *thing, struct CreatureControl *cctrl, const struct Packet *pckt)
{
    if (!can_process_creature_input(thing)) {
        return;
    }
    int32_t speed_limit = get_creature_speed(thing);
    /* Endless (the user, 2026-11-28: "During Possession mode, hold SHIFT for the creature to run at slapped speed"):
       with the speed key held it runs as fast as a slap makes it (twice its speed, as calculate_correct_creature_maxspeed
       has it), not more when a slap or a timebomb already does; from the packet, so every machine and the possession
       prediction agree */
    if (((pckt->control_flags & PCtr_Run) != 0) && !creature_affected_by_slap(thing)
        && !creature_under_spell_effect(thing, CSAfF_Timebomb))
    {
        speed_limit *= 2;
        if (speed_limit > MAX_VELOCITY)
            speed_limit = MAX_VELOCITY;
    }
    if ((pckt->control_flags & PCtr_MoveUp) != 0) {
        cctrl->move_speed = compute_controlled_speed_increase(cctrl->move_speed, speed_limit);
        cctrl->creature_control_flags |= CCFlg_MoveY;
    }
    if ((pckt->control_flags & PCtr_MoveDown) != 0) {
        cctrl->move_speed = compute_controlled_speed_decrease(cctrl->move_speed, speed_limit);
        cctrl->creature_control_flags |= CCFlg_MoveY;
    }
    if ((pckt->control_flags & PCtr_MoveLeft) != 0) {
        cctrl->orthogn_speed = compute_controlled_speed_increase(cctrl->orthogn_speed, speed_limit);
        cctrl->creature_control_flags |= CCFlg_MoveX;
    }
    if ((pckt->control_flags & PCtr_MoveRight) != 0) {
        cctrl->orthogn_speed = compute_controlled_speed_decrease(cctrl->orthogn_speed, speed_limit);
        cctrl->creature_control_flags |= CCFlg_MoveX;
    }
    if (flag_is_set(thing->movement_flags, TMvF_Flying)) {
        if ((pckt->control_flags & PCtr_Ascend) != 0) {
            apply_creature_vertical_control(thing, cctrl, speed_limit, CREATURE_ASCEND_ANGLE);
        }
        if ((pckt->control_flags & PCtr_Descend) != 0) {
            apply_creature_vertical_control(thing, cctrl, speed_limit, CREATURE_DESCEND_ANGLE);
        }
    }
    // Discard inputs for frozen creature
    if ((packet_camera_context(pckt) == CamIV_FirstPerson) && !flag_is_set(game.operation_flags, GOF_Paused)) {
        apply_first_person_look(thing, cctrl, pckt);
    }
}

CrInstance get_packet_triggered_instance(const struct Thing *thing, const struct CreatureControl *cctrl, const struct Packet *pckt)
{
    if (creature_is_dying(thing) || (thing->active_state == CrSt_CreatureUnconscious)) {
        return CrInst_NULL;
    }
    if ((pckt->control_flags & PCtr_LBtnRelease) != 0) {
        return cctrl->active_instance_id;
    }
    // endless: at a World Boss fight the right button casts a ready Armour, Heal or Speed on the creature itself
    if (((pckt->control_flags & PCtr_RBtnRelease) != 0) && world_boss_support_armed(thing, cctrl->active_instance_id)) {
        return cctrl->active_instance_id;
    }
    // Button is held down - check whether the instance has auto-repeat
    const struct InstanceInfo *inst_inf = creature_instance_info_get(cctrl->active_instance_id);
    if (((pckt->control_flags & PCtr_LBtnHeld) != 0) && ((inst_inf->instance_property_flags & InstPF_RepeatTrigger) != 0)) {
        return cctrl->active_instance_id;
    }
    // Endless Keeper (the user, 2026-11-18: "allow Player to hold Left Mouse click to continuously attack instead having
    // to click spam"): a held button repeats any attack (an instance that fires a shot: melee swings and missiles), as
    // fast as its own reset allows; spells and other abilities still take a click each
    if (((pckt->control_flags & PCtr_LBtnHeld) != 0) && (get_instance_shot_model(cctrl->active_instance_id) > 0)) {
        return cctrl->active_instance_id;
    }
    // ... and an imp's dig (not a shot itself: its task picks what to do ahead), unless it carries something (each
    // press would drop it and pick it up again)
    if (((pckt->control_flags & PCtr_LBtnHeld) != 0) && (cctrl->active_instance_id == CrInst_FIRST_PERSON_DIG) &&
        (cctrl->dragtng_idx == 0)) {
        return cctrl->active_instance_id;
    }
    return CrInst_NULL;
}

CrInstance get_packet_instant_instance(const struct Packet *pckt)
{
    if ((pckt->action != PckA_CtrlCrtrSetInstnc) || (pckt->actn_par2 != 0)) {
        return CrInst_NULL;
    }
    const struct InstanceInfo *inst_inf = creature_instance_info_get(pckt->actn_par1);
    if (!inst_inf->instant) {
        return CrInst_NULL;
    }
    return pckt->actn_par1;
}

void process_user_creature_control_packet_control(NetUserId user)
{
    SYNCDBG(6,"Starting");
    struct Thing* cctng = thing_get(get_user_state(user)->controlled_thing_idx);
    struct Packet* pckt = get_packet(user);
    struct CreatureControl* ccctrl = creature_control_get_from_thing(cctng);
    if (!thing_is_creature(cctng) || creature_control_invalid(ccctrl)) {
        return;
    }
    if (user > SERVER_ID && user < MAX_NET_USERS && game.hh_members[user].carrier) {
        apply_first_person_look(cctng, ccctrl, pckt);
        return;
    }
    apply_creature_movement_controls(cctng, ccctrl, pckt);
    const CrInstance inst_id = get_packet_triggered_instance(cctng, ccctrl, pckt);
    if (possession_instance_can_start(cctng, ccctrl, inst_id, get_gameturn(), pckt, true)) {
        process_player_use_instance(cctng, inst_id, pckt);
    }
}

void process_user_creature_control_packet_action(NetUserId user)
{
  const PlayerNumber plyr_idx = get_net_user_player_number(user);
  struct CreatureControl *cctrl;
  struct Thing *thing;
  struct Packet *pckt;
  CrInstance inst_id;
  struct UserState* ustate = get_user_state(user);
  pckt = get_packet(user);
  SYNCDBG(6,"Processing player %d action %d",(int)plyr_idx,(int)pckt->action);
  if (user > SERVER_ID && user < MAX_NET_USERS && game.hh_members[user].carrier && pckt->action != PckA_DirectCtrlExit)
      return;
  switch (pckt->action)
  {
  case PckA_DirectCtrlExit:
      ustate->influenced_thing_idx = pckt->actn_par1;
      ustate->influenced_thing_creation = pckt->actn_par2;
      thing = thing_get(get_user_state(user)->controlled_thing_idx);
      cctrl = creature_control_get_from_thing(thing);
      struct Thing* dragtng = thing_get(cctrl->dragtng_idx);
      if (!thing_is_invalid(dragtng))
      {
          creature_drop_dragged_object(thing, dragtng);
      }
      set_user_instance(user, PI_DirctCtLeave, 0);
      break;
  case PckA_CtrlCrtrSetInstnc:
      thing = thing_get(get_user_state(user)->controlled_thing_idx);
      if (!thing_exists(thing))
        break;
      cctrl = creature_control_get_from_thing(thing);
      if (creature_control_invalid(cctrl))
        break;
      inst_id = get_packet_instant_instance(pckt);
      if ((inst_id != CrInst_NULL) && world_boss_support_armed(thing, inst_id))
        inst_id = CrInst_NULL; // endless: at a World Boss fight Armour, Heal and Speed are made ready, not cast at once
      if (inst_id == CrInst_NULL) {
        cctrl->active_instance_id = pckt->actn_par1;
      } else if (possession_instance_can_start(thing, cctrl, inst_id, get_gameturn(), pckt, false)) {
        process_player_use_instance(thing, inst_id, pckt);
        if (plyr_idx == my_player_number) {
            instant_instance_selected(inst_id);
        }
      }
      break;
  case PckA_CheatCtrlCrtrSetInstnc:
      if (!user_cheats_allowed(user))
        break;
      thing = thing_get(get_user_state(user)->controlled_thing_idx);
      if (!thing_exists(thing))
        break;
      cctrl = creature_control_get_from_thing(thing);
      if (creature_control_invalid(cctrl))
        break;
      inst_id = pckt->actn_par1;
      // Cheat mode no need check any, just do/select it.
      cctrl->active_instance_id = inst_id;
      break;
      case PckA_DirectCtrlDragDrop:
      {
         thing = thing_get(get_user_state(user)->controlled_thing_idx);
         direct_control_pick_up_or_drop(user, thing);
         break;
      }
    default:
        apply_first_person_packet_action(ustate, pckt);
        break;
  }
}

static void load_old_packets(void)
{
    GameTurn historical_turn = get_gameturn() - game.input_lag_turns;
    MULTIPLAYER_LOG("load_input_lag_packets: current_turn=%lu historical_turn=%lu", (unsigned long)get_gameturn(), (unsigned long)historical_turn);

    for (int i = 0; i < PACKETS_COUNT; i++) {
        if (netstate_is_server() && (i != SERVER_ID)) {
            /* thin-client play: the client's next input, whenever it came */
            if (user_present(i))
                netstate_server_take_input(i, &game.packets[i]);
            else
                memset(&game.packets[i], 0, sizeof(struct Packet));
            continue;
        }
        const char* player_name = (i == 0) ? "Host" : "Client";
        const struct Packet *packet = get_history_packet(i, historical_turn);
        if (packet != NULL) {
            game.packets[i] = *packet;
            if (i <= 1) {
                if (is_packet_empty(&game.packets[i])) {
                    MULTIPLAYER_LOG("load_input_lag_packets: loaded packet[%s] is EMPTY", player_name);
                } else {
                    MULTIPLAYER_LOG("load_input_lag_packets: loaded packet[%s] turn=%lu checksum=%08lx", player_name, (unsigned long)game.packets[i].turn, (unsigned long)game.packets[i].checksum);
                }
            }
            continue;
        }
        memset(&game.packets[i], 0, sizeof(struct Packet));
        if (i <= 1) {
            MULTIPLAYER_LOG("load_input_lag_packets: cleared packet[%s] (no stored packet)", player_name);
        }
    }
    if (!netstate_is_server())
        input_lag_observe_host_packet(&game.packets[SERVER_ID]);
}

/** Thin-client play: fills the local packet as exchange_packets does before sending it (camera, possession,
 *  cursor, dig tags, timestamps). */
void prepare_local_packet_for_send(void)
{
    update_dig_tag_input();
    if (!replay.load_enable) {
        set_pending_timestamp_packet_action(get_local_packet());
        camera_packet_set_state(get_local_packet());
        set_packet_possession_target(get_local_packet());
        observer_set_packet_cursor(get_local_packet());
    }
}

void set_local_packet_turn(void) {
    struct Packet* pckt = get_local_packet();
    pckt->turn = get_gameturn();
    MULTIPLAYER_LOG("set_local_packet_turn: turn=%lu checksum=%08lx", (unsigned long)get_gameturn(), (unsigned long)pckt->checksum);
}


/**
 * Exchange packets if MP game
 */
static TbBool spectator_waiting;

/** Once: exchange_packets' wait was a network spectator's, waiting for the next turn. */
TbBool packets_take_spectator_wait(void)
{
    const TbBool waiting = spectator_waiting;
    spectator_waiting = false;
    return waiting;
}

enum PacketExchangeResult exchange_packets(void)
{
    SYNCDBG(5, "Starting");
    if (network_is_active() && network_spectator_resync_pending) {
        return network_spectator_load_turn(0);
    }

    MULTIPLAYER_LOG("process_packets: === BEGIN turn=%lu ===", (unsigned long)get_gameturn());
    const NetUserId local_user = get_local_user();
    TbBool spectator = network_user_is_spectator(local_user);
    struct Packet *my_packet = get_local_packet();
    if (observer_is_active()) {
        process_observer_global_packet_action();
        if (quit_game || exit_keeper) {
            clear_packets();
            return PExR_Advance;
        }
    }
    if (netstate_is_server())
        game.input_lag_turns = 0; /* thin-client play: inputs are taken as they come */
    if (!replay.load_enable) {
        if (!spectator && !netstate_is_server()) {
            input_lag_update(my_packet);
        }
        set_local_packet_turn();
        update_turn_checksums();
    }
    update_dig_tag_input();
    if (!replay.load_enable && !spectator) {
        set_pending_timestamp_packet_action(get_local_packet());
        camera_packet_set_state(get_local_packet());
        set_packet_possession_target(get_local_packet());
        observer_set_packet_cursor(get_local_packet());
    }
    if (!spectator) {
        store_packet_history(local_user, my_packet);
    }
    host_spoof_dropped_user_packets();
    TbBigChecksum packet_checksum = my_packet->checksum;
    if (network_is_active()) {
        if (!replay.load_enable) {
            const char *player_name = "Client";
            if (local_user == SERVER_ID) {
                player_name = "Host";
            }
            MULTIPLAYER_LOG("process_packets: SENDING packet[%s] turn=%lu checksum=%08lx", player_name, (unsigned long)my_packet->turn, (unsigned long)my_packet->checksum);
            if (LbNetwork_ExchangeGameplay(my_packet, game.packets, sizeof(struct Packet)) != Lb_OK) {
                ERRORLOG("LbNetwork_ExchangeGameplay failed");
            }
        }
        process_disconnected_network_players();
        if (quit_game || exit_keeper) {
            clear_packets();
            return PExR_Advance;
        }
        network_spectator_finish_conversion();
        if (network_user_is_spectator(netstate.my_id)) {
            enum PacketExchangeResult result = network_spectator_load_turn(packet_checksum);
            if (network_spectator_desynced && !network_spectator_resync_requested) {
                network_spectator_request_resync();
            }
            if (result == PExR_Wait) {
                local_state.process_turn_time = 0;
                observer_store_packets(NULL);
                spectator_waiting = true; /* (its view still moves: game_loop.c; the layer split, stage 3) */
                clear_packets();
            }
            return result;
        }
    }
    if (!netstate_is_server() && input_lag_skips_processing()) {
        clear_packets();
    } else {
        if (network_is_active()) {
            MULTIPLAYER_LOG("process_packets: Loading packets from packet history");
            load_old_packets();
        }
        if (netstate.resync_pending) {
            MULTIPLAYER_LOG("process_packets: Skipping checksums, resync data is pending");
        } else if (network_is_active() && !netstate_thin_mode() && checksums_different()) {
            set_flag(local_system_flags, GSF_NetGameNoSync);
            clear_flag(local_system_flags, GSF_NetSeedNoSync);
        } else {
            clear_flag(local_system_flags, GSF_NetGameNoSync);
            clear_flag(local_system_flags, GSF_NetSeedNoSync);
        }
    }

    if (network_is_active()) {
        network_spectator_prepare_turn(packet_checksum);
    }
    return PExR_Advance;
}

/**
 * Process all packets influencing local game state.
 */
void clear_users_button_state(void)
{
    for (NetUserId user = 0; user < MAX_NET_USERS; user++)
    {
        struct UserState *ustate = get_user_state(user);
        if (user_state_invalid(ustate))
            continue;
        ustate->cursor_button_down = 0;
    }
}

void process_packets(void)
{
    observer_store_packets(game.packets);
    if (!replay.load_enable && flag_is_set(game.operation_flags, GOF_Paused))
        clear_users_button_state();
    process_queued_chat_messages();
    if (replay.load_enable)
        verify_replay_checksum();
    // Write packets into file, if requested
    if ((replay.save_enable) && (replay.fopened) && !flag_is_set(game.operation_flags, GOF_Paused)) {
        save_packets();
    } else {
        replay_forget_saved_turn();
    }
    //Debug code, to find packet errors
    #if DEBUG_NETWORK_PACKETS
    write_debug_packets();
    #endif
    // Process the packets
    for (NetUserId user = 0; (user < PACKETS_COUNT) && !replay_playback_is_paused(); user++)
    {
        const PlayerNumber plyr_idx = get_net_user_player_number(user);
        if (plyr_idx < 0) {
            continue;
        }
        struct PlayerInfo* packet_player = get_player(plyr_idx);
        if (player_exists(packet_player) && ((packet_player->allocflags & PlaF_CompCtrl) == 0)) {
            WORLD_PROF(WPS_PkUsers, process_user_packet(user));
        }
    }
    update_dig_prediction_cursor_preview();
    // Clear all packets
    clear_packets();
    if (network_is_active()) {
        network_spectator_convert_requested_users();
        network_spectator_seat_users();
        network_spectator_send_snapshots();
    }
    if (quit_game || exit_keeper) {
        return;
    }
    if (network_is_active() && !netstate_thin_mode() && !network_user_is_spectator(netstate.my_id) && (netstate.resync_pending || (local_system_flags & (GSF_NetGameNoSync | GSF_NetSeedNoSync)) != 0)) {
        if (netstate.resync_pending || (network_is_host() && resync_game_allowed())) {
            SYNCDBG(0,"Resyncing");
            resync_game();
        }
    }
    if (replay.load_enable)
        replay_apply_pending_resync();
    get_current_stutter_milliseconds();
    MULTIPLAYER_LOG("process_packets: === END turn=%lu ===", (unsigned long)get_gameturn());
    SYNCDBG(7,"Finished");
}




/******************************************************************************/
