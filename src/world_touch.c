/* Endless Keeper: Android's dungeon view shortcuts. */
#include "pre_inc.h"
#include "world_touch.h"
#include <stdlib.h>
#include <stdio.h>
#include "bflib_mouse.h"
#include "bflib_datetm.h"
#include "kjm_input.h"
#include "game_legacy.h"
#include "player_data.h"
#include "local_camera.h"
#include "observer.h"
#include "replay.h"
#include "frontend.h"
#include "gui_parchment.h"
#include "vidmode.h"
#include "config_magic.h"
#include <string.h>
#include "config.h"
#include "config_keeperfx.h"
#include "config_strings.h"
#include "config_objects.h"
#include "engine_render.h"
#include "front_simple.h"
#include "frontmenu_ingame_tabs.h"
#include "room_data.h"
#include "thing_objects.h"
#include "world_champion.h"
#include "world_side_panel.h"
#include "ui_safe_area.h"
#include "ui_molten.h"
#include "world_stream.h"
#include "world_attract.h"
#include "world_game_menu.h"
#include "post_inc.h"

TbBool world_touch_enabled(void)
{
#ifdef KFX_ANDROID
    return true;
#else
    static int test = -1;
    if (test < 0)
        test = getenv("KFX_TOUCH_TEST") != NULL;
    return test;
#endif
}

enum TouchAction { Touch_Slap, Touch_Heart, Touch_Champion, Touch_Count };
static TbBool armed;
static int cx, radius, cy[Touch_Count];
static int finish_x, finish_y, finish_w, finish_h;

static int touch_radius(void)
{
    const int height = ui_safe_bottom_edge() - ui_safe_top;
    return min(max(23, height / 20), height / 12);
}

/* Event boxes can stay open while settings change. Leave their buttons clear even if the
   player switches these shortcuts on after opening the box. */
int world_touch_column_width(void)
{
    return world_touch_enabled() ? 2 * (touch_radius() * 6 / 5) : 0;
}

int world_touch_dial_units(int units)
{
    if (!world_touch_enabled() || !(show_slap_button || show_go_to_heart_button || show_possess_champion_button))
        return units;
    /* The Classic dial, day label and boss timer must fit above the first button. */
    return min(units, max(1, (ui_safe_bottom_edge() - ui_safe_top) / 18));
}

int world_touch_tip_edge(void)
{
    return radius > 0 && get_local_view_type() == PVT_DungeonTop ? cx - radius : ui_safe_right_edge();
}

TbBool world_touch_slap_active(void)
{
    return armed && show_slap_button && cy[Touch_Slap] && get_local_view_type() == PVT_DungeonTop;
}

static int touch_action(long x, long y)
{
    if (!radius || get_local_view_type() != PVT_DungeonTop || get_local_map_fade() != PVT_None ||
        world_game_menu_open() || a_menu_window_is_active())
        return -1;
    const long dx = x - cx;
    if (dx < -radius || dx > radius)
        return -1;
    for (int i = 0; i < Touch_Count; i++)
    {
        const long dy = y - cy[i];
        if (cy[i] && dy >= -radius && dy <= radius && dx * dx + dy * dy <= radius * radius)
            return i;
    }
    return -1;
}

/* A campaign can end while building or casting. Finish is independent of the
   Endless shortcuts, the current hand mode and the objective being dismissed. */
static TbBool can_finish(void)
{
    if (dm_result_visible()) return !dm_report_open();
    if (game.game_kind != GKind_LocalGame || replay.load_enable || world_mode_active() || observer_is_active() ||
        world_attract_active() || get_local_view_type() != PVT_DungeonTop || get_local_map_fade() != PVT_None ||
        a_menu_window_is_active() || (game.operation_flags & GOF_Paused))
        return false;
    const struct PlayerInfo *player = get_my_player();
    return player->victory_state == VicS_WonLevel || player->victory_state == VicS_LostLevel;
}

