/******************************************************************************/
// Free implementation of the Dungeon Keeper strategy game.
/******************************************************************************/
/** @file local_camera.c
 *     Client-side camera rendering for multiplayer with reduced input lag.
 * @par Purpose:
 *     Renders the local player's camera based on more up-to-date packets
 *     instead of input-lagged packets for smoother multiplayer experience.
 * @par Comment:
 *     None.
 * @author   KeeperFX Team
 * @date     04 Dec 2025
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "observer.h"
#include "local_camera.h"
#include "world_boss.h"
#include "engine_camera.h"
#include "engine_render.h"
#include "engine_redraw.h"
#include "net_exchange_gameplay.h"
#include "packets.h"
#include "player_data.h"
#include "config_creature.h"
#include "config_keeperfx.h"
#include "thing_creature.h"
#include "game_legacy.h"
#include "dungeon_data.h"
#include "map_data.h"
#include "bflib_math.h"
#include "bflib_planar.h"
#include "frontmenu_ingame_map.h"
#include "frontend.h"
#include "gui_parchment.h"
#include "player_instances.h"
#include "local_possession.h"
#include "creature_control.h"
#include "bflib_datetm.h"
#include "world_pages.h"
#include "map_blocks.h"
#include "world_stream.h"
#include "world_deathmatch.h"
#include "world_attract.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "net_state.h"
#include "config_players.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
static struct Packet observer_camera_packet;
static int64_t camera_update_time;
static TbBool camera_step_due = true;
static TbBool send_camera_jump;
static int64_t free_step_ns, look_step_ns;
static uint32_t pending_zoom;
/* local_screen_turns: the instance seen last, and the creature whose Possession was started here */
static unsigned char instance_watch_last = PI_Unset;
static ThingIndex instance_watch_recorded = 0;
/* local_screen_turns: the user's view type seen last (PVT_None: the next turn applies the view as it is) */
static unsigned short view_watch_last = PVT_None;
/* the camera cues game logic gave (UserState camera_jumps / camera_heads; stage 3): the counts last seen, and whose
   (another user's, as the observer's, are taken as they are) */
static NetUserId cue_watch_user = -1;
static uint16_t jump_watch_last, heads_watch_last;
/* how far the possession zoom moves the view a turn (each way): the game's 128, or more when the creature taken over
   is farther than the zoom's turns at 128 reach, so the zoom ends at the creature (2026-12-07: a creature taken over
   far from the middle of the view had the zoom end over the floor, half a screen short of it) */
static int32_t possession_zoom_reach = 128;
extern float interpolate_time;
/******************************************************************************/
static unsigned char get_local_user_view_type(NetUserId user);
static int get_local_active_camera_index(void);
static struct Camera *get_local_dungeon_camera(void);
static void set_local_camera_destination_position(NetUserId user);

TbBool local_camera_shows_user(NetUserId user)
{
    if (is_local_user(user)) {
        return true;
    }
    return observer_is_active() && !is_observer_camera_active() && user == get_displayed_user();
}

static TbBool local_camera_follows_user(NetUserId user)
{
    return local_camera_shows_user(user) && local_state.camera.ready && !is_observer_camera_active();
}

static TbBool local_camera_follows_user_dungeon(NetUserId user)
{
    return local_camera_follows_user(user) && get_local_user_view_type(user) != PVT_MapScreen;
}

static TbBool get_packet_rotation_pivot(const struct Packet *pckt, MapCoord *x, MapCoord *y)
{
    if (!flag_is_set(pckt->control_flags, PCtr_MapCoordsValid))
        return false;
    *x = pckt->pos_x;
    *y = pckt->pos_y;
    return true;
}

/* Paged camera coordinates wrap after 65535 two-unit steps. A glide moving
   half that distance in one turn can be read as going the other way. */
static TbBool camera_move_needs_full_position(void)
{
    return world_paged && local_state.camera.move_cam != NULL
        && (abs(local_state.camera.move_delta[0]) >= UINT16_MAX || abs(local_state.camera.move_delta[1]) >= UINT16_MAX);
}

void camera_packet_set_state(struct Packet *pckt)
{
    packet_set_camera_context(pckt, get_local_active_camera_index());
    local_state.camera.has_rotation_pivot = get_packet_rotation_pivot(pckt, &local_state.camera.rotation_pivot_x, &local_state.camera.rotation_pivot_y);
    if (!local_state.camera.ready || is_observer_camera_active() || (get_local_view_type() != PVT_DungeonTop) || (get_user_view_type(get_my_user()) != PVT_DungeonTop)
     || player_instance_controls_camera(get_local_user_state()->instance_num)) {
        // senseless to transmit camera coords during these times, and a camera instance is computed from the dungeon camera it started with
        packet_clear_camera_position(pckt);
        return;
    }
    const int cam_idx = get_local_active_camera() - local_state.camera.current;
    if ((cam_idx != CamIV_Isometric) && (cam_idx != CamIV_FrontView)) {
        packet_clear_camera_position(pckt);
        return;
    }
    const struct Camera *cam = &local_state.camera.destination[cam_idx];
    const TbBool front_view = (cam_idx == CamIV_FrontView);
    if (world_paged && network_is_active() && !network_is_host())
    {
        /* diagnostics (2026-11-08, cameras jumping on far dig orders): the view this machine sends jumping far */
        static MapCoord last_x, last_y;
        static TbBool last_known = false;
        const long jump = labs((long)cam->mappos.x.val - (long)last_x) + labs((long)cam->mappos.y.val - (long)last_y);
        if (last_known && (jump > 16 * STL_PER_SLB * COORD_PER_STL))
            SYNCLOG("Thin client: this machine's view moved %ld slabs since the last packet, slab (%d,%d) to (%d,%d) (action %d)",
                jump / (STL_PER_SLB * COORD_PER_STL), (int)coord_slab(last_x), (int)coord_slab(last_y),
                (int)coord_slab(cam->mappos.x.val), (int)coord_slab(cam->mappos.y.val), (int)pckt->action);
        last_x = cam->mappos.x.val;
        last_y = cam->mappos.y.val;
        last_known = true;
    }

    /* A paged camera normally sends only its low bits relative to its last
       position. A Heart jump can cross many periods. Send the full position
       without displacing a placement, cancel or other player command. */
    if (send_camera_jump && world_paged && netstate_is_client()) { /* mp: D18 */
        if (pckt->action != PckA_None) {
            packet_clear_camera_position(pckt);
            return;
        }
        set_packet_action(pckt, PckA_BookmarkLoad, cam->mappos.x.val, cam->mappos.y.val, 0, 0);
        send_camera_jump = false;
    }
    /* A distant jump (e.g. H from a misplaced save) needs both full coordinates.
       Wait for a free action slot, then let the server's PI_ZoomToPos drive the glide. */
    else if (pckt->action == PckA_None && local_state.camera.move_cam == cam && camera_move_needs_full_position())
    {
        set_packet_action(pckt, PckA_ZoomToPosition, local_state.camera.move_target[0], local_state.camera.move_target[1], 0, 0);
        local_state.camera.move_cam = NULL;
    }

    // Correct the dungeon camera's angle whenever the action slot is free. The local camera ignores this correction,
    // so it's safe to send mid-rotation.
    if ((pckt->action == PckA_None)
     && (cam->rotation_angle_x != get_local_user_state()->dungeon_camera.yaw[front_view]))
    {
        set_packet_action(pckt, PckA_SetMapRotation, cam->rotation_angle_x, 0, 0, 0);
    }
#ifdef KFX_ANDROID
    /* A touch pinch zooms only this machine's view. The user's camera (a server's copy of it too) catches up the same
       way as the angle: otherwise every view reset from it - leaving the map or a creature, a server following the
       view - put the old zoom back (2026-11-09) */
    if ((pckt->action == PckA_None) && (cam->zoom > 0)
     && (cam->zoom != get_local_user_state()->dungeon_camera.zoom[front_view]))
    {
        set_packet_action(pckt, PckA_SetMapZoom, cam->zoom, 0, 0, 0);
    }
#endif
    packet_set_camera_position(pckt, cam->mappos.x.val, cam->mappos.y.val);
}

void set_packet_power_on_thing(struct Packet *pckt, PowerKind pwkind, ThingIndex thing_idx)
{
    set_packet_action(pckt, PckA_UsePwrOnThing, pwkind, thing_idx, 0, 0);
}

void rotate_local_camera(int32_t angle)
{
    local_state.camera.rotation_pending = true;
    local_state.camera.rotation_angle = angle & ANGLE_MASK;
}

static void apply_local_camera_rotation(void)
{
    if (!local_state.camera.rotation_pending) {
        return;
    }
    local_state.camera.rotation_pending = false;
    struct Packet rotation;
    memset(&rotation, 0, sizeof(rotation));
    rotation.action = PckA_SetMapRotation;
    rotation.actn_par1 = local_state.camera.rotation_angle;
    packet_set_camera_context(&rotation, get_local_active_camera_index());
    process_camera_action(local_state.camera.destination, &rotation);
}

static void sync_camera_state(int cam_idx, struct Camera *cam)
{
    local_state.camera.current[cam_idx] = *cam;
    local_state.camera.destination[cam_idx] = *cam;
    local_state.camera.previous[cam_idx] = *cam;
}

static void apply_dungeon_camera_pose(struct Camera cams[], const struct DungeonCamera *pose)
{
    const struct DungeonCamera dcam = *pose;
    const int dungeon_cam_indices[] = {CamIV_Isometric, CamIV_FrontView};
    for (int i = 0; i < 2; i++) {
        struct Camera *cam = &cams[dungeon_cam_indices[i]];
        cam->mappos.x.val = dcam.x;
        cam->mappos.y.val = dcam.y;
        cam->velocity_x = 0;
        cam->velocity_y = 0;
    }
    for (int i = 0; i < 2; i++) {
        struct Camera *cam = &cams[dungeon_cam_indices[i]];
        cam->zoom = dcam.zoom[i];
        cam->rotation_angle_x = dcam.yaw[i];
    }
    cams[CamIV_Isometric].rotation_angle_y = dcam.pitch;
}

/** canonical dungeon camera of the current user or or attaché */
static const struct DungeonCamera *displayed_dungeon_camera(void)
{
    const struct UserState *ustate = get_user_state(get_displayed_user());
    if (user_state_invalid(ustate)) {
        ustate = get_local_user_state();
    }
    return &ustate->dungeon_camera;
}

/** local camera <- canonical dungeon camera */
static void apply_dungeon_camera(struct Camera cams[])
{
    apply_dungeon_camera_pose(cams, displayed_dungeon_camera());
}

/** local camera <- given dungeon camera */
void set_local_camera_destination_pose(NetUserId user, const struct DungeonCamera *pose)
{
    if (!local_camera_follows_user_dungeon(user)) {
        return;
    }
    apply_dungeon_camera_pose(local_state.camera.destination, pose);
}

/** local view mode from wibble bool */
void update_local_dungeon_view_mode(NetUserId user)
{
    if (!is_local_user(user))
        return;
    const unsigned char view_mode = (get_local_user_state()->prefs[UPref_Wibble] != 0) ? PVM_IsoWibbleView : PVM_IsoStraightView;
    local_state.camera.current[CamIV_Isometric].view_mode = view_mode;
    local_state.camera.previous[CamIV_Isometric].view_mode = view_mode;
    local_state.camera.destination[CamIV_Isometric].view_mode = view_mode;
}

