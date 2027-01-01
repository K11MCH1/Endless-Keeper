/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file frontmenu_ingame_map.c
 *     Map on in-game GUI panel drawing and support functions.
 * @par Purpose:
 *     On-screen drawing of the map area in GUI panel.
 * @par Comment:
 *     None.
 * @author   Tomasz Lis
 * @date     20 Jan 2009 - 23 Nov 2012
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "observer.h"
#include "kfx/renderer/RendererManager.h"
#include "frontmenu_ingame_map.h"

#include "globals.h"
#include "bflib_basics.h"
#include "bflib_video.h"
#include "bflib_sprite.h"
#include "bflib_vidraw.h"
#include "bflib_sprfnt.h"
#include "bflib_math.h"
#include "bflib_guibtns.h"
#include "bflib_mouse.h"
#include "bflib_planar.h"

#include "frontend.h"
#include "front_input.h"
#include "player_data.h"
#include "game_legacy.h"
#include "creature_states.h"
#include "creature_states_hero.h"
#include "creature_battle.h"
#include "config_creature.h"
#include "config_terrain.h"
#include "power_hand.h"
#include "kjm_input.h"
#include "frontmenu_ingame_tabs.h"
#include "thing_doors.h"
#include "vidmode.h"
#include "vidfade.h"
#include "player_instances.h"
#include "engine_redraw.h"
#include "engine_render.h"
#include "gui_draw.h"
#include "local_camera.h"

#include <math.h>
#include "world_stream.h"
#include "world_attract.h"
#include "world_deathmatch.h"
#include "world_creature_window.h"
#include "config_keeperfx.h"
#include "world_daynight.h"
#include "world_siegecamp.h"
#include "world_pages.h"
#include "world_colours.h"
#include "world_undead.h"
#include "world_expedition.h"
#include "roomspace_input.h"
#include "net_state.h"
#include "world_alarm.h"
#include "world_side_panel.h"
#include "dm_lobby.h"
#include "post_inc.h"

// Local constants
#define ANGLE_MASK_4 8188    // Angle mask rounded to multiples of 4 (0x1FFC)
#define MAP_ARROW_DISTANCE -1536    // Distance/scale factor for map arrow drawing

/******************************************************************************/
enum PanelColourIds
{
    PnC_Wall          = 1,
    PnC_Rock          = 2,
    PnC_Unexplored    = 3,
    PnC_Tagged_Gold   = 4,
    PnC_Gold          = 5,
    PnC_Lava          = 6,
    PnC_Water         = 7,
    PnC_purplePath    = 8,
    PnC_RockFloor     = 9,
    PnC_Tagged_Gems   = 10,
    PnC_Gems          = 11,
    //12-255 left free for future use
    PnC_Abyss         = 12,
    PnC_RoomsStart    = 256,  //rooms 256-2559  (9*256 entries) TERRAIN_ITEMS_MAX
    PnC_DoorsStart    = 2560, //doors 2560-38559 (9*2000*2 entries) TRAPDOOR_TYPES_MAX
    PnC_DoorsStartLocked  = 2569,
    /* Preserve existing map memory codes. Extra seats use the unused tail
       of the uint16 range so the viewer can still identify the owner. */
    PnC_PathStart     = 38560,
    PnC_ExtraRooms    = PnC_PathStart + PLAYERS_MAX,
    PnC_End           = PnC_ExtraRooms + (PLAYERS_MAX - COLOURS_COUNT) * TERRAIN_ITEMS_MAX,
};
/* Two codes per sleeping keeper. Pair zero is the Black Undead. Keep the
 * existing codes below this range so saved human and terrain codes still work. */
#define PnC_MemoryEnd (PnC_End + 2 * (WORLD_MAX_KEEPERS + 1))
_Static_assert(PnC_MemoryEnd <= 65536, "panel codes must fit in map memory");

static int panel_room_code(int kind, PlayerNumber owner)
{
    if (owner < COLOURS_COUNT)
        return PnC_RoomsStart + kind * COLOURS_COUNT + owner;
    return PnC_ExtraRooms + kind * (PLAYERS_MAX - COLOURS_COUNT) + owner - COLOURS_COUNT;
}

enum TbPixelsColours
{
    Tbp_OpenDoor   = 60,
    Tbp_LockedDoor = 79,
    Tbp_DoorHighlighted = 31

};
/**************************/
static int32_t *MapShapeStart = NULL;
static int32_t *MapShapeEnd = NULL;

/**
 * Frame-scoped pointer to the renderer-owned minimap pixel buffer. Set by
 * panel_map_draw_slabs() via UIRenderer_AcquireMinimapBuffer() and cleared by
 * panel_map_submit_to_renderer() once the data is handed off.
 */
static unsigned char *s_minimap_pixels = NULL;

static long PanelMapY;
static long PanelMapX;
static long PrevPixelSize;
/** Colour of each basic kind (below PnC_RoomsStart), indexed by the pixel it is drawn over. */
static TbPixel MapKindColours[PnC_Abyss + 1][256];
/** Colours of the per-player kinds, from PnC_RoomsStart on. */
static unsigned char PanelColours[PnC_End];
static long PrevRoomHighlight;
static long PrevDoorHighlight;
static unsigned short PanelMap[MAX_SUBTILES_X*MAX_SUBTILES_Y];

long clicked_on_small_map;
unsigned char grabbed_small_map;
long MapDiagonalLength = 0;



/******************************************************************************/

static void panel_map_draw_pixel(RealScreenCoord x, RealScreenCoord y, TbPixel col)
{
    if (s_minimap_pixels == NULL)
        return;
    if ((y >= 0) && (y < MapDiagonalLength))
    {
        if ((x >= MapShapeStart[y]) && (x < MapShapeEnd[y]))
        {
            s_minimap_pixels[y * MapDiagonalLength + x] = col;
        }
    }
}

/** Draws the square dot for the given zoom, centred on (x, y). */
static void panel_map_draw_square(int32_t x, int32_t y, TbPixel col, int32_t zoom)
{
    short pixel_end = get_pixels_scaled_and_zoomed(zoom);
    for (int p = 0; p < pixel_end; p++)
    {
        panel_map_draw_pixel(x + draw_square[p].delta_x, y + draw_square[p].delta_y, col);
    }
}

/** Draws five square dots for the given zoom as a cross, centred on (x, y). */
static void panel_map_draw_cross(int32_t x, int32_t y, TbPixel col, int32_t zoom)
{
    short offset = scale_pixel(zoom);
    panel_map_draw_square(x, y, col, zoom);
    panel_map_draw_square(x + offset, y, col, zoom);
    panel_map_draw_square(x - offset, y, col, zoom);
    panel_map_draw_square(x, y + offset, col, zoom);
    panel_map_draw_square(x, y - offset, col, zoom);
}

static void panel_map_draw_creature_dot(int32_t x, int32_t y, TbPixel col, int32_t basic_zoom, TbBool is_low_res)
{
    if (is_low_res)
    {
        // At low resolutions, we only need the single pixel
        panel_map_draw_pixel(x, y, col);
        return;
    }
    panel_map_draw_square(x, y, col, basic_zoom);
}

/** Draws the 8 symmetric points of a circle outline at offsets (sx, sy) and (sy, sx). */
static void panel_map_draw_circle_points(int32_t center_x, int32_t center_y, int sx, int sy, TbPixel col)
{
    panel_map_draw_pixel(center_x - sx, center_y - sy, col);
    panel_map_draw_pixel(center_x + sx, center_y - sy, col);
    panel_map_draw_pixel(center_x - sx, center_y + sy, col);
    panel_map_draw_pixel(center_x + sx, center_y + sy, col);
    panel_map_draw_pixel(center_x - sy, center_y - sx, col);
    panel_map_draw_pixel(center_x + sy, center_y - sx, col);
    panel_map_draw_pixel(center_x - sy, center_y + sx, col);
    panel_map_draw_pixel(center_x + sy, center_y + sx, col);
}

