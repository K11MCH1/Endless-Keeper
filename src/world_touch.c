/* Endless Keeper: Android's slap toggle. Only the normal slap packet leaves this machine. */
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
#include "frontend.h"
#include "gui_parchment.h"
#include "vidmode.h"
#include "config_magic.h"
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

static TbBool armed;
static int cx, cy, radius;

TbBool world_touch_slap_active(void)
{
    return armed && radius > 0 && get_local_view_type() == PVT_DungeonTop;
}

TbBool world_touch_slap_inputs(void)
{
    if (!radius)
        return false;
    const int dx = GetMouseX() - cx, dy = GetMouseY() - cy;
    if (dx * dx + dy * dy > radius * radius)
        return false;
    /* The bridge synthesizes the press when the finger lifts. Consume both edges
       now so a delayed release cannot reach the dungeon. */
    if (left_button_clicked)
        armed = !armed;
    left_button_clicked = left_button_held = left_button_released = 0;
    return true;
}

void world_touch_slap_draw(TbBool unobstructed)
{
    static struct UmHost host = {.name = "slap", .slot = UmSl_AllyBar, .gen = 0x53000000}; /* never in possession */
    static GameTurn last_turn;
    radius = 0;
    if (!world_touch_enabled())
        return;
    const TbBool playing = world_mode_active() && !world_attract_active() && !observer_is_active();
    if (!playing || get_gameturn() < last_turn)
        armed = false;
    last_turn = get_gameturn();
    if (!playing || !unobstructed ||
        get_local_view_type() != PVT_DungeonTop || get_local_map_fade() != PVT_None ||
        a_menu_window_is_active() || world_game_menu_open() || get_local_user_state_prediction()->work_state != PSt_CtrlDungeon)
        return;
    const int height = ui_safe_bottom_edge() - ui_safe_top;
    radius = max(23, height / 20);
    const int half = radius * 6 / 5;
    cx = ui_safe_right_edge() - half;
    cy = ui_safe_top + height / 2;
    const int sprite = get_power_model_stats(PwrK_SLAP)->bigsym_sprite_idx;
    char key[48];
    snprintf(key, sizeof(key), "%d %d %d", half, (int)armed, sprite);
    if (um_host_begin(&host, 2 * half, 2 * half, key))
    {
        const unsigned long start = LbTimerClock();
        struct UiCanvas *c = &host.canvas;
        const float u = half / 60.0f, a = half - radius, b = half + radius;
        if (armed && !um_host_flat())
            ui_glow_rrect(c, a,a,b,b, radius, 10*u, UIC(255,126,20,210));
        /* The game's Slap power icon, including any custom spell artwork. */
        ui_fill_rrect(c, a, a, b, b, radius, armed ? UIC(255,205,83,255) : UIC(186,137,62,255),
            armed ? UIC(255,96,12,255) : UIC(80,45,18,255), false);
        const float inset = (armed ? 6 : 3) * u;
        ui_fill_rrect(c, a + inset, a + inset, b - inset, b - inset, radius - inset,
            armed ? UIC(150,45,6,255) : UIC(41,22,14,255), UIC(12,6,3,255), false);
        if (armed)
            ui_stroke_rrect(c, a, a, b, b, radius, 2*u, UM_LIGHT);
        um_icon_draw(c, sprite, a, a, b, b, 0.76f, armed ? 1.45f : 1.15f);
        um_host_painted(&host, start);
    }
    um_host_show(&host, cx - half, cy - half);
}