/* Keep the first-person eye below door lintels as the creature grows. The
 * third-person pivot and simulation still use the creature's scaled height. */
static int first_person_eye_height(const struct Thing *thing)
{
    return world_mode_active() ? get_creature_base_eye_height(thing) : get_creature_eye_height(thing);
}

static void update_first_person_camera(struct Camera *cam, const struct UserState *ustate, TbBool snap)
{
    if (ustate->controlled_thing_idx <= 0) {
        return;
    }
    struct Thing *ctrltng = thing_get(ustate->controlled_thing_idx);
    if (!thing_exists(ctrltng)) {
        return;
    }
    const int eye_height = first_person_eye_height(ctrltng);
    update_first_person_position(cam, ctrltng, creature_control_get_from_thing(ctrltng), eye_height);
    cam->rotation_angle_x = ctrltng->move_angle_xy;
    cam->rotation_angle_y = ctrltng->move_angle_z;
    if (snap) {
        sync_camera_state(CamIV_FirstPerson, cam);
    }
    local_state.camera.first_person_look_pending = false;
}

void init_local_cameras(struct PlayerInfo *player)
{
    if (!is_my_player(player) || (local_state.camera.ready && is_observer_camera_active())) {
        return;
    }
    local_state.camera.first_person_look_pending = false;
    free_step_ns = look_step_ns = 0;
    pending_zoom = 0;
    camera_update_time = get_time_tick_ns();
    camera_step_due = true;
    send_camera_jump = false;
    /* a new level or a loaded game: an instance under way is started here (local_screen_turns) */
    instance_watch_last = PI_Unset;
    instance_watch_recorded = 0;
    view_watch_last = PVT_None;
    {
        /* the cues so far are this view's starting point (it is put where the camera is below) */
        const struct UserState *mine = get_user_state(get_my_user());
        cue_watch_user = get_my_user();
        jump_watch_last = user_state_invalid(mine) ? 0 : mine->camera_jumps;
        heads_watch_last = user_state_invalid(mine) ? 0 : mine->camera_heads;
    }
    struct Camera cams[CamIV_EndList];
    memset(cams, 0, sizeof(cams));

    struct Camera *cam = &cams[CamIV_FirstPerson];
    cam->mappos.z.val = 256;
    cam->horizontal_fov = first_person_horizontal_fov;
    cam->rotation_angle_x = ANGLE_EAST;

    cam = &cams[CamIV_Isometric];
    cam->horizontal_fov = 94;
    cam->rotation_angle_x = DEGREES_45;
    cam->view_mode = (get_local_user_state()->prefs[UPref_Wibble] != 0) ? PVM_IsoWibbleView : PVM_IsoStraightView;

    cam = &cams[CamIV_Parchment];
    cam->mappos.z.val = 32;
    cam->horizontal_fov = 94;

    cam = &cams[CamIV_FrontView];
    cam->mappos.z.val = 32;
    cam->horizontal_fov = 94;
    cam->view_mode = PVM_FrontView;

    apply_dungeon_camera(cams);
    if (player == &local_observer_player && get_user_active_camera_index(OBSERVER_USER) == CamIV_FirstPerson) {
        update_first_person_camera(&cams[CamIV_FirstPerson], get_user_state(get_displayed_user()), false);
    }
    for (int i = 0; i < CamIV_EndList; i++) {
        sync_camera_state(i, &cams[i]);
    }
    local_state.camera.move_cam = NULL;
    local_state.camera.ready = true;
}

/* one turn of a camera move to a place (move_local_camera_to_position) */
static void step_local_camera_move(void)
{
    if (camera_move_needs_full_position() && get_local_user_state()->instance_num != PI_ZoomToPos)
        return;
    local_state.camera.move_cam->velocity_x = 0;
    local_state.camera.move_cam->velocity_y = 0;
    if (view_move_camera_to_position(&local_state.camera.move_cam->mappos.x.val, &local_state.camera.move_cam->mappos.y.val,
            local_state.camera.move_target[0], local_state.camera.move_target[1], local_state.camera.move_delta[0], local_state.camera.move_delta[1])) {
        local_state.camera.move_cam = NULL;
    }
}

void jump_local_camera_to_position(MapCoord x, MapCoord y)
{
    if (observer_is_active()) {
        move_local_camera_to_position(x, y); /* Observer mode already jumps. */
        return;
    }
    if (!local_camera_follows_user_dungeon(get_my_user()))
        return;
    /* Respect the arena lock before touching even the current render frame. */
    MapCoord x1, y1, x2, y2;
    if (world_boss_view_box(&x1, &y1, &x2, &y2) && (x < x1 || x > x2 || y < y1 || y > y2))
        return;
    local_state.camera.move_cam = NULL;
    local_state.camera.has_rotation_pivot = false;
    const int views[] = {CamIV_Isometric, CamIV_FrontView};
    for (int i = 0; i < 2; ++i) {
        struct Camera cam = local_state.camera.destination[views[i]];
        view_set_camera_position(&cam, x, y);
        cam.velocity_x = cam.velocity_y = 0;
        sync_camera_state(views[i], &cam);
    }
    send_camera_jump = world_paged && netstate_is_client(); /* mp: D18 */
}

void move_local_camera_to_position(MapCoord x, MapCoord y)
{
    if (!local_state.camera.ready) {
        return;
    }
    if (observer_is_active()) {
        enter_observer_camera();
        observer_camera_jump(coord_subtile(x), coord_subtile(y));
        return;
    }
    int cam_idx = get_local_active_camera() - local_state.camera.current;
    struct Camera *cam = &local_state.camera.destination[cam_idx];
    local_state.camera.move_cam = cam;
    local_state.camera.move_target[0] = x;
    local_state.camera.move_target[1] = y;
    view_set_camera_move_to_position(cam->mappos.x.val, cam->mappos.y.val, x, y, &local_state.camera.move_delta[0], &local_state.camera.move_delta[1]);
}

static void process_local_camera_movement(struct Camera *cam)
{
    const int32_t rate = camera_move_rate(cam, get_local_user_state(), local_state.camera_speedup_pressed);
    if (local_state.camera_movement_y != 0.0f) {
        view_set_camera_y_velocity(cam, (int32_t)(local_state.camera_movement_y * rate / 4.0f), (int32_t)(local_state.camera_movement_y * rate));
    }
    if (local_state.camera_movement_x != 0.0f) {
        view_set_camera_x_velocity(cam, (int32_t)(local_state.camera_movement_x * rate / 4.0f), (int32_t)(local_state.camera_movement_x * rate));
    }
}

struct LocalCameraRotation {
    TbBool cw;
    TbBool ccw;
    TbBool around_cursor;
};

static struct LocalCameraRotation take_local_camera_rotation(void)
{
    struct LocalCameraRotation rotation;
    rotation.cw = local_state.camera_rotate_cw;
    rotation.ccw = local_state.camera_rotate_ccw;
    rotation.around_cursor = local_state.camera_rotate_around_cursor;
    local_state.camera_rotate_cw = false;
    local_state.camera_rotate_ccw = false;
    local_state.camera_rotate_around_cursor = false;
    return rotation;
}

static void process_local_camera_controls(struct Camera* cam, const struct Packet* pckt)
{
    MapCoord x = cam->mappos.x.val; /* the reference for the paged world's wrapped packet positions */
    MapCoord y = cam->mappos.y.val;
    const TbBool dungeon_view = (cam->view_mode == PVM_IsoWibbleView) || (cam->view_mode == PVM_IsoStraightView) || (cam->view_mode == PVM_FrontView);
    if (dungeon_view && packet_get_camera_position(pckt, &x, &y))
    {
        view_set_camera_position(cam, x, y);
        cam->velocity_x = 0;
        cam->velocity_y = 0;
    }
    process_camera_view_controls(cam, pckt, get_local_user_state());
}

static void process_local_camera_rotation(struct Camera *cam, TbBool has_pivot, MapCoord pivot_x, MapCoord pivot_y, const struct LocalCameraRotation *rotation)
{
    const TbBool use_pivot = rotation->around_cursor && has_pivot;
    const MapCoord rot_x = use_pivot ? pivot_x : -1;
    const MapCoord rot_y = use_pivot ? pivot_y : -1;
    const TbBool front_view = (cam->view_mode == PVM_FrontView);
    if (rotation->ccw)
    {
        if (front_view)
            cam->rotation_angle_x = (cam->rotation_angle_x + DEGREES_90) & ANGLE_MASK;
        else
            view_set_camera_rotation_velocity_around(cam, 16, 64, rot_x, rot_y);
    }
    if (rotation->cw)
    {
        if (front_view)
            cam->rotation_angle_x = (cam->rotation_angle_x - DEGREES_90) & ANGLE_MASK;
        else
            view_set_camera_rotation_velocity_around(cam, -16, -64, rot_x, rot_y);
    }
}

/* Test switch KFX_POSSESS_LOOKTEST=<angle units a second>: in Possession the mouse turns the view steadily at that
   rate (as a hand moving the mouse would, by the time since the last look), and the drawn view's turning speed is
   measured frame by frame (logged every 5 seconds): how even it is, still frames, backward frames.
   KFX_POSSESS_LOOKTEST=m: only the measure (the player's own mouse or finger turns the view; a phone's swipes). */
#define LOOK_TEST_MEASURE (-3)
static int look_test_rate(void)
{
    static int rate = -2;
    if (rate == -2)
    {
        const char *v = getenv("KFX_POSSESS_LOOKTEST");
        rate = (v != NULL) ? ((v[0] == 'm') ? LOOK_TEST_MEASURE : atoi(v)) : -1;
        if (rate > 0)
            SYNCLOG("Possession look test: the view turns %d angle units a second", rate);
        else if (rate == LOOK_TEST_MEASURE)
            SYNCLOG("Possession look test: the view's turning is measured (the player turns it)");
    }
    return rate;
}

static int32_t look_test_turn(void)
{
    static int64_t last_ns = 0;
    static int64_t carry = 0; /* in angle units times 1e9 */
    const int64_t now = get_time_tick_ns();
    if (last_ns == 0)
        last_ns = now;
    carry += (now - last_ns) * (int64_t)look_test_rate();
    last_ns = now;
    const int32_t turn = (int32_t)(carry / 1000000000LL);
    carry -= (int64_t)turn * 1000000000LL;
    return turn;
}

