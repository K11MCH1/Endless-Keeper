/******************************************************************************/
// Free implementation of the Dungeon Keeper strategy game.
/******************************************************************************/
/** @file possession_view.c
 *     Endless Keeper: the crosshair of third-person Possession, and its test switch.
 * @par Purpose:
 *     Draws where the possessed creature's attacks and spells go while the camera sits behind it (the user,
 *     2026-11-28: "Camera behind the creature. Crosshair for aiming."): the point its aim (yaw and pitch from its shot
 *     origin, as thing_fire_shot fires without a target) first meets rock, and the creature the game would pick as the
 *     target (find_possession_target, by yaw, as the packet's target and the server pick it) with corner marks.
 *     Drawing only: nothing here changes the game.
 * @par Comment:
 *     None.
 * @author   Endless Keeper
 * @date     28 Nov 2026
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "possession_view.h"
#include "bflib_planar.h"
#include "bflib_vidraw.h"
#include "config_creature.h"
#include "creature_control.h"
#include "creature_instances.h"
#include "engine_camera.h"
#include "engine_render.h"
#include "game_legacy.h"
#include "local_camera.h"
#include "local_possession.h"
#include "player_data.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "vidfade.h"
#include "vidmode.h"
#include "bflib_keybrd.h"
#include "config.h"
#include "dungeon_data.h"
#include "net_game.h"
#include "scrcapt.h"
#include "keeperfx.hpp"
#include "player_instances.h"
#include "thing_navigate.h"
#include "map_blocks.h"
#include "bflib_datetm.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
/* the crosshair last drawn, for the test switch's log */
static int32_t last_cross_x;
static int32_t last_cross_y;
static ThingIndex last_cross_target;

/* how far the aim is followed to rock: past this the crosshair is the aim's far point */
#define CROSSHAIR_AIM_STEP 32
#define CROSSHAIR_AIM_STEPS 96

/** Where the aim meets rock (or its far point), smoothly. project_point_to_wall_on_angle marches whole steps of 32 with
 *  the step's x/y/z rounded to whole units, so the line could only turn in ~2 degree notches and the point only stop on
 *  a step: the crosshair moved in a grid (the user, 2026-12-06). Here the direction is kept exact, and the last step is
 *  halved down to the boundary. Test switch KFX_CROSSHAIR_OLD=1: the marched point, for comparing. */
static void crosshair_trace(const struct Coord3d *origin, struct Coord3d *hit, int32_t yaw, int32_t pitch)
{
    static int old = -1;
    if (old < 0)
        old = (getenv("KFX_CROSSHAIR_OLD") != NULL) ? 1 : 0;
    if (old)
    {
        project_point_to_wall_on_angle(origin, hit, yaw, pitch, CROSSHAIR_AIM_STEP, CROSSHAIR_AIM_STEPS);
        return;
    }
    const long len = 1L << 16;
    const double ux = (double)distance_with_angle_to_coord_x(len, yaw) / (double)len;
    const double uy = (double)distance_with_angle_to_coord_y(len, yaw) / (double)len;
    const double uz = (double)distance_with_angle_to_coord_z(len, pitch) / (double)len;
    /* (x/y and z each from the whole length, as the march takes them: the same line, unrounded) */
    struct Coord3d pos = *origin;
    double free_t = 0.0;
    double solid_t = -1.0;
    for (long n = 0; n <= CROSSHAIR_AIM_STEPS; n++)
    {
        const double t = (double)n * CROSSHAIR_AIM_STEP;
        pos.x.val = (MapCoord)((double)origin->x.val + ux * t);
        pos.y.val = (MapCoord)((double)origin->y.val + uy * t);
        pos.z.val = (MapCoord)((double)origin->z.val + uz * t);
        if (point_in_map_is_solid(&pos))
        {
            solid_t = t;
            break;
        }
        free_t = t;
    }
    double t = free_t;
    if (solid_t > 0.0)
    {
        for (int i = 0; i < 8; i++)
        {
            const double mid = (free_t + solid_t) / 2.0;
            pos.x.val = (MapCoord)((double)origin->x.val + ux * mid);
            pos.y.val = (MapCoord)((double)origin->y.val + uy * mid);
            pos.z.val = (MapCoord)((double)origin->z.val + uz * mid);
            if (point_in_map_is_solid(&pos))
                solid_t = mid;
            else
                free_t = mid;
        }
        t = solid_t;
    }
    hit->x.val = (MapCoord)((double)origin->x.val + ux * t);
    hit->y.val = (MapCoord)((double)origin->y.val + uy * t);
    hit->z.val = (MapCoord)((double)origin->z.val + uz * t);
}

