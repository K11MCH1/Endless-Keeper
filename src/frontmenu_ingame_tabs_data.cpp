/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file frontmenu_ingame_tabs_data.cpp
 *     Main in-game GUI, visible during gameplay.
 * @par Purpose:
 *     Structures to show and maintain tabbed menu appearing ingame.
 * @par Comment:
 *     None.
 * @author   KeeperFX Team
 * @date     05 Jan 2009 - 11 Feb 2013
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "frontmenu_ingame_tabs.h"
#include "globals.h"
#include "bflib_basics.h"

#include "bflib_guibtns.h"
#include "bflib_sprite.h"
#include "bflib_sprfnt.h"
#include "bflib_vidraw.h"

#include "gui_frontbtns.h"
#include "world_classic_panel.h"
#include "gui_draw.h"
#include "frontend.h"
#include "frontmenu_saves.h"
#include "config_settings.h"
#include "config_strings.h"
#include "frontmenu_options.h"
#include "game_legacy.h"
#include "frontmenu_ingame_evnt.h"
#include "frontmenu_ingame_opts.h"
#include "sprites.h"
#include "player_instances.h"
#include "world_stream.h"
#include "world_misdeeds.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
void gui_go_to_map(struct GuiButton *gbtn);
void gui_turn_on_autopilot(struct GuiButton *gbtn);
void menu_tab_maintain(struct GuiButton *gbtn);
void gui_area_autopilot_button(struct GuiButton *gbtn);
void maintain_turn_on_autopilot(struct GuiButton *gbtn);
void gui_choose_room(struct GuiButton *gbtn);
void gui_area_event_button(struct GuiButton *gbtn);
void gui_remove_area_for_rooms(struct GuiButton *gbtn);
void gui_area_big_room_button(struct GuiButton *gbtn);
void gui_choose_spell(struct GuiButton *gbtn);
void gui_go_to_next_spell(struct GuiButton *gbtn);
void gui_area_spell_button(struct GuiButton *gbtn);
void gui_choose_special_spell(struct GuiButton *gbtn);
void gui_area_big_spell_button(struct GuiButton *gbtn);
void gui_choose_workshop_item(struct GuiButton *gbtn);
void gui_go_to_next_trap(struct GuiButton *gbtn);
void gui_over_trap_button(struct GuiButton *gbtn);
void maintain_trap(struct GuiButton *gbtn);
void gui_area_trap_button(struct GuiButton *gbtn);
void gui_go_to_next_door(struct GuiButton *gbtn);
void maintain_door(struct GuiButton *gbtn);
void gui_over_door_button(struct GuiButton *gbtn);
void gui_remove_area_for_traps(struct GuiButton *gbtn);
void gui_area_big_trap_button(struct GuiButton *gbtn);
void gui_area_trap_build_info_button(struct GuiButton* gbtn);
void maintain_big_trap(struct GuiButton *gbtn);
void gui_creature_query_background1(struct GuiMenu *gmnu);
void gui_creature_query_background2(struct GuiMenu *gmnu);
void maintain_room(struct GuiButton *gbtn);
void maintain_big_room(struct GuiButton *gbtn);
void maintain_spell(struct GuiButton *gbtn);
void maintain_big_spell(struct GuiButton *gbtn);
void maintain_trap(struct GuiButton *gbtn);
void maintain_door(struct GuiButton *gbtn);
void maintain_buildable_info(struct GuiButton *gbtn);
void pick_up_creature_doing_activity(struct GuiButton *gbtn);
void gui_go_to_next_creature_activity(struct GuiButton *gbtn);
void gui_go_to_next_room(struct GuiButton *gbtn);
void gui_over_room_button(struct GuiButton *gbtn);
void gui_area_room_button(struct GuiButton *gbtn);
void pick_up_next_creature(struct GuiButton *gbtn);
void gui_go_to_next_creature(struct GuiButton *gbtn);
void gui_area_anger_button(struct GuiButton *gbtn);
void gui_area_smiley_anger_button(struct GuiButton *gbtn);
void gui_area_experience_button(struct GuiButton *gbtn);
void gui_area_instance_button(struct GuiButton *gbtn);
void maintain_instance(struct GuiButton *gbtn);
void gui_select_possession_instance(struct GuiButton *gbtn);
void maintain_activity_up(struct GuiButton *gbtn);
void maintain_activity_down(struct GuiButton *gbtn);
void maintain_activity_pic(struct GuiButton *gbtn);
void maintain_activity_row(struct GuiButton *gbtn);
void gui_scroll_activity_up(struct GuiButton *gbtn);
void gui_scroll_activity_up(struct GuiButton *gbtn);
void gui_scroll_activity_down(struct GuiButton *gbtn);
void gui_scroll_activity_down(struct GuiButton *gbtn);
void maintain_activity_up(struct GuiButton *gbtn);
void maintain_activity_down(struct GuiButton *gbtn);
void maintain_activity_pic(struct GuiButton *gbtn);
void maintain_activity_row(struct GuiButton *gbtn);
void gui_activity_background(struct GuiMenu *gmnu);
void gui_area_ally(struct GuiButton *gbtn);
void gui_area_stat_button(struct GuiButton *gbtn);
void maintain_event_button(struct GuiButton *gbtn);
void gui_toggle_ally(struct GuiButton *gbtn);
void maintain_ally(struct GuiButton *gbtn);
void maintain_prison_bar(struct GuiButton *gbtn);
void maintain_flee_bar(struct GuiButton *gbtn);
void maintain_player_info_button(struct GuiButton *gbtn);
void pick_up_next_wanderer(struct GuiButton *gbtn);
void gui_go_to_next_wanderer(struct GuiButton *gbtn);
void pick_up_next_worker(struct GuiButton *gbtn);
void gui_go_to_next_worker(struct GuiButton *gbtn);
void pick_up_next_fighter(struct GuiButton *gbtn);
void gui_go_to_next_fighter(struct GuiButton *gbtn);
void gui_area_payday_button(struct GuiButton *gbtn);
void gui_area_research_bar(struct GuiButton *gbtn);
void gui_area_workshop_bar(struct GuiButton *gbtn);
void gui_area_player_creature_info(struct GuiButton *gbtn);
void gui_area_player_room_info(struct GuiButton *gbtn);
void spell_lost_first_person(struct GuiButton *gbtn);
void gui_set_tend_to(struct GuiButton *gbtn);
void gui_set_query(struct GuiButton *gbtn);
void maintain_query_button(struct GuiButton *gbtn);
void maintain_player_page2(struct GuiButton *gbtn);
void gui_set_page(struct GuiButton* gbtn);
/******************************************************************************/
struct GuiButtonInit main_menu_buttons[] = {
  {LbBtnT_NormalBtn,    BID_OPTIONS, 0, 0,                 NULL,           NULL,  NULL,               0,  68,   0,  68,   0, 68, 16, gui_area_new_normal_button, GPS_rpanel_rpanel_btn_quit_act, GUIStr_MnuOptionsDesc,&options_menu, {0},        0, NULL },
  {LbBtnT_NormalBtn,BID_MAP_ZOOM_IN, 0, 0,          gui_zoom_in,           NULL,  NULL,               0, 112,   4, 114,   4, 26, 66, gui_area_new_vertical_button, GPS_rpanel_rpanel_mapbt2a, GUIStr_PaneZoomInDesc,      0,       {0},            0, NULL },
  {LbBtnT_NormalBtn,BID_MAP_ZOOM_OU, 0, 0,         gui_zoom_out,           NULL,  NULL,               0, 110,  70, 114,  70, 26, 66, gui_area_new_vertical_button, GPS_rpanel_rpanel_mapbt3a, GUIStr_PaneZoomOutDesc,     0,       {0},            0, NULL },
  {LbBtnT_NormalBtn,BID_MAP_ZOOM_FS, 0, 0,        gui_go_to_map,           NULL,  NULL,               0,   0,   0,   0,   0, 30, 31, gui_area_new_vertical_button, GPS_rpanel_rpanel_btn_bigmap_act, GUIStr_PaneLargeMapDesc,    0,       {0},            0, NULL },
  {LbBtnT_NormalBtn,     BID_ASSIST, 0, 0,gui_turn_on_autopilot,           NULL,  NULL,               0,   0,  70,   0,  70, 16, 67, gui_area_autopilot_button, GPS_rpanel_rpanel_btn_cassisti_act, GUIStr_Empty,               0,       {0},            0, maintain_turn_on_autopilot },
  { LbBtnT_RadioBtn,   BID_INFO_TAB, 0, 0,    gui_set_menu_mode,           NULL,  NULL,      GMnu_QUERY,   0, 154,   0, 154, 28, 34, gui_draw_tab, GPS_rpanel_rpanel_tab_infoa, GUIStr_InformationPanelDesc,0,{.ptr = &info_tag},     0, menu_tab_maintain },
  { LbBtnT_RadioBtn,   BID_ROOM_TAB, 0, 0,    gui_set_menu_mode,           NULL,  NULL,       GMnu_ROOM,  28, 154,  28, 154, 28, 34, gui_draw_tab, GPS_rpanel_rpanel_tab_rooma, GUIStr_RoomPanelDesc,       0,{.ptr = &room_tag},     0, menu_tab_maintain },
  { LbBtnT_RadioBtn,  BID_SPELL_TAB, 0, 0,    gui_set_menu_mode,           NULL,  NULL,      GMnu_SPELL,  56, 154,  56, 154, 28, 34, gui_draw_tab, GPS_rpanel_rpanel_tab_spela, GUIStr_ResearchPanelDesc,   0,{.ptr = &spell_tag},    0, menu_tab_maintain },
  { LbBtnT_RadioBtn,  BID_MNFCT_TAB, 0, 0,    gui_set_menu_mode,           NULL,  NULL,       GMnu_TRAP,  84, 154,  84, 154, 28, 34, gui_draw_tab, GPS_rpanel_rpanel_tab_wrksha, GUIStr_WorkshopPanelDesc,   0,{.ptr = &trap_tag},     0, menu_tab_maintain },
  { LbBtnT_RadioBtn, BID_CREATR_TAB, 0, 0,    gui_set_menu_mode,           NULL,  NULL,   GMnu_CREATURE, 112, 154, 112, 154, 28, 34, gui_draw_tab, GPS_rpanel_rpanel_tab_crtra, GUIStr_CreaturePanelDesc,   0,{.ptr = &creature_tag}, 0, menu_tab_maintain },
  {LbBtnT_NormalBtn,   BID_MSG_EV01, 0, 0,       gui_open_event, gui_kill_event,  NULL,               0, 138, 360, 138, 360, 24, 30, gui_area_event_button,             0, GUIStr_Empty,               0,       {0},            0, maintain_event_button },
  {LbBtnT_NormalBtn,   BID_MSG_EV02, 0, 0,       gui_open_event, gui_kill_event,  NULL,               0, 138, 330, 138, 330, 24, 30, gui_area_event_button,             0, GUIStr_Empty,               0,       {1},            0, maintain_event_button },
  {LbBtnT_NormalBtn,   BID_MSG_EV03, 0, 0,       gui_open_event, gui_kill_event,  NULL,               0, 138, 300, 138, 300, 24, 30, gui_area_event_button,             0, GUIStr_Empty,               0,       {2},            0, maintain_event_button },
  {LbBtnT_NormalBtn,   BID_MSG_EV04, 0, 0,       gui_open_event, gui_kill_event,  NULL,               0, 138, 270, 138, 270, 24, 30, gui_area_event_button,             0, GUIStr_Empty,               0,       {3},            0, maintain_event_button },
  {LbBtnT_NormalBtn,   BID_MSG_EV05, 0, 0,       gui_open_event, gui_kill_event,  NULL,               0, 138, 240, 138, 240, 24, 30, gui_area_event_button,             0, GUIStr_Empty,               0,       {4},            0, maintain_event_button },
  {LbBtnT_NormalBtn,   BID_MSG_EV06, 0, 0,       gui_open_event, gui_kill_event,  NULL,               0, 138, 210, 138, 210, 24, 30, gui_area_event_button,             0, GUIStr_Empty,               0,       {5},            0, maintain_event_button },
  {LbBtnT_NormalBtn,   BID_MSG_EV07, 0, 0,       gui_open_event, gui_kill_event,  NULL,               0, 138, 180, 138, 180, 24, 30, gui_area_event_button,             0, GUIStr_Empty,               0,       {6},            0, maintain_event_button },
  {LbBtnT_NormalBtn,   BID_MSG_EV08, 0, 0,       gui_open_event, gui_kill_event,  NULL,               0, 138, 150, 138, 150, 24, 30, gui_area_event_button,             0, GUIStr_Empty,               0,       {7},            0, maintain_event_button },
  {LbBtnT_NormalBtn,   BID_MSG_EV09, 0, 0,       gui_open_event, gui_kill_event,  NULL,               0, 138, 120, 138, 120, 24, 30, gui_area_event_button,             0, GUIStr_Empty,               0,       {8},            0, maintain_event_button },
  {LbBtnT_NormalBtn,   BID_MSG_EV10, 0, 0,       gui_open_event, gui_kill_event,  NULL,               0, 138,  90, 138,  90, 24, 30, gui_area_event_button,             0, GUIStr_Empty,               0,       {9},            0, maintain_event_button },
  {LbBtnT_NormalBtn,   BID_MSG_EV11, 0, 0,       gui_open_event, gui_kill_event,  NULL,               0, 138,  60, 138,  60, 24, 30, gui_area_event_button,             0, GUIStr_Empty,               0,      {10},            0, maintain_event_button },
  {LbBtnT_NormalBtn,   BID_MSG_EV12, 0, 0,       gui_open_event, gui_kill_event,  NULL,               0, 138,  30, 138,  30, 24, 30, gui_area_event_button,             0, GUIStr_Empty,               0,      {11},            0, maintain_event_button },
  {LbBtnT_NormalBtn,   BID_MSG_EV13, 0, 0,       gui_open_event, gui_kill_event,  NULL,               0, 138,   0, 138,   0, 24, 30, gui_area_event_button,             0, GUIStr_Empty,               0,      {12},            0, maintain_event_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0,                 NULL,           NULL,  NULL,               0,  22, 122,  22, 122, 94, 40, NULL,                              0, GUIStr_TeamMoneyAvailable,  0,       {0},            0, NULL },
  {              -1,    BID_DEFAULT, 0, 0,                 NULL,           NULL,  NULL,               0,   0,   0,   0,   0,  0,  0, NULL,                              0,   0,                        0,       {0},            0, NULL },
};