/**
 * Draws single call to arms overlay on minimap.
 * @param owner Owner of the call to arms.
 * @param pos_x Position relative to the minimap centre.
 * @param pos_y Position relative to the minimap centre.
 * @param zoom Scale between map coordinates and minimap pixels.
 */
static void draw_call_to_arms_circle(unsigned char owner, int32_t pos_x, int32_t pos_y, int32_t zoom)
{
    const struct PowerConfigStats *powerst = get_power_model_stats(PwrK_CALL2ARMS);
    struct Dungeon *dungeon = get_players_num_dungeon(owner);
    const int units_per_px = (16*status_panel_width + 140/2) / 140;
    const TbPixel col = world_display_palette_colour(owner);
    int i = 2*(PANEL_MAP_RADIUS*units_per_px/16) / 2;
    const int32_t center_x = i + pos_x;
    const int32_t center_y = i + pos_y;
    float circle_time;
    if ((game.operation_flags & GOF_Paused) == 0) {
        circle_time = ((get_gameturn() + owner) & 7) + local_state.process_turn_time;
    } else {
        circle_time = ((get_gameturn() + owner) & 7);
    }
    const int64_t cscale = circle_time * powerst->strength[dungeon->cta_power_level];
    const int32_t base_y = ((cscale >> 3) << 8) / zoom;
    if (base_y <= 1)
        return;
    int sy = base_y;
    int sx;
    i = 3 - 2 * base_y;
    for (sx = 0; sx < sy; sx++)
    {
        panel_map_draw_circle_points(center_x, center_y, sx, sy, col);
        if (i >= 0)
        {
            i += 4 * (sx - sy) + 10*units_per_px/16;
            sy--;
        } else
        {
            i += 4 * (sx - 1) + 10*units_per_px/16;
        }
    }
    if (sy == sx)
    {
        panel_map_draw_circle_points(center_x, center_y, sx, sy, col);
    }
}

static void map_to_minimap(MapCoord* x, MapCoord* y, const struct Camera *cam, int32_t zoom)
{
    const MapCoordDelta tmp_x = (*x - (MapCoordDelta)cam->mappos.x.val) / zoom;
    const MapCoordDelta tmp_y = (*y - (MapCoordDelta)cam->mappos.y.val) / zoom;
    const int32_t cos = LbCosL(cam->rotation_angle_x & ANGLE_MASK_4);
    const int32_t sin = LbSinL(cam->rotation_angle_x & ANGLE_MASK_4);
    *x = (tmp_x * cos + tmp_y * sin) >> 16;
    *y = (tmp_y * cos - tmp_x * sin) >> 16;
}

static struct Coord2d thing_minimap_position(struct Thing* thing, const struct Camera *cam, int32_t zoom)
{
    struct Coord2d result;
    const struct ThingInterpolateResult interp = interpolate_thing(thing);
    MapCoord x = interp.mappos.x.val;
    MapCoord y = interp.mappos.y.val;
    map_to_minimap(&x, &y, cam, zoom);
    result.x.val = x;
    result.y.val = y;
    return result;
}

/** State shared by the overlay drawing of one minimap frame. */
struct MinimapOverlay {
    struct PlayerInfo *player;
    const struct Camera *cam;
    int32_t zoom;                /**< Scale between map coordinates and minimap pixels. */
    int32_t basic_zoom;          /**< Unscaled minimap zoom, sizes the dots. */
    RealScreenCoord basepos;     /**< Minimap centre, in minimap pixels. */
    TbBool is_low_res;
};

typedef void (*MinimapThingDraw)(struct Thing *thing, const struct MinimapOverlay *ov);

/** Calls draw for every thing of the class, stopping on a broken list. */
static void draw_overlay_things_of_class(ThingClass tng_class, MinimapThingDraw draw, const struct MinimapOverlay *ov)
{
    const struct StructureList *slist = get_list_for_thing_class(tng_class);
    uint32_t k = 0;
    int i = slist->index;
    while (i != 0)
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
        {
            ERRORLOG("Jump to invalid thing detected");
            break;
        }
        i = thing->next_of_class;
        draw(thing, ov);
        k++;
        if (k > slist->count)
        {
            ERRORLOG("Infinite loop detected when sweeping things list");
            break;
        }
    }
}

static void panel_map_draw_ring(int32_t center_x, int32_t center_y, int32_t radius, TbPixel col, int units_per_px);
static void draw_overlay_call_to_arms(struct Thing *thing, const struct MinimapOverlay *ov)
{
    if (thing->owner != ov->player->id_number && dm_match_active())
        return;
    if (thing_is_picked_up(thing) || (thing->model != ObjMdl_CTAEnsign))//TODO CONFIG object model dependency, move to config
        return;
    const struct Coord2d pos = thing_minimap_position(thing, ov->cam, ov->zoom);
    if (world_alarm_flag(thing))
    {
        /* endless worlds: an Alarm Bell's flag rings three times as wide, two pixels thick (the user, 2026-11-22) */
        const struct PowerConfigStats *powerst = get_power_model_stats(PwrK_CALL2ARMS);
        const int units_per_px = (16 * status_panel_width + 140 / 2) / 140;
        float circle_time = (float)(get_gameturn() & 7);
        if ((game.operation_flags & GOF_Paused) == 0)
            circle_time += local_state.process_turn_time;
        const int64_t cscale = (int64_t)(circle_time * powerst->strength[0]) * 3;
        const int32_t radius = (int32_t)(((cscale >> 3) << 8) / ov->zoom);
        const TbPixel col = world_display_palette_colour(thing->owner);
        panel_map_draw_ring(pos.x.val + ov->basepos, pos.y.val + ov->basepos, radius, col, units_per_px);
        panel_map_draw_ring(pos.x.val + ov->basepos, pos.y.val + ov->basepos, radius + 1, col, units_per_px);
        return;
    }
    draw_call_to_arms_circle(thing->owner, pos.x.val, pos.y.val, ov->zoom);
}

static void draw_overlay_trap(struct Thing *thing, const struct MinimapOverlay *ov)
{
    if (thing->owner != ov->player->id_number)
        return;
    const struct Coord2d pos = thing_minimap_position(thing, ov->cam, ov->zoom);
    TbPixel col;
    if ((thing->model == gui_trap_type_highlighted) && ((get_gameturn() % (2 * gui_blink_rate)) >= gui_blink_rate)) {
        col = player_highlight_colours[thing->owner];
    } else {
        col = 60;
    }
    panel_map_draw_cross(pos.x.val + ov->basepos, pos.y.val + ov->basepos, col, ov->basic_zoom * 2);
}

static void draw_overlay_spell_or_box(struct Thing *thing, const struct MinimapOverlay *ov)
{
    if (thing_is_picked_up(thing) || !thing_revealed(thing, ov->player->id_number))
        return;
    const struct Coord2d pos = thing_minimap_position(thing, ov->cam, ov->zoom);
    if (((get_gameturn() % (4 * gui_blink_rate)) / gui_blink_rate) != 1)
        return;
    TbPixel col;
    if (thing_is_special_box(thing) || thing_is_spellbook(thing)) {
        col = colours[15][0][15];
    } else if (thing_is_workshop_crate(thing)) {
        col = colours[7][6][7];
    } else {
        return;
    }
    panel_map_draw_square(pos.x.val + ov->basepos, pos.y.val + ov->basepos, col, ov->basic_zoom);
}

