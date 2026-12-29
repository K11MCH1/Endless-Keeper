/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file frontmenu_ingame_tabs.h
 *     Header file for frontmenu_ingame_tabs.c.
 * @par Purpose:
 *     Main in-game GUI, visible during gameplay.
 * @par Comment:
 *     Just a header file - #defines, typedefs, function prototypes etc.
 * @author   KeeperFX Team
 * @date     05 Jan 2009 - 03 Jan 2011
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#ifndef DK_FRONTMENU_INGAMETABS_H
#define DK_FRONTMENU_INGAMETABS_H

#include "globals.h"

#include "bflib_guibtns.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
#pragma pack(1)

struct GuiMenu;
struct GuiButton;

enum IngameButtonGroupIDs {
    GID_NONE = 0,
    GID_MINIMAP_AREA,
    GID_TABS_AREA,
    GID_INFO_PANE,
    GID_ROOM_PANE,
    GID_POWER_PANE,
    GID_TRAP_PANE,
    GID_DOOR_PANE,
    GID_CREATR_PANE,
    GID_MESSAGE_AREA,
};

/******************************************************************************/
/** The Creatures tab's rows of a kind: the classic panel shows 6; endless's modern side panel as many as it has room for,
 *  up to CREATURE_TAB_ROWS_MAX (2026-12-08; 36 covers UI scale 50% on a 4:3 or 5:4 screen) */
#define CREATURE_TAB_ROWS_MAX 36
extern int creature_tab_rows;
enum CreaturePickupOrder {
    CrPick_Normal = 0,
    CrPick_Highest,
    CrPick_Lowest,
};
void gui_cycle_creature_pickup(struct GuiButton *gbtn);
void gui_draw_creature_pickup(struct GuiButton *gbtn);
const char *creature_pickup_label(void);
/** The Information tab's rows of a keeper (this keeper's own first): the classic panel shows 4; the modern side panel as
 *  many as it has room for, up to QUERY_TAB_ROWS_MAX (2026-12-08) */
#define QUERY_TAB_ROWS_MAX 36
extern int query_tab_rows;
/** Endless: the modern side panel's keeper rows scrolled (the rows after this keeper's own), its scroll bar (2026-12-11) */
extern int query_tab_top;
int world_info_panel_keepers(void);
/** Endless: the keeper in a row of the Information tab (-1: none); its buttons hold the row, not the player */
PlayerNumber world_info_panel_player(int idx);
extern int32_t activity_list[4 * CREATURE_TAB_ROWS_MAX];
extern char gui_room_type_highlighted;
extern char gui_door_type_highlighted;
extern char gui_trap_type_highlighted;
extern char gui_creature_type_highlighted;
extern unsigned long first_person_instance_top_half_selected;

#pragma pack()
/******************************************************************************/
extern struct GuiMenu main_menu;
extern struct GuiMenu room_menu;
extern struct GuiMenu spell_menu;
extern struct GuiMenu spell_lost_menu;
extern struct GuiMenu trap_menu;
extern struct GuiMenu creature_menu;
extern struct GuiMenu event_menu;
extern struct GuiMenu query_menu;
extern struct GuiMenu creature_query_menu1;
extern struct GuiMenu creature_query_menu2;
extern struct GuiMenu creature_query_menu3;
extern struct GuiMenu creature_query_menu4;
extern struct GuiMenu creature_query_menu5;
void gui_creature_query_background2(struct GuiMenu *gmnu);
extern struct TiledSprite status_panel;
extern struct Around const draw_square[];
extern struct GuiMenu spell_menu2;
extern struct GuiMenu room_menu2;
extern struct GuiMenu trap_menu2;

#define AROUND_2x2_PIXEL      4
#define AROUND_3x3_PIXEL      9
#define AROUND_4x4_PIXEL      16
#define AROUND_5x5_PIXEL      25
#define AROUND_6x6_PIXEL      36

#define ONE_PIXEL       2048
#define TWO_PIXELS      1024
#define THREE_PIXELS     512
#define FOUR_PIXELS      256

extern const short pixels_needed[];

/******************************************************************************/
short get_pixels_scaled_and_zoomed(long basic_zoom);
short scale_pixel(long basic_zoom);
void gui_zoom_in(struct GuiButton *gbtn);
void gui_zoom_out(struct GuiButton *gbtn);
void gui_go_to_map(struct GuiButton *gbtn);
void gui_set_page(struct GuiButton *gbtn);
void draw_whole_status_panel(void);
void gui_set_button_flashing(long btn_idx, long gameturns);
short button_designation_to_tab_designation(short btn_designt_id);
short get_button_designation(short btn_group, short btn_item);
void draw_placefiller(long scr_x, long scr_y, long units_per_px);

void gui_over_creature_button(struct GuiButton* gbtn);

void update_room_tab_to_config(void);
void update_trap_tab_to_config(void);
void update_powers_tab_to_config(void);

void go_to_my_next_room_of_type(RoomKind rkind);
RoomIndex find_my_next_room_of_type(RoomKind rkind);
RoomIndex find_next_room_of_type(PlayerNumber plyr_idx, RoomKind rkind);

void gui_query_next_creature_of_owner_and_model(struct GuiButton *gbtn);
void gui_query_next_creature_of_owner(struct GuiButton *gbtn);
void gui_set_query(struct GuiButton *gbtn);
void gui_go_to_next_creature(struct GuiButton *gbtn);
void gui_go_to_next_creature_activity(struct GuiButton *gbtn);
void gui_go_to_next_wanderer(struct GuiButton *gbtn);
void gui_go_to_next_worker(struct GuiButton *gbtn);
void gui_go_to_next_fighter(struct GuiButton *gbtn);
void gui_go_to_next_room(struct GuiButton *gbtn);
void gui_go_to_next_trap(struct GuiButton *gbtn);
void gui_go_to_next_door(struct GuiButton *gbtn);
void gui_go_to_next_spell(struct GuiButton *gbtn);

void gui_set_tend_to(struct GuiButton *gbtn);
int gui_hellhound_role(const struct GuiButton *gbtn);
void maintain_spell_next_page_button(struct GuiButton *gbtn);
void maintain_room_next_page_button(struct GuiButton *gbtn);
void maintain_trap_next_page_button(struct GuiButton *gbtn);
void gui_switch_players_visible(struct GuiButton* gbtn);
void gui_scroll_activity_up(struct GuiButton *gbtn);
void gui_scroll_activity_down(struct GuiButton *gbtn);

void go_to_adjacent_menu_tab(int direction);
/** The Computer Assist slot (0..3) the keeper's assistant is, or -1 (Endless Keeper: the Game Menu shows it too). */
int get_active_computer_assist_slot(void);
/******************************************************************************/
#ifdef __cplusplus
}
#endif
#endif
