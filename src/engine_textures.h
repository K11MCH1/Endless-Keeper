/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file engine_textures.h
 *     Header file for engine_textures.c.
 * @par Purpose:
 *     Texture blocks support.
 * @par Comment:
 *     Just a header file - #defines, typedefs, function prototypes etc.
 * @author   Tomasz Lis
 * @date     02 Apr 2010 - 02 May 2014
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/

#ifndef DK_ENGNTEXTR_H
#define DK_ENGNTEXTR_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
// Num of known texture files
#define TEXTURE_VARIATIONS_COUNT      32

// Static textures in tmapa
#define TEXTURE_BLOCKS_STAT_COUNT_A   544
// Static textures in tmapb
#define TEXTURE_BLOCKS_STAT_COUNT_B   544
#define TEX_B_START_POINT             1000

#define TEXTURE_BLOCKS_STAT_COUNT   (TEXTURE_BLOCKS_STAT_COUNT_A + TEXTURE_BLOCKS_STAT_COUNT_B)
// Animated texture frames count
#define TEXTURE_BLOCKS_ANIM_FRAMES    8
// Animated textures amount
#define TEXTURE_BLOCKS_ANIM_COUNT    TEX_B_START_POINT - TEXTURE_BLOCKS_STAT_COUNT_A
#define TEXTURE_BLOCKS_COUNT         (TEXTURE_BLOCKS_STAT_COUNT + TEXTURE_BLOCKS_ANIM_COUNT)

#define  TEXTURE_LAND_MARKED_LAND     578
#define  TEXTURE_LAND_MARKED_GOLD     579
/******************************************************************************/

/* Endless Keeper (2026-12-03): the level's own tile set (set 0; also scratch for the land view and torture screen).
 * The other 31 sets are loaded the first time something draws them (texture_set_ensure); until then their
 * block_ptrs show set 0. The game used to load all 32 (36 MB, 64 files) at every level start. */
extern unsigned char block_mem[TEXTURE_BLOCKS_STAT_COUNT * 32 * 32];
extern unsigned char *block_ptrs[TEXTURE_VARIATIONS_COUNT * TEXTURE_BLOCKS_COUNT];
extern long block_dimension;
extern long block_count_per_row;
// Flag indicating that textures for the current level are loaded in block mem and ready to use.
extern TbBool level_textures_ready;
extern volatile unsigned int level_textures_generation;
/******************************************************************************/
void setup_texture_block_mem(void);
/* A tile set (the slab texture pack, 0..31) is in memory, loading it the first time it is drawn in a level.
 * Game thread (it reads files). False: the level's textures aren't loaded yet, or out of memory. */
/* The gate leaf uses only B tiles. Missing private art falls back to stock steel. */
#define ECLIPSE_GATE_SET 16
TbBool eclipse_gate_texture_ready(void);
TbBool texture_set_ensure(int set);
short init_animating_texture_maps(void);
short update_animating_texture_maps(void);
TbBool load_texture_map_file(unsigned long tmapidx, LevelNumber lvnum, short fgroup);

/******************************************************************************/
#ifdef __cplusplus
}
#endif
#endif