static void draw_overlay_possessed_thing(const struct MinimapOverlay *ov, int32_t x, int32_t y, TbPixel col)
{
    if ((get_local_view_type() != PVT_CreatureContrl) && (get_local_view_type() != PVT_CreaturePasngr))
        return;
    if ((get_gameturn() % (8 * gui_blink_rate)) >= 4 * gui_blink_rate)
    {
        col = colours[15][15][15];
    }
    if (ov->is_low_res)
    {
        // At low resolutions, we only need the single pixel
        panel_map_draw_pixel(x, y, col);
        return;
    }
    panel_map_draw_cross(x, y, col, ov->basic_zoom * 2);
}

static void draw_overlay_creature(struct Thing *thing, const struct MinimapOverlay *ov)
{
    if (thing_is_picked_up(thing))
        return;
    // Endless world: a Siege camp's heroes waiting in their camp show no dot (world_siegecamp.c)
    if (world_siegecamp_hidden(thing))
        return;
    const PlayerNumber plyr_idx = ov->player->id_number;
    const TbBool blink_on = (get_gameturn() % (8 * gui_blink_rate)) < 4 * gui_blink_rate;
    TbPixel col1 = 31;
    TbPixel col2 = 1;
    if (thing_revealed(thing, plyr_idx))
    {
        if (blink_on || world_mode_active())
        {
            col1 = world_display_dot_colour(thing->owner,blink_on);
            col2 = col1;
        }
        const struct Coord2d pos = thing_minimap_position(thing, ov->cam, ov->zoom);
        const int32_t x = pos.x.val + ov->basepos;
        const int32_t y = pos.y.val + ov->basepos;
        if (thing->owner != plyr_idx)
        {
            TbPixel col = col1;
            if (thing->owner == game.neutral_player_num) {
                col = player_room_colours[((get_gameturn() + neutral_flash_rate) % (4 * neutral_flash_rate)) / neutral_flash_rate];
            }
            panel_map_draw_creature_dot(x, y, col, ov->basic_zoom, ov->is_low_res);
        } else
        if ((thing->model == gui_creature_type_highlighted) && ((get_gameturn() % (4 * gui_blink_rate)) >= 2 * gui_blink_rate))
        {
            short offset = scale_pixel(ov->basic_zoom * 4);
            panel_map_draw_creature_dot(x + offset, y, col2, ov->basic_zoom, ov->is_low_res);
            panel_map_draw_creature_dot(x - offset, y, col2, ov->basic_zoom, ov->is_low_res);
            panel_map_draw_creature_dot(x, y + offset, col2, ov->basic_zoom, ov->is_low_res);
            panel_map_draw_creature_dot(x, y - offset, col2, ov->basic_zoom, ov->is_low_res);
            panel_map_draw_creature_dot(x, y, 31, ov->basic_zoom, ov->is_low_res);
        } else
        if (user_controls_thing(get_displayed_user(), thing, UCT_Direct | UCT_Passenger | UCT_Other))
        {
            draw_overlay_possessed_thing(ov, x, y, col2);
        } else
        {
            panel_map_draw_creature_dot(x, y, col2, ov->basic_zoom, ov->is_low_res);
        }
    } else
    // Hero tunnelers may be visible on unrevealed terrain too (if on revealed, then they're already drawn)
    if (is_hero_tunnelling_to_attack(thing))
    {
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        for (int m = 0; m < 5; m++)
        {
            SubtlCodedCoords memberpos = cctrl->party.member_pos_stl[m];
            if (memberpos == 0)
                break;
            if (blink_on)
            {
                col1 = world_display_palette_colour(cctrl->party.target_plyr_idx >= 0 ? cctrl->party.target_plyr_idx : 0);
                col2 = world_display_palette_colour(thing->owner);
            }
            MapCoord x = subtile_coord_center(stl_num_decode_x(memberpos));
            MapCoord y = subtile_coord_center(stl_num_decode_y(memberpos));
            map_to_minimap(&x, &y, ov->cam, ov->zoom);
            TbPixel col = (thing->owner == plyr_idx) ? col2 : col1;
            panel_map_draw_creature_dot(x + ov->basepos, y + ov->basepos, col, ov->basic_zoom, ov->is_low_res);
        }
    } else
    // Endless world: heroes of a day raid show like tunnelling parties, blinking white and the target's colour
    if (world_raid_hero(thing))
    {
        const PlayerNumber target = world_raid_hero_target(thing);
        if (blink_on && target >= 0)
            col1 = world_display_palette_colour(target);
        const struct Coord2d pos = thing_minimap_position(thing, ov->cam, ov->zoom);
        panel_map_draw_creature_dot(pos.x.val + ov->basepos, pos.y.val + ov->basepos, col1, ov->basic_zoom, ov->is_low_res);
    }
}

/** Draws the animated arrow from the minimap centre towards the player's own dungeon heart. */
static void draw_line_to_heart(const struct MinimapOverlay *ov)
{
    if (ov->player == &local_observer_player) {
        return;
    }
    struct Thing *thing = get_player_soul_container(ov->player->id_number);
    if (!thing_exists(thing)) {
        return;
    }
    const struct Coord2d pos = thing_minimap_position(thing, ov->cam, ov->basic_zoom);
    const RealScreenCoord basepos = ov->basepos;
    const int32_t dist = get_distance_xy(basepos, basepos, pos.x.val + basepos, pos.y.val + basepos);
    const int32_t angle = -(LbArcTanAngle(pos.x.val, pos.y.val) & ANGLE_MASK) & ANGLE_MASK_4;
    const int delta_x = scale_ui_value(MAP_ARROW_DISTANCE) * LbSinL(angle) >> 16;
    const int delta_y = scale_ui_value(MAP_ARROW_DISTANCE) * LbCosL(angle) >> 16;
    const int32_t frame = (get_gameturn() & 3) + 1;
    int draw_x = -delta_x / 2 + (frame * delta_x) / 4 + (basepos << 8);
    int draw_y = -delta_y / 2 + (frame * delta_y) / 4 + (basepos << 8);
    for (int32_t i = dist - 4; i > 0; i -= 4)
    {
        if ((draw_x < 0) || (draw_x >> 8 >= MapDiagonalLength))
            break;
        if ((draw_y < 0) || (draw_y >> 8 >= MapDiagonalLength))
            break;
        draw_x += delta_x;
        draw_y += delta_y;
        panel_map_draw_square(draw_x >> 8, draw_y >> 8, 15, ov->basic_zoom * 2);
    }
}

/** A ring of the Call to Arms' shape (the midpoint circle the Alarm Bells' flag draws), centred on (x, y). */
static void panel_map_draw_ring(int32_t center_x, int32_t center_y, int32_t radius, TbPixel col, int units_per_px)
{
    if (radius <= 1)
        return;
    int sy = radius;
    int sx;
    int i = 3 - 2 * radius;
    for (sx = 0; sx < sy; sx++)
    {
        panel_map_draw_circle_points(center_x, center_y, sx, sy, col);
        if (i >= 0)
        {
            i += 4 * (sx - sy) + 10*units_per_px/16;
            sy--;
        } else
        {
            i += 4 * (sx - 1) + 10*units_per_px/16;
        }
    }
    if (sy == sx)
        panel_map_draw_circle_points(center_x, center_y, sx, sy, col);
}

/* Endless worlds: the local keeper's expeditions (world_expedition.c): three red dots each, a red Call to Arms ring
   going out from its place again and again (as the Alarm Bells' flag), and the query mode's question mark on what
   they found. Only that keeper sees them. */