/** The shot origin of thing_fire_shot for a creature (its shot_shift, grown with its level), at the drawn place. */
static void crosshair_shot_origin(const struct Thing *creatng, const struct CreatureControl *cctrl, const struct Coord3d *drawn,
    int32_t yaw, struct Coord3d *pos)
{
    const int32_t grow = game.conf.crtr_conf.exp.size_increase_on_exp * creature_size_exp_level(cctrl->exp_level);
    const int32_t shift_x = cctrl->shot_shift_x + (cctrl->shot_shift_x * grow) / 100;
    const int32_t shift_y = cctrl->shot_shift_y + (cctrl->shot_shift_y * grow) / 100;
    const int32_t shift_z = cctrl->shot_shift_z + (cctrl->shot_shift_z * grow) / 100;
    (void)creatng;
    *pos = *drawn;
    pos->x.val += distance_with_angle_to_coord_x(shift_x, yaw + DEGREES_90);
    pos->y.val += distance_with_angle_to_coord_y(shift_x, yaw + DEGREES_90);
    pos->x.val += distance_with_angle_to_coord_x(shift_y, yaw);
    pos->y.val += distance_with_angle_to_coord_y(shift_y, yaw);
    pos->z.val += shift_z;
}

static void crosshair_box(long x, long y, long w, long h, TbPixel colour)
{
    if ((w > 0) && (h > 0)) {
        LbDrawBox(x / pixel_size, y / pixel_size, (w + pixel_size - 1) / pixel_size, (h + pixel_size - 1) / pixel_size, colour);
    }
}

/** A bar with a dark edge one unit round it, so it shows on bright and dark ground alike. */
static void crosshair_bar(long x, long y, long w, long h, long edge, TbPixel colour)
{
    crosshair_box(x - edge, y - edge, w + 2 * edge, h + 2 * edge, colours[0][0][0]);
    crosshair_box(x, y, w, h, colour);
}

/** A filled disc of radius r round (cx, cy), drawn as one-pixel rows. */
static void crosshair_disc(long cx, long cy, long r, TbPixel colour)
{
    long half = r;
    for (long dy = 0; dy <= r; dy++)
    {
        while ((half > 0) && (half * half + dy * dy > r * r)) {
            half--;
        }
        crosshair_box(cx - half, cy - dy, 2 * half + 1, 1, colour);
        if (dy != 0) {
            crosshair_box(cx - half, cy + dy, 2 * half + 1, 1, colour);
        }
    }
}

/** The crosshair: a dot with a dark rim, so it shows on bright and dark ground alike (the user, 2026-12-03: "make the
    Crosshair a dot instead"). */
static void draw_crosshair_dot(long cx, long cy, long unit, TbPixel colour)
{
    const long r = max(3, unit * 2); /* the user, 2026-12-04: "slightly bigger" (was 1.5 units) */
    const long edge = max(1, unit / 2);
    crosshair_disc(cx, cy, r + edge, colours[0][0][0]);
    crosshair_disc(cx, cy, r, colour);
}