static TbBool over_finish(long x, long y)
{
    return finish_w && x >= finish_x && x < finish_x + finish_w &&
        y >= finish_y && y < finish_y + finish_h && can_finish();
}

TbBool world_touch_over(long x, long y)
{
    return over_finish(x, y) || touch_action(x, y) >= 0;
}

/* Scripted tap on the very same rectangle as the Android control. */
void world_touch_test_finish(void)
{
    if (finish_w && getenv("KFX_DM_REPORT_TEST")) {
        LbMouseSetPositionInitial((finish_x+finish_w/2)/max(1,pixel_size),(finish_y+finish_h/2)/max(1,pixel_size));
        left_button_clicked = 1;
    }
}

TbBool world_touch_finish_pressed(void)
{
    if (!over_finish(GetMouseX(), GetMouseY()))
        return false;
    const TbBool pressed = left_button_clicked;
    left_button_clicked = left_button_held = left_button_released = 0;
    return pressed;
}

TbBool world_touch_inputs(void)
{
    const int action = touch_action(GetMouseX(), GetMouseY());
    if (action < 0)
        return false;
    /* The bridge can send both edges in one turn, or hold the press for another frame. */
    if (left_button_clicked)
    {
        switch (action)
        {
        case Touch_Slap:
            armed = !armed;
            break;
        case Touch_Heart:
            go_to_my_next_room_of_type(RoK_DUNGHEART);
            break;
        case Touch_Champion:
            world_champion_possess_key();
            break;
        }
    }
    left_button_clicked = left_button_held = left_button_released = 0;
    return true;
}

/* Use a still of the actual Soul Container, including a replacement animation from a mod. */
static unsigned char *touch_heart(int *w, int *h)
{
    const unsigned short anim = get_object_model_stats(ObjMdl_SoulCountainer)->sprite_anim_idx;
    const unsigned char *data;
    int32_t idx;
    if (!resolve_keepersprite_draw_data(anim, 0, 0, &idx, &data, w, h, NULL) || *w <= 0 || *h <= 0)
        return NULL;
    const struct TbSprite sprite = {.Data = (TbSpriteData)data, .SWidth = *w, .SHeight = *h};
    unsigned char *px = calloc((size_t)*w * *h, 4);
    if (px)
        ui_sprite_rgba(&sprite, engine_palette, px);
    return px;
}

static void touch_icon(struct UiCanvas *c, int action, int slap, int x, int y)
{
    if (action == Touch_Slap)
    {
        um_icon_draw(c, slap, x - radius, y - radius, x + radius, y + radius, 0.76f, armed ? 1.45f : 1.15f);
        return;
    }
    static unsigned char *pixels[Touch_Count];
    static int widths[Touch_Count], heights[Touch_Count];
    if (!pixels[action])
    {
        int *w = &widths[action], *h = &heights[action];
        pixels[action] = action == Touch_Heart ? touch_heart(w, h) :
            world_png_rgba_read(prepare_file_path(FGrp_FxData, "ui_icons/HUD/champion_crown.png"), w, h);
    }
    const int w = widths[action], h = heights[action];
    if (!pixels[action] || w <= 0 || h <= 0)
        return;
    const float scale = (action == Touch_Heart ? 1.50f : 1.36f) * radius / max(w, h);
    const int dw = max(1, (int)(w * scale + 0.5f)), dh = max(1, (int)(h * scale + 0.5f));
    ui_image_gain(c, x - dw / 2, y - dh / 2, dw, dh, pixels[action], w, h, 1.1f);
}