static void draw_overlay_expeditions(const struct MinimapOverlay *ov, int32_t units_per_px)
{
    if (ov->player == &local_observer_player)
        return;
    static struct WorldExpeditionView view;
    world_expedition_view(ov->player->id_number, &view);
    if (view.dots + view.pings + view.marks + view.rects == 0)
        return;
    const TbPixel red = world_expedition_colour();
    /* the Pentagram's Siege Maps: each stronghold's box, its four sides in the heroes' colour (the map turns with the
       camera: the corners are turned, the sides drawn point by point) */
    {
        const TbPixel hero = world_display_palette_colour(PLAYER_GOOD);
        for (int i = 0; i < view.rects; i++)
        {
            const MapCoord cxs[4] = {view.rect_x1[i], view.rect_x2[i], view.rect_x2[i], view.rect_x1[i]};
            const MapCoord cys[4] = {view.rect_y1[i], view.rect_y1[i], view.rect_y2[i], view.rect_y2[i]};
            MapCoord sx[4], sy[4];
            for (int k = 0; k < 4; k++)
            {
                sx[k] = cxs[k];
                sy[k] = cys[k];
                map_to_minimap(&sx[k], &sy[k], ov->cam, ov->zoom);
            }
            for (int k = 0; k < 4; k++)
            {
                const int k2 = (k + 1) & 3;
                const int steps = max(1, (int)max(labs((long)(sx[k2] - sx[k])), labs((long)(sy[k2] - sy[k]))));
                for (int t = 0; t <= steps; t++)
                    panel_map_draw_pixel(sx[k] + (sx[k2] - sx[k]) * t / steps + ov->basepos,
                        sy[k] + (sy[k2] - sy[k]) * t / steps + ov->basepos, hero);
            }
        }
    }
    const struct PowerConfigStats *ctast = get_power_model_stats(PwrK_CALL2ARMS);
    float circle_time = (float)(get_gameturn() & 7);
    if ((game.operation_flags & GOF_Paused) == 0)
        circle_time += local_state.process_turn_time;
    for (int i = 0; i < view.pings; i++)
    {
        MapCoord x = view.ping_x[i], y = view.ping_y[i];
        map_to_minimap(&x, &y, ov->cam, ov->zoom);
        const int64_t cscale = (int64_t)(circle_time * ctast->strength[0]);
        panel_map_draw_ring(x + ov->basepos, y + ov->basepos, (int32_t)(((cscale >> 3) << 8) / ov->zoom), red, units_per_px);
    }
    for (int i = 0; i < view.dots; i++)
    {
        MapCoord x = view.dot_x[i], y = view.dot_y[i];
        map_to_minimap(&x, &y, ov->cam, ov->zoom);
        panel_map_draw_creature_dot(x + ov->basepos, y + ov->basepos, red, ov->basic_zoom, ov->is_low_res);
    }
    const unsigned char *qidx, *qmask;
    int qw, qh;
    world_expedition_qmark_bitmap(&qidx, &qmask, &qw, &qh);
    const int px = max(1, (units_per_px * 3 / 4 + 8) / 16); /* minimap pixels a pixel of the mark */
    for (int i = 0; i < view.marks; i++)
    {
        MapCoord x = view.mark_x[i], y = view.mark_y[i];
        map_to_minimap(&x, &y, ov->cam, ov->zoom);
        const int32_t left = x + ov->basepos - qw * px / 2, top = y + ov->basepos - qh * px / 2;
        for (int qy = 0; qy < qh; qy++)
            for (int qx = 0; qx < qw; qx++)
            {
                if (!qmask[qy * qw + qx])
                    continue;
                for (int dy = 0; dy < px; dy++)
                    for (int dx = 0; dx < px; dx++)
                        panel_map_draw_pixel(left + qx * px + dx, top + qy * px + dy, qidx[qy * qw + qx]);
            }
    }
}

void panel_map_draw_overlay_things(int32_t units_per_px, int32_t scaled_zoom, int32_t basic_zoom)
{
    SYNCDBG(7,"Starting");
    if (scaled_zoom < 1) {
        return;
    }
    struct MinimapOverlay ov;
    ov.player = get_my_player();
    ov.cam = get_local_active_camera();
    if (ov.cam == NULL)
        return;
    ov.zoom = scaled_zoom;
    ov.basic_zoom = basic_zoom;
    ov.basepos = MapDiagonalLength / 2;
    ov.is_low_res = (units_per_px < 16);
    draw_overlay_things_of_class(TCls_Object, draw_overlay_call_to_arms, &ov);
    draw_overlay_things_of_class(TCls_Trap, draw_overlay_trap, &ov);
    draw_overlay_things_of_class(TCls_Creature, draw_overlay_creature, &ov);
    draw_overlay_things_of_class(TCls_Object, draw_overlay_spell_or_box, &ov);
    draw_overlay_expeditions(&ov, units_per_px); /* endless worlds: the Expedition spell */
    draw_line_to_heart(&ov);
}

int panel_code_class(unsigned short code, PlayerNumber *owner)
{
    *owner = game.neutral_player_num;
    switch (code)
    {
    case PnC_Wall: return PCC_Wall;
    case PnC_Rock: return PCC_Rock;
    case PnC_Tagged_Gold: case PnC_Gold: return PCC_Gold;
    case PnC_Tagged_Gems: case PnC_Gems: return PCC_Gems;
    case PnC_Lava: return PCC_Lava;
    case PnC_Water: return PCC_Water;
    case PnC_purplePath: return PCC_Purple;
    case PnC_RockFloor: return PCC_RockFloor;
    case PnC_Abyss: return PCC_Abyss;
    default: break;
    }
    if ((code >= PnC_RoomsStart) && (code < PnC_DoorsStart))
    {
        *owner = (code - PnC_RoomsStart) % COLOURS_COUNT;
        return PCC_Room;
    }
    if ((code >= PnC_DoorsStart) && (code < PnC_PathStart))
    {
        *owner = (code - PnC_DoorsStart) % COLOURS_COUNT;
        return ((((code - PnC_DoorsStart) / COLOURS_COUNT) & 1) != 0) ? PCC_DoorLocked : PCC_Door;
    }
    if ((code >= PnC_ExtraRooms) && (code < PnC_End))
    {
        *owner = COLOURS_COUNT + (code - PnC_ExtraRooms) % (PLAYERS_MAX - COLOURS_COUNT);
        return PCC_Room;
    }
    if ((code >= PnC_PathStart) && (code < PnC_ExtraRooms))
    {
        *owner = code - PnC_PathStart;
        return PCC_Path;
    }
    return PCC_None;
}

static unsigned short remembered_code(int keeper, int kind)
{
    return PnC_End + 2 * keeper + (kind == PCC_Path);
}

unsigned short panel_remember_code(unsigned short code)
{
    PlayerNumber p;
    const int kind = panel_code_class(code,&p);
    if (kind != PCC_Path && kind != PCC_Room) return code;
    if (undead_keeper(p)) return remembered_code(0,kind);
    const int32_t id = world_player_identity(p);
    if (id < 1000 || id >= 1000 + WORLD_MAX_KEEPERS) return code;
    return remembered_code(id - 1000 + 1,kind);
}

unsigned char panel_remembered_colour(unsigned short code)
{
    if (code < PnC_End || code >= PnC_MemoryEnd) return 0;
    return world_display_remembered_colour((code - PnC_End) / 2,(code - PnC_End) & 1);
}

TbBool panel_test_owner_codes(void)
{
    for (int p = 0; p < PLAYERS_MAX; ++p)
    {
        PlayerNumber owner;
        if (panel_code_class(PnC_PathStart + p,&owner) != PCC_Path || owner != p) return false;
        for (int kind = 0; kind < TERRAIN_ITEMS_MAX; ++kind)
            if (panel_code_class(panel_room_code(kind,p),&owner) != PCC_Room || owner != p) return false;
    }
    for (int k = 0; k <= WORLD_MAX_KEEPERS; ++k)
        if (panel_remembered_colour(remembered_code(k,PCC_Room)) != world_display_remembered_colour(k,false) ||
            panel_remembered_colour(remembered_code(k,PCC_Path)) != world_display_remembered_colour(k,true)) return false;
    return true;
}