/* Placed below overflowing Classic lists. Off-screen until the layout runs. */
#define CLASSIC_ARROW(sprite) {LbBtnT_HoldableBtn, BID_DEFAULT, 0, 0, world_classic_scroll_click, world_classic_scroll_click, NULL, 0, -4000, -4000, -4000, -4000, 22, 24, gui_area_new_normal_button, sprite, GUIStr_Empty, NULL, {0}, 0, world_classic_scroll_maintain }
#define CLASSIC_ARROWS CLASSIC_ARROW(GPS_rpanel_rpanel_btn_up_act), CLASSIC_ARROW(GPS_rpanel_rpanel_btn_down_act)

struct GuiButtonInit room_menu_buttons[] = {
  {LbBtnT_NormalBtn,  BID_ROOM_TD01, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0, 2,238,  6, 242, 32, 36, gui_area_room_button, GPS_room_treasury_std_s, CpgStr_RoomDesc1+0,  0,       {2},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD03, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,34,238, 38, 242, 32, 36, gui_area_room_button, GPS_room_lair_std_s, CpgStr_RoomDesc1+10, 0,      {14},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD02, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,66,238, 70, 242, 32, 36, gui_area_room_button, GPS_room_hatchery_std_s, CpgStr_RoomDesc1+9,  0,      {13},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD05, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,98,238,102, 242, 32, 36, gui_area_room_button, GPS_room_training_std_s, CpgStr_RoomDesc1+3,  0,       {6},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD04, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0, 2,276,  6, 280, 32, 36, gui_area_room_button, GPS_room_research_std_s, CpgStr_RoomDesc1+1,  0,       {3},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD13, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,34,276, 38, 280, 32, 36, gui_area_room_button, GPS_room_bridge_std_s, CpgStr_RoomDesc1+11, 0,      {15},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD14, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,66,276, 70, 280, 32, 36, gui_area_room_button, GPS_room_grdpost_std_s, CpgStr_RoomDesc1+12, 0,      {16},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD08, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,98,276,102, 280, 32, 36, gui_area_room_button, GPS_room_workshop_std_s, CpgStr_RoomDesc1+6,  0,       {8},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD06, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0, 2,314,  6, 318, 32, 36, gui_area_room_button, GPS_room_prison_std_s, CpgStr_RoomDesc1+2,  0,       {4},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD12, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,34,314, 38, 318, 32, 36, gui_area_room_button, GPS_room_torture_std_s, CpgStr_RoomDesc1+4,  0,       {5},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD11, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,66,314, 70, 318, 32, 36, gui_area_room_button, GPS_room_armory_std_s, CpgStr_RoomDesc1+8,  0,      {12},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD07, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,98,314,102, 318, 32, 36, gui_area_room_button, GPS_room_temple_std_s, CpgStr_RoomDesc1+13, 0,      {10},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD10, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0, 2,352,  6, 356, 32, 36, gui_area_room_button, GPS_room_graveyard_std_s, CpgStr_RoomDesc1+7,  0,      {11},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD09, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,34,352, 38, 356, 32, 36, gui_area_room_button, GPS_room_scavenge_std_s, CpgStr_RoomDesc1+14, 0,       {9},               0, maintain_room },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,  66, 352,  70, 356, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,        0,       {0},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD16, 0, 0, gui_remove_area_for_rooms,NULL,NULL,                 0,  98, 352, 102, 356, 32, 36, gui_area_new_no_anim_button, GPS_rpanel_frame_portrt_sell, GUIStr_SellRoomDesc, 0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,   8, 210,   8, 194,126, 44, gui_area_big_room_button,          0, GUIStr_Empty,        0,       {0},               0, maintain_big_room },
  {LbBtnT_NormalBtn,  BID_ROOM_NXPG, 0, 1, gui_set_page,       NULL,        NULL,               0,  78, 188,  78, 188, 52, 20, gui_area_new_normal_button, GPS_rpanel_rpanel_btn_nxpage_act, GUIStr_Empty,&room_menu2,{GMnu_ROOM2},    0, maintain_room_next_page_button },
  CLASSIC_ARROWS,
  {              -1,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,   0,   0,   0,   0,  0,  0, NULL,                              0,   0,                 0,       {0},               0, NULL },
};