static void look_test_frame(void)
{
    static struct {
        int64_t last_ns, report_ns;
        int32_t last_yaw;
        TbBool have;
        double sum, sumsq;
        long frames, still, back;
        double max_speed;
        double jerk_sq, jerk_max;
        long jerk_n;
    } lt;
    if (((look_test_rate() <= 0) && (look_test_rate() != LOOK_TEST_MEASURE)) || (get_local_active_camera_index() != CamIV_FirstPerson))
    {
        lt.have = false;
        return;
    }
    const int64_t now = get_time_tick_ns();
    const int32_t yaw = local_state.camera.current[CamIV_FirstPerson].rotation_angle_x;
    if (!lt.have)
    {
        memset(&lt, 0, sizeof(lt));
        lt.have = true;
        lt.last_ns = now;
        lt.report_ns = now;
        lt.last_yaw = yaw;
        return;
    }
    const double dt = (double)(now - lt.last_ns) / 1e9;
    if (dt <= 0.0)
        return;
    const int32_t d = get_angle_signed_difference(lt.last_yaw, yaw);
    const double speed = (double)d / dt;
    lt.last_ns = now;
    lt.last_yaw = yaw;
    {
        /* the jerk: how far each frame's view is from the straight line through the frames 5 before and 5 after it (its
           time between them): an even turn is within half an angle unit (the angles are whole), a turn in fits is not */
        static int64_t ring_t[11];
        static double ring_a[11];
        static double unwrapped = 0.0;
        static int ring_n = 0;
        unwrapped += d;
        for (int k = 0; k < 10; k++)
        {
            ring_t[k] = ring_t[k + 1];
            ring_a[k] = ring_a[k + 1];
        }
        ring_t[10] = now;
        ring_a[10] = unwrapped;
        if (ring_n < 11)
            ring_n++;
        if ((ring_n == 11) && (ring_t[10] > ring_t[0]))
        {
            const double f = (double)(ring_t[5] - ring_t[0]) / (double)(ring_t[10] - ring_t[0]);
            const double off = fabs(ring_a[5] - (ring_a[0] + (ring_a[10] - ring_a[0]) * f));
            lt.jerk_sq += off * off;
            lt.jerk_n++;
            if (off > lt.jerk_max)
                lt.jerk_max = off;
        }
    }
    lt.frames++;
    lt.sum += speed;
    lt.sumsq += speed * speed;
    if (d == 0)
        lt.still++;
    if (d < 0)
        lt.back++;
    if (speed > lt.max_speed)
        lt.max_speed = speed;
    if (now - lt.report_ns >= 5000000000LL)
    {
        const double mean = lt.sum / (double)lt.frames;
        const double var = max(0.0, lt.sumsq / (double)lt.frames - mean * mean);
        SYNCLOG("Possession look test: %ld frames, view turning %.0f units/s (wanted %d), unevenness %.0f%%, "
            "still frames %ld, backward frames %ld, fastest frame %.0f units/s; off the smooth path %.2f units (rms), "
            "most %.1f", lt.frames, mean, look_test_rate(),
            (mean != 0.0) ? 100.0 * sqrt(var) / fabs(mean) : 0.0, lt.still, lt.back, lt.max_speed,
            (lt.jerk_n > 0) ? sqrt(lt.jerk_sq / (double)lt.jerk_n) : 0.0, lt.jerk_max);
        lt.report_ns = now;
        lt.frames = lt.still = lt.back = 0;
        lt.sum = lt.sumsq = lt.max_speed = 0.0;
        lt.jerk_sq = lt.jerk_max = 0.0;
        lt.jerk_n = 0;
    }
}

/* Test switch KFX_POSSESS_MOVETEST=1: in Possession, each drawn frame's eye and the possessed creature as drawn are
   measured, and every 5 seconds logged ("Possession move test"): how far each frame's eye height, eye place and the
   creature's place from the eye (what third person shows) are from the straight line through the frames 5 before and
   5 after (their time between them). A steady walk and its bob stay within a unit or two; a view that moves in fits
   is off by its fits. For comparing single player with a joined game (walk with KFX_WORLD_CLIENTTEST=C..,W..). */
static TbBool move_test_restart_due = false;

/* the move test's 5 s windows start again from here (the client test's walk: single player and a joined game then
   measure the same stretch of it) */
void possession_move_test_restart(void)
{
    move_test_restart_due = true;
}

static void move_test_frame(void)
{
    static int on = -1;
    if (on < 0)
    {
        const char *v = getenv("KFX_POSSESS_MOVETEST");
        on = ((v != NULL) && (atoi(v) != 0)) ? 1 : 0;
    }
    enum { MT_RING = 11, MT_VALUES = 6 };
    static int64_t ring_t[MT_RING];
    static double ring_v[MT_RING][MT_VALUES];
    static int ring_n = 0;
    static int64_t report_ns = 0;
    static double sq[3], most[3], moved;
    static long n, frames;
    struct Thing *ctrltng = thing_get(get_local_user_state()->controlled_thing_idx);
    if (!on || (get_local_active_camera_index() != CamIV_FirstPerson) || !thing_is_creature(ctrltng))
    {
        ring_n = 0;
        return;
    }
    const int64_t now = get_time_tick_ns();
    if ((ring_n > 0) && (now <= ring_t[MT_RING - 1]))
        return;
    const struct Camera *eye = &local_state.camera.current[CamIV_FirstPerson];
    const struct ThingInterpolateResult drawn = interpolate_thing(ctrltng);
    double v[MT_VALUES];
    v[0] = (double)eye->mappos.x.val;
    v[1] = (double)eye->mappos.y.val;
    v[2] = (double)eye->mappos.z.val;
    v[3] = (double)drawn.mappos.x.val - v[0];
    v[4] = (double)drawn.mappos.y.val - v[1];
    v[5] = (double)drawn.mappos.z.val - v[2];

    if ((ring_n > 0) && (fabs(v[0] - ring_v[MT_RING - 1][0]) + fabs(v[1] - ring_v[MT_RING - 1][1]) > 4096.0))
        ring_n = 0; /* (a jump: the world moved, or another creature) */
    if (ring_n > 0)
        moved += sqrt((v[0] - ring_v[MT_RING - 1][0]) * (v[0] - ring_v[MT_RING - 1][0]) + (v[1] - ring_v[MT_RING - 1][1]) * (v[1] - ring_v[MT_RING - 1][1]));
    memmove(&ring_t[0], &ring_t[1], sizeof(ring_t[0]) * (MT_RING - 1));
    memmove(&ring_v[0], &ring_v[1], sizeof(ring_v[0]) * (MT_RING - 1));
    ring_t[MT_RING - 1] = now;
    memcpy(ring_v[MT_RING - 1], v, sizeof(v));
    if (ring_n < MT_RING)
        ring_n++;
    if ((report_ns == 0) || move_test_restart_due)
    {
        report_ns = now;
        memset(sq, 0, sizeof(sq));
        memset(most, 0, sizeof(most));
        moved = 0.0;
        n = frames = 0;
        move_test_restart_due = false;
    }
    frames++;
    if (ring_n == MT_RING)
    {
        const double f = (double)(ring_t[5] - ring_t[0]) / (double)(ring_t[MT_RING - 1] - ring_t[0]);
        double off[MT_VALUES];
        for (int k = 0; k < MT_VALUES; k++)
            off[k] = ring_v[5][k] - (ring_v[0][k] + (ring_v[MT_RING - 1][k] - ring_v[0][k]) * f);
        const double d[3] = {fabs(off[2]), sqrt(off[0] * off[0] + off[1] * off[1]), sqrt(off[3] * off[3] + off[4] * off[4] + off[5] * off[5])};
        for (int k = 0; k < 3; k++)
        {
            sq[k] += d[k] * d[k];
            if (d[k] > most[k])
                most[k] = d[k];
        }
        n++;
    }
    if (now - report_ns >= 5000000000LL)
    {
        const double secs = (double)(now - report_ns) / 1e9;
        SYNCLOG("Possession move test (%s): %ld frames in %.1f s, the eye moved %.0f units/s; off the smooth path (rms / most): "
            "eye height %.2f / %.1f, eye place %.2f / %.1f, creature from the eye %.2f / %.1f",
            local_possession_third_person() ? "behind" : "first person", frames, secs, moved / secs,
            (n > 0) ? sqrt(sq[0] / (double)n) : 0.0, most[0], (n > 0) ? sqrt(sq[1] / (double)n) : 0.0, most[1],
            (n > 0) ? sqrt(sq[2] / (double)n) : 0.0, most[2]);
        report_ns = now;
        memset(sq, 0, sizeof(sq));
        memset(most, 0, sizeof(most));
        moved = 0.0;
        n = frames = 0;
    }
}

// applies mouse to local first-person camera
void look_local_first_person_camera(struct Thing *ctrltng, int32_t turn_x, int32_t turn_y, int32_t *yaw, int32_t *pitch)
{
    if (look_test_rate() > 0)
    {
        turn_x = look_test_turn();
        turn_y = 0;
    }
    const struct Camera *cam = &local_state.camera.destination[CamIV_FirstPerson];
    if (!thing_exists(ctrltng)) {
        *yaw = cam->rotation_angle_x;
        *pitch = cam->rotation_angle_y;
        return;
    }
    if (!local_state.camera.ready || local_possession_look_frozen(ctrltng)) {
        const struct Thing *viewtng = local_possession_eye(ctrltng);
        *yaw = viewtng->move_angle_xy;
        *pitch = viewtng->move_angle_z;
        return;
    }
    /* from the look not yet applied, if there is one: a joined game reads the mouse at every pass while it waits for
       the server's next turn, and each pass started again from the camera's last turn, so all but the last pass's
       mouse movement was lost and the view turned in fits (the user, 2026-12-06: "Camera panning in Possession Mode
       jitters heavily") */
    static int old_way = -1; /* test switch KFX_POSSESS_LOOKTEST_OLD=1: the look as before, for comparison */
    if (old_way < 0)
        old_way = (getenv("KFX_POSSESS_LOOKTEST_OLD") != NULL) ? 1 : 0;
    const TbBool pending = local_state.camera.first_person_look_pending && !old_way;
    process_first_person_look(ctrltng, turn_x, turn_y,
        pending ? local_state.camera.first_person_look_yaw : cam->rotation_angle_x,
        pending ? local_state.camera.first_person_look_pitch : cam->rotation_angle_y,
        &local_state.camera.first_person_look_yaw, &local_state.camera.first_person_look_pitch, &local_state.camera.first_person_look_roll);
    const long test_yaw = world_client_test_look_yaw(); /* KFX_WORLD_CLIENTTEST's walk: a fixed heading */
    if (test_yaw >= 0)
        local_state.camera.first_person_look_yaw = test_yaw;
    if (pending)
    {
        /* still no more than the creature turns in a turn, as one pass a turn gives (and the server allows) */
        const struct CreatureModelConfig *crconf = creature_stats_get_from_thing(ctrltng);
        const int32_t max_turn = max((int32_t)crconf->max_turning_speed, 1);
        const int32_t dyaw = clamp(get_angle_signed_difference(cam->rotation_angle_x, local_state.camera.first_person_look_yaw),
            -max_turn, max_turn);
        const int32_t dpitch = clamp(get_angle_signed_difference(cam->rotation_angle_y, local_state.camera.first_person_look_pitch),
            -max_turn, max_turn);
        local_state.camera.first_person_look_yaw = (cam->rotation_angle_x + dyaw) & ANGLE_MASK;
        local_state.camera.first_person_look_pitch = (cam->rotation_angle_y + dpitch) & ANGLE_MASK;
        local_state.camera.first_person_look_roll = 170 * dyaw / max_turn;
    }
    local_state.camera.first_person_look_pending = true;
    *yaw = local_state.camera.first_person_look_yaw;
    *pitch = local_state.camera.first_person_look_pitch;
}

// when not canonically able to adjust camera (e.g. frozen),
// rotate camera quickly (but smoothly) back to the facing the creature will have
static void snap_back_first_person_look(struct Camera *cam, const struct Thing *ctrltng)
{
    const int32_t delta_yaw = get_angle_signed_difference(cam->rotation_angle_x, ctrltng->move_angle_xy);
    const int32_t delta_pitch = get_angle_signed_difference(cam->rotation_angle_y, ctrltng->move_angle_z);
    cam->rotation_angle_x = (cam->rotation_angle_x + delta_yaw / 2) & ANGLE_MASK;
    cam->rotation_angle_y = (cam->rotation_angle_y + delta_pitch / 2) & ANGLE_MASK;
}