unsigned short panel_map_code_at(MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    if (world_paged)
    {
        struct WorldPage *pg = wp_page_of_subtile(stl_x, stl_y);
        return (pg != NULL) ? pg->panel[wp_stl_index(stl_x, stl_y)] : 0;
    }
    if ((stl_x < 0) || (stl_y < 0) || (stl_x > game.map_subtiles_x) || (stl_y > game.map_subtiles_y))
        return 0;
    return PanelMap[stl_x + (SubtlCodedCoords)stl_y * (game.map_subtiles_x + 1)];
}

static unsigned short panel_cell_colour(PlayerNumber plyr_idx, MapSubtlCoord stl_x, MapSubtlCoord stl_y,
    const struct Map *mapblk, const struct SlabMap *slb, unsigned char mark_flags, TbBool revealed)
{
    if ((mark_flags & SlbAtFlg_Unexplored) != 0)
        return PnC_Unexplored;
    int col = 0;
    if (revealed) {
        PlayerNumber owner = slabmap_owner(slb);
        if (owner < 0 || owner >= PLAYERS_MAX)
            owner = PLAYER_NEUTRAL;
        if ((slb->kind == SlbT_GOLD) || (slb->kind == SlbT_DENSEGOLD))
        {
            col = PnC_Gold;
            if ((mark_flags & SlbAtFlg_TaggedValuable) != 0)
            {
                col--;
            }
        } else
        if (slb->kind == SlbT_GEMS)
        {
            col = PnC_Gems;
            if ((mark_flags & SlbAtFlg_TaggedValuable) != 0)
            {
                col--;
            }
        }
        else
        if ((mapblk->flags & SlbAtFlg_IsRoom) != 0)
        {
            struct Room *room;
            room = room_get(slb->room_index);
            col = panel_room_code(room->kind, owner);
        } else
        if (slb->kind == SlbT_ROCK)
        {
            col = PnC_Rock;
        } else
        if (slb->kind == SlbT_ROCK_FLOOR)
        {
            col = PnC_RockFloor;
        }
        else
        if (subtile_has_abyss_on_top(stl_x, stl_y)) {
            col = PnC_Abyss;
        }
        else
        if ((mapblk->flags & SlbAtFlg_Filled) != 0)
        {
            col = PnC_Wall;
        } else
        if ((mapblk->flags & SlbAtFlg_IsDoor) != 0)
        {
            struct Thing *doortng;
            doortng = get_door_for_position(stl_x, stl_y);
            if (!thing_is_invalid(doortng)) {
                if(door_is_hidden_to_player(doortng,plyr_idx))
                {
                    col = PnC_Wall;
                }
                else
                {
                    /* Door symbols show lock state. Keep their legacy stride and slot. */
                    const int slot = owner < COLOURS_COUNT ? owner : get_player_color_idx(owner) % COLOURS_COUNT;
                    col = slot + COLOURS_COUNT * ((doortng->door.is_locked == 1) + 2 * doortng->model) + PnC_DoorsStart;
                }
            }
        } else
        if ((mapblk->flags & SlbAtFlg_Blocking) == 0)
        {
            if (slb->kind == SlbT_LAVA) {
                col = PnC_Lava;
            } else
            if (slb->kind == SlbT_WATER) {
                col = PnC_Water;
            }  else
            if (slb->kind == SlbT_PURPLE)
            {
                col = PnC_purplePath;
            } else {
                col = owner + PnC_PathStart;
            }
        }

    }
    return col;
}

static void panel_update_cell(PlayerNumber plyr_idx, MapSubtlCoord stl_x, MapSubtlCoord stl_y, const PlayerBitFlags *vision)
{
    MapSlabCoord slb_x = subtile_slab(stl_x);
    MapSlabCoord slb_y = subtile_slab(stl_y);
    SubtlCodedCoords stl_num = get_subtile_number(stl_x, stl_y);
    struct Map *mapblk = get_map_block_at_pos(stl_num);
    struct SlabMap *slb = get_slabmap_block(slb_x, slb_y);
    const unsigned char mark_flags = dig_marks_display_flags(stl_x, stl_y, mapblk->flags); /* a thin client's own dig marks */
    TbBool revealed;
    if (get_my_player() == &local_observer_player) {
        revealed = map_block_revealed_to_players(mapblk, local_observer_player.allied_players);
    } else {
        revealed = map_block_revealed_in_scan(mapblk,plyr_idx,vision);
    }
    const unsigned short col = panel_cell_colour(plyr_idx, stl_x, stl_y, mapblk, slb, mark_flags, revealed);
    if (world_paged)
    {
        struct WorldPage *pg = wp_page_of_subtile(stl_x, stl_y);
        if (pg != NULL)
            pg->panel[wp_stl_index(stl_x, stl_y)] = col;
        return;
    }
    ushort *mapptr = &PanelMap[stl_num];
    *mapptr = col;
}

/* A paged scan already owns the page. Use the local visibility planes and
   slab row directly instead of encoding and decoding the map position and
   searching the page table again for each of the 2,304 panel entries. */
static void panel_update_page(struct WorldPage *pg, long x, long y, long ex, long ey, const PlayerBitFlags *vision)
{
    const long x0 = (long)pg->cx * WP_CHUNK_STL, y0 = (long)pg->cy * WP_CHUNK_STL;
    x = max(x, x0);
    y = max(y, y0);
    ex = min(ex, x0 + WP_CHUNK_STL);
    ey = min(ey, y0 + WP_CHUNK_STL);
    if (x >= ex || y >= ey)
        return;
    static int check = -1;
    if (check < 0)
        check = getenv("KFX_PERF_CHECK") != NULL;
    const TbBool predicted = netstate_is_client(); /* mp: D30 */
    TbBool high = false;
    if (vision)
        for (int j = 1; j < PLAYER_MASK_WORDS; ++j)
            if (vision->w[j] && pg->visibility[j-1])
                high = true;
    for (long py = y; py < ey; ++py)
    {
        int i = (py-y0) * WP_CHUNK_STL + (x-x0);
        const struct SlabMap *row = &pg->slab[((py-y0) / STL_PER_SLB) * WP_CHUNK_SLABS];
        for (long px = x; px < ex; ++px, ++i)
        {
            if (!vision) {
                /* Observers, debug fog and initialization keep the full checks. */
                panel_update_cell(my_player_number, px, py, NULL);
                continue;
            }
            const struct Map *block = &pg->map[i];
            const unsigned char flags = predicted ? dig_marks_display_flags(px, py, block->flags) : block->flags;
            const TbBool seen = (block->revealed & vision->w[0]) != 0 ||
                (high && pmask_intersects(wp_visibility(pg, i), *vision));
            const unsigned short col = panel_cell_colour(my_player_number, px, py, block,
                &row[(px-x0) / STL_PER_SLB], flags, seen);
            if (check) {
                panel_update_cell(my_player_number, px, py, NULL);
                if (col != pg->panel[i]) {
                    ERRORLOG("Panel colour mismatch at (%ld,%ld): %d vs %d", px, py, col, pg->panel[i]);
                    check = 0;
                }
            }
            pg->panel[i] = col;
        }
    }
}

void panel_map_update_subtile(PlayerNumber plyr_idx, MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    panel_update_cell(plyr_idx,stl_x,stl_y,NULL);
}

/* The terrain flood, individual reveals and post-init all refresh the same
   local map. During synchronous keeper setup no intermediate frame is shown. */
static unsigned panel_batch_depth;
static TbBool panel_batch_dirty;

void panel_map_batch_begin(void)
{
    ++panel_batch_depth;
}

