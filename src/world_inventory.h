/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_inventory.h
 *     Endless Keeper: the Keepsakes Inventory (world_inventory.c, 2026-12-15).
 */
/******************************************************************************/
#ifndef DK_WORLD_INVENTORY_H
#define DK_WORLD_INVENTORY_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Opens it (a click on a Treasury's floating gem, world_level_window.c). */
void world_inventory_show(void);
/** Closes it; the gems it showed as new are seen. */
void world_inventory_close(void);
/** Send the pending Seen mask after player input leaves a free action. */
void world_inventory_send_seen(void);
TbBool world_inventory_open(void);
TbBool world_inventory_list_at(long x, long y);
void world_inventory_list_scroll(int rows);
/** Escape and right-click: shuts the Sort list or Destroy's question first (true when it did). */
TbBool world_inventory_cancel(void);
/** Drawn after the other windows in the middle of the view (GameUI.cpp), with its tooltip. */
void world_inventory_draw(void);
/** Its clicks and wheel (front_input.c, the Dungeon view); true when the input was its. */
TbBool world_inventory_inputs(void);
/** The pointer is on it (frontend.cpp game_is_busy_doing_gui); choosing a gem, the whole screen is its. */
TbBool world_inventory_mouse_over(void);

struct Thing;
struct UiCanvas;
/** Opens it over the creature window to choose a gem for the creature's slot `cslot` (its Attunement page, 2026-12-15):
 *  a gem highlighted, Slot sends it and closes; Cancel closes. */
void world_inventory_pick(const struct Thing *creatng, int cslot);
/** It is choosing a gem over the creature window: it has the mouse till it closes (front_input.c get_gui_inputs). */
TbBool world_inventory_modal(void);
void world_inventory_attune_mouse_test(long t);
/** The slot of this creature a gem is being chosen for (-1: none). */
int world_inventory_pick_slot(const struct Thing *creatng);
/** A Keepsake's picture as the Inventory has it (the floor diamond in its grade's colour), `s` pixels across, its middle
 *  at (cx, cy). */
void world_inventory_classic_gem(int x, int y, int size, int grade);
void world_inventory_gem_picture(struct UiCanvas *c, float cx, float cy, float s, int grade);

#ifdef __cplusplus
}
#endif
#endif
