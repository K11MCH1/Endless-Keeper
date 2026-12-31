/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file GameUI.cpp
 *     Owner/orchestrator of the composed in-game UI.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kfx/ui/GameUI.h"

#include "frontmenu_ingame_tabs.h" /* draw_whole_status_panel */
#include "frontend.h"              /* draw_gui */
#include "engine_redraw.h"         /* draw_overlay_compass */
#include "gui_msgs.h"              /* message_draw */
#include "power_hand.h"            /* draw_power_hand */
#include "gui_boxmenu.h"           /* gui_draw_all_boxes */
#include "kfx/renderer/RendererManager.h"
#include "player_data.h"           /* struct PlayerInfo, PVT_MapScreen, local_state */
#include "gui_parchment.h"         /* get_local_map_fade */
#include "bflib_basics.h"          /* TbBool */
#include "local_camera.h"
#include "observer.h"
#include "world_daynight.h"
#include "world_circles.h"
#include "chat_box.h"
#include "world_creature_window.h"
#include "world_keeper_panel.h"
#include "world_level_window.h"
#include "world_inventory.h"
#include "world_touch.h"
#include "world_side_panel.h"
#include "world_game_menu.h"
#include "roomspace.h"
#include "world_pentagram_screen.h"
#include "world_social_screen.h"
#include "world_reaper.h"
#include "world_debug_menu.h"
#include "gui_frontmenu.h"         /* menu_is_active */

#include "post_inc.h"

/******************************************************************************/

GameUI& GameUI::Get()
{
    static GameUI s_instance;
    return s_instance;
}

bool GameUI::IsActiveForCurrentView(const struct PlayerInfo* player) const
{
    if (!player) {
        return false;
    }
    return (get_local_view_type() != PVT_MapScreen) && (get_local_map_fade() == PVT_None);
}

void GameUI::DrawFrame(struct PlayerInfo* player)
{
    observer_update_cursor();
    if (dm_report_open() || !IsActiveForCurrentView(player)) {
        return;
    }

    TbBool show_sidebar = local_state.show_gui;

    if (show_sidebar) {
        draw_whole_status_panel();
    }
    chat_box_turn(); /* an endless server's chat box opens, closes and moves with the message dialogs */
    /* endless: the creature window and the World Boss window are windows over the view - what the view draws over
       itself (the day's dial, the World Boss strip and bar, the messages) goes under them, not across their titles
       and their top rows */
    const bool window_on_top = world_creature_window_open() || menu_is_active(GMnu_WORLD_BOSS_PICK) || world_keeper_panel_open() ||
        world_level_window_open();
    /* (the Pentagram's screen hides the game: its menus, message box, dial and chat box are not drawn over it; the
       message box was, the user 2026-11-27) */
    const bool pentagram = world_pentagram_screen_open() || world_social_screen_open(); /* (the Social screen's the same) */
    if (window_on_top && !pentagram) {
        world_daynight_draw();
        message_draw();
        if (show_sidebar)
            world_side_buffs_draw(); /* endless: the buffs row, under the window */
    }
    if (!pentagram)
        draw_gui();
    if (!window_on_top && !pentagram) {
        world_daynight_draw();
    }
    if (show_sidebar && !pentagram) {
        if (world_side_panel_on())
            world_side_panel_draw_over(); /* endless, the modern side panel's compass letters */
        else if (!menu_is_active(GMnu_WORLD_BOSS_PICK)) /* (endless: the boss's Players list lies over the classic minimap) */
            draw_overlay_compass(local_state.minimap_pos_x, local_state.minimap_pos_y);
        if (!window_on_top)
            world_side_buffs_draw(); /* endless: the buffs row beside the minimap (either panel) */
    }

    if (!window_on_top && !pentagram) {
        message_draw();
    }
    world_circles_draw(); /* endless worlds: a breached circle's name */
    if (!pentagram)
        world_reaper_hud_draw(); /* endless worlds: the Heart's Reaper icon, top right (once the Heart is unlocked) */
    if (!pentagram)
        world_debug_menu_draw(); /* the DEBUG button and its window (cheats on) */
    if (!pentagram) {
        chat_box_draw_faded();
        chat_box_draw_input();
    }
    world_social_screen_draw(); /* endless: the Social screen, under a player's Profile (the Keeper panel) */
    world_keeper_panel_draw_last(); /* endless: the Keeper panel over everything but the Hand */
    world_pentagram_screen_draw(); /* endless: the Pentagram's screen over everything */
    if (!pentagram)
        world_level_window_draw_last(); /* endless: Rooms & Spells To Level, the same (its slots are the Pentagram's) */
    if (!pentagram)
        world_inventory_draw(); /* endless: the Keepsakes Inventory (a Treasury's gem; the Library's slots) */
    if (!dm_result_visible()) world_touch_draw(!window_on_top && !pentagram && !world_inventory_open());
    world_level_book_draw(); /* endless: the spellbook over the Library the Hand is on, under the Hand */
    if (!window_on_top && !pentagram)
        roomspace_draw_highlight_size();
    if (!window_on_top && !pentagram && !world_inventory_open() && !world_coop_prompt_open() && !world_game_menu_open())
        draw_allied_hands();
    world_hand_draw_hover(); /* endless: the open Hand over the Soul Container's picture and the book */
    draw_power_hand();
    world_game_menu_draw(); /* endless (2026-12-08): the Game Menu over everything (world_game_menu.c) */
    gui_draw_all_boxes();
}

/******************************************************************************/
// C shim

extern "C" {

void GameUI_DrawFrame(struct PlayerInfo* player)
{
    GameUI::Get().DrawFrame(player);
}

} // extern "C"