void panel_map_batch_end(void)
{
    if (panel_batch_depth && --panel_batch_depth == 0 && panel_batch_dirty)
    {
        panel_batch_dirty = false;
        panel_map_update(0, 0, game.map_subtiles_x+1, game.map_subtiles_y+1);
    }
}

void panel_map_update(long x, long y, long w, long h)
{
    /* Attract runs are separate hidden worlds and never display a minimap.
       Fog and exploration still update in the simulation as usual. */
    if (world_attract_active())
        return;
    if (panel_batch_depth)
    {
        panel_batch_dirty = true;
        return;
    }
    SYNCDBG(17,"Starting for rect (%ld,%ld) at (%ld,%ld)",w,h,x,y);
    PlayerBitFlags mask;
    const PlayerBitFlags *vision = world_paged && get_my_player() != &local_observer_player ?
        map_scan_vision(my_player_number,&mask) : NULL;
    if (world_paged)
    {
        /* only the loaded chunks have minimap codes */
        MapSubtlCoord bx1, by1, bx2, by2;
        map_loop_subtile_bounds(&bx1, &by1, &bx2, &by2);
        if (bx1 > bx2)
            return;
        const long ex = min(min(x + w, (long)bx2 + 1), (long)game.map_tiles_x * STL_PER_SLB);
        const long ey = min(min(y + h, (long)by2 + 1), (long)game.map_tiles_y * STL_PER_SLB);
        x = max(max(x, (long)bx1), 0L);
        y = max(max(y, (long)by1), 0L);
        if (x >= ex || y >= ey)
            return;
        if ((int64_t)(ex-x) * (ey-y) > 4 * (int64_t)WP_CHUNK_STL_CELLS) {
            /* A large rectangle can span distant and disjoint islands. */
            for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
                panel_update_page(pg, x, y, ex, ey, vision);
        } else {
            for (long cy = y / WP_CHUNK_STL; cy <= (ey-1) / WP_CHUNK_STL; ++cy)
                for (long cx = x / WP_CHUNK_STL; cx <= (ex-1) / WP_CHUNK_STL; ++cx) {
                    struct WorldPage *pg = wp_page(cx, cy);
                    if (pg)
                        panel_update_page(pg, x, y, ex, ey, vision);
                }
        }
        return;
    }
    MapSubtlCoord stl_x;
    MapSubtlCoord stl_y;
    for (stl_y = y; stl_y < y + h; stl_y++)
    {
        if (stl_y > game.map_subtiles_y)
            break;
        for (stl_x = x; stl_x < x + w; stl_x++)
        {
            if (stl_x > game.map_subtiles_x)
                break;
            if (subtile_has_slab(stl_x, stl_y))
            {
                panel_update_cell(my_player_number,stl_x,stl_y,vision); //player->id number is still unitialized when this function is called at level start
            }
        }
    }
}

static void do_map_rotate_stuff(float relpos_x, float relpos_y, float *coord_x, float *coord_y, long zoom)
{
    const struct Camera *cam = get_local_active_camera();
    const int angle = cam->rotation_angle_x & ANGLE_MASK_4;
    const int shift_x = -LbSinL(angle);
    const int shift_y = LbCosL(angle);
    const float dx = (shift_y * relpos_x + shift_x * relpos_y) / (1UL << 16);
    const float dy = (shift_y * relpos_y - shift_x * relpos_x) / (1UL << 16);
    *coord_x = zoom * dx + cam->mappos.x.val;
    *coord_y = zoom * dy + cam->mappos.y.val;
}

static void do_map_rotate_stuff_subtile(float relpos_x, float relpos_y, MapSubtlCoord *stl_x, MapSubtlCoord *stl_y, long zoom)
{
    float tmp_x, tmp_y;
    do_map_rotate_stuff(relpos_x, relpos_y, &tmp_x, &tmp_y, zoom);
    *stl_x = lroundf(tmp_x) / COORD_PER_STL;
    *stl_y = lroundf(tmp_y) / COORD_PER_STL;
}

short do_left_map_drag(int32_t curr_x, int32_t curr_y, int32_t zoom, struct Packet *pckt)
{
  SYNCDBG(17,"Starting");
  static float frac_x, frac_y;
  if (!clicked_on_small_map)
  {
    grabbed_small_map = 0;
    return 0;
  }
#ifdef KFX_ANDROID
  /* endless (2026-12-10): a finger can't be put back in the middle as the mouse is (each move came as its distance
     from the middle: the camera ran off and the drag stuck); it moves by its own steps */
  float x = (curr_x - old_mx) / 2.f;
  float y = (curr_y - old_my) / 2.f;
#else
  TbGraphicsWindow ewnd;
  store_engine_window(&ewnd, 1);
  float x = (curr_x - (ewnd.x + (ewnd.width  >> 1))) / 2.f;
  float y = (curr_y - (ewnd.y + (ewnd.height >> 1))) / 2.f;
#endif
  if (!grabbed_small_map)
  {
    if ((abs(curr_x - old_mx) < 2) && (abs(curr_y - old_my) < 2))
      return 0;
    grabbed_small_map = 1;
    x = y = 0;
    frac_x = frac_y = 0;
  }
  float exact_x, exact_y;
  do_map_rotate_stuff(x, y, &exact_x, &exact_y, zoom);
  exact_x += frac_x;
  exact_y += frac_y;
  const MapCoord coord_x = lroundf(exact_x);
  const MapCoord coord_y = lroundf(exact_y);
  const MapSubtlCoord stl_x = coord_x / COORD_PER_STL;
  const MapSubtlCoord stl_y = coord_y / COORD_PER_STL;
  frac_x = exact_x - coord_x;
  frac_y = exact_y - coord_y;
  game.hand_over_subtile_x = stl_x;
  game.hand_over_subtile_y = stl_y;
  if (subtile_has_slab(stl_x, stl_y))
  {
    set_packet_action(pckt, PckA_BookmarkLoad, coord_x, coord_y, 0, 0);
  }
  return 1;
}

short do_left_map_click(long begin_x, long begin_y, int32_t curr_x, int32_t curr_y, long zoom, struct Packet *pckt)
{
  SYNCDBG(17,"Starting");
  short result;
  result = 0;
  if ((left_button_released) && (clicked_on_small_map))
  {
      if (grabbed_small_map)
      {
        game.small_map_state = 2;
#ifndef KFX_ANDROID
        LbMouseSetPosition(begin_x + MapDiagonalLength/2, begin_y + MapDiagonalLength/2);
#endif
      } else
      {
        do_map_rotate_stuff_subtile(curr_x - begin_x - MapDiagonalLength/2, curr_y - begin_y - MapDiagonalLength/2, &curr_x, &curr_y, zoom);
        game.hand_over_subtile_x = curr_x;
        game.hand_over_subtile_y = curr_y;
        if (subtile_has_slab(curr_x, curr_y))
        {
          const MapCoord x = subtile_coord_center(curr_x);
          const MapCoord y = subtile_coord_center(curr_y);
          set_packet_action(pckt, PckA_BookmarkLoad, x, y, 0, 0);
          result = 1;
        }
      }
    grabbed_small_map = 0;
    clicked_on_small_map = 0;
    left_button_released = 0;
  }
  return result;
}