/** Corner marks round the creature the aim picks. */
static void draw_target_marks(long cx, long cy, long half, long unit, TbPixel colour)
{
    const long len = 4 * unit;
    const long thick = unit;
    const long edge = max(1, unit / 2);
    for (int sx = -1; sx <= 1; sx += 2)
    {
        for (int sy = -1; sy <= 1; sy += 2)
        {
            const long corner_x = cx + sx * half;
            const long corner_y = cy + sy * half;
            crosshair_bar((sx < 0) ? corner_x : corner_x - len, (sy < 0) ? corner_y : corner_y - thick, len, thick, edge, colour);
            crosshair_bar((sx < 0) ? corner_x : corner_x - thick, (sy < 0) ? corner_y : corner_y - len, thick, len, edge, colour);
        }
    }
}

/** The target the creature's active attack or spell would take: none for a spell on itself. */
static ThingIndex crosshair_target(struct Thing *viewtng, const struct CreatureControl *cctrl, int32_t yaw)
{
    const CrInstance inst_id = cctrl->active_instance_id;
    if (inst_id == CrInst_NULL) {
        return 0;
    }
    const struct InstanceInfo *inst_inf = creature_instance_info_get(inst_id);
    if (flag_is_set(inst_inf->instance_property_flags, InstPF_SelfBuff) && !flag_is_set(inst_inf->instance_property_flags, InstPF_RangedBuff)) {
        return 0;
    }
    return find_possession_target(viewtng, inst_id, yaw);
}

/** Test switch KFX_CROSSHAIR_LOG=1: every 5 s, how smoothly the crosshair moved over the frames drawn (its place from the
 *  middle of the view): frames, the mean and largest change of its step from one frame to the next ("jerk", in pixels; an
 *  even sweep stays near 0), frames whose step was over 4 pixels off the last one, and frames it stood still while the
 *  view turned. With KFX_POSSESS_LOOKTEST turning the view steadily. */
static void crosshair_log_frame(long dx, long dy, int32_t yaw, int32_t pitch, const struct Coord3d *hit)
{
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_CROSSHAIR_LOG") != NULL) ? 1 : 0;
    if (!on)
        return;
    static struct {
        TbBool have, have_step;
        long x, y, sx, sy;
        int32_t yaw, pitch;
        long frames, steps, still;
        double jerk, jerk_max;
        int64_t report_ns;
    } cl;
    const int64_t now = get_time_tick_ns();
    if (cl.report_ns == 0)
        cl.report_ns = now;
    if (cl.have)
    {
        const long stx = dx - cl.x;
        const long sty = dy - cl.y;
        const TbBool turned = (yaw != cl.yaw) || (pitch != cl.pitch);
        if (cl.have_step)
        {
            const double j = sqrt((double)((stx - cl.sx) * (stx - cl.sx) + (sty - cl.sy) * (sty - cl.sy)));
            cl.jerk += j;
            if (j > cl.jerk_max)
                cl.jerk_max = j;
            if (j > 4.0)
                cl.steps++;
            cl.frames++;
        }
        if (turned && (stx == 0) && (sty == 0))
            cl.still++;
        cl.sx = stx;
        cl.sy = sty;
        cl.have_step = true;
    }
    cl.x = dx;
    cl.y = dy;
    cl.yaw = yaw;
    cl.pitch = pitch;
    cl.have = true;
    if ((now - cl.report_ns >= 5000000000LL) && (cl.frames > 0))
    {
        SYNCLOG("Crosshair log: %ld frames, jerk mean %.2f max %.1f px, %ld steps over 4 px, %ld still while turning; now %ld,%ld from the middle, hit %d,%d,%d",
            cl.frames, cl.jerk / (double)cl.frames, cl.jerk_max, cl.steps, cl.still, dx, dy,
            (int)hit->x.val, (int)hit->y.val, (int)hit->z.val);
        cl.frames = cl.steps = cl.still = 0;
        cl.jerk = cl.jerk_max = 0.0;
        cl.report_ns = now;
    }
}