struct GuiButtonInit room_menu2_buttons[] = {
  {LbBtnT_NormalBtn,  BID_ROOM_TD17, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0, 2,238,  6, 242, 32, 36, gui_area_room_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,  0,       {2},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD18, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,34,238, 38, 242, 32, 36, gui_area_room_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty, 0,      {14},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD19, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,66,238, 70, 242, 32, 36, gui_area_room_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,  0,      {13},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD20, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,98,238,102, 242, 32, 36, gui_area_room_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,  0,       {6},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD21, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0, 2,276,  6, 280, 32, 36, gui_area_room_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,  0,       {3},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD22, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,34,276, 38, 280, 32, 36, gui_area_room_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty, 0,      {15},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD23, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,66,276, 70, 280, 32, 36, gui_area_room_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty, 0,      {16},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD24, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,98,276,102, 280, 32, 36, gui_area_room_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,  0,       {8},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD25, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0, 2,314,  6, 318, 32, 36, gui_area_room_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,  0,       {4},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD26, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,34,314, 38, 318, 32, 36, gui_area_room_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,  0,       {5},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD27, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,66,314, 70, 318, 32, 36, gui_area_room_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,  0,      {12},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD28, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,98,314,102, 318, 32, 36, gui_area_room_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty, 0,      {10},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD29, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0, 2,352,  6, 356, 32, 36, gui_area_room_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,  0,      {11},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD30, 0, 0, gui_choose_room,gui_go_to_next_room,gui_over_room_button,0,34,352, 38, 356, 32, 36, gui_area_room_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty, 0,       {9},               0, maintain_room },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,  66, 352,  70, 356, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,        0,       {0},               0, maintain_room },
  {LbBtnT_NormalBtn,  BID_ROOM_TD31, 0, 0, gui_remove_area_for_rooms,NULL,NULL,                 0,  98, 352, 102, 356, 32, 36, gui_area_new_no_anim_button, GPS_rpanel_frame_portrt_sell, GUIStr_SellRoomDesc, 0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,   8, 210,   8, 194,126, 44, gui_area_big_room_button,          0, GUIStr_Empty,        0,       {0},               0, maintain_big_room },
  {LbBtnT_NormalBtn,  BID_ROOM_NXPG, 0, 1, gui_set_page,       NULL,        NULL,               0,  78, 188,  78, 188, 52, 20, gui_area_new_normal_button, GPS_rpanel_rpanel_btn_nxpage_act, GUIStr_Empty,&room_menu,{GMnu_ROOM},    0, maintain_room_next_page_button },
  {              -1,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,   0,   0,   0,   0,  0,  0, NULL,                              0,   0,                  0,       {0},               0, NULL },
};

struct GuiButtonInit spell_menu_buttons[] = {
  {LbBtnT_NormalBtn, BID_POWER_TD16, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,   2, 238,   6, 242, 32, 36, gui_area_spell_button, GPS_keepower_possess_std_s, CpgStr_PowerDesc1+0,  0,      {18},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD01, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  34, 238,  38, 242, 32, 36, gui_area_spell_button, GPS_keepower_imp_std_s, CpgStr_PowerDesc1+1,  0,       {2},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD02, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  66, 238,  70, 242, 32, 36, gui_area_spell_button, GPS_keepower_sight_std_s, CpgStr_PowerDesc1+2,  0,       {5},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD07, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  98, 238, 102, 242, 32, 36, gui_area_spell_button, GPS_keepower_speed_std_s, CpgStr_PowerDesc1+7,  0,      {11},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD15, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,   2, 276,   6, 280, 32, 36, gui_area_spell_button, GPS_crspell_whip_std_s, CpgStr_PowerDesc1+6,  0,       {3},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD03, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  34, 276,  38, 280, 32, 36, gui_area_spell_button, GPS_keepower_cta_std_s, CpgStr_PowerDesc1+3,  0,       {6},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD09, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  66, 276,  70, 280, 32, 36, gui_area_spell_button, GPS_keepower_conceal_std_s, CpgStr_PowerDesc1+9,  0,      {13},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD14, 0, 0, gui_choose_special_spell,NULL,   NULL,               0,  98, 276, 102, 280, 32, 36, gui_area_spell_button, GPS_keepower_holdaud_std_s, CpgStr_PowerDesc1+4,  0,       {9},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD04, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,   2, 314,   6, 318, 32, 36, gui_area_spell_button, GPS_keepower_cavein_std_s, CpgStr_PowerDesc1+5,  0,       {7},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD06, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  34, 314,  38, 318, 32, 36, gui_area_spell_button, GPS_keepower_heal_std_s, CpgStr_PowerDesc1+14, 0,       {8},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD05, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  66, 314,  70, 318, 32, 36, gui_area_spell_button, GPS_keepower_lightng_std_s, CpgStr_PowerDesc1+10, 0,      {10},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD08, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  98, 314, 102, 318, 32, 36, gui_area_spell_button, GPS_keepower_armor_std_s, CpgStr_PowerDesc1+8,  0,      {12},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD10, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,   2, 352,   6, 356, 32, 36, gui_area_spell_button, GPS_keepower_chicken_std_s, CpgStr_PowerDesc1+11, 0,      {15},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD11, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  34, 352,  38, 356, 32, 36, gui_area_spell_button, GPS_keepower_disease_std_s, CpgStr_PowerDesc1+12, 0,      {14},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD13, 0, 0, gui_choose_special_spell,NULL,   NULL,               0,  66, 352,  70, 356, 32, 36, gui_area_spell_button, GPS_keepower_armagedn_std_s, CpgStr_PowerDesc1+16, 0,      {19},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD12, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  98, 352, 102, 356, 32, 36, gui_area_spell_button, GPS_keepower_dstwall_std_s, CpgStr_PowerDesc1+13, 0,      {16},               0, maintain_spell },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,   8, 210,   8, 194,126, 44, gui_area_big_spell_button,         0, GUIStr_Empty,         0,       {0},               0, maintain_big_spell },
  {LbBtnT_NormalBtn, BID_POWER_NXPG, 0, 1, gui_set_page,       NULL,        NULL,               0,  78, 188,  78, 188, 52, 20, gui_area_new_normal_button, GPS_rpanel_rpanel_btn_nxpage_act, GUIStr_Empty,&spell_menu2,{GMnu_SPELL2},    0, maintain_spell_next_page_button },
  CLASSIC_ARROWS,
  {              -1,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,   0,   0,   0,   0,  0,  0, NULL,                              0,   0,                  0,       {0},               0, NULL },
};

struct GuiButtonInit spell_menu2_buttons[] = {
  {LbBtnT_NormalBtn, BID_POWER_TD17, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,   2, 238,   6, 242, 32, 36, gui_area_spell_button, GPS_keepower_timebomb_std_s, CpgStr_PowerDesc1+15,  0,      {18},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD18, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  34, 238,  38, 242, 32, 36, gui_area_spell_button, GPS_rpanel_frame_portrt_empty, CpgStr_Empty,  0,       {2},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD19, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  66, 238,  70, 242, 32, 36, gui_area_spell_button, GPS_rpanel_frame_portrt_empty, CpgStr_Empty,  0,       {5},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD20, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  98, 238, 102, 242, 32, 36, gui_area_spell_button, GPS_rpanel_frame_portrt_empty, CpgStr_Empty,  0,      {11},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD21, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,   2, 276,   6, 280, 32, 36, gui_area_spell_button, GPS_rpanel_frame_portrt_empty, CpgStr_Empty,  0,       {3},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD22, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  34, 276,  38, 280, 32, 36, gui_area_spell_button, GPS_rpanel_frame_portrt_empty, CpgStr_Empty,  0,       {6},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD23, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  66, 276,  70, 280, 32, 36, gui_area_spell_button, GPS_rpanel_frame_portrt_empty, CpgStr_Empty,  0,      {13},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD24, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,               0,  98, 276, 102, 280, 32, 36, gui_area_spell_button, GPS_rpanel_frame_portrt_empty, CpgStr_Empty,  0,       {9},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD25, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,   2, 314,   6, 318, 32, 36, gui_area_spell_button, GPS_rpanel_frame_portrt_empty, CpgStr_Empty,  0,       {7},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD26, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  34, 314,  38, 318, 32, 36, gui_area_spell_button, GPS_rpanel_frame_portrt_empty, CpgStr_Empty, 0,       {8},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD27, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  66, 314,  70, 318, 32, 36, gui_area_spell_button, GPS_rpanel_frame_portrt_empty, CpgStr_Empty, 0,      {10},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD28, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  98, 314, 102, 318, 32, 36, gui_area_spell_button, GPS_rpanel_frame_portrt_empty, CpgStr_Empty,  0,      {12},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD29, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,   2, 352,   6, 356, 32, 36, gui_area_spell_button, GPS_rpanel_frame_portrt_empty, CpgStr_Empty, 0,      {15},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD30, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  34, 352,  38, 356, 32, 36, gui_area_spell_button, GPS_rpanel_frame_portrt_empty, CpgStr_Empty, 0,      {14},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD31, 0, 0, gui_choose_special_spell,NULL,   NULL,               0,  66, 352,  70, 356, 32, 36, gui_area_spell_button, GPS_rpanel_frame_portrt_empty, CpgStr_Empty, 0,      {19},               0, maintain_spell },
  {LbBtnT_NormalBtn, BID_POWER_TD32, 0, 0, gui_choose_spell,gui_go_to_next_spell,NULL,          0,  98, 352, 102, 356, 32, 36, gui_area_spell_button, GPS_rpanel_frame_portrt_empty, CpgStr_Empty, 0,      {16},               0, maintain_spell },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,   8, 210,   8, 194,126, 44, gui_area_big_spell_button,         0, GUIStr_Empty,         0,       {0},               0, maintain_big_spell },
  {LbBtnT_NormalBtn, BID_POWER_NXPG, 0, 1, gui_set_page,       NULL,        NULL,               0,  78, 188,  78, 188, 52, 20, gui_area_new_normal_button, GPS_rpanel_rpanel_btn_nxpage_act, GUIStr_Empty,&spell_menu,{GMnu_SPELL},    0, maintain_spell_next_page_button },
  {              -1,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,   0,   0,   0,   0,  0,  0, NULL,                              0,   0,                  0,       {0},               0, NULL },
};