short do_right_map_click(long start_x, long start_y, long curr_mx, long curr_my, long zoom, struct Packet *pckt)
{
    int32_t x;
    int32_t y;
    SYNCDBG(17,"Starting");
    struct PlayerInfo *player;
    struct Thing *thing;
    do_map_rotate_stuff_subtile(curr_mx - start_x - MapDiagonalLength/2, curr_my - start_y - MapDiagonalLength/2, &x, &y, zoom);
    game.hand_over_subtile_x = x;
    game.hand_over_subtile_y = y;
    player = get_my_player();
    thing = get_first_thing_in_power_hand(player);
    if (!thing_is_invalid(thing))
    {
        if (can_place_thing_here(thing, x, y, player->id_number))
          game.small_map_state = 1;
    }
    if (right_button_clicked)
      right_button_clicked = 0;
    if (right_button_released)
    {
        right_button_released = 0;
        if (subtile_has_slab(x, y))
        {
            set_packet_action(pckt, PckA_UsePwrHandDrop, x, y, 0, 0);
            return 1;
        }
    }
    return 0;
}

static void setup_map_shape(long units_per_px)
{
    if (MapDiagonalLength != 2*(PANEL_MAP_RADIUS*units_per_px/16))
    {
        MapDiagonalLength = 2*(PANEL_MAP_RADIUS*units_per_px/16);
        free(MapShapeStart);
        MapShapeStart = (int32_t *)calloc(MapDiagonalLength, sizeof(int32_t));
        free(MapShapeEnd);
        MapShapeEnd = (int32_t *)calloc(MapDiagonalLength, sizeof(int32_t));
    }
    if ((MapShapeStart == NULL) || (MapShapeEnd == NULL)) {
        MapDiagonalLength = 0;
        return;
    }
    long radius;
    radius = MapDiagonalLength / 2;
    long quarter_area;
    quarter_area = radius * radius;
    int i;
    for (i=0; i < MapDiagonalLength; i++)
    {
        long n;
        n = (radius - i - 1) * (i - radius + 1) + quarter_area;
        MapShapeStart[i] = radius - LbSqrL(n);
        MapShapeEnd[i] = radius + LbSqrL(n);
    }
}

/** Unexplored and tagged valuables blink between tinted and plain. */
static void set_blinking_kind_colours(int frame)
{
    for (int bg = 0; bg < 256; bg++)
    {
        if (frame != 0)
        {
            MapKindColours[PnC_Unexplored][bg] = ghost_table_blend(bg, 26*256, 0, 0);
            MapKindColours[PnC_Tagged_Gold][bg] = ghost_table_blend(bg, 140*256, 0, 0);
            MapKindColours[PnC_Tagged_Gems][bg] = ghost_table_blend(bg, 0, 6, 102);
        } else
        {
            MapKindColours[PnC_Unexplored][bg] = bg;
            MapKindColours[PnC_Tagged_Gold][bg] = bg;
            MapKindColours[PnC_Tagged_Gems][bg] = ghost_table_blend(bg, 0, 6, 100);
        }
    }
}

/** Room colour for a player slot; neutral rooms flash through frcol. */
static TbPixel panel_room_colour(PlayerNumber plyr_idx, TbPixel frcol)
{
    if (plyr_idx == PLAYER_NEUTRAL)
        return frcol;
    return world_display_palette_colour(plyr_idx);
}

void setup_panel_colors(void)
{
    const int frame = (get_gameturn() % (4 * gui_blink_rate)) / gui_blink_rate;
    const TbPixel frcol = player_room_colours[(get_gameturn() % (4 * neutral_flash_rate)) / neutral_flash_rate];
    // Index 0 is the transparent sentinel
    TbPixel rock_col = 0;
    if (RendererCompositesMinimapBackground())
    {
        unsigned char black_idx = colours[0][0][0];
        rock_col = (black_idx != 0) ? black_idx : 1;
    }
    set_blinking_kind_colours(frame);
    for (int bg = 0; bg < 256; bg++)
    {
        MapKindColours[0][bg] = bg;
        MapKindColours[PnC_Wall][bg]       = ghost_table_blend(bg, 16*256, 0, 0);
        MapKindColours[PnC_Rock][bg]       = rock_col;
        MapKindColours[PnC_Gold][bg]       = ghost_table_blend(bg, 140*256, 0, 0);
        MapKindColours[PnC_Lava][bg]       = 146;
        MapKindColours[PnC_Water][bg]      = 85;
        MapKindColours[PnC_purplePath][bg] = 255;
        MapKindColours[PnC_Gems][bg]       = ghost_table_blend(bg, 0, 6, 102);
        MapKindColours[PnC_RockFloor][bg]  = 145;
        MapKindColours[PnC_Abyss][bg]      = pixmap.map_abyss[bg];
    }

    for (PlayerNumber k = 0; k < PLAYERS_MAX; k++)
    {
        const TbPixel room_col = k < PLAYERS_COUNT ? panel_room_colour(k, frcol) : 31;
        for (int i = 0; i < TERRAIN_ITEMS_MAX; i++)
            PanelColours[panel_room_code(i, k)] = room_col;
        PanelColours[PnC_PathStart + k] = k < PLAYERS_COUNT ? world_display_path_colour(k) : 31;
    }
    int n = PnC_DoorsStart;
    for (int i = TRAPDOOR_TYPES_MAX; i > 0; i--)
    {
        for (int k = 0; k < COLOURS_COUNT; k++)
        {
            PanelColours[n + k] = Tbp_OpenDoor;
            PanelColours[n + COLOURS_COUNT + k] = Tbp_LockedDoor;
        }
        n += 2 * COLOURS_COUNT;
    }
}

void update_panel_color_player_color(PlayerNumber plyr_idx, unsigned char color_idx)
{
    if (plyr_idx < 0 || plyr_idx >= PLAYERS_MAX || color_idx >= COLOURS_COUNT)
        return;
    const TbPixel room_col = world_mode_active()
        ? world_display_palette_colour(plyr_idx)
        : player_room_colours[color_idx];
    const TbPixel path_col = world_mode_active()
        ? world_display_path_colour(plyr_idx)
        : player_path_colours[color_idx];
    for (int i = 0; i < TERRAIN_ITEMS_MAX; i++)
        PanelColours[panel_room_code(i, plyr_idx)] = room_col;
    PanelColours[PnC_PathStart + plyr_idx] = path_col;
}

void update_panel_colors(void)
{
    const TbPixel frcol = player_room_colours[(get_gameturn() % (4 * neutral_flash_rate)) / neutral_flash_rate];
    set_blinking_kind_colours((get_gameturn() % (4 * gui_blink_rate)) / gui_blink_rate);
    int n = PnC_RoomsStart;
    for (int i=TERRAIN_ITEMS_MAX; i > 0; i--)
    {
        PanelColours[n + PLAYER_NEUTRAL] = frcol;
        n += COLOURS_COUNT;
    }

    const TbBool highlight_off = (get_gameturn() % (2 * gui_blink_rate)) >= gui_blink_rate;
    int highlight = highlight_off ? -1 : gui_room_type_highlighted;
    if (PrevRoomHighlight != highlight)
    {
        for (PlayerNumber k = 0; k < PLAYERS_COUNT; k++)
        {
            if (PrevRoomHighlight >= 0 && PrevRoomHighlight < TERRAIN_ITEMS_MAX)
                PanelColours[panel_room_code(PrevRoomHighlight, k)] = panel_room_colour(k, frcol);
            if (highlight >= 0 && highlight < TERRAIN_ITEMS_MAX)
                PanelColours[panel_room_code(highlight, k)] = 31;
        }
        PrevRoomHighlight = highlight;
    }

    highlight = highlight_off ? -1 : gui_door_type_highlighted;
    if (highlight != PrevDoorHighlight)
    {
        if ((PrevDoorHighlight >= 0) && (PrevDoorHighlight != TRAPDOOR_TYPES_MAX))
        {
            n = 2 * COLOURS_COUNT * PrevDoorHighlight;
            for (int k=0; k < COLOURS_COUNT; k++)
            {
              PanelColours[n + PnC_DoorsStart       + k] = Tbp_OpenDoor;
              PanelColours[n + PnC_DoorsStartLocked + k] = Tbp_LockedDoor;
            }
        }
        if (highlight >= 0)
        {
            n = 2 * COLOURS_COUNT * highlight;
            for (int k=0; k < COLOURS_COUNT; k++)
            {
              PanelColours[n + PnC_DoorsStart       + k] = Tbp_DoorHighlighted;
              PanelColours[n + PnC_DoorsStartLocked + k] = Tbp_DoorHighlighted;
            }
        }
        PrevDoorHighlight = highlight;
    }
}