static void wall_test_frame(void);
void draw_possession_crosshair(void)
{
    wall_test_frame(); /* (KFX_POSSESS_WALLTEST) */
    if (!local_possession_third_person() || (get_local_view_type() != PVT_CreatureContrl)) {
        return;
    }
    struct Thing *thing = thing_get(get_local_user_state()->controlled_thing_idx);
    if (!thing_is_creature(thing)) {
        return;
    }
    const struct CreatureControl *cctrl = get_local_creature_control(thing);
    struct Thing *viewtng = get_local_possession_view(thing);
    const struct Camera *cam = get_local_active_camera();
    /* the camera keeps the look the creature turns to: its yaw and pitch are the aim */
    const int32_t yaw = cam->rotation_angle_x;
    const int32_t pitch = cam->rotation_angle_y;
    const struct ThingInterpolateResult drawn = interpolate_thing(thing);
    struct Coord3d origin;
    crosshair_shot_origin(thing, cctrl, &drawn.mappos, yaw, &origin);
    struct Coord3d hit;
    crosshair_trace(&origin, &hit, yaw, pitch);

    const long unit = max(1, (long)MyScreenHeight / 360);
    int32_t cx = local_state.engine_window_x + local_state.engine_window_width / 2;
    int32_t cy = local_state.engine_window_y + local_state.engine_window_height / 2;
    int32_t sx;
    int32_t sy;
    if (map_to_screen_in_front(&hit, &sx, &sy)) {
        cx = sx;
        cy = sy;
    }
    TbPixel colour = colours[15][15][15];
    const ThingIndex target_idx = crosshair_target(viewtng, cctrl, yaw);
    struct Thing *target = thing_get(target_idx);
    if ((target_idx != 0) && thing_exists(target))
    {
        /* the game aims at it, not along the line: marks round it and the crosshair turns red */
        colour = colours[15][3][3];
        const struct ThingInterpolateResult tdrawn = interpolate_thing(target);
        struct Coord3d mid = tdrawn.mappos;
        mid.z.val += target->clipbox_size_z / 2;
        struct Coord3d top = tdrawn.mappos;
        top.z.val += target->clipbox_size_z;
        int32_t tx;
        int32_t ty;
        int32_t top_x;
        int32_t top_y;
        if (map_to_screen_in_front(&mid, &tx, &ty) && map_to_screen_in_front(&top, &top_x, &top_y))
        {
            const long half = max(6 * unit, (long)abs(ty - top_y) + 2 * unit);
            draw_target_marks(tx, ty, half, unit, colour);
        }
    }
    draw_crosshair_dot(cx, cy, unit, colour);
    crosshair_log_frame(cx - (local_state.engine_window_x + local_state.engine_window_width / 2),
        cy - (local_state.engine_window_y + local_state.engine_window_height / 2), yaw, pitch, &hit);
    last_cross_x = cx;
    last_cross_y = cy;
    last_cross_target = target_idx;
}

static void possess_view_test_log(const char *what, const struct Thing *thing)
{
    const struct Camera *cam = get_local_active_camera();
    SYNCLOG("POSSESS_VIEW: %s: third=%d creature (%d,%d,%d) camera (%d,%d,%d) back %d (reach %d/1024) yaw %d pitch %d; crosshair (%d,%d) of window (%d,%d %dx%d), target %d",
        what, (int)local_possession_view(), (int)thing->mappos.x.val, (int)thing->mappos.y.val, (int)thing->mappos.z.val,
        (int)cam->mappos.x.val, (int)cam->mappos.y.val, (int)cam->mappos.z.val,
        (int)get_2d_distance(&thing->mappos, &cam->mappos), (int)local_state.camera.third_person_reach, (int)cam->rotation_angle_x, (int)cam->rotation_angle_y,
        (int)last_cross_x, (int)last_cross_y, (int)local_state.engine_window_x, (int)local_state.engine_window_y,
        (int)local_state.engine_window_width, (int)local_state.engine_window_height, (int)last_cross_target);
}