struct GuiButtonInit spell_lost_menu_buttons[] = {
  {LbBtnT_NormalBtn, BID_POWER_TD16, 0, 0, spell_lost_first_person,NULL,    NULL,               0,   2, 238,   8, 250, 32, 36, gui_area_new_no_anim_button, GPS_keepower_possess_std_s, CpgStr_PowerDesc1+0,  0,      {18},               0, maintain_spell },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,  34, 238,  40, 250, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,  66, 238,  72, 250, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,  98, 238, 104, 250, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,   2, 276,   8, 288, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,  34, 276,  40, 288, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,  66, 276,  72, 288, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,  98, 276, 104, 288, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,   2, 314,   8, 326, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,  34, 314,  40, 326, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,  66, 314,  72, 326, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,  98, 314, 104, 326, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,   2, 352,   8, 364, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,  34, 352,  40, 364, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,  66, 352,  72, 364, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,  98, 352, 104, 364, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,   8, 210,   8, 194,126, 44, gui_area_big_spell_button,         0, GUIStr_Empty,         0,       {0},               0, NULL },
  {              -1,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,   0,   0,   0,   0,  0,  0, NULL,                              0,   0,                  0,       {0},               0, NULL },
};

struct GuiButtonInit trap_menu_buttons[] = {
  {LbBtnT_NormalBtn, BID_MNFCT_TD02, 0, 0, NULL,                      NULL, NULL, 0,   2, 238,   6, 242, 32, 36, NULL, GPS_trapdoor_trap_alarm_std_s, CpgStr_AlarmTrapDesc,                     0,       {2},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD03, 0, 0, NULL,                      NULL, NULL, 0,  34, 238,  38, 242, 32, 36, NULL, GPS_trapdoor_trap_gas_std_s, CpgStr_PoisonGasTrapDesc,                   0,       {3},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD04, 0, 0, NULL,                      NULL, NULL, 0,  66, 238,  70, 242, 32, 36, NULL, GPS_trapdoor_trap_lightning_std_s, CpgStr_LightningTrapDesc,             0,       {4},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD15, 0, 0, NULL,                      NULL, NULL, 0,  98, 238, 102, 242, 32, 36, NULL, GPS_trapdoor_trap_lava_std_s, CpgStr_LavaTrapDesc,                       0,       {6},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD01, 0, 0, NULL,                      NULL, NULL, 0,   2, 276,   6, 280, 32, 36, NULL, GPS_trapdoor_trap_boulder_std_s, CpgStr_TrapBoulderDesc,                 0,       {1},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD05, 0, 0, NULL,                      NULL, NULL, 0,  34, 276,  38, 280, 32, 36, NULL, GPS_trapdoor_trap_wop_std_s, CpgStr_WordOfPowerTrapDesc,                 0,       {5},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD11, 0, 0, NULL,                      NULL, NULL, 0,  66, 276,  70, 280, 32, 36, NULL, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,                             0,       {0},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD12, 0, 0, NULL,                      NULL, NULL, 0,  98, 276, 102, 280, 32, 36, NULL, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,                             0,       {0},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD06, 0, 0, NULL,                      NULL, NULL, 0,   2, 314,   6, 318, 32, 36, NULL, GPS_trapdoor_door_wood_std_s, CpgStr_WoodenDoorDesc,                     0,       {7},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD07, 0, 0, NULL,                      NULL, NULL, 0,  34, 314,  38, 318, 32, 36, NULL, GPS_trapdoor_door_braced_std_s, CpgStr_BracedDoorDesc,                   0,       {8},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD08, 0, 0, NULL,                      NULL, NULL, 0,  66, 314,  70, 318, 32, 36, NULL, GPS_trapdoor_door_iron_std_s, CpgStr_IronDoorDesc,                       0,       {9},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD09, 0, 0, NULL,                      NULL, NULL, 0,  98, 314, 102, 318, 32, 36, NULL, GPS_trapdoor_door_magic_std_s, CpgStr_MagicDoorDesc,                     0,      {10},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD13, 0, 0, NULL,                      NULL, NULL, 0,   2, 352,   6, 356, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD14, 0, 0, NULL,                      NULL, NULL, 0,  34, 352,  38, 356, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD16, 0, 0, NULL,                      NULL, NULL, 0,  66, 352,  70, 356, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,         0,       {0},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD10, 0, 0, gui_remove_area_for_traps, NULL, NULL, 0,  98, 352, 102, 356, 32, 36, gui_area_new_no_anim_button, GPS_rpanel_frame_portrt_sell, GUIStr_SellItemDesc,0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,                      NULL, NULL, 0,   8, 210,   8, 194,126, 44, gui_area_big_trap_button,          0, GUIStr_Empty,                            0,       {0},               0, maintain_big_trap },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,                      NULL, NULL, 0, 110, 215, 110, 216, 16, 20, gui_area_trap_build_info_button,   0, GUIStr_Empty,                            0,       {0},               0, maintain_buildable_info },
  {LbBtnT_NormalBtn, BID_MNFCT_NXPG, 0, 1, gui_set_page,                      NULL, NULL, 0,  78, 188,  78, 188, 52, 20, gui_area_new_normal_button, GPS_rpanel_rpanel_btn_nxpage_act, GUIStr_Empty,&trap_menu2, {GMnu_TRAP2},              0, maintain_trap_next_page_button },
  CLASSIC_ARROWS,
  {              -1,    BID_DEFAULT, 0, 0, NULL,                      NULL, NULL, 0,   0,   0,   0,   0,  0,  0, NULL,                              0,   0,                                     0,       {0},               0, NULL },
};

struct GuiButtonInit trap_menu2_buttons[] = {
  {LbBtnT_NormalBtn, BID_MNFCT_TD17, 0, 0, NULL,                      NULL, NULL, 0,   2, 238,   6, 242, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,               0,       {2},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD18, 0, 0, NULL,                      NULL, NULL, 0,  34, 238,  38, 242, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,               0,       {3},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD19, 0, 0, NULL,                      NULL, NULL, 0,  66, 238,  70, 242, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,               0,       {4},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD20, 0, 0, NULL,                      NULL, NULL, 0,  98, 238, 102, 242, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,               0,       {6},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD21, 0, 0, NULL,                      NULL, NULL, 0,   2, 276,   6, 280, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,               0,       {1},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD22, 0, 0, NULL,                      NULL, NULL, 0,  34, 276,  38, 280, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,               0,       {5},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD23, 0, 0, NULL,                      NULL, NULL, 0,  66, 276,  70, 280, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,               0,       {0},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD24, 0, 0, NULL,                      NULL, NULL, 0,  98, 276, 102, 280, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,               0,       {0},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD25, 0, 0, NULL,                      NULL, NULL, 0,   2, 314,   6, 318, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,               0,       {7},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD26, 0, 0, NULL,                      NULL, NULL, 0,  34, 314,  38, 318, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,               0,       {8},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD27, 0, 0, NULL,                      NULL, NULL, 0,  66, 314,  70, 318, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,               0,       {9},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD28, 0, 0, NULL,                      NULL, NULL, 0,  98, 314, 102, 318, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,               0,      {10},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD29, 0, 0, NULL,                      NULL, NULL, 0,   2, 352,   6, 356, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,               0,       {0},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD30, 0, 0, NULL,                      NULL, NULL, 0,  34, 352,  38, 356, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,               0,       {0},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD31, 0, 0, NULL,                      NULL, NULL, 0,  66, 352,  70, 356, 32, 36, gui_area_new_null_button, GPS_rpanel_frame_portrt_empty, GUIStr_Empty,               0,       {0},               0, NULL },
  {LbBtnT_NormalBtn, BID_MNFCT_TD32, 0, 0, gui_remove_area_for_traps, NULL, NULL, 0,  98, 352, 102, 356, 32, 36, gui_area_new_no_anim_button, GPS_rpanel_frame_portrt_sell, GUIStr_SellItemDesc,      0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,                      NULL, NULL, 0,   8, 210,   8, 194,126, 44, gui_area_big_trap_button,          0, GUIStr_Empty,                                  0,       {0},               0,    maintain_big_trap },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,                      NULL, NULL, 0, 110, 215, 110, 216, 16, 20, gui_area_trap_build_info_button,   0, GUIStr_Empty,                                  0,       {0},               0,    maintain_buildable_info },
  {LbBtnT_NormalBtn, BID_MNFCT_NXPG, 0, 1, gui_set_page,                      NULL, NULL, 0,  78, 188,  78, 188, 52, 20, gui_area_new_normal_button, GPS_rpanel_rpanel_btn_nxpage_act, GUIStr_Empty, &trap_menu,       {GMnu_TRAP},               0, maintain_trap_next_page_button },
  {              -1,    BID_DEFAULT, 0, 0, NULL,                      NULL, NULL, 0,   0,   0,   0,   0,  0,  0,                    NULL,           0,                              0,                0,       {0},               0, NULL },
};

