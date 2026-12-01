/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_layout.h
 *     Endless worlds: a keeper's dungeon laid out in plots (world_layout.c).
 */
/******************************************************************************/
#ifndef DK_WORLD_LAYOUT_H
#define DK_WORLD_LAYOUT_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Computer2;

/** A room a keeper wants: its kind and its side in slabs (3, 5, 7 or 9; a square). */
struct WorldLayoutWant {
    RoomKind kind;
    int side;
};

#define WORLD_LAYOUT_MAX_SIDE 9

/** The layout styles (world_layout.c): enemy keepers get one from their record, a player's assistant Compact. */
enum WorldLayoutStyle { WlS_Grid = 0, WlS_Compact, WlS_Maze, WlS_Walled, WlS_Layered, WlS_Open, WlS_COUNT };
int world_layout_style_for(uint32_t id_hash);
const char *world_layout_style_name(int style);

/** One step of a computer-run keeper's building (an enemy keeper, or a player's computer assistant): each wanted room
 *  gets a plot of the grid round its Heart and grows there to its side, always a square, its way to the Heart dug along
 *  the grid's corridors. wants: best first. instant: done at once and free (a keeper's growth while it slept), else its
 *  Imps dig and the rooms are paid for, never below keep_gold. Returns the slabs placed or marked. */
int world_layout_step(struct Computer2 *comp, PlayerNumber plyr_idx, int style, uint32_t seed,
    const struct WorldLayoutWant *wants, int count, TbBool instant, long keep_gold);
/** The side of the keeper's largest room of a kind that stands in its plot (0: none), and how full that kind's rooms
 *  are, in percent of their capacity (any room of the kind). */
int world_layout_room_side(PlayerNumber plyr_idx, RoomKind rkind);
/** Has the kind a plot given (a room begun or to come)? */
TbBool world_layout_kind_planned(PlayerNumber plyr_idx, RoomKind rkind);
int world_layout_fill_pct(PlayerNumber plyr_idx, RoomKind rkind);
/** The seat's plots are forgotten (another keeper takes the seat, a new level). */
void world_layout_forget(PlayerNumber plyr_idx);
/** The game reports a room of the kind too small or full (output_room_message): the layout gives it more room. */
void world_layout_room_too_small(PlayerNumber plyr_idx, RoomKind rkind);
/** Is such a report waiting to be acted on? */
TbBool world_layout_room_small(PlayerNumber plyr_idx, RoomKind rkind);
/** Saved with the world (LAY1): each seat's plan. */
void world_layout_reset(void);
size_t world_layout_save_size(void);
void world_layout_save(uint8_t *buf);
TbBool world_layout_load(const uint8_t *buf, size_t len);

#ifdef __cplusplus
}
#endif
#endif