static void possess_view_test_shot(const char *name)
{
    char fname[64];
    snprintf(fname, sizeof(fname), "scrshots/%s.%s", name, (screenshot_format == 1) ? "png" : "bmp");
    SYNCLOG("POSSESS_VIEW: screenshot %s: %d", fname, (int)take_screenshot(fname));
}

/* Test switch KFX_POSSESS_VIEW_TEST=T[,MODEL] (single player only): at T player 0 gets a MODEL (default TROLL) 6 subtiles from its
   Heart and takes it over in third person, with a hostile Archer 5 subtiles ahead of it; T+10 screenshot tp_target (the
   Archer marked if the aim picks it), T+60 its first attack and T+62 screenshot tp_swipe, T+80 screenshot
   tp_third (crosshair, the Archer marked if the aim picks it), then tp_third_up / tp_third_down (looking fully up and
   down); T+112 C (farther behind), screenshots tp_far, tp_far_up, tp_far_down; T+144 C (farthest behind), tp_farthest,
   tp_farthest_up, tp_farthest_down; T+176 C (first person), T+186 screenshot tp_first, T+190 C (behind), S (walking
   backwards) held T+190..T+330 so the camera meets a wall behind, T+340 screenshot tp_wall, T+350 C (farther behind),
   T+362 screenshot tp_wall_far, T+370 C (farthest behind), T+382 screenshot tp_wall_farthest, T+410 the game quits.
   "POSSESS_VIEW:" lines give the camera and crosshair at each step. */
/* Test switch KFX_POSSESS_WALLTEST=T[,MODEL] (2026-12-16, single player; the user's videos of the view going inside the
   walls in first-person Possession when the creature walks against them): at T player 0 gets a MODEL (default IMP) 6
   subtiles east of its Heart and takes it over in first person; then it walks against the walls: east (T+10), 30
   degrees left of east (T+90), 60 degrees right of east (T+170), north (T+250), and stands against the wall turning
   round (T+330); the game quits at T+420. Every turn "WALLTEST:" logs the creature, the eye and how near rock is to
   each (the nearest solid point round them, level with the eye: 0 = in rock); every drawn frame is measured too (the
   drawn eye), and every 20 turns the frames' nearest rock is logged; the first four frames nearer rock than 40 are
   saved as screenshots wt_near_N. */
static long wall_test_at = -2;
static int wall_test_frames = 0, wall_test_near32 = 0, wall_test_near64 = 0, wall_test_in_rock = 0, wall_test_min = 9999;
static int wall_test_shots = 0;

/** How near rock is to pos, level with it: the nearest of 16 directions' first solid point, out to 256; 0 in rock. */
static int wall_test_clearance(const struct Coord3d *pos)
{
    if (point_in_map_is_solid(pos))
        return 0;
    for (int r = 4; r <= 256; r += 4)
        for (int d = 0; d < 16; d++)
        {
            const double a = (double)d * 3.14159265358979 / 8.0;
            struct Coord3d q = *pos;
            q.x.val += (MapCoordDelta)(r * cos(a));
            q.y.val += (MapCoordDelta)(r * sin(a));
            if (point_in_map_is_solid(&q))
                return r;
        }
    return 9999;
}

/** Each drawn frame in Possession while the wall test runs: the drawn eye's nearness to rock. */
static void wall_test_frame(void)
{
    if ((wall_test_at < 0) || ((long)get_gameturn() < wall_test_at + 2))
        return;
    const struct Camera *cam = get_local_active_camera();
    if (cam == NULL)
        return;
    const int c = wall_test_clearance(&cam->mappos);
    wall_test_frames++;
    if (c < 64)
        wall_test_near64++;
    if (c < 32)
        wall_test_near32++;
    if (c == 0)
        wall_test_in_rock++;
    if (c < wall_test_min)
        wall_test_min = c;
    if ((c < 40) && (wall_test_shots < 4))
    {
        char name[32];
        snprintf(name, sizeof(name), "wt_near_%d", wall_test_shots++);
        SYNCLOG("WALLTEST: frame turn %lu: the drawn eye (%d,%d,%d) %d from rock", (unsigned long)get_gameturn(),
            (int)cam->mappos.x.val, (int)cam->mappos.y.val, (int)cam->mappos.z.val, c);
        possess_view_test_shot(name);
    }
}