struct GuiButtonInit creature_menu_buttons[] = {
  {LbBtnT_NormalBtn,BID_CRTR_NXWNDR, 0, 0, pick_up_next_wanderer,gui_go_to_next_wanderer    ,NULL,  0,  26, 192,  26, 192, 36, 24, gui_area_new_normal_button, GPS_rpanel_tab_crtr_wandr_act, GUIStr_CreatureIdleDesc,       0,       {0},            0, NULL },
  {LbBtnT_NormalBtn,BID_CRTR_NXWRKR, 0, 0, pick_up_next_worker,gui_go_to_next_worker        ,NULL,  0,  62, 192,  62, 192, 36, 24, gui_area_new_normal_button, GPS_rpanel_tab_crtr_work_act, GUIStr_CreatureWorkingDesc,    0,       {0},            0, NULL },
  {LbBtnT_NormalBtn,BID_CRTR_NXFIGT, 0, 0, pick_up_next_fighter,gui_go_to_next_fighter      ,NULL,  0,  98, 192,  98, 192, 36, 24, gui_area_new_normal_button, GPS_rpanel_tab_crtr_fight_act, GUIStr_CreatureFightingDesc,   0,       {0},            0, NULL },
  {LbBtnT_HoldableBtn,  BID_DEFAULT, 0, 0, gui_scroll_activity_up,gui_scroll_activity_up    ,NULL,  0,  47, 364,  47, 364, 22, 24, gui_area_new_normal_button, GPS_rpanel_rpanel_btn_up_act, GUIStr_Empty,                  0,       {0},            0, maintain_activity_up },
  {LbBtnT_HoldableBtn,  BID_DEFAULT, 0, 0, gui_scroll_activity_down,gui_scroll_activity_down,NULL,  0,  69, 364,  69, 364, 22, 24, gui_area_new_normal_button, GPS_rpanel_rpanel_btn_down_act, GUIStr_Empty,                  0,       {0},            0, maintain_activity_down },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button,  0,   0, 196,   0, 218, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,0,26,220,26,220,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[0+0]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,0,62,220,62,220,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[0+1]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,0,98,220,98,220,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[0+2]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button,  1,   0, 220,   0, 242, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,1,26,244,26,244,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[4+0]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,1,62,244,62,244,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[4+1]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,1,98,244,98,244,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[4+2]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button,  2,   0, 244,   0, 266, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,2,26,268,26,268,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[8]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,2,62,268,62,268,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[9]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,2,98,268,98,268,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[10]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button,  3,   0, 268,   0, 290, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,3,26,292,26,292,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[12]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,3,62,292,62,292,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[13]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,3,98,292,98,292,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[14]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button,  4,   0, 292,   0, 314, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,4,26,316,26,316,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[16]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,4,62,316,62,316,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[17]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,4,98,316,98,316,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[18]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button,  5,   0, 314,   0, 338, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,5,26,340,26,340,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[20]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,5,62,340,62,340,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[21]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,5,98,340,98,340,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[22]},0,maintain_activity_row },
  /* endless (2026-12-08): rows 6-13, shown only where the modern side panel has room for them (creature_tab_rows) */
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button,  6,   0, 340,   0, 362, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,6,26,364,26,364,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[24]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,6,62,364,62,364,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[25]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,6,98,364,98,364,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[26]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button,  7,   0, 364,   0, 386, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,7,26,388,26,388,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[28]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,7,62,388,62,388,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[29]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,7,98,388,98,388,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[30]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button,  8,   0, 388,   0, 410, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,8,26,412,26,412,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[32]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,8,62,412,62,412,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[33]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,8,98,412,98,412,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[34]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button,  9,   0, 412,   0, 434, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,9,26,436,26,436,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[36]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,9,62,436,62,436,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[37]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,9,98,436,98,436,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[38]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 10,   0, 436,   0, 458, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,10,26,460,26,460,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[40]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,10,62,460,62,460,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[41]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,10,98,460,98,460,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[42]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 11,   0, 460,   0, 482, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,11,26,484,26,484,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[44]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,11,62,484,62,484,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[45]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,11,98,484,98,484,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[46]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 12,   0, 484,   0, 506, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,12,26,508,26,508,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[48]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,12,62,508,62,508,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[49]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,12,98,508,98,508,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[50]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 13,   0, 508,   0, 530, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,13,26,532,26,532,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[52]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,13,62,532,62,532,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[53]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,13,98,532,98,532,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[54]},0,maintain_activity_row },
  /* endless (2026-12-08, later): rows 14-35, for smaller UI scales and taller screens (creature_tab_rows) */
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 14,   0, 532,   0, 554, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,14,26,556,26,556,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[56]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,14,62,556,62,556,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[57]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,14,98,556,98,556,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[58]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 15,   0, 556,   0, 578, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,15,26,580,26,580,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[60]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,15,62,580,62,580,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[61]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,15,98,580,98,580,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[62]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 16,   0, 580,   0, 602, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,16,26,604,26,604,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[64]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,16,62,604,62,604,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[65]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,16,98,604,98,604,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[66]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 17,   0, 604,   0, 626, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,17,26,628,26,628,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[68]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,17,62,628,62,628,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[69]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,17,98,628,98,628,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[70]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 18,   0, 628,   0, 650, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,18,26,652,26,652,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[72]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,18,62,652,62,652,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[73]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,18,98,652,98,652,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[74]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 19,   0, 652,   0, 674, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,19,26,676,26,676,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[76]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,19,62,676,62,676,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[77]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,19,98,676,98,676,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[78]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 20,   0, 676,   0, 698, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,20,26,700,26,700,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[80]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,20,62,700,62,700,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[81]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,20,98,700,98,700,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[82]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 21,   0, 700,   0, 722, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,21,26,724,26,724,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[84]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,21,62,724,62,724,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[85]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,21,98,724,98,724,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[86]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 22,   0, 724,   0, 746, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,22,26,748,26,748,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[88]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,22,62,748,62,748,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[89]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,22,98,748,98,748,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[90]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 23,   0, 748,   0, 770, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,23,26,772,26,772,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[92]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,23,62,772,62,772,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[93]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,23,98,772,98,772,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[94]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 24,   0, 772,   0, 794, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,24,26,796,26,796,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[96]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,24,62,796,62,796,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[97]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,24,98,796,98,796,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[98]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 25,   0, 796,   0, 818, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,25,26,820,26,820,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[100]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,25,62,820,62,820,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[101]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,25,98,820,98,820,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[102]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 26,   0, 820,   0, 842, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,26,26,844,26,844,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[104]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,26,62,844,62,844,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[105]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,26,98,844,98,844,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[106]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 27,   0, 844,   0, 866, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,27,26,868,26,868,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[108]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,27,62,868,62,868,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[109]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,27,98,868,98,868,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[110]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 28,   0, 868,   0, 890, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,28,26,892,26,892,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[112]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,28,62,892,62,892,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[113]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,28,98,892,98,892,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[114]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 29,   0, 892,   0, 914, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,29,26,916,26,916,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[116]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,29,62,916,62,916,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[117]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,29,98,916,98,916,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[118]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 30,   0, 916,   0, 938, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,30,26,940,26,940,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[120]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,30,62,940,62,940,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[121]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,30,98,940,98,940,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[122]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 31,   0, 940,   0, 962, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,31,26,964,26,964,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[124]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,31,62,964,62,964,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[125]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,31,98,964,98,964,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[126]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 32,   0, 964,   0, 986, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,32,26,988,26,988,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[128]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,32,62,988,62,988,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[129]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,32,98,988,98,988,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[130]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 33,   0, 988,   0, 1010, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,33,26,1012,26,1012,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[132]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,33,62,1012,62,1012,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[133]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,33,98,1012,98,1012,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[134]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 34,   0, 1012,   0, 1034, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,34,26,1036,26,1036,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[136]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,34,62,1036,62,1036,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[137]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,34,98,1036,98,1036,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[138]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_next_creature,gui_go_to_next_creature,gui_over_creature_button, 35,   0, 1036,   0, 1058, 22, 22, gui_area_creatrmodel_button,            0, GUIStr_PickCreatrMostExpDesc,  0,       {0},            0, maintain_activity_pic },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,35,26,1060,26,1060,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrIdleDesc,     0,{.lptr = &activity_list[140]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,35,62,1060,62,1060,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrWorkingDesc,  0,{.lptr = &activity_list[141]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, pick_up_creature_doing_activity,gui_go_to_next_creature_activity,NULL,35,98,1060,98,1060,32,20,gui_area_anger_button, GPS_rpanel_tab_crtr_annoy_lv00, GUIStr_PickCreatrFightingDesc, 0,{.lptr = &activity_list[142]},0,maintain_activity_row },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, gui_cycle_creature_pickup,NULL,NULL,0,4,192,4,192,22,24,gui_draw_creature_pickup, 0, GUIStr_Empty, 0, {0}, 0, NULL },
  {              -1,    BID_DEFAULT, 0, 0,                            NULL,                            NULL,NULL,0, 0,  0, 0,  0, 0, 0,                 NULL,                              0,                             0, 0,       {0},            0, NULL },
};

