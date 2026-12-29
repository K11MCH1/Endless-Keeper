/******************************************************************************/
// Free implementation of the Dungeon Keeper strategy game.
/******************************************************************************/
/** @file local_camera.h
 *     Header file for local_camera.c.
 * @par Purpose:
 *     Client-side camera rendering for multiplayer with reduced input lag.
 * @par Comment:
 *     Just a header file - #defines, typedefs, function prototypes etc.
 * @author   KeeperFX Team
 * @date     04 Dec 2025
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#ifndef DK_LOCAL_CAMERA_H
#define DK_LOCAL_CAMERA_H

#include "globals.h"
#include "bflib_basics.h"
#include "engine_camera.h"
#include "net_main.h"

#ifdef __cplusplus
extern "C" {
#endif

/******************************************************************************/
struct Thing;
struct Packet;
struct PlayerInfo;

/******************************************************************************/
void init_local_cameras(struct PlayerInfo *player);
TbBool update_local_camera_time(void);
void update_local_cameras(void);
void local_camera_frame(const struct Packet *packet, int64_t now);
TbBool local_camera_free_running(void);
void update_local_first_person_view(void);
void interpolate_local_cameras(void);
/** This frame's place of the dungeon views, after interpolate_local_cameras (the main menu's scenery glide, which knows
 *  where its camera is between two turns: world_attract_frame_camera). */
void local_camera_place_frame(MapCoord x, MapCoord y);
void sync_local_camera(NetUserId user);
/** KFX_POSSESS_MOVETEST: its 5 s windows start again from the next frame. */
void possession_move_test_restart(void);
void sync_local_camera_pose(NetUserId user, const struct DungeonCamera *pose);
void update_local_dungeon_view_mode(NetUserId user);
void rotate_local_camera(int32_t angle);
void set_local_camera_destination(NetUserId user);
void set_local_camera_destination_pose(NetUserId user, const struct DungeonCamera *pose);
void step_local_possession_camera(NetUserId user, const struct Thing *thing);
void record_local_possession_start(NetUserId user);
/** Once a frame from game_update.cpp, single player and a joined client alike, with the turns played since the last
 *  call: this machine's screen part of them. A change of the user's view type (update_local_view), then the camera
 *  part of its player instances (the possession zoom in, the eye's start, the zoom out, the heart, a zoom to a place). */
void local_screen_turns(NetUserId user, int turns);
enum PossessionView { PossV_FirstPerson = 0, PossV_Behind, PossV_FarBehind, PossV_FarthestBehind, PossV_Count };
TbBool local_carried_view(void);
TbBool local_possession_third_person(void);
unsigned char local_possession_view(void);
void toggle_local_possession_view(void);
int32_t get_local_possession_start_zoom(NetUserId user);
void carry_local_dungeon_position(NetUserId user, TbBool from_front_view);
void look_local_first_person_camera(struct Thing *ctrltng, int32_t turn_x, int32_t turn_y, int32_t *yaw, int32_t *pitch);
void move_local_camera_to_position(MapCoord x, MapCoord y);
void jump_local_camera_to_position(MapCoord x, MapCoord y);
void update_local_view_prediction(const struct Packet *pckt);
TbBool local_camera_shows_user(NetUserId user);
unsigned char get_local_view_type(void);
unsigned char get_displayed_view_type(void);
struct Camera* get_local_active_camera(void);
void set_packet_power_on_thing(struct Packet *pckt, PowerKind pwkind, ThingIndex thing_idx);
void camera_packet_set_state(struct Packet *pckt);
struct Packet *get_observer_camera_packet(void);
TbBool is_observer_camera_active(void);
void enter_observer_camera(void);
void return_to_player_camera(void);
void set_observer_camera_view(unsigned char view_type);
void fade_observer_camera_view(unsigned char view_type);
void observer_camera_jump(MapSubtlCoord stl_x, MapSubtlCoord stl_y);

/******************************************************************************/
#ifdef __cplusplus
}
#endif
#endif