static void possession_wall_test_turn(void)
{
    static ThingIndex idx = 0;
    static char model_name[32] = "IMP";
    if (wall_test_at == -2)
    {
        const char *v = getenv("KFX_POSSESS_WALLTEST");
        wall_test_at = (v != NULL) ? atol(v) : -1;
        const char *comma = (v != NULL) ? strchr(v, ',') : NULL;
        if (comma != NULL)
            snprintf(model_name, sizeof(model_name), "%s", comma + 1);
    }
    const long t = (long)get_gameturn();
    if ((wall_test_at < 0) || (t < wall_test_at) || (t > wall_test_at + 420) || network_is_active())
        return;
    const long k = t - wall_test_at;
    struct Thing *thing = thing_get(idx);
    if (k == 0)
    {
        struct Thing *heart = get_player_soul_container(PLAYER0);
        const ThingModel model = get_id(creature_desc, model_name);
        if (!thing_exists(heart) || (model <= 0))
        {
            SYNCLOG("WALLTEST: no heart or no creature %s", model_name);
            wall_test_at = -1;
            return;
        }
        struct Coord3d pos = heart->mappos;
        pos.x.val += 6 * COORD_PER_STL;
        pos.z.val = 0;
        thing = create_creature(&pos, model, PLAYER0);
        if (!thing_exists(thing))
        {
            wall_test_at = -1;
            return;
        }
        move_thing_in_map(thing, &pos);
        thing->move_angle_xy = ANGLE_EAST;
        idx = thing->index;
        local_state.camera.third_person = PossV_FirstPerson;
        local_state.camera.third_person_chosen = true;
        SYNCLOG("WALLTEST: taking over %s index %d: %d", thing_model_name(thing), (int)thing->index,
            (int)control_creature_as_controller(get_my_user(), thing));
        return;
    }
    if (!thing_exists(thing))
        return;
    /* the look: where it walks */
    int32_t yaw = -1;
    if ((k >= 10) && (k < 90))
        yaw = ANGLE_EAST;
    else if ((k >= 90) && (k < 170))
        yaw = (ANGLE_EAST - 171) & ANGLE_MASK;
    else if ((k >= 170) && (k < 250))
        yaw = (ANGLE_EAST + 341) & ANGLE_MASK;
    else if ((k >= 250) && (k < 330))
        yaw = ANGLE_NORTH;
    else if ((k >= 330) && (k < 410))
        yaw = (ANGLE_NORTH + (k - 330) * 26) & ANGLE_MASK;
    if (yaw >= 0)
    {
        local_state.camera.first_person_look_yaw = yaw;
        local_state.camera.first_person_look_pitch = 0;
        local_state.camera.first_person_look_pending = true;
    }
    lbKeyOn[KC_W] = ((k >= 10) && (k < 330)) ? 1 : 0;
    {
        const struct Camera *cam = &local_state.camera.destination[CamIV_FirstPerson];
        struct Coord3d eye_level = thing->mappos;
        eye_level.z.val = cam->mappos.z.val;
        SYNCLOG("WALLTEST: turn %ld yaw %d: creature (%d,%d,%d) rock %d; eye (%d,%d,%d) rock %d, %d from the creature",
            k, (int)thing->move_angle_xy, (int)thing->mappos.x.val, (int)thing->mappos.y.val, (int)thing->mappos.z.val,
            wall_test_clearance(&eye_level), (int)cam->mappos.x.val, (int)cam->mappos.y.val, (int)cam->mappos.z.val,
            wall_test_clearance(&cam->mappos), (int)get_2d_distance(&thing->mappos, &cam->mappos));
    }
    if ((k % 20) == 0)
    {
        SYNCLOG("WALLTEST: frames %d: nearest rock %d; nearer than 64: %d, nearer than 32: %d, in rock: %d",
            wall_test_frames, wall_test_min, wall_test_near64, wall_test_near32, wall_test_in_rock);
        wall_test_frames = wall_test_near64 = wall_test_near32 = wall_test_in_rock = 0;
        wall_test_min = 9999;
    }
    if (k == 420)
    {
        SYNCLOG("WALLTEST: done");
        quit_game = 1;
        exit_keeper = 1;
    }
}