struct GuiButtonInit query_menu_buttons[] = {
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_set_query,                NULL, NULL, 0,  44, 374,  44, 374, 52, 20, gui_area_new_normal_button,    GPS_rpanel_rpanel_btn_crinfo_act,      GUIStr_GoToQueryMode,        0,       {0},            0, maintain_query_button },
  {LbBtnT_NormalBtn,    BID_QUERY_2,      0, 0, gui_switch_players_visible,   NULL, NULL, 0,  14, 374,  14, 374, 52, 20, gui_area_new_normal_button,    GPS_rpanel_rpanel_btn_nxpage_act,      GUIStr_MoreInformation,      0,       {0},            0, maintain_player_page2 },
  {LbBtnT_ToggleBtn,    BID_QRY_IMPRSN,   0, 0, gui_set_tend_to, NULL, NULL, 1,  36, 190,  36, 190, 32, 26, gui_area_flash_cycle_button,   GPS_rpanel_tendency_prisne_act,        GUIStr_CreatureImprisonDesc, 0,{.ptr = &game.creatures_tend_imprison}, 1, maintain_prison_bar },
  {LbBtnT_ToggleBtn,    BID_QRY_FLEE,     0, 0, gui_set_tend_to, NULL, NULL, 2,  74, 190,  74, 190, 32, 26, gui_area_flash_cycle_button,   GPS_rpanel_tendency_fleee_act,         GUIStr_CreatureFleeDesc,     0,{.ptr = &game.creatures_tend_flee}, 1, maintain_flee_bar },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, NULL,            NULL, NULL, 0,   4, 216,   4, 222,132, 24, gui_area_payday_button,        GPS_rpanel_rpanel_payday_counter,      GUIStr_PayTimeDesc,          0,       {0},            0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, NULL,            NULL, NULL, 0,   2, 246,   2, 246, 60, 24, gui_area_research_bar,         GPS_room_research_std_s,               GUIStr_ResearchTimeDesc,     0,       {0},            0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, NULL,            NULL, NULL, 0,  74, 246,  74, 246, 60, 24, gui_area_workshop_bar,         GPS_room_workshop_std_s,               GUIStr_WorkshopTimeDesc,     0,       {0},            0, NULL },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 274,  74, 274, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {0},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 298,  74, 298, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_blue_std_a,  GUIStr_NumberOfCreaturesDesc,0,       {1},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 322,  74, 322, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_green_std_a, GUIStr_NumberOfCreaturesDesc,0,       {2},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 346,  74, 346, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_yellow_std_a,GUIStr_NumberOfCreaturesDesc,0,       {3},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 274,   4, 274, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {0},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 298,   4, 298, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_blue_std_a,    GUIStr_NumberOfRoomsDesc,    0,       {1},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 322,   4, 322, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_green_std_a,   GUIStr_NumberOfRoomsDesc,    0,       {2},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 346,   4, 346, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_yellow_std_a,  GUIStr_NumberOfRoomsDesc,    0,       {3},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 274,  62, 274, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {0},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 298,  62, 298, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {1},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 322,  62, 322, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {2},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 346,  62, 346, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {3},            0, maintain_ally },
  /* endless (2026-12-08): keeper rows 4-35 (creatures, rooms, ally each), shown only where the modern side panel has room for them (query_tab_rows) */
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 370,  74, 370, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {4},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 370,   4, 370, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {4},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 370,  62, 370, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {4},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 394,  74, 394, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {5},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 394,   4, 394, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {5},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 394,  62, 394, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {5},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 418,  74, 418, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {6},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 418,   4, 418, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {6},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 418,  62, 418, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {6},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 442,  74, 442, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {7},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 442,   4, 442, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {7},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 442,  62, 442, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {7},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 466,  74, 466, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {8},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 466,   4, 466, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {8},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 466,  62, 466, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {8},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 490,  74, 490, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {9},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 490,   4, 490, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {9},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 490,  62, 490, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {9},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 514,  74, 514, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {10},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 514,   4, 514, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {10},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 514,  62, 514, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {10},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 538,  74, 538, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {11},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 538,   4, 538, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {11},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 538,  62, 538, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {11},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 562,  74, 562, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {12},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 562,   4, 562, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {12},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 562,  62, 562, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {12},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 586,  74, 586, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {13},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 586,   4, 586, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {13},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 586,  62, 586, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {13},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 610,  74, 610, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {14},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 610,   4, 610, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {14},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 610,  62, 610, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {14},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 634,  74, 634, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {15},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 634,   4, 634, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {15},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 634,  62, 634, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {15},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 658,  74, 658, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {16},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 658,   4, 658, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {16},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 658,  62, 658, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {16},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 682,  74, 682, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {17},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 682,   4, 682, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {17},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 682,  62, 682, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {17},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 706,  74, 706, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {18},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 706,   4, 706, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {18},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 706,  62, 706, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {18},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 730,  74, 730, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {19},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 730,   4, 730, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {19},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 730,  62, 730, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {19},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 754,  74, 754, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {20},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 754,   4, 754, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {20},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 754,  62, 754, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {20},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 778,  74, 778, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {21},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 778,   4, 778, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {21},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 778,  62, 778, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {21},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 802,  74, 802, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {22},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 802,   4, 802, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {22},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 802,  62, 802, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {22},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 826,  74, 826, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {23},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 826,   4, 826, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {23},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 826,  62, 826, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {23},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 850,  74, 850, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {24},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 850,   4, 850, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {24},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 850,  62, 850, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {24},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 874,  74, 874, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {25},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 874,   4, 874, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {25},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 874,  62, 874, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {25},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 898,  74, 898, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {26},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 898,   4, 898, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {26},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 898,  62, 898, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {26},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 922,  74, 922, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {27},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 922,   4, 922, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {27},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 922,  62, 922, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {27},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 946,  74, 946, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {28},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 946,   4, 946, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {28},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 946,  62, 946, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {28},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 970,  74, 970, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {29},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 970,   4, 970, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {29},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 970,  62, 970, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {29},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 994,  74, 994, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {30},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 994,   4, 994, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {30},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 994,  62, 994, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {30},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 1018,  74, 1018, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {31},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 1018,   4, 1018, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {31},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 1018,  62, 1018, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {31},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 1042,  74, 1042, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {32},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 1042,   4, 1042, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {32},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 1042,  62, 1042, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {32},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 1066,  74, 1066, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {33},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 1066,   4, 1066, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {33},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 1066,  62, 1066, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {33},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 1090,  74, 1090, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {34},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 1090,   4, 1090, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {34},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 1090,  62, 1090, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {34},            0, maintain_ally },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,  74, 1114,  74, 1114, 60, 24, gui_area_player_creature_info, GPS_plyrsym_symbol_player_red_std_a,   GUIStr_NumberOfCreaturesDesc,0,       {35},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DUNGEON_INFO, 0, 0, NULL,            NULL, NULL, 0,   4, 1114,   4, 1114, 60, 24, gui_area_player_room_info,     GPS_plyrsym_symbol_room_red_std_a,     GUIStr_NumberOfRoomsDesc,    0,       {35},            0, maintain_player_info_button },
  {LbBtnT_NormalBtn,    BID_DEFAULT,      0, 0, gui_toggle_ally, NULL, NULL, 0,  62, 1114,  62, 1114, 14, 22, gui_area_ally,                 0,                                     GUIStr_AllyWithPlayer,       0,       {35},            0, maintain_ally },
  CLASSIC_ARROWS,
  {              -1,    BID_DEFAULT,      0, 0, NULL,            NULL, NULL, 0,   0,   0,   0,   0,  0,  0, NULL,                          0,                                     0,                           0,       {0},            0, NULL },
};
#undef CLASSIC_ARROWS
#undef CLASSIC_ARROW

struct GuiButtonInit event_menu_buttons[] = {
  {              -1,    BID_DEFAULT, 0, 0, NULL,               NULL,        NULL,               0,   0,   0,   0,   0,  0,  0, NULL,                              0,   0,                         0,       {0},            0, NULL },
};

struct GuiButtonInit creature_query_buttons1[] = {
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 1, NULL,                                NULL,                                               NULL,               0,  44, 374,  44, 374, 52, 20, gui_area_new_normal_button, GPS_rpanel_rpanel_btn_nxpage_act, GUIStr_MoreInformation,&creature_query_menu2,{0},    0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,                                NULL,                                               NULL,               0,  80, 200,  80, 200, 56, 24, gui_area_smiley_anger_button, GPS_rpanel_bar_rounded_empty, GUIStr_CreatureAngerDesc,0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,                                NULL,                                               NULL,               0,  80, 230,  80, 230, 56, 24, gui_area_experience_button, GPS_rpanel_bar_rounded_full, GUIStr_ExperienceDesc,   0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, gui_query_next_creature_of_owner,    gui_query_next_creature_of_owner_and_model,         NULL,               0,   4, 266,   4, 266,126, 14, NULL,                              0, GUIStr_NameAndHealthDesc,0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, gui_select_possession_instance,      NULL,                                               NULL,               0,   4, 290,   4, 290, 60, 24, gui_area_instance_button,          0, GUIStr_Empty,            0,       {0},               0, maintain_instance },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, gui_select_possession_instance,      NULL,                                               NULL,               0,  72, 290,  72, 290, 60, 24, gui_area_instance_button,          0, GUIStr_Empty,            0,       {1},               0, maintain_instance },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, gui_select_possession_instance,      NULL,                                               NULL,               0,   4, 318,   4, 318, 60, 24, gui_area_instance_button,          0, GUIStr_Empty,            0,       {2},               0, maintain_instance },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, gui_select_possession_instance,      NULL,                                               NULL,               0,  72, 318,  72, 318, 60, 24, gui_area_instance_button,          0, GUIStr_Empty,            0,       {3},               0, maintain_instance },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, gui_select_possession_instance,      NULL,                                               NULL,               0,   4, 346,   4, 346, 60, 24, gui_area_instance_button,          0, GUIStr_Empty,            0,       {4},               0, maintain_instance },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 1, gui_select_possession_instance,      NULL,                                               NULL,               0,  72, 346,  72, 346, 60, 24, gui_area_instance_button,          0, GUIStr_Empty,            0,       {5},               0, maintain_instance },
  {              -1,    BID_DEFAULT, 0, 0, NULL,                                NULL,                                               NULL,               0,   0,   0,   0,   0,  0,  0, NULL,                              0,   0,                     0,       {0},               0, NULL },
};