static void update_local_first_person_eye(struct Thing *ctrltng)
{
    struct Camera* cam = &local_state.camera.destination[CamIV_FirstPerson];
    struct Thing *viewtng = local_possession_eye(ctrltng);
    const int eye_height = first_person_eye_height(ctrltng);
    update_first_person_position(cam, viewtng, get_local_creature_control(ctrltng), eye_height);

    // A replay shows the recorded look as the creature took it.
    if (replay.load_enable)
    {
        local_state.camera.first_person_look_pending = false;
        cam->rotation_angle_x = ctrltng->move_angle_xy;
        cam->rotation_angle_y = ctrltng->move_angle_z;
        return;
    }
    if (local_possession_look_frozen(ctrltng))
    {
        local_state.camera.first_person_look_pending = false;
        snap_back_first_person_look(cam, viewtng);
        return;
    }
    if (!local_state.camera.first_person_look_pending) {
        return;
    }
    local_state.camera.first_person_look_pending = false;
    cam->rotation_angle_x = local_state.camera.first_person_look_yaw;
    cam->rotation_angle_y = local_state.camera.first_person_look_pitch;
    if ((ctrltng->movement_flags & TMvF_Flying) != 0) {
        cam->rotation_angle_z = local_state.camera.first_person_look_roll;
    }
}

/* Endless Keeper: third-person Possession (the user, 2026-11-28: "Camera behind the creature. Crosshair for aiming.").
   The camera keeps the creature's yaw and pitch and sits behind and above its eye, offset at right angles to the look:
   the creature's aim (its yaw and pitch) then stays parallel to the view, so the crosshair (possession_view.c)
   stays near the middle and rises to it with distance. Rock between the eye and the camera pulls the camera in at once;
   it eases back out over a few turns. */
#define THIRD_PERSON_REACH_FULL 1024
#define THIRD_PERSON_REACH_EASE_OUT 128
#define THIRD_PERSON_CLEARANCE 48
/* trace steps per half of the near view's offset: 32 for behind, 48 farther, 64 farthest, so a step is as long in each */
#define THIRD_PERSON_TRACE_STEPS_PER_HALF 16

static TbBool third_person_point_blocked(MapCoord x, MapCoord y, MapCoord z)
{
    static const signed char corners[6][3] = {{-1,-1,0},{1,-1,0},{-1,1,0},{1,1,0},{0,0,1},{0,0,-1}};
    for (int i = 0; i < 6; i++)
    {
        struct Coord3d pos;
        const MapCoord px = x + corners[i][0] * THIRD_PERSON_CLEARANCE;
        const MapCoord py = y + corners[i][1] * THIRD_PERSON_CLEARANCE;
        const MapCoord pz = z + corners[i][2] * THIRD_PERSON_CLEARANCE;
        if ((px < 0) || (py < 0) || (pz < 0)) {
            return true;
        }
        if ((px >= game.map_subtiles_x * COORD_PER_STL) || (py >= game.map_subtiles_y * COORD_PER_STL)) {
            return true;
        }
        pos.x.val = px;
        pos.y.val = py;
        pos.z.val = pz;
        if (point_in_map_is_solid(&pos)) {
            return true;
        }
    }
    return false;
}

/* A carried creature has no solid body to chase. Keep the player's chosen
 * view mode intact while borrowing a first-person camera above the walls. */
static struct {
    ThingIndex thing;
    GameTurn created, start, last;
    TbBool dropping;
    MapCoord z;
    int pitch;
} held_view;

TbBool local_carried_view(void)
{
    const NetUserId u = get_local_user();
    return held_view.thing && u > SERVER_ID && u < MAX_NET_USERS &&
        get_local_view_type() == PVT_CreatureContrl &&
        get_local_user_state()->controlled_thing_idx == held_view.thing &&
        game.hh_members[u].state == HH_Playing && !is_observer_camera_active();
}

TbBool local_possession_third_person(void)
{
    if (local_carried_view() || !local_state.camera.ready || (local_state.camera.third_person == PossV_FirstPerson) || is_observer_camera_active()
     || (get_my_player() == &local_observer_player) || (get_local_active_camera_index() != CamIV_FirstPerson)) {
        return false;
    }
    const struct Thing *ctrltng = thing_get(get_local_user_state()->controlled_thing_idx);
    return thing_is_creature(ctrltng);
}

/** The possession view shown now: PossV_FirstPerson whenever the camera is not behind a possessed creature. */
unsigned char local_possession_view(void)
{
    return local_possession_third_person() ? local_state.camera.third_person : PossV_FirstPerson;
}

/* C (and the Android button) go round the views: first person, behind, farther behind (the user, 2026-11-28) and
   farthest behind (2026-12-03) */
void toggle_local_possession_view(void)
{
    if (local_carried_view())
        return;
    static const char *names[PossV_Count] = {"first person", "behind", "farther behind", "farthest behind"};
    local_state.camera.third_person = (local_state.camera.third_person + 1) % PossV_Count;
    local_state.camera.third_person_chosen = true;
    /* into the near view from first person the camera eases out from the eye; between the behind views it
       glides from where it is */
    if (local_state.camera.third_person <= PossV_Behind) {
        local_state.camera.third_person_reach = 0;
    }
    SYNCLOG("Possession view: %s", names[local_state.camera.third_person]);
}

static void place_third_person_camera(struct Camera *cam, const struct Thing *viewtng, int eye_height)
{
    const int32_t yaw = cam->rotation_angle_x;
    const int32_t pitch = cam->rotation_angle_y;
    /* farther behind: half as far again, and as much higher (the user, 2026-11-28: "a bit farther"); farthest behind
       (2026-12-03): the same step again, twice the near view's offset */
    int32_t reach_scale = 2;
    if (local_state.camera.third_person == PossV_FarBehind) {
        reach_scale = 3;
    } else if (local_state.camera.third_person == PossV_FarthestBehind) {
        reach_scale = 4;
    }
    const int trace_steps = THIRD_PERSON_TRACE_STEPS_PER_HALF * reach_scale;
    const int32_t back = (384 + eye_height) * reach_scale / 2;
    const int32_t up = (96 + eye_height / 4) * reach_scale / 2;
    const int64_t cos_p = LbCosL(pitch);
    const int64_t sin_p = LbSinL(pitch);
    /* behind along the look and above it at right angles: forward f = (cos p, sin p), up u = (-sin p, cos p) */
    const int32_t horiz = (int32_t)((-(int64_t)back * cos_p - (int64_t)up * sin_p) >> LbFPMath_TrigmBits);
    const int32_t vert = (int32_t)((-(int64_t)back * sin_p + (int64_t)up * cos_p) >> LbFPMath_TrigmBits);
    const MapCoord pivot_x = viewtng->mappos.x.val;
    const MapCoord pivot_y = viewtng->mappos.y.val;
    /* the creature's own height, not the first-person eye's: the eye bobs with every step, which behind the creature
       only shook the view (the user, 2026-11-28) */
    const MapCoord pivot_z = viewtng->mappos.z.val + eye_height;
    const MapCoordDelta dx = distance_with_angle_to_coord_x(horiz, yaw);
    const MapCoordDelta dy = distance_with_angle_to_coord_y(horiz, yaw);
    const MapCoordDelta dz = vert;
    /* the farthest clear point on the line from the eye to the wanted place, a step short of the rock */
    int32_t clear = 0;
    for (int i = 1; i <= trace_steps; i++)
    {
        if (third_person_point_blocked(pivot_x + dx * i / trace_steps, pivot_y + dy * i / trace_steps,
                pivot_z + dz * i / trace_steps)) {
            break;
        }
        clear = i;
    }
    clear = clear * THIRD_PERSON_REACH_FULL / trace_steps;
    int32_t reach = local_state.camera.third_person_reach + THIRD_PERSON_REACH_EASE_OUT;
    if (reach > clear) {
        reach = clear;
    }
    local_state.camera.third_person_reach = reach;
    view_set_camera_position(cam, pivot_x + dx * reach / THIRD_PERSON_REACH_FULL, pivot_y + dy * reach / THIRD_PERSON_REACH_FULL);
    cam->mappos.z.val = pivot_z + dz * reach / THIRD_PERSON_REACH_FULL;
}

/* a thin client: farther than this between two of its turns (a teleport, the world moved) the eye doesn't glide */
#define FIRST_PERSON_GLIDE_MAX (16 * COORD_PER_STL)

static float carry_ease(int age, int length)
{
    const float f = clamp(age, 0, length) / (float)length;
    return f * f * (3 - 2 * f);
}

static TbBool carried_eye(struct Camera *cam, const struct Thing *t)
{
    const NetUserId u = get_local_user();
    if (u <= SERVER_ID || u >= MAX_NET_USERS || game.hh_members[u].state != HH_Playing ||
        get_local_view_type() != PVT_CreatureContrl || !thing_is_creature(t)) {
        held_view.thing = 0;
        return false;
    }
    const struct HellhoundMember *m = &game.hh_members[u];
    const GameTurn now = get_gameturn();
    struct Camera *prev = &local_state.camera.previous[CamIV_FirstPerson];
    if (held_view.thing != t->index || held_view.created != t->creation_turn ||
        (GameTurnDelta)(now - held_view.last) > 20 || (GameTurnDelta)(now - held_view.last) < 0)
        held_view.thing = 0;
    if (!m->carrier && !held_view.thing)
        return false;
    const TbBool dropping = !m->carrier;
    if (!held_view.thing || dropping != held_view.dropping) {
        held_view.thing = t->index;
        held_view.created = t->creation_turn;
        held_view.dropping = dropping;
        held_view.start = now;
        held_view.z = prev->mappos.z.val;
        held_view.pitch = get_angle_signed_difference(0, prev->rotation_angle_y);
    }
    const int age = (GameTurnDelta)(now - held_view.start);
    if (dropping && age >= 10) {
        held_view.thing = 0;
        return false;
    }
    const int steps = clamp((GameTurnDelta)(now - held_view.last), 1, 5);
    held_view.last = now;
    const int target_x = dropping ? cam->mappos.x.val : m->hand_x;
    const int target_y = dropping ? cam->mappos.y.val : m->hand_y;
    const int dx = target_x - prev->mappos.x.val, dy = target_y - prev->mappos.y.val;
    const float f = carry_ease(age + 1, dropping ? 10 : 15);
    /* Don't pan through undiscovered terrain on a jump between distant pages. */
    if (abs(dx) > FIRST_PERSON_GLIDE_MAX || abs(dy) > FIRST_PERSON_GLIDE_MAX) {
        prev->mappos.x.val = target_x;
        prev->mappos.y.val = target_y;
        view_set_camera_position(cam, target_x, target_y);
    } else {
        const float follow = dropping ? f : f * (1.0f - powf(0.61f, steps));
        view_set_camera_position(cam, prev->mappos.x.val + lroundf(dx * follow),
            prev->mappos.y.val + lroundf(dy * follow));
    }
    int pitch;
    if (dropping) {
        cam->mappos.z.val = held_view.z + lroundf((cam->mappos.z.val - held_view.z) * f);
        pitch = lroundf(held_view.pitch * (1 - f));
    } else {
        const float swing = 6.2831853f * (age % 65) / 65.0f;
        const int height = FILLED_COLUMN_HEIGHT * 3 / 2 + lroundf(56 * sinf(swing));
        const int look = get_angle_signed_difference(0, cam->rotation_angle_y);
        cam->mappos.z.val = held_view.z + lroundf((height - held_view.z) * f);
        pitch = age < 9 ? held_view.pitch + lroundf((-200 - held_view.pitch) * carry_ease(age + 1, 9))
            : clamp(look, -227, -96);
    }
    local_state.camera.first_person_look_pitch = cam->rotation_angle_y = pitch & ANGLE_MASK;
    cam->rotation_angle_z = 0;
    local_state.camera.third_person_reach = 0;
    return true;
}

