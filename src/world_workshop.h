/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_workshop.h
 *     Endless worlds: traps and doors bought with gold, their boxes built to order (2026-12-03).
 */
/******************************************************************************/
#ifndef WORLD_WORKSHOP_H
#define WORLD_WORKSHOP_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;
struct Dungeon;
struct Column;
struct GuiButton;

/** keeperfx.cfg BUY_TRAPS_AND_DOORS (the launcher's Gameplay option; on by default). In a network game the host's
 *  (net_game.c's start sync); thin clients follow the server's game state. */
extern TbBool world_workshop_purchases;
/** Each turn on the single player's or the host's machine: the option into the game state (game.world_workshop_classic). */
void world_workshop_setting_turn(void);
/** The rules apply to this keeper (an endless world, a keeper's seat, the option on). */
TbBool world_workshop_rules(PlayerNumber plyr_idx);
/** The Workshop's and Library's workers stay in a full room (an endless world, a keeper's seat; with the option on or off). */
TbBool world_workshop_room_rules(PlayerNumber plyr_idx);
/** A trap's or door's price to place now: its base + 200 a Workshop level above the first. */
GoldAmount world_trapdoor_price(PlayerNumber plyr_idx, ThingClass cls, ThingModel model);
GoldAmount world_trapdoor_price_at(ThingClass cls, ThingModel model, int level);
TbBool world_trapdoor_affordable(PlayerNumber plyr_idx, ThingClass cls, ThingModel model);
/** Game state: takes the price; the level paid at (1..), 0 when the gold isn't there. */
int world_trapdoor_pay(PlayerNumber plyr_idx, ThingClass cls, ThingModel model);
/** A computer keeper may buy one now (the price and a reserve for wages). */
TbBool world_trapdoor_ai_can_buy(PlayerNumber plyr_idx, ThingClass cls, ThingModel model);
/** Selling a bought trap or door: everything back while its box was never brought, half after. False: not bought. */
TbBool world_trapdoor_sell_value(const struct Thing *thing, GoldAmount *value);

/** A door just placed becomes a plan: open, see-through, 1 health, until its box is brought. */
void world_door_make_plan(struct Thing *doortng, int level);
TbBool world_door_is_plan(const struct Thing *doortng);
/** Game state: an Imp brought the door's box - the door stands. */
void world_door_complete(struct Thing *doortng);

/** Game state, each turn (process_player_manufacturing): the Workshop builds the boxes placed traps and doors wait
 *  for. True: handled (the stock manufacture stays off). */
TbBool world_workshop_manufacture(PlayerNumber plyr_idx);
/** The Workshop has work: a box to build, or a trap or door to level. */
TbBool world_workshop_has_work(PlayerNumber plyr_idx);
/** Manufacture points for one box: the config's, +25% a Workshop level above the first. */
long world_workshop_points_required(PlayerNumber plyr_idx, ThingClass cls, ThingModel model);
/** The Imps' tasks to carry door boxes to door plans (spdigger_stack.c, beside the empty traps). */
int world_workshop_add_door_tasks(struct Dungeon *dungeon, int max_tasks);
/** A door plan of that kind no Imp is bringing a box to yet; INVALID_THING if none. */
struct Thing *world_workshop_plan_door_for_crate(const struct Thing *digger, ThingModel door_model);

/** Rendering: the closed door's column over a door plan's subtile (drawn see-through), else NULL. */
const struct Column *world_plan_door_column(MapSubtlCoord stl_x, MapSubtlCoord stl_y);
/** Rendering: the column to draw solid on a subtile: over a door plan its own without the door's cubes (the open door
 *  pulled up into its frame; all of the door is drawn see-through instead), else the column given. */
struct Column *world_plan_door_shown_column(MapSubtlCoord stl_x, MapSubtlCoord stl_y, struct Column *real);

/** The trap and door buttons' tooltip: the text with the price. False: not a trap/door button or no rules. */
TbBool world_workshop_tooltip(const struct GuiButton *gbtn, const char *text, char *out, size_t out_len);

#ifdef __cplusplus
}
#endif
#endif