struct GuiButtonInit creature_query_buttons2[] = {
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 1, NULL,                                NULL,                                               NULL,               0,  44, 374,  44, 374, 52, 20, gui_area_new_normal_button, GPS_rpanel_rpanel_btn_nxpage_act, GUIStr_MoreInformation,&creature_query_menu3,{0},    0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,                                NULL,                                               NULL,               0,  80, 200,  80, 200, 56, 24, gui_area_smiley_anger_button, GPS_rpanel_bar_rounded_empty, GUIStr_CreatureAngerDesc,0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, NULL,                                NULL,                                               NULL,               0,  80, 230,  80, 230, 56, 24, gui_area_experience_button, GPS_rpanel_bar_rounded_full, GUIStr_ExperienceDesc,   0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, gui_query_next_creature_of_owner,    gui_query_next_creature_of_owner_and_model,         NULL,               0,   4, 266,   4, 266,126, 14, NULL,                              0, GUIStr_NameAndHealthDesc,0,       {0},               0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, gui_select_possession_instance,      NULL,                                               NULL,               0,   4, 290,   4, 290, 60, 24, gui_area_instance_button,          0, GUIStr_Empty,            0,       {4},               0, maintain_instance },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, gui_select_possession_instance,      NULL,                                               NULL,               0,  72, 290,  72, 290, 60, 24, gui_area_instance_button,          0, GUIStr_Empty,            0,       {5},               0, maintain_instance },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, gui_select_possession_instance,      NULL,                                               NULL,               0,   4, 318,   4, 318, 60, 24, gui_area_instance_button,          0, GUIStr_Empty,            0,       {6},               0, maintain_instance },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, gui_select_possession_instance,      NULL,                                               NULL,               0,  72, 318,  72, 318, 60, 24, gui_area_instance_button,          0, GUIStr_Empty,            0,       {7},               0, maintain_instance },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 0, gui_select_possession_instance,      NULL,                                               NULL,               0,   4, 346,   4, 346, 60, 24, gui_area_instance_button,          0, GUIStr_Empty,            0,       {8},               0, maintain_instance },
  {LbBtnT_NormalBtn,    BID_DEFAULT, 0, 1, gui_select_possession_instance,      NULL,                                               NULL,               0,  72, 346,  72, 346, 60, 24, gui_area_instance_button,          0, GUIStr_Empty,            0,       {9},               0, maintain_instance },
  {              -1,    BID_DEFAULT, 0, 0, NULL,                                NULL,                                               NULL,               0,   0,   0,   0,   0,  0,  0, NULL,                              0,   0,                     0,       {0},               0, NULL },
};

/** The fourth tab's "more" button: on to the Rap Sheet in endless worlds (not while possessing), else back to the
 *  first tab as ever. */
static void query4_more_maintain(struct GuiButton *gbtn)
{
    gbtn->parent_menu = world_misdeeds_rap_page_shown() ? &creature_query_menu5 : &creature_query_menu1;
}

struct GuiButtonInit creature_query_buttons3[] = {
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 1, NULL,                                NULL,                                               NULL,               0,  44, 374,  44, 374, 52, 20, gui_area_new_normal_button, GPS_rpanel_rpanel_btn_nxpage_act, GUIStr_MoreInformation,&creature_query_menu4,          {0}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 0, gui_query_next_creature_of_owner,    gui_query_next_creature_of_owner_and_model,         NULL,               0,   4, 204,   4, 204,126, 14, NULL,                              0, GUIStr_NameAndHealthDesc,0,       {0},               0, NULL },
  {LbBtnT_EditBox,      BID_DEFAULT,    0, 0, world_misdeeds_rename_done,          NULL,                                               NULL,               0, 118, 205, 118, 205, 12, 12, world_misdeeds_pencil_draw,        0, GUIStr_Empty,            0,       {0}, WORLD_MISDEED_NAME_MAX, world_misdeeds_pencil_maintain }, /* endless worlds: Rename */
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,   4, 226,   4, 226, 60, 24, gui_area_stat_button, GPS_crspell_heal_std_s, GUIStr_CreatureHealthDesc,     0,         {CrLStat_Health}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,  72, 226,  72, 226, 60, 24, gui_area_stat_button, GPS_symbols_creatr_stat_strength_std, GUIStr_CreatureStrengthDesc,   0,       {CrLStat_Strength}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,   4, 256,   4, 256, 60, 24, gui_area_stat_button, GPS_symbols_creatr_stat_armor_std, GUIStr_CreatureArmourDesc,     0,         {CrLStat_Armour}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,  72, 256,  72, 256, 60, 24, gui_area_stat_button, GPS_symbols_creatr_stat_defense_std, GUIStr_CreatureDefenceDesc,    0,        {CrLStat_Defence}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,   4, 286,   4, 286, 60, 24, gui_area_stat_button, GPS_symbols_creatr_stat_luck_std, GUIStr_CreatureLuckDesc,       0,           {CrLStat_Luck}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,  72, 286,  72, 286, 60, 24, gui_area_stat_button, GPS_symbols_creatr_stat_dexterity_std, GUIStr_CreatureDexterityDesc,  0,      {CrLStat_Dexterity}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,   4, 316,   4, 316, 60, 24, gui_area_stat_button, GPS_symbols_creatr_stat_wage_std, GUIStr_CreatureWageDesc,       0,       {CrLStat_GoldWage}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,  72, 316,  72, 316, 60, 24, gui_area_stat_button, GPS_symbols_creatr_stat_gold_std, GUIStr_CreatureGoldHeldDesc,   0,       {CrLStat_GoldHeld}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,   4, 346,   4, 346, 60, 24, gui_area_stat_button, GPS_symbols_creatr_stat_age_std, GUIStr_CreatureTimeInDungeonDesc,0,      {CrLStat_AgeTime}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,  72, 346,  72, 346, 60, 24, gui_area_stat_button, GPS_symbols_creatr_stat_kills_std, GUIStr_CreatureKillsDesc,      0,          {CrLStat_Kills}, 0, NULL },
  {              -1,    BID_DEFAULT,    0, 0, NULL,                                NULL,                                               NULL,               0,   0,   0,   0,   0,  0,  0, NULL,                              0,   0,                           0,                      {0}, 0, NULL },
};

struct GuiButtonInit creature_query_buttons4[] = {
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 1, NULL,                                NULL,                                               NULL,               0,  44, 374,  44, 374, 52, 20, gui_area_new_normal_button, GPS_rpanel_rpanel_btn_nxpage_act, GUIStr_MoreInformation,&creature_query_menu1,           {0}, 0, query4_more_maintain },
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 0, gui_query_next_creature_of_owner,    gui_query_next_creature_of_owner_and_model,         NULL,               0,   4, 204,   4, 204,126, 14, NULL,                              0, GUIStr_NameAndHealthDesc,0,       {0},               0, NULL },
  {LbBtnT_EditBox,      BID_DEFAULT,    0, 0, world_misdeeds_rename_done,          NULL,                                               NULL,               0, 118, 205, 118, 205, 12, 12, world_misdeeds_pencil_draw,        0, GUIStr_Empty,            0,       {0}, WORLD_MISDEED_NAME_MAX, world_misdeeds_pencil_maintain }, /* endless worlds: Rename */
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,   4, 226,   4, 226, 60, 24, gui_area_stat_button, GPS_crspell_speedup_dis_s, GUIStr_CreatureSpeedDesc,       0,          {CrLStat_Speed}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,  72, 226,  72, 226, 60, 24, gui_area_stat_button, GPS_crspell_whip_std_s, GUIStr_CreatureLoyaltyDesc,     0,        {CrLStat_Loyalty}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,   4, 256,   4, 256, 60, 24, gui_area_stat_button, GPS_room_research_std_s, GUIStr_CreatureResrchSkillDesc,  0,  {CrLStat_ResearchSkill}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,  72, 256,  72, 256, 60, 24, gui_area_stat_button, GPS_room_workshop_std_s, GUIStr_CreatureManfctrSkillDesc, 0,{CrLStat_ManufactureSkill},0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,   4, 286,   4, 286, 60, 24, gui_area_stat_button, GPS_room_training_std_s, GUIStr_CreatureTraingSkillDesc,  0,  {CrLStat_TrainingSkill}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,  72, 286,  72, 286, 60, 24, gui_area_stat_button, GPS_room_scavenge_std_s, GUIStr_CreatureScavngSkillDesc,  0,  {CrLStat_ScavengeSkill}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,   4, 316,   4, 316, 60, 24, gui_area_stat_button, GPS_symbols_creatr_stat_traingcst_std, GUIStr_CreatureTraingCostDesc,  0,   {CrLStat_TrainingCost}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,  72, 316,  72, 316, 60, 24, gui_area_stat_button, GPS_symbols_creatr_stat_scavngcst_std, GUIStr_CreatureScavngCostDesc,  0,   {CrLStat_ScavengeCost}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,   4, 346,   4, 346, 60, 24, gui_area_stat_button, GPS_trapdoor_trap_boulder_std_s, GUIStr_CreatureWeightDesc,      0,         {CrLStat_Weight}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_QUERY_INFO, 0, 0, NULL,                                NULL,                                               NULL,               0,  72, 346,  72, 346, 60, 24, gui_area_stat_button, GPS_symbols_creatr_stat_blood_std, GUIStr_CreatureBloodTypeDesc,   0,      {CrLStat_BloodType}, 0, NULL },
  {              -1,    BID_DEFAULT,    0, 0, NULL,                                NULL,                                               NULL,               0,   0,   0,   0,   0,  0,  0, NULL,                              0,   0,                            0,                      {0}, 0, NULL },
};