static void update_local_first_person_camera(struct Thing *ctrltng)
{
    struct Camera* cam = &local_state.camera.destination[CamIV_FirstPerson];
    struct Thing *viewtng = local_possession_eye(ctrltng);
    const TbBool was_same_eye = (local_state.camera.third_person_eye_thing == ctrltng->index);
    /* the eye's own place, without last turn's third-person offset: its height is smoothed from where it was */
    if (local_state.camera.third_person_eye_thing == ctrltng->index) {
        cam->mappos = local_state.camera.third_person_eye;
    }
    const MapCoord eye_z_before = cam->mappos.z.val;
    update_local_first_person_eye(ctrltng);
    local_state.camera.third_person_eye = cam->mappos;
    local_state.camera.third_person_eye_thing = ctrltng->index;
    if (carried_eye(cam, ctrltng))
        return;
    if (local_possession_third_person()) {
        place_third_person_camera(cam, viewtng, get_creature_eye_height(ctrltng));
    } else {
        local_state.camera.third_person_reach = 0;
    }
    if (netstate_is_client()) { /* mp: D12 */
        /* a thin client's turns come in bursts: the eye glides from where it was last turn (as in single player: the
           walking bob, the look behind the creature and its pull-in move between turns), carried along by the turns a
           burst played at once, which the creature isn't drawn moving through (it is drawn from its place at the last
           turn's start, previous_mappos). Before 2026-12-06 the glide started from the creature's step alone: the bob's
           height and the third-person camera's swing round the creature jumped at each turn (the user: "head bobbing
           harsh" in first person, "camera jitters heavily" behind) */
        struct Camera *prev = &local_state.camera.previous[CamIV_FirstPerson];
        static ThingIndex glide_idx = 0;
        static GameTurn glide_created = 0;
        static struct Coord3d glide_pos;
        const MapCoordDelta skip_x = viewtng->previous_mappos.x.val - glide_pos.x.val;
        const MapCoordDelta skip_y = viewtng->previous_mappos.y.val - glide_pos.y.val;
        const MapCoordDelta skip_z = viewtng->previous_mappos.z.val - glide_pos.z.val;
        static int glide_old = -1; /* test switch KFX_POSSESS_GLIDE_OLD=1: the glide as before 2026-12-06, for comparing */
        if (glide_old < 0)
            glide_old = (getenv("KFX_POSSESS_GLIDE_OLD") != NULL) ? 1 : 0;
        if (!glide_old && (glide_idx == viewtng->index) && (glide_created == viewtng->creation_turn) && was_same_eye
         && (abs(skip_x) <= FIRST_PERSON_GLIDE_MAX) && (abs(skip_y) <= FIRST_PERSON_GLIDE_MAX) && (abs(skip_z) <= FIRST_PERSON_GLIDE_MAX)) {
            prev->mappos.x.val += skip_x;
            prev->mappos.y.val += skip_y;
            prev->mappos.z.val += skip_z;
        } else {
            /* a new creature, a jump or the world moved: from the creature's own step */
            prev->mappos.x.val = cam->mappos.x.val - (viewtng->mappos.x.val - viewtng->previous_mappos.x.val);
            prev->mappos.y.val = cam->mappos.y.val - (viewtng->mappos.y.val - viewtng->previous_mappos.y.val);
            prev->mappos.z.val = cam->mappos.z.val - (viewtng->mappos.z.val - viewtng->previous_mappos.z.val);
            /* a new Possession: its eye comes down from where it was before this step (the start of the Possession and
               the view change's step), as single player draws it; from the creature's step its first step down was
               never drawn (2026-12-06, the parity suite: 672 at once, single player 832 to 672) */
            if (!was_same_eye && !glide_old)
                prev->mappos.z.val = eye_z_before;
        }
        glide_idx = viewtng->index;
        glide_created = viewtng->creation_turn;
        glide_pos = viewtng->mappos;
    }
}

TbBool update_local_camera_time(void)
{
    const int64_t now = get_time_tick_ns();
    const int64_t interval = 1000000000 / turns_per_second;
    if (local_state.fast_forward <= 1 || now < camera_update_time) {
        camera_update_time = now;
        camera_step_due = true;
    } else {
        const int64_t elapsed = now - camera_update_time;
        camera_step_due = elapsed >= interval;
        if (camera_step_due) {
            camera_update_time = now - min(elapsed - interval, interval);
        }
    }
    return camera_step_due;
}

static void update_camera_step(const struct Packet *pckt)
{
    if (!local_state.camera.ready) {
        return;
    }
    struct PlayerInfo *player = get_my_player();
    const unsigned char previous_camera_idx = get_user_active_camera_index(get_my_user());
    if (player == &local_observer_player) {
        observer_update_view();
    }
    struct Thing *ctrltng = thing_get(get_local_user_state()->controlled_thing_idx);
    const int active_cam_idx = get_local_active_camera() - local_state.camera.current;
    const TbBool following_player = observer_is_active() && !is_observer_camera_active();
    const TbBool move_camera = camera_step_due || following_player;
    const struct LocalCameraRotation rotation = take_local_camera_rotation();
    local_state.camera.previous_deviation_x = local_state.camera.destination_deviation_x;
    local_state.camera.previous_deviation_y = local_state.camera.destination_deviation_y;
    local_state.camera.destination_deviation_x = 0;
    local_state.camera.destination_deviation_y = 0;

    if (move_camera || active_cam_idx == CamIV_FirstPerson || player_instance_controls_camera(get_local_user_state()->instance_num)) {
        memcpy(local_state.camera.previous, local_state.camera.destination, sizeof(local_state.camera.previous));
    }
    if (is_observer_camera_active()) {
        if (local_state.observer_camera_view_type == PVT_DungeonTop) {
            process_camera_action(local_state.camera.destination, &observer_camera_packet);
            apply_local_camera_rotation();
            struct Camera *cam = &local_state.camera.destination[local_state.observer_camera_idx];
            process_local_camera_movement(cam);
            MapCoord pivot_x = 0;
            MapCoord pivot_y = 0;
            const TbBool has_pivot = get_packet_rotation_pivot(&observer_camera_packet, &pivot_x, &pivot_y);
            process_local_camera_rotation(cam, has_pivot, pivot_x, pivot_y, &rotation);
            process_camera_view_controls(cam, &observer_camera_packet, get_local_user_state());
            if (move_camera) {
                view_process_camera_velocity(cam);
            }
        }
        local_state.camera_movement_x = 0.0f;
        local_state.camera_movement_y = 0.0f;
        memset(&observer_camera_packet, 0, sizeof(observer_camera_packet));
        return;
    }
    if (player == &local_observer_player) {
        const unsigned char inum = get_user_state(get_displayed_user())->instance_num;
        if (!player_instance_controls_camera(inum) || (inum == PI_ZoomToPos)) {
            apply_dungeon_camera(local_state.camera.destination);
        }
        update_local_dungeon_view_mode(OBSERVER_USER);
        if (get_user_active_camera_index(OBSERVER_USER) == CamIV_FirstPerson) {
            update_first_person_camera(&local_state.camera.destination[CamIV_FirstPerson], get_user_state(get_displayed_user()),
                previous_camera_idx != CamIV_FirstPerson);
        }
        return;
    }
    if (replay_playback_is_paused()) {
        pckt = NULL;
    }
    if (pckt != NULL) {
        // Absolute camera rotation doesn't overwrite local camera except on replays
        if ((pckt->action != PckA_SetMapRotation) || replay.load_enable) {
            process_camera_action(local_state.camera.destination, pckt);
        }
        // Skip interpolation for parchment jumps, while retaining it for minimap dragging.
        if (pckt->action == PckA_ZoomFromMap) {
            memcpy(local_state.camera.previous, local_state.camera.destination, sizeof(local_state.camera.previous));
        }
    }
    apply_local_camera_rotation();

    if (active_cam_idx == CamIV_FirstPerson && thing_exists(ctrltng)) {
        return;
    }
    if (pckt == NULL) {
        return;
    }

    struct Camera *cam = &local_state.camera.destination[active_cam_idx];
    if (active_cam_idx == CamIV_Parchment) {
        cam->mappos.x.val = pckt->pos_x;
        cam->mappos.y.val = pckt->pos_y;
    }
    if (move_camera && local_state.camera.move_cam != NULL) {
        step_local_camera_move();
    }
    if (local_state.camera.move_cam != cam) {
        // Same as the packet camera: a parchment map jump ignores the packet's camera controls.
        if (pckt->action != PckA_ZoomFromMap) {
            if (!replay.load_enable && get_local_view_type() != PVT_MapScreen) {
                process_local_camera_movement(cam);
                process_local_camera_rotation(cam, local_state.camera.has_rotation_pivot,
                    local_state.camera.rotation_pivot_x, local_state.camera.rotation_pivot_y, &rotation);
                process_camera_view_controls(cam, pckt, get_local_user_state());
            } else {
                process_local_camera_controls(cam, pckt);
            }
            local_state.camera_movement_x = 0.0f;
            local_state.camera_movement_y = 0.0f;
        }
        if (move_camera) {
            view_process_camera_velocity(cam);
        }
    }
    {
        /* endless: a keeper at a World Boss fight sees the arena only: its dungeon cameras stay inside it */
        MapCoord box_x1, box_y1, box_x2, box_y2;
        if (world_boss_view_box(&box_x1, &box_y1, &box_x2, &box_y2))
        {
            static const int dungeon_cams[2] = {CamIV_Isometric, CamIV_FrontView};
            for (int i = 0; i < 2; i++)
            {
                struct Camera *bcam = &local_state.camera.destination[dungeon_cams[i]];
                const MapCoord to_x = max(box_x1, min((MapCoord)bcam->mappos.x.val, box_x2));
                const MapCoord to_y = max(box_y1, min((MapCoord)bcam->mappos.y.val, box_y2));
                if (to_x != (MapCoord)bcam->mappos.x.val) {
                    bcam->mappos.x.val = to_x;
                    bcam->velocity_x = 0;
                }
                if (to_y != (MapCoord)bcam->mappos.y.val) {
                    bcam->mappos.y.val = to_y;
                    bcam->velocity_y = 0;
                }
            }
            /* a glide to somewhere outside it (a message's place) would never arrive, and holds the
               camera's keys meanwhile: it ends here */
            if ((local_state.camera.move_cam != NULL) &&
                ((local_state.camera.move_target[0] < box_x1) || (local_state.camera.move_target[0] > box_x2) ||
                 (local_state.camera.move_target[1] < box_y1) || (local_state.camera.move_target[1] > box_y2))) {
                local_state.camera.move_cam = NULL;
            }
        }
    }
    if (active_cam_idx == CamIV_Isometric) {
        struct Dungeon* dungeon = get_players_num_dungeon(my_player_number);
        if (dungeon->camera_deviate_jump != 0) {
            int32_t angle = cam->rotation_angle_x;
            local_state.camera.destination_deviation_x += ( (dungeon->camera_deviate_jump * LbSinL(angle) >> 8) >> 8);
            local_state.camera.destination_deviation_y += (-(dungeon->camera_deviate_jump * LbCosL(angle) >> 8) >> 8);
        }
    }
}