static void draw_finish(struct UmHost *host)
{
    const int height = ui_safe_bottom_edge() - ui_safe_top;
    const int width = ui_safe_right_edge() - ui_safe_left;
    if (height < 12 || width < 12)
        return;
    const int r = touch_radius();
    finish_h = clamp(r * 2 * ui_scale_percent / 100, height / 12, height / 7);
    finish_w = min(4 * finish_h, width / 2);
    finish_x = ui_safe_right_edge() - r / 2 - finish_w;
    finish_y = ui_safe_top + r;
    const char *label = get_string(GUIStr_FinishLevel);
    if (um_host_begin(host, finish_w, finish_h, label))
    {
        const unsigned long start = LbTimerClock();
        const struct UmStyle style = {finish_h / 48.0f, um_host_flat()};
        const float pad = 2 * style.u;
        um_button(&host->canvas, &style, pad, pad, finish_w - pad, finish_h - pad,
            UmB_Primary, UmS_Normal, 22 * style.u, label);
        um_host_painted(host, start);
    }
    um_host_show(host, finish_x, finish_y);
}

void world_touch_draw(TbBool unobstructed)
{
    /* A single canvas keeps the entire column in the existing Slap texture slot. */
    static struct UmHost host = {.name = "touch", .slot = UmSl_AllyBar, .gen = 0x53000000};
    static GameTurn last_turn;
    if (!world_touch_enabled())
        return;
    radius = 0;
    finish_w = 0;
    memset(cy, 0, sizeof(cy));
    const TbBool playing = world_mode_active() && !world_attract_active() && !observer_is_active();
    if (!playing || get_gameturn() < last_turn || !show_slap_button)
        armed = false;
    last_turn = get_gameturn();
    if (unobstructed && can_finish())
    {
        draw_finish(&host);
        return;
    }
    if (!playing || !unobstructed || !local_state.show_gui ||
        get_local_view_type() != PVT_DungeonTop || get_local_map_fade() != PVT_None ||
        a_menu_window_is_active() || world_game_menu_open() || get_local_user_state_prediction()->work_state != PSt_CtrlDungeon)
        return;

    const TbBool show[Touch_Count] = {show_slap_button, show_go_to_heart_button, show_possess_champion_button};
    const int count = show[Touch_Slap] + show[Touch_Heart] + show[Touch_Champion];
    const int height = ui_safe_bottom_edge() - ui_safe_top;
    if (!count || height < 12)
        return;
    radius = touch_radius();
    const int half = radius * 6 / 5, step = 2 * half;
    cx = ui_safe_right_edge() - half;
    const int top = ui_safe_top + height / 2 - half;
    int row = 0;
    for (int i = 0; i < Touch_Count; i++)
        if (show[i])
            cy[i] = top + half + step * row++;

    const int slap = get_power_model_stats(PwrK_SLAP)->bigsym_sprite_idx;
    char key[64];
    snprintf(key, sizeof(key), "%d %d %d %d%d%d", radius, (int)armed, slap, show[0], show[1], show[2]);
    if (um_host_begin(&host, step, step * count, key))
    {
        const unsigned long start = LbTimerClock();
        struct UiCanvas *c = &host.canvas;
        const float u = half / 60.0f;
        for (int i = 0; i < Touch_Count; i++)
        {
            if (!show[i])
                continue;
            const int y = cy[i] - top;
            const float l = half - radius, r = half + radius, t = y - radius, b = y + radius;
            const TbBool lit = i == Touch_Slap && armed;
            if (lit && !um_host_flat())
                ui_glow_rrect(c, l, t, r, b, radius, 10*u, UIC(255,126,20,210));
            ui_fill_rrect(c, l, t, r, b, radius, lit ? UIC(255,205,83,255) : UIC(186,137,62,255),
                lit ? UIC(255,96,12,255) : UIC(80,45,18,255), false);
            const float inset = (lit ? 6 : 3) * u;
            ui_fill_rrect(c, l + inset, t + inset, r - inset, b - inset, radius - inset,
                lit ? UIC(150,45,6,255) : UIC(41,22,14,255), UIC(12,6,3,255), false);
            if (lit)
                ui_stroke_rrect(c, l, t, r, b, radius, 2*u, UM_LIGHT);
            touch_icon(c, i, slap, half, y);
        }
        um_host_painted(&host, start);
    }
    um_host_show(&host, cx - half, top);
}