/* endless worlds: the Rap Sheet (world_misdeeds.c draws it in the menu's background) */
struct GuiButtonInit creature_query_buttons5[] = {
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 1, NULL,                                NULL,                                               NULL,               0,  44, 374,  44, 374, 52, 20, gui_area_new_normal_button, GPS_rpanel_rpanel_btn_nxpage_act, GUIStr_MoreInformation,&creature_query_menu1,           {0}, 0, NULL },
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 0, gui_query_next_creature_of_owner,    gui_query_next_creature_of_owner_and_model,         NULL,               0,   4, 204,   4, 204,126, 14, NULL,                              0, GUIStr_NameAndHealthDesc,0,       {0},               0, NULL },
  {LbBtnT_EditBox,      BID_DEFAULT,    0, 0, world_misdeeds_rename_done,          NULL,                                               NULL,               0, 118, 205, 118, 205, 12, 12, world_misdeeds_pencil_draw,        0, GUIStr_Empty,            0,       {0}, WORLD_MISDEED_NAME_MAX, world_misdeeds_pencil_maintain }, /* endless worlds: Rename */
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 0, world_misdeeds_pick_click,           NULL,                                               NULL,               0,   4, 300,   4, 300,132, 14, world_misdeeds_pick_draw,          0, GUIStr_Empty,            0,       {0},               0, world_misdeeds_pick_maintain },
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 0, world_misdeeds_pick_click,           NULL,                                               NULL,               0,   4, 316,   4, 316,132, 14, world_misdeeds_pick_draw,          0, GUIStr_Empty,            0,       {1},               0, world_misdeeds_pick_maintain },
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 0, world_misdeeds_mark_click,           NULL,                                               NULL,               0,   4, 230,   4, 230,132, 14, world_misdeeds_mark_draw,          0, GUIStr_Empty,            0,       {0},               0, world_misdeeds_mark_maintain }, /* Deadly Pairs: mark for the rack */
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 0, world_misdeeds_mark_click,           NULL,                                               NULL,               0,   4, 230,   4, 230,132, 14, world_misdeeds_mark_draw,          0, GUIStr_Empty,            0,       {1},               0, world_misdeeds_mark_maintain }, /* Deadly Pairs: mark for the rack */
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 0, world_misdeeds_mark_click,           NULL,                                               NULL,               0,   4, 230,   4, 230,132, 14, world_misdeeds_mark_draw,          0, GUIStr_Empty,            0,       {2},               0, world_misdeeds_mark_maintain }, /* Deadly Pairs: mark for the rack */
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 0, world_misdeeds_mark_click,           NULL,                                               NULL,               0,   4, 230,   4, 230,132, 14, world_misdeeds_mark_draw,          0, GUIStr_Empty,            0,       {3},               0, world_misdeeds_mark_maintain }, /* Deadly Pairs: mark for the rack */
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 0, world_misdeeds_mark_click,           NULL,                                               NULL,               0,   4, 230,   4, 230,132, 14, world_misdeeds_mark_draw,          0, GUIStr_Empty,            0,       {4},               0, world_misdeeds_mark_maintain }, /* Deadly Pairs: mark for the rack */
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 0, world_misdeeds_regimen_click,        NULL,                                               NULL,               0,   4, 230,   4, 230,132, 10, world_misdeeds_regimen_draw,       0, GUIStr_Empty,            0,       {0},               0, world_misdeeds_regimen_maintain }, /* Regimens */
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 0, world_misdeeds_regimen_click,        NULL,                                               NULL,               0,   4, 230,   4, 230,132, 10, world_misdeeds_regimen_draw,       0, GUIStr_Empty,            0,       {1},               0, world_misdeeds_regimen_maintain }, /* Contracts */
  {LbBtnT_NormalBtn,    BID_DEFAULT,    0, 0, world_misdeeds_regimen_click,        NULL,                                               NULL,               0,   4, 230,   4, 230,132, 10, world_misdeeds_regimen_draw,       0, GUIStr_Empty,            0,       {2},               0, world_misdeeds_regimen_maintain }, /* Marching Order */
  {              -1,    BID_DEFAULT,    0, 0, NULL,                                NULL,                                               NULL,               0,   0,   0,   0,   0,  0,  0, NULL,                              0,   0,                            0,                      {0}, 0, NULL },
};

struct GuiMenu main_menu =
 {           GMnu_MAIN, 0, 1, main_menu_buttons,                    0,   0, 140, 400, NULL,                        0, NULL,    NULL,                    0, 0, 0,};
struct GuiMenu room_menu =
 {           GMnu_ROOM, 0, 1, room_menu_buttons,                    0,   0, 140, 400, NULL,                        0, NULL,    NULL,                    0, 0, 1,};
struct GuiMenu spell_menu =
 {          GMnu_SPELL, 0, 1, spell_menu_buttons,                   0,   0, 140, 400, NULL,                        0, NULL,    NULL,                    0, 0, 1,};
struct GuiMenu spell_lost_menu =
 {     GMnu_SPELL_LOST, 0, 1, spell_lost_menu_buttons,              0,   0, 140, 400, NULL,                        0, NULL,    NULL,                    0, 0, 1,};
struct GuiMenu trap_menu =
 {           GMnu_TRAP, 0, 1, trap_menu_buttons,                    0,   0, 140, 400, NULL,                        0, NULL,    NULL,                    0, 0, 1,};
struct GuiMenu creature_menu =
 {       GMnu_CREATURE, 0, 1, creature_menu_buttons,                0,   0, 140, 400, gui_activity_background,     0, NULL,    NULL,                    0, 0, 1,};
struct GuiMenu query_menu =
 {          GMnu_QUERY, 0, 1, query_menu_buttons,                   0,   0, 140, 400, NULL,                        0, NULL,    NULL,                    0, 0, 1,};
struct GuiMenu event_menu =
 {          GMnu_EVENT, 0, 1, event_menu_buttons,                   0,   0, 140, 400, NULL,                        0, NULL,    NULL,                    0, 0, 0,};
struct GuiMenu creature_query_menu1 =
 {GMnu_CREATURE_QUERY1, 0, 1, creature_query_buttons1,              0,   0, 140, 400, gui_creature_query_background1,0,NULL,   NULL,                    0, 0, 1,};
struct GuiMenu creature_query_menu2 =
 {GMnu_CREATURE_QUERY2, 0, 1, creature_query_buttons2,              0,   0, 140, 400, gui_creature_query_background1,0,NULL,   NULL,                    0, 0, 1,};
struct GuiMenu creature_query_menu3 =
 {GMnu_CREATURE_QUERY3, 0, 1, creature_query_buttons3,              0,   0, 140, 400, gui_creature_query_background2,0,NULL,   NULL,                    0, 0, 1,};
struct GuiMenu creature_query_menu4 =
 {GMnu_CREATURE_QUERY4, 0, 1, creature_query_buttons4,              0,   0, 140, 400, gui_creature_query_background2,0,NULL,   NULL,                    0, 0, 1,};
struct GuiMenu creature_query_menu5 =
 {GMnu_CREATURE_QUERY5, 0, 1, creature_query_buttons5,              0,   0, 140, 400, world_misdeeds_rap_background, 0,NULL,   NULL,                    0, 0, 1,};
struct GuiMenu spell_menu2 =
 {          GMnu_SPELL2, 0, 1, spell_menu2_buttons,                 0,   0, 140, 400, NULL,                        0, NULL,    NULL,                    0, 0, 1,};
 struct GuiMenu room_menu2 =
 {          GMnu_ROOM2, 0, 1, room_menu2_buttons,                   0,   0, 140, 400, NULL,                        0, NULL,    NULL,                    0, 0, 1,};
 struct GuiMenu trap_menu2 =
 {          GMnu_TRAP2, 0, 1, trap_menu2_buttons,                   0,   0, 140, 400, NULL,                        0, NULL,    NULL,                    0, 0, 1,};

struct TiledSprite status_panel = {
    2, 4, {
        { 1, 2,},
        { 3, 4,},
        { 5, 6,},
        {21,22,},
    },
};
/******************************************************************************/
#ifdef __cplusplus
}
#endif
/******************************************************************************/