void update_local_cameras(void)
{
    const struct Packet *pckt = netstate_is_client() ? netstate_client_last_input() : get_history_packet(get_local_user(), get_gameturn()); /* mp: net */
    update_camera_step(pckt);
}

TbBool local_camera_free_running(void)
{
    if (!netstate_remote_play() || !local_state.camera.ready || observer_is_active())
        return false;
    const int index = get_local_active_camera_index();
    return index != CamIV_FirstPerson && !player_instance_controls_camera(get_local_user_state()->instance_num);
}

/* Retain the camera's native acceleration, friction and zoom steps. Sample
 * every frame and interpolate on the local clock even if no state arrived.
 * The state path still owns jumps, fades, instances and spectator following. */
void local_camera_frame(const struct Packet *packet, int64_t now)
{
    const int64_t interval = 1000000000 / max(1, turns_per_second);
    if (!local_camera_free_running())
    {
        free_step_ns = 0;
        pending_zoom = 0;
        /* Advance the look origin once per local tick while waiting for a
           pose. Keep the creature's per-tick turn limit in the input path. */
        if (local_state.camera.ready && get_local_active_camera_index() == CamIV_FirstPerson &&
            get_local_view_type() == PVT_CreatureContrl && !observer_is_active() &&
            !player_instance_controls_camera(get_local_user_state()->instance_num) &&
            local_state.camera.first_person_look_pending && now - look_step_ns >= interval)
        {
            struct Camera *cam = &local_state.camera.destination[CamIV_FirstPerson];
            cam->rotation_angle_x = local_state.camera.first_person_look_yaw;
            cam->rotation_angle_y = local_state.camera.first_person_look_pitch;
            look_step_ns = now;
        }
        return;
    }
    const TbBool jump = packet->action == PckA_ZoomFromMap || packet->action == PckA_BookmarkLoad;
    pending_zoom |= packet->control_flags & (PCtr_ViewZoomIn | PCtr_ViewZoomOut | PCtr_ViewZoomPos |
        PCtr_ViewTiltUp | PCtr_ViewTiltDown | PCtr_ViewTiltReset);
    if (!jump && free_step_ns && now >= free_step_ns && now - free_step_ns < interval)
        return;
    free_step_ns = !jump && free_step_ns && now >= free_step_ns && now - free_step_ns < 2*interval
        ? free_step_ns + interval : now;
    struct Packet step = *packet;
    step.control_flags |= pending_zoom;
    pending_zoom = 0;
    local_state.camera.has_rotation_pivot = get_packet_rotation_pivot(&step,
        &local_state.camera.rotation_pivot_x, &local_state.camera.rotation_pivot_y);
    update_camera_step(&step);
}

void update_local_first_person_view(void)
{
    struct PlayerInfo *player = get_my_player();
    struct Thing *ctrltng = thing_get(get_local_user_state()->controlled_thing_idx);
    if (!local_state.camera.ready || is_observer_camera_active() || (player == &local_observer_player)
     || (get_local_active_camera_index() != CamIV_FirstPerson) || !thing_exists(ctrltng)) {
        return;
    }
    update_local_first_person_camera(ctrltng);
}

static void interpolate_camera_deviations(void)
{
    struct PlayerInfo* my_player = get_my_player();
    if (!player_exists(my_player)) {
        return;
    }
    struct Camera *active_camera = get_local_active_camera();
    if (active_camera->view_mode != PVM_IsoWibbleView && active_camera->view_mode != PVM_IsoStraightView) {
        return;
    }
    const float interpolated_deviation_x = interpolate(local_state.camera.previous_deviation_x, local_state.camera.destination_deviation_x);
    const float interpolated_deviation_y = interpolate(local_state.camera.previous_deviation_y, local_state.camera.destination_deviation_y);
    int32_t total_deviation_x = (int32_t)interpolated_deviation_x;
    int32_t total_deviation_y = (int32_t)interpolated_deviation_y;
    struct Dungeon* dungeon = get_players_num_dungeon(my_player_number);
    const TbBool quakes = !dm_event_disabled(DmE_Quakes);
    if (quakes && dungeon->camera_deviate_quake != 0) {
        total_deviation_x += UNSYNC_RANDOM(80) - 40;
        total_deviation_y += UNSYNC_RANDOM(80) - 40;
    }
    const int tremble = quakes ? world_boss_tremble(&local_state.camera.current[CamIV_Isometric].mappos) : 0;
    if (tremble > 0)
    {
        total_deviation_x += (int)UNSYNC_RANDOM(tremble * 2 + 1) - tremble;
        total_deviation_y += (int)UNSYNC_RANDOM(tremble * 2 + 1) - tremble;
    }
    if (total_deviation_x == 0 && total_deviation_y == 0) {
        return;
    }
    struct Camera* cam = &local_state.camera.current[CamIV_Isometric];
    const MapCoord max_x = (game.map_subtiles_x + 1) * COORD_PER_STL - 1;
    const MapCoord max_y = (game.map_subtiles_y + 1) * COORD_PER_STL - 1;
    cam->mappos.x.val = clamp(cam->mappos.x.val + total_deviation_x, 0, max_x);
    cam->mappos.y.val = clamp(cam->mappos.y.val + total_deviation_y, 0, max_y);
}

void interpolate_local_cameras(void)
{
    if (!local_state.camera.ready) {
        return;
    }
    float camera_fraction = 1.0f;
    if (is_feature_on(Ft_DeltaTime)) {
        camera_fraction = interpolate_time;
    }
    const int camera_idx = get_local_active_camera() - local_state.camera.current;
    if (free_step_ns && local_camera_free_running())
        camera_fraction = clamp((get_time_tick_ns() - free_step_ns) * (turns_per_second / 1e9f), 0.f, 1.f);
    if (local_state.fast_forward > 1 && (!observer_is_active() || is_observer_camera_active()) && camera_idx != CamIV_FirstPerson && !player_instance_controls_camera(get_local_user_state()->instance_num)) {
        const float elapsed = (get_time_tick_ns() - camera_update_time) / 1e9f * turns_per_second;
        camera_fraction = clamp(elapsed, 0.0f, 1.0f);
    }
    for (int i = 0; i < CamIV_EndList; i++) {
        struct Camera* prev = &local_state.camera.previous[i];
        struct Camera* desired = &local_state.camera.destination[i];
        struct Camera* out = &local_state.camera.current[i];
        const float mappos_x = LbLerp(prev->mappos.x.val, desired->mappos.x.val, camera_fraction);
        const float mappos_y = LbLerp(prev->mappos.y.val, desired->mappos.y.val, camera_fraction);
        const float mappos_z = LbLerp(prev->mappos.z.val, desired->mappos.z.val, camera_fraction);
        const float angle_x = lerp_angle(prev->rotation_angle_x, desired->rotation_angle_x, camera_fraction);
        const float angle_y = lerp_angle(prev->rotation_angle_y, desired->rotation_angle_y, camera_fraction);
        const float angle_z = lerp_angle(prev->rotation_angle_z, desired->rotation_angle_z, camera_fraction);
        const float zoom = LbLerp(prev->zoom, desired->zoom, camera_fraction);
        out->mappos.x.val = lroundf(mappos_x);
        out->mappos.y.val = lroundf(mappos_y);
        if (world_paged)
        {
            /* the chunked world's positions are past float's 24 bits: interpolate the step, not the position */
            out->mappos.x.val = prev->mappos.x.val + lroundf((float)(desired->mappos.x.val - prev->mappos.x.val) * camera_fraction);
            out->mappos.y.val = prev->mappos.y.val + lroundf((float)(desired->mappos.y.val - prev->mappos.y.val) * camera_fraction);
        }
        out->mappos.z.val = lroundf(mappos_z);
        out->rotation_angle_x = lroundf(angle_x) & ANGLE_MASK;
        out->rotation_angle_y = lroundf(angle_y) & ANGLE_MASK;
        out->rotation_angle_z = lroundf(angle_z) & ANGLE_MASK;
        out->zoom = lroundf(zoom);
    }
    if (camera_idx == CamIV_FirstPerson && netstate_remote_play() && get_local_view_type() == PVT_CreatureContrl)
    {
        struct Camera *view = &local_state.camera.current[CamIV_FirstPerson];
        const struct Camera *eye = &local_state.camera.destination[CamIV_FirstPerson];
        const TbBool pending = local_state.camera.first_person_look_pending;
        view->rotation_angle_x = pending ? local_state.camera.first_person_look_yaw : eye->rotation_angle_x;
        view->rotation_angle_y = pending ? local_state.camera.first_person_look_pitch : eye->rotation_angle_y;
    }
    interpolate_camera_deviations();
    look_test_frame();
    move_test_frame();
}

void local_camera_place_frame(MapCoord x, MapCoord y)
{
    if (!local_state.camera.ready) {
        return;
    }
    const int dungeon_cam_indices[] = {CamIV_Isometric, CamIV_FrontView};
    for (int i = 0; i < 2; i++) {
        local_state.camera.current[dungeon_cam_indices[i]].mappos.x.val = x;
        local_state.camera.current[dungeon_cam_indices[i]].mappos.y.val = y;
    }
}

static void snap_local_camera_pose(const struct DungeonCamera *pose)
{
    struct Camera cams[CamIV_EndList];
    memcpy(cams, local_state.camera.destination, sizeof(cams));
    apply_dungeon_camera_pose(cams, pose);
    for (int i = 0; i < CamIV_EndList; i++) {
        sync_camera_state(i, &cams[i]);
    }
}

void sync_local_camera(NetUserId user)
{
    if (!local_camera_follows_user(user)) {
        return;
    }
    const unsigned char cam_idx = get_user_active_camera_index(user);
    if (cam_idx == CamIV_Parchment) {
        return;
    }
    if (cam_idx == CamIV_FirstPerson) {
        update_first_person_camera(&local_state.camera.destination[CamIV_FirstPerson], get_user_state(user), true);
        return;
    }
    if (get_local_user_view_type(user) != PVT_MapScreen) {
        snap_local_camera_pose(displayed_dungeon_camera());
    }
}

/** Snaps the local dungeon cameras to a pose without any interpolation */
void sync_local_camera_pose(NetUserId user, const struct DungeonCamera *pose)
{
    if (local_camera_follows_user_dungeon(user)) {
        snap_local_camera_pose(pose);
    }
}

void carry_local_dungeon_position(NetUserId user, TbBool from_front_view)
{
    if (!local_camera_shows_user(user) || !local_state.camera.ready) {
        return;
    }
    int from_idx = CamIV_Isometric;
    int to_idx = CamIV_FrontView;
    if (from_front_view) {
        from_idx = CamIV_FrontView;
        to_idx = CamIV_Isometric;
    }
    struct Camera *camera_sets[] = {local_state.camera.current, local_state.camera.previous, local_state.camera.destination};
    for (int i = 0; i < 3; i++) {
        struct Camera *cams = camera_sets[i];
        cams[to_idx].mappos.x.val = cams[from_idx].mappos.x.val;
        cams[to_idx].mappos.y.val = cams[from_idx].mappos.y.val;
        cams[to_idx].velocity_x = 0;
        cams[to_idx].velocity_y = 0;
    }
}

/* how far above the creature's eye the first-person eye starts a Possession */
#define POSSESSION_EYE_START_ABOVE 640