void auto_gen_tables(long units_per_px)
{
    if (PrevPixelSize != 256 * units_per_px / 16)
    {
        PrevPixelSize = 256 * units_per_px / 16;
        setup_map_shape(units_per_px);
        setup_panel_colors();
    }
}

void panel_map_draw_slabs(long x, long y, long units_per_px, long zoom)
{
    PanelMapX = scale_value_for_resolution_with_upp(x,units_per_px);
    PanelMapY = scale_value_for_resolution_with_upp(y,units_per_px);
    // auto_gen_tables sets MapDiagonalLength; acquire the buffer afterwards so
    // it gets the correct (non-zero) size on the very first frame.
    auto_gen_tables(units_per_px);
    s_minimap_pixels = UIRenderer_AcquireMinimapBuffer(PanelMapX, PanelMapY, MapDiagonalLength);
    update_panel_colors();
    struct Camera *cam = get_local_active_camera();

    if ((cam == NULL) || (MapDiagonalLength < 1) || (s_minimap_pixels == NULL))
        return;

    const int32_t shift_x = -LbSinL(cam->rotation_angle_x) * zoom / 256;
    const int32_t shift_y = LbCosL(cam->rotation_angle_x) * zoom / 256;
    int64_t shift_stl_x = ((int64_t)cam->mappos.x.val << 8) - MapDiagonalLength * shift_x / 2 - MapDiagonalLength * shift_y / 2;
    int64_t shift_stl_y = ((int64_t)cam->mappos.y.val << 8) - MapDiagonalLength * shift_y / 2 + MapDiagonalLength * shift_x / 2;

    // The buffer from UIRenderer_AcquireMinimapBuffer() already holds what each pixel is
    // drawn over, in its own size*size coordinate space (no PanelMapX/Y offset -- the
    // renderer positions it at (PanelMapX, PanelMapY) on submit).
    TbPixel *out_line;
    out_line = s_minimap_pixels;
    if (world_mode_active())
    {
        // Endless world: what lies outside the loaded window (and in its rock frame) comes from the map
        // memory of dropped chunks; nothing is loaded or generated for it.
        const MapSubtlCoord frame_x2 = game.map_subtiles_x - STL_PER_SLB;
        const MapSubtlCoord frame_y2 = game.map_subtiles_y - STL_PER_SLB;
        /* The modern side panel: earth and impenetrable rock are tints of what lies under the map - the classic panel's
           stone, the dark view behind the glass now - and came out the wrong way round there, earth the darker. They
           swap colours (the user, 2026-11-27: "cant you just flip the color of Impenetrable Rock and Earth"). */
        const TbBool flip = world_side_hud_modern();
        for (int h = 0; h < MapDiagonalLength; h++)
        {
            int start_w = MapShapeStart[h];
            int end_w = MapShapeEnd[h];
            int64_t px = shift_stl_x + shift_y * start_w;
            int64_t py = shift_stl_y - shift_x * start_w;
            TbPixel *out = &out_line[start_w];
            for (int w = start_w; w < end_w; w++)
            {
                MapSubtlCoord stl_x = (MapSubtlCoord)(px >> 16);
                MapSubtlCoord stl_y = (MapSubtlCoord)(py >> 16);
                unsigned short kind;
                if (world_paged)
                {
                    struct WorldPage *pg = wp_page_of_subtile(stl_x, stl_y);
                    kind = (pg != NULL) ? pg->panel[wp_stl_index(stl_x, stl_y)] : world_minimap_code(stl_x, stl_y);
                } else
                if ((stl_x >= STL_PER_SLB) && (stl_y >= STL_PER_SLB) && (stl_x < frame_x2) && (stl_y < frame_y2))
                    kind = PanelMap[stl_x + (SubtlCodedCoords)stl_y * (game.map_subtiles_x + 1)];
                else
                    kind = world_minimap_code(stl_x, stl_y);
                if (kind >= PnC_MemoryEnd)
                    kind = 0;
                if (flip && ((kind == 0) || (kind == PnC_Rock)))
                    kind = (kind == 0) ? PnC_Rock : 0; /* (earth: blocking, not filled - kind 0; the filled kind is the walls) */
                *out = (kind <= PnC_Abyss) ? MapKindColours[kind][*out] :
                    (kind < PnC_End) ? PanelColours[kind] : panel_remembered_colour(kind);
                px += shift_y;
                py -= shift_x;
                out++;
            }
            out_line += MapDiagonalLength;
            shift_stl_x += shift_x;
            shift_stl_y += shift_y;
        }
        return;
    }
    int h;
    for (h = 0; h < MapDiagonalLength; h++)
    {
        int start_w;
        int end_w;
        start_w = MapShapeStart[h];
        end_w = MapShapeEnd[h];
        int subpos_x;
        int subpos_y;
        subpos_y = shift_stl_x + shift_y * (end_w - 1);
        subpos_x = shift_stl_y - shift_x * (end_w - 1);
        for (; end_w > start_w; end_w--)
        {
            if ((subpos_y >= 0) && (subpos_x >= 0) && (subpos_y < ((int64_t)1<<16)*game.map_subtiles_x) && (subpos_x < ((int64_t)1<<16)*game.map_subtiles_y)) {
                break;
            }
            subpos_y -= shift_y;
            subpos_x += shift_x;
        }
        subpos_y = shift_stl_x + shift_y * start_w;
        subpos_x = shift_stl_y - shift_x * start_w;
        for (; start_w < end_w; start_w++)
        {
            if ((subpos_y >= 0) && (subpos_x >= 0) && (subpos_y < ((int64_t)1<<16)*game.map_subtiles_x) && (subpos_x < ((int64_t)1<<16)*game.map_subtiles_y)) {
                break;
            }
            subpos_y += shift_y;
            subpos_x -= shift_x;
        }
        TbPixel *out;
        out = &out_line[start_w];
        unsigned int precor_y;
        unsigned int precor_x;
        precor_x = subpos_y;
        precor_y = subpos_x;
        int w;
        for (w = end_w-start_w; w > 0; w--)
        {
            SubtlCodedCoords pnmap_idx;
            pnmap_idx = ((precor_x>>16)) + (((SubtlCodedCoords)(precor_y>>16)) * (game.map_subtiles_x + 1) );
            unsigned short kind = world_paged ? panel_map_code_at((MapSubtlCoord)(precor_x>>16), (MapSubtlCoord)(precor_y>>16))
                                              : PanelMap[pnmap_idx];
            *out = (kind <= PnC_Abyss) ? MapKindColours[kind][*out] : ((kind < PnC_End) ? PanelColours[kind] : 0);
            precor_x += shift_y;
            precor_y -= shift_x;
            out++;
        }
        out_line += MapDiagonalLength;
        shift_stl_x += shift_x;
        shift_stl_y += shift_y;
    }
}

/**
 * After panel_map_draw_slabs + panel_map_draw_overlay_things have finished
 * writing into the renderer-owned pixel buffer, submit the minimap data to
 * the renderer so it appears in the frame.
 */
void panel_map_submit_to_renderer(void)
{
    UIRenderer_SubmitMinimap(PanelMapX, PanelMapY, MapDiagonalLength, MapShapeStart, MapShapeEnd);
    s_minimap_pixels = NULL;
}
/******************************************************************************/