void possession_view_test_turn(void)
{
    possession_wall_test_turn();
    static long at = -2;
    static ThingIndex idx = 0;
    static char model_name[32] = "TROLL";
    if (at == -2)
    {
        const char *v = getenv("KFX_POSSESS_VIEW_TEST");
        at = (v != NULL) ? atol(v) : -1;
        const char *comma = (v != NULL) ? strchr(v, ',') : NULL;
        if (comma != NULL) {
            snprintf(model_name, sizeof(model_name), "%s", comma + 1);
        }
    }
    const long t = (long)get_gameturn();
    if ((at < 0) || (t < at) || (t > at + 530) || network_is_active())
        return;
    const long k = t - at;
    struct Thing *thing = thing_get(idx);
    if (k == 0)
    {
        struct Thing *heart = get_player_soul_container(PLAYER0);
        const ThingModel model = get_id(creature_desc, model_name);
        if (!thing_exists(heart) || (model <= 0))
        {
            SYNCLOG("POSSESS_VIEW: no heart or no creature %s", model_name);
            at = -1;
            return;
        }
        struct Coord3d pos = heart->mappos;
        pos.x.val += 6 * COORD_PER_STL;
        pos.z.val = 0;
        thing = create_creature(&pos, model, PLAYER0);
        if (!thing_exists(thing))
        {
            at = -1;
            return;
        }
        move_thing_in_map(thing, &pos);
        thing->move_angle_xy = ANGLE_EAST;
        idx = thing->index;
        local_state.camera.third_person = PossV_Behind;
        local_state.camera.third_person_chosen = true;
        SYNCLOG("POSSESS_VIEW: taking over %s index %d: %d", thing_model_name(thing), (int)thing->index,
            (int)control_creature_as_controller(get_my_user(), thing));
        struct Coord3d epos = pos;
        epos.x.val += 5 * COORD_PER_STL;
        const ThingModel archer = get_id(creature_desc, "ARCHER");
        struct Thing *enemy = (archer > 0) ? create_creature(&epos, archer, PLAYER_GOOD) : INVALID_THING;
        if (thing_exists(enemy)) {
            move_thing_in_map(enemy, &epos);
            SYNCLOG("POSSESS_VIEW: archer index %d at (%d,%d)", (int)enemy->index, (int)epos.x.val, (int)epos.y.val);
        }
        return;
    }
    if (!thing_exists(thing))
        return;
    if ((k % 20) == 0)
        possess_view_test_log("turn", thing);
    {
        /* test switch KFX_POSSESS_SPIN=D (with this test): from T+196 to T+330 the creature turns D degrees a turn, so
           the camera sweeps round (the dynamic lights' sizes as the view turns, 2026-12-04) */
        static int spin = -1;
        if (spin < 0)
        {
            const char *sv = getenv("KFX_POSSESS_SPIN");
            spin = (sv != NULL) ? (atoi(sv) * 2048 / 360) : 0;
        }
        if ((spin > 0) && (k >= 196) && (k <= 330))
            thing->move_angle_xy = (thing->move_angle_xy + spin) & ANGLE_MASK;
    }
    if (k == 10)
        possess_view_test_shot("tp_target");
    if (k == 60)
    {
        /* the creature's first attack, for the swipe drawn behind it (smaller than in first person) */
        const CrInstance inst = creature_instance_get_available_id_for_pos(thing, 0);
        if (inst > 0)
            set_creature_instance(thing, inst, 0, 0);
    }
    if (k == 62)
        possess_view_test_shot("tp_swipe");
    /* each behind view in the open: level, looking fully up (the camera drops behind, towards the floor) and fully
       down (it rises); C goes round: behind (T+80) -> farther behind (T+112) -> farthest behind (T+144) -> first person
       (T+176) -> behind (T+190); backed up to a wall: farther (T+350) -> farthest (T+370) */
    static const char *const view_shots[3] = {"tp_third", "tp_far", "tp_farthest"};
    for (int v = 0; v < 3; v++)
    {
        const long vat = 80 + 32 * v; /* 80, 112, 144 */
        char name[32];
        if ((v > 0) && (k == vat))
            toggle_local_possession_view();
        if (k == vat + 12 - 12 * (v == 0))
            possess_view_test_shot(view_shots[v]);
        if ((k == vat + 14) || (k == vat + 22) || (k == vat + 30))
        {
            /* the possession's pitch limit is 227 either way (clamp_first_person_pitch) */
            const int32_t pitch = (k == vat + 14) ? 227 : ((k == vat + 22) ? (ANGLE_MASK - 227 + 1) : 0);
            local_state.camera.first_person_look_pitch = pitch;
            local_state.camera.first_person_look_pending = true;
            local_state.camera.destination[CamIV_FirstPerson].rotation_angle_y = pitch;
        }
        if ((k == vat + 20) || (k == vat + 28))
        {
            possess_view_test_log((k == vat + 20) ? "up" : "down", thing);
            snprintf(name, sizeof(name), "%s_%s", view_shots[v], (k == vat + 20) ? "up" : "down");
            possess_view_test_shot(name);
        }
    }
    if ((k == 176) || (k == 190) || (k == 350) || (k == 370))
        toggle_local_possession_view();
    if (k == 186)
        possess_view_test_shot("tp_first");
    if ((k >= 190) && (k < 330))
        lbKeyOn[KC_S] = 1;
    else if (k == 330)
        lbKeyOn[KC_S] = 0;
    if (k == 340)
        possess_view_test_shot("tp_wall");
    if (k == 362)
        possess_view_test_shot("tp_wall_far");
    if (k == 382)
        possess_view_test_shot("tp_wall_farthest");
    {
        /* test switch KFX_POSSESS_LEAVE (with this test, 2026-12-05): T+395 the creature is left, T+420 and T+440
           screenshots tp_left_a / tp_left_b of the dungeon view after it (the water once lost its shader there), and
           the game quits at T+450 */
        static int leave = -1;
        if (leave < 0)
            leave = (getenv("KFX_POSSESS_LEAVE") != NULL);
        if (leave)
        {
            if (k == 395)
            {
                /* (as the DirectCtrlExit packet does) */
                struct UserState *ustate = get_user_state(get_my_user());
                ustate->influenced_thing_idx = thing->index;
                ustate->influenced_thing_creation = thing->creation_turn;
                set_user_instance(get_my_user(), PI_DirctCtLeave, 0);
            }
            if (k == 420)
                possess_view_test_shot("tp_left_a");
            if (k == 440)
                possess_view_test_shot("tp_left_b");
            /* then the Full map and back (M), as the user did to get the water back: T+520 screenshot tp_left_map */
            if ((k == 450) || (k == 490))
                lbKeyOn[KC_M] = 1;
            else if ((k == 452) || (k == 492))
                lbKeyOn[KC_M] = 0;
            if (k == 470)
                possess_view_test_shot("tp_map");
            if (k == 520)
                possess_view_test_shot("tp_left_map");
            if (k < 530)
                return;
        }
    }
    if ((k == 410) || (k == 530))
    {
        SYNCLOG("POSSESS_VIEW: done");
        quit_game = 1;
        exit_keeper = 1;
    }
}
/******************************************************************************/
#ifdef __cplusplus
}
#endif