void record_local_possession_start(NetUserId user)
{
    if (!local_camera_shows_user(user) || !local_state.camera.ready)
        return;
    /* the keeperfx.cfg POSSESSION_VIEW until the player switches with C; then the last choice for the session */
    if (!local_state.camera.third_person_chosen) {
        local_state.camera.third_person = possession_third_person_default;
    }
    local_state.camera.third_person_reach = 0;
    local_state.camera.third_person_eye_thing = 0;
    if (is_observer_camera_active()) {
        local_state.camera.possession_start_zoom = 0;
    } else {
        local_state.camera.possession_start_zoom = local_state.camera.destination[CamIV_Isometric].zoom;
    }
    /* the first-person eye comes down to the creature's eye from a set height above it, as single player's did from the
       height its eye camera was last left at (2026-12-06, the parity suite: a joined game's eye rose from the floor,
       single player's came down, and a later Possession started wherever the last one ended) */
    const struct UserState *ustate = get_user_state(user);
    const struct Thing *thing = thing_get((ustate->influenced_thing_idx != 0) ? ustate->influenced_thing_idx : ustate->controlled_thing_idx);
    possession_zoom_reach = 128;
    if (thing_is_creature(thing))
    {
        const struct Camera *iso = &local_state.camera.destination[CamIV_Isometric];
        const int32_t far = max(labs((long)thing->mappos.x.val - (long)iso->mappos.x.val), labs((long)thing->mappos.y.val - (long)iso->mappos.y.val));
        const int32_t turns = (ustate->instance_num == PI_PsngrCtrl) ? player_instance_info[PI_PsngrCtrl].length_turns : player_instance_info[PI_DirctCtrl].length_turns;
        if (turns > 1)
            possession_zoom_reach = max(128, (far + turns - 2) / (turns - 1));
        const MapCoord start_z = thing->mappos.z.val + first_person_eye_height(thing) + POSSESSION_EYE_START_ABOVE;
        local_state.camera.destination[CamIV_FirstPerson].mappos.z.val = start_z;
        local_state.camera.previous[CamIV_FirstPerson].mappos.z.val = start_z;
        local_state.camera.current[CamIV_FirstPerson].mappos.z.val = start_z;
    }
}

int32_t get_local_possession_start_zoom(NetUserId user)
{
    if (!local_camera_shows_user(user) || local_state.camera.possession_start_zoom <= 0)
        return get_user_state(user)->dungeon_camera.zoom[false];
    return local_state.camera.possession_start_zoom;
}

/** possession zoom applies to local camera only */
void step_local_possession_camera(NetUserId user, const struct Thing *thing)
{
    if (!local_camera_follows_user_dungeon(user)) {
        return;
    }
    struct Camera *cam = &local_state.camera.destination[CamIV_Isometric];
    cam->zoom = zoom_in_step(cam->zoom, 30000, 0);
    // turn toward creature's facing
    int32_t mv_a = (thing->move_angle_xy - cam->rotation_angle_x) & ANGLE_MASK;
    if (mv_a > DEGREES_180)
        mv_a -= DEGREES_360;
    mv_a = clamp(mv_a, -DEGREES_30, DEGREES_30);
    cam->rotation_angle_x = (cam->rotation_angle_x + mv_a) & ANGLE_MASK;
    // move toward a point behind the creature's eyes
    const int32_t radius = get_creature_eye_height(thing) + thing->mappos.z.val;
    const MapCoordDelta mv_x = thing->mappos.x.val + distance_with_angle_to_coord_x(radius, cam->rotation_angle_x) - (MapCoordDelta)cam->mappos.x.val;
    const MapCoordDelta mv_y = thing->mappos.y.val + distance_with_angle_to_coord_y(radius, cam->rotation_angle_x) - (MapCoordDelta)cam->mappos.y.val;
    cam->mappos.x.val += clamp(mv_x, -possession_zoom_reach, possession_zoom_reach);
    cam->mappos.y.val += clamp(mv_y, -possession_zoom_reach, possession_zoom_reach);
    cam->velocity_x = 0;
    cam->velocity_y = 0;
    cam->velocity_rotation = 0;
}

/* The player instances' camera part (2026-12-07, the layer split, SP-MP-LAYERS.md stages 1 and 1b): the zoom towards the
   creature taken over, the first-person eye's start, the zoom back out on leaving, the zoom out of the heart at a
   level's start and the move to a place (an event, a room in a list). The instances themselves
   (player_instances.c) are game logic and move no camera: they ran on the server only, so a joined game had none of
   this (2026-12-06). Single player and a joined client both drive it from here, once for each turn played. */
static void set_local_leave_creature_camera_at(NetUserId user, int32_t elapsed, TbBool snap)
{
    const struct UserState *ustate = get_user_state(user);
    if (ustate->prefs[UPref_FrontView] != 0)
        return;
    struct DungeonCamera pose = ustate->dungeon_camera;
    const int32_t dungeon_zoom = pose.zoom[false];
    int32_t zoom = get_local_possession_start_zoom(user);
    for (int32_t i = 0; i < player_instance_info[PI_DirctCtrl].length_turns; i++)
        zoom = zoom_in_step(zoom, 30000, 0);
    for (int32_t i = 0; i < elapsed; i++)
        zoom = max(zoom_out_step(zoom, 30000, 0), dungeon_zoom);
    pose.zoom[false] = zoom;
    if (snap)
        sync_local_camera_pose(user, &pose);
    else
        set_local_camera_destination_pose(user, &pose);
}

/* the zoom out of the heart at a level's start (moved from player_instances.c, 2026-12-07, stage 1b) */
static void set_local_heart_zoom_out_camera(NetUserId user, TbBool snap)
{
    struct PlayerInfo *player = get_user_player(user);
    const struct UserState *ustate = get_user_state(user);
    const struct Thing *heart = get_player_soul_container(player->id_number);
    struct DungeonCamera pose = ustate->dungeon_camera;
    const int32_t total_turns = player_instance_info[PI_HeartZoomOut].length_turns;
    const int32_t elapsed = player_instance_elapsed_turns(ustate, PI_HeartZoomOut);
    if (ustate->prefs[UPref_FrontView] == 0 && thing_exists(heart) && (elapsed < total_turns))
    {
        /* endless (2026-12-09, the user: after the heart, "zooms out automatically to the distance that the Full map
           sets when exiting it, and also the camera direction due north", turning "while zooming out"): it ends at the
           view's own zoom, which leaving the map keeps, and at the dungeon camera's yaw, due north
           (pinstfs_zoom_out_of_heart), turning there by stock's 45 degrees. The zoom goes by an even ratio a turn
           (stock's even steps of the zoom number made most of a far zoom out come in its last two turns) */
        const int32_t start_zoom = 24000;
        const int32_t end_zoom = max(pose.zoom[false], 1);
        const float t = (float)elapsed / (float)total_turns;
        pose.zoom[false] = (int32_t)((float)start_zoom * powf((float)end_zoom / (float)start_zoom, t) + 0.5f);
        pose.yaw[false] = (pose.yaw[false] - DEGREES_45 + elapsed * DEGREES_2_8125) & ANGLE_MASK;
        heart_zoom_out_position(heart, pose.yaw[false], &pose.x, &pose.y);
    }
    if (snap)
        sync_local_camera_pose(user, &pose);
    else
        set_local_camera_destination_pose(user, &pose);
}

/* one turn of it: `started`, the instance's first turn here; `ended_inum`, the instance that ended before this turn
   (else PI_Unset) */
static void local_instance_camera_turn(NetUserId user, TbBool started, unsigned char ended_inum)
{
    const struct UserState *ustate = get_user_state(user);
    /* the launcher's background: its director (world_attract.c) has the camera every turn. Before the heart zoom
       out moved here (stage 1b) it ran ahead of the director, which overwrote it; after it, the two took turns and the
       background's picture flipped between the battle and the heart for a second (2026-12-07) */
    const TbBool director = world_attract_active();
    /* A joined client can receive several turns at once. Finish the glide
       before its first wrapped camera packet goes back to the server. */
    if (ended_inum == PI_ZoomToPos && camera_move_needs_full_position())
    {
        local_state.camera.move_cam = NULL;
        set_local_camera_destination_position(user);
    }
    if ((ended_inum == PI_HeartZoomOut) && (ustate->prefs[UPref_FrontView] == 0) && !director)
        set_local_camera_destination_pose(user, &ustate->dungeon_camera);
    /* an instance's last step: single player took it in the instance's last turn, which is seen here already ended
       (2026-12-06: a joined game's zoom out stopped one step short of the dungeon view) */
    if ((ended_inum == PI_DirctCtLeave) || (ended_inum == PI_PsngrCtLeave))
        set_local_leave_creature_camera_at(user, player_instance_info[ended_inum].length_turns, false);
    if ((ended_inum == PI_DirctCtrl) || (ended_inum == PI_PsngrCtrl))
    {
        const struct Thing *thing = thing_get((ustate->influenced_thing_idx != 0) ? ustate->influenced_thing_idx : ustate->controlled_thing_idx);
        if ((ustate->prefs[UPref_FrontView] == 0) && thing_exists(thing))
            step_local_possession_camera(user, thing);
    }
    switch (ustate->instance_num)
    {
    case PI_DirctCtrl:
    case PI_PsngrCtrl:
    {
        if (started)
            record_local_possession_start(user);
        const struct Thing *thing = thing_get(ustate->influenced_thing_idx);
        if ((ustate->prefs[UPref_FrontView] == 0) && thing_exists(thing))
            step_local_possession_camera(user, thing);
        break;
    }
    case PI_DirctCtLeave:
    case PI_PsngrCtLeave:
    {
        /* from the turn before (the creature's view as left), towards this turn's step */
        const int32_t elapsed = player_instance_elapsed_turns(ustate, ustate->instance_num);
        if (started)
            set_local_leave_creature_camera_at(user, max(elapsed - 1, 0), true);
        set_local_leave_creature_camera_at(user, elapsed, false);
        break;
    }
    case PI_HeartZoomOut:
        if (!director)
            set_local_heart_zoom_out_camera(user, started);
        break;
    case PI_ZoomToPos:
        /* (a click on an event or a room in a list): the view moves there; its first step in this turn, as when the
           instance began before this turn's camera update (a joined client jumped there: the server's camera moved
           more than six slabs, which net_state.c followed, until 2026-12-07) */
        if (started && !is_observer_camera_active())
        {
            move_local_camera_to_position(ustate->zoom_to_pos_x, ustate->zoom_to_pos_y);
            if (camera_step_due && (local_state.camera.move_cam != NULL))
                step_local_camera_move();
        }
        break;
    default:
        break;
    }
}

/** local camera <- the canonical dungeon camera's place only; its zoom and turn stay this machine's (a creature asked
 *  about, followed: the server's zoom and turn are a round trip old on a joined client; the audit, 2026-12-07, finding 3) */
static void set_local_camera_destination_position(NetUserId user)
{
    if (!local_camera_follows_user_dungeon(user))
        return;
    const struct DungeonCamera *pose = displayed_dungeon_camera();
    const int dungeon_cam_indices[] = {CamIV_Isometric, CamIV_FrontView};
    for (int i = 0; i < 2; i++)
    {
        struct Camera *cam = &local_state.camera.destination[dungeon_cam_indices[i]];
        cam->mappos.x.val = pose->x;
        cam->mappos.y.val = pose->y;
        cam->velocity_x = 0;
        cam->velocity_y = 0;
    }
}

/* the camera cues of game logic, and a joined game's own (its view put where the server has its camera: a keyframe, a
   jump the server made) */
static void local_camera_cues(NetUserId user, const struct UserState *ustate)
{
    /* this machine's zoom before a resync puts the server's there: a KeepZoom jump keeps it (the audit, finding 6) */
    const int zoom_isometric = local_state.camera.destination[CamIV_Isometric].zoom;
    const int zoom_front = local_state.camera.destination[CamIV_FrontView].zoom;
    if (netstate_take_view_resync())
        sync_local_camera_pose(user, &ustate->dungeon_camera);
    if (cue_watch_user != user)
    {
        cue_watch_user = user;
        jump_watch_last = ustate->camera_jumps;
        heads_watch_last = ustate->camera_heads;
        return;
    }
    if (ustate->camera_jumps != jump_watch_last)
    {
        jump_watch_last = ustate->camera_jumps;
        switch (ustate->camera_jump_kind)
        {
        case CJmp_ZoomToPos:
            observer_camera_jump(coord_subtile(ustate->zoom_to_pos_x), coord_subtile(ustate->zoom_to_pos_y));
            break;
        case CJmp_KeepZoom:
        {
            struct DungeonCamera pose = ustate->dungeon_camera;
            if (zoom_isometric > 0)
                pose.zoom[false] = zoom_isometric;
            if (zoom_front > 0)
                pose.zoom[true] = zoom_front;
            sync_local_camera_pose(user, &pose);
            break;
        }
        default:
            sync_local_camera_pose(user, &ustate->dungeon_camera);
            break;
        }
    }
    if (ustate->camera_heads != heads_watch_last)
    {
        heads_watch_last = ustate->camera_heads;
        if ((ustate->work_state == PSt_CreatrInfo) || (ustate->work_state == PSt_CreatrInfoAll))
            set_local_camera_destination_position(user); /* (a creature asked about, followed: its place only) */
        else
            set_local_camera_destination(user);
    }
}

void local_screen_turns(NetUserId user, int turns)
{
    const struct UserState *ustate = get_user_state(user);
    if (user_state_invalid(ustate))
        return;
    if (turns > 0)
    {
        /* a change of view (taking a creature over, leaving it, the map): this machine's view, camera, sound and mouse
           for it, as set_user_view_type gave single player, which a joined client's streamed view change never ran
           (2026-12-07, the layer split's stage 2; the map's own fade is predicted at the key, front_input.c). First,
           so that an instance's camera (a leave's zoom out) starts from it */
        const unsigned short view = ustate->view_type;
        if (view != view_watch_last)
        {
            update_local_view(user, view_watch_last == PVT_MapScreen);
            view_watch_last = view;
        }
    }
    /* game logic's camera cues: where game logic snapped or set this machine's camera itself until stage 3 (a jump to
       the heart, a creature's turn, the observer's zoom); also while paused */
    local_camera_cues(user, ustate);
    if (turns > 0)
    {
        const unsigned char inum = ustate->instance_num;
        const TbBool changed = (inum != instance_watch_last);
        for (int i = 0; i < turns; i++)
        {
            local_instance_camera_turn(user, (i == 0) && changed, ((i == 0) && changed) ? instance_watch_last : (unsigned char)PI_Unset);
            if ((i == 0) && changed && ((inum == PI_DirctCtrl) || (inum == PI_PsngrCtrl)))
                instance_watch_recorded = ustate->influenced_thing_idx;
        }
        instance_watch_last = inum;
    }
    /* a Possession whose instance this machine never saw (a joined game's turns all in one burst): started all the same */
    const ThingIndex now = (get_user_view_type(user) == PVT_CreatureContrl) ? ustate->controlled_thing_idx : 0;
    if ((now != 0) && (now != instance_watch_recorded))
    {
        /* (not the heart zoom's: its spectator is no possession, nor drawn from behind; the audit, 2026-12-07, finding 2) */
        if ((ustate->instance_num != PI_HeartZoom) && (ustate->instance_num != PI_HeartZoomOut))
            record_local_possession_start(user);
        instance_watch_recorded = now;
    }
}

void set_local_camera_destination(NetUserId user)
{
    if (!local_camera_follows_user_dungeon(user)) {
        return;
    }
    apply_dungeon_camera(local_state.camera.destination);
    struct Thing *ctrltng = thing_get(get_user_state(user)->controlled_thing_idx);
    if (thing_exists(ctrltng)) {
        local_state.camera.destination[CamIV_FirstPerson].rotation_angle_x = ctrltng->move_angle_xy;
        local_state.camera.destination[CamIV_FirstPerson].rotation_angle_y = ctrltng->move_angle_z;
    }
}

static void sync_local_camera_leaving_map(const struct Packet *pckt)
{
    struct DungeonCamera pose = get_local_user_state()->dungeon_camera;
    /* the zoom, turn and tilt as this machine's view has them: a touch pinch or twist (Android) changes only the local
       camera, and taking them from the user's camera here undid the pinch every time the map was left (2026-11-08) */
    pose.zoom[false] = local_state.camera.destination[CamIV_Isometric].zoom;
    pose.zoom[true] = local_state.camera.destination[CamIV_FrontView].zoom;
    pose.yaw[false] = local_state.camera.destination[CamIV_Isometric].rotation_angle_x;
    pose.yaw[true] = local_state.camera.destination[CamIV_FrontView].rotation_angle_x;
    pose.pitch = local_state.camera.destination[CamIV_Isometric].rotation_angle_y;
    if (pckt->action == PckA_ZoomFromMap)
    {
        set_view_position(&pose.x, &pose.y, subtile_coord_center(pckt->actn_par1), subtile_coord_center(pckt->actn_par2));
        pose.yaw[false] = 0;
        pose.yaw[true] = 0;
    }
    sync_local_camera_pose(get_my_user(), &pose);
}

void update_local_view_prediction(const struct Packet *pckt)
{
    const TbBool on_map = (get_local_view_type() == PVT_MapScreen);
    if (pckt->action == PckA_ZoomFromMap) {
        local_state.camera.move_cam = NULL;
    }
    if (pckt->action == PckA_SaveViewType && pckt->actn_par1 == PVT_MapScreen) {
        start_local_map_fade(PVT_MapScreen);
        local_state.view_type = PVT_MapScreen;
        toggle_status_menu(0);
    } else if ((pckt->action == PckA_LoadViewType && pckt->actn_par1 == PVT_DungeonTop)
            || (pckt->action == PckA_ZoomFromMap && pckt->actn_par3 == 0)) {
        local_state.view_type = PVT_DungeonTop;
        toggle_status_menu(local_state.show_panel);
        if (on_map) {
            sync_local_camera_leaving_map(pckt);
            start_local_map_fade(PVT_DungeonTop);
        }
    }
}

struct Packet *get_observer_camera_packet(void)
{
    return &observer_camera_packet;
}

TbBool is_observer_camera_active(void)
{
    return local_state.observer_camera_active;
}

void enter_observer_camera(void)
{
    if (is_observer_camera_active() || !local_state.camera.ready) {
        return;
    }
    int32_t cam_idx = CamIV_Isometric;
    if (get_local_user_state()->prefs[UPref_FrontView] != 0) {
        cam_idx = CamIV_FrontView;
    }
    struct Camera cams[CamIV_EndList];
    memcpy(cams, local_state.camera.destination, sizeof(cams));
    apply_dungeon_camera(cams);
    sync_camera_state(cam_idx, &cams[cam_idx]);
    local_state.camera.move_cam = NULL;
    memset(&observer_camera_packet, 0, sizeof(observer_camera_packet));
    local_state.observer_camera_active = true;
    local_state.observer_camera_view_type = PVT_DungeonTop;
    local_state.observer_camera_idx = cam_idx;
    observer_update_vision();
}

void return_to_player_camera(void)
{
    clicked_on_small_map = 0;
    grabbed_small_map = 0;
    if (local_state.observer_camera_active && local_state.observer_camera_view_type != PVT_DungeonTop) {
        set_observer_camera_view(PVT_DungeonTop);
    }
    local_state.observer_camera_active = false;
    if (observer_is_active()) {
        local_observer_user_state.view_type = PVT_None;
        observer_update_view();
        observer_store_packets(NULL);
    }
    init_local_cameras(get_my_player());
}

void set_observer_camera_view(unsigned char view_type)
{
    if (!is_observer_camera_active()) {
        return;
    }
    if (view_type != PVT_DungeonTop && view_type != PVT_MapScreen) {
        return;
    }
    local_state.camera.move_cam = NULL;
    memset(&observer_camera_packet, 0, sizeof(observer_camera_packet));
    local_state.camera_movement_x = 0.0f;
    local_state.camera_movement_y = 0.0f;
    local_state.observer_camera_view_type = view_type;
    toggle_status_menu(view_type == PVT_DungeonTop && local_state.show_gui);
    setup_engine_window(0, 0, MyScreenWidth, MyScreenHeight);
}

void fade_observer_camera_view(unsigned char view_type)
{
    if (is_observer_camera_active() && (local_state.observer_camera_view_type != view_type)) {
        start_local_map_fade(view_type);
    }
    set_observer_camera_view(view_type);
}

void observer_camera_jump(MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    if (!is_observer_camera_active()) {
        return;
    }
    struct Packet jump;
    memset(&jump, 0, sizeof(jump));
    jump.action = PckA_ZoomFromMap;
    jump.actn_par1 = stl_x;
    jump.actn_par2 = stl_y;
    process_camera_action(local_state.camera.destination, &jump);
    memcpy(local_state.camera.previous, local_state.camera.destination, sizeof(local_state.camera.previous));
    memcpy(local_state.camera.current, local_state.camera.destination, sizeof(local_state.camera.current));
    fade_observer_camera_view(PVT_DungeonTop);
}

static unsigned char get_local_user_view_type(NetUserId user)
{
    if (!is_local_user(user)) {
        return get_user_view_type(user);
    }
    if (get_local_map_fade() == PVT_MapFadeIn) {
        return PVT_DungeonTop;
    }
    if (is_observer_camera_active()) {
        return local_state.observer_camera_view_type;
    }
    if (local_state.view_type == PVT_None) {
        return get_user_view_type(user);
    }
    if (local_state.view_type == PVT_MapScreen || get_user_view_type(user) == PVT_MapScreen) {
        return local_state.view_type;
    }
    return get_user_view_type(user);
}

unsigned char get_local_view_type(void)
{
    return get_local_user_view_type(get_my_user());
}

unsigned char get_displayed_view_type(void)
{
    const NetUserId user = get_displayed_user();
    if (is_local_user(user))
        return get_local_view_type();
    return get_user_view_type(user);
}

static int get_local_active_camera_index(void)
{
    return get_local_active_camera() - local_state.camera.current;
}

struct Camera* get_local_active_camera(void)
{
    const NetUserId user = get_my_user();
    if (!local_state.camera.ready) {
        return &local_state.camera.current[get_user_active_camera_index(user)];
    }
    const unsigned char view_type = get_local_user_view_type(user);
    if (view_type == PVT_MapScreen) {
        return &local_state.camera.current[CamIV_Parchment];
    }
    if (is_observer_camera_active()) {
        return &local_state.camera.current[local_state.observer_camera_idx];
    }
    if (view_type == PVT_DungeonTop && get_user_view_type(user) == PVT_MapScreen) {
        return get_local_dungeon_camera();
    }
    return &local_state.camera.current[get_user_active_camera_index(user)];
}

static struct Camera *get_local_dungeon_camera(void)
{
    return &local_state.camera.current[(get_local_user_state()->prefs[UPref_FrontView] != 0) ? CamIV_FrontView : CamIV_Isometric];
}
/******************************************************************************/
#ifdef __cplusplus
}
#endif
