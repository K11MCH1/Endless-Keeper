/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file engine_textures.c
 *     Texture blocks support.
 * @par Purpose:
 *     Defines texture blocks, their initialization and loading.
 * @par Comment:
 *     None.
 * @author   Tomasz Lis
 * @date     02 Apr 2010 - 02 May 2014
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "engine_textures.h"

#include "globals.h"
#include "bflib_basics.h"
#include "bflib_fileio.h"
#include "bflib_dernc.h"
#include "engine_lenses.h"
#include "front_simple.h"
#include "config.h"
#include "game_legacy.h"
#include "world_grade.h"
#include "world_stream.h"
#include "world_undead.h"
#include "kfx/renderer/RendererManager.h"
#include <stdlib.h>
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
unsigned char block_mem[TEXTURE_BLOCKS_STAT_COUNT * 32 * 32];
unsigned char *block_ptrs[TEXTURE_VARIATIONS_COUNT * TEXTURE_BLOCKS_COUNT];

long block_dimension = 32;
long block_count_per_row = 8;
TbBool level_textures_ready = 0;
volatile unsigned int level_textures_generation = 0;

static int32_t anim_counter = -1;
static int32_t anim_start_frame;

#define TEXTURE_SET_BYTES ((long)TEXTURE_BLOCKS_STAT_COUNT * 32 * 32)
/* sets 1..31, made the first time each is drawn and kept for the run (the renderer may be reading one) */
static unsigned char *block_sets[TEXTURE_VARIATIONS_COUNT];
static unsigned char block_set_loaded[TEXTURE_VARIATIONS_COUNT];   /* tried this level (found or not) */
static TbBool gate_leaf_loaded;
static unsigned long tex_tmapidx;
static LevelNumber tex_lvnum;
static short tex_fgroup;
/******************************************************************************/
#ifdef __cplusplus
}
#endif
/******************************************************************************/
/* Points a set's static blocks at its pixels (the animated blocks are set by animate_texture_set). */
static void point_texture_set(int f, unsigned char *src)
{
    unsigned char** dst = block_ptrs + (size_t)f * TEXTURE_BLOCKS_COUNT;
    for (int i = 0; i < TEXTURE_BLOCKS_STAT_COUNT_A / block_count_per_row; i++)
    {
        for (unsigned long k = 0; k < block_count_per_row; k++)
        {
            *dst = src;
            src += block_dimension;
            dst++;
        }
        src += (block_dimension-1)*block_dimension*block_count_per_row;
    }
    dst += TEXTURE_BLOCKS_ANIM_COUNT;

    for (int i = 0; i < TEXTURE_BLOCKS_STAT_COUNT_B / block_count_per_row; i++)
    {
        for (unsigned long k = 0; k < block_count_per_row; k++)
        {
            *dst = src;
            src += block_dimension;
            dst++;
        }
        src += (block_dimension-1)*block_dimension*block_count_per_row;
    }
}

void setup_texture_block_mem(void)
{
    for (int i = 0; i < (TEXTURE_VARIATIONS_COUNT * TEXTURE_BLOCKS_COUNT); i++)
    {
        block_ptrs[i] = block_mem + block_dimension;
    }
    /* every set shows the level's own until it is drawn (texture_set_ensure) */
    for (int f = 0; f < TEXTURE_VARIATIONS_COUNT; f++)
        point_texture_set(f, block_mem);
}

static void animate_texture_set(int f, int32_t frame)
{
    unsigned char** dst = block_ptrs + (size_t)f * TEXTURE_BLOCKS_COUNT;
    for (int i = 0; i < TEXTURE_BLOCKS_ANIM_COUNT; i++)
    {
        short j = game.texture_animation[TEXTURE_BLOCKS_ANIM_FRAMES*i+frame];
        if (((j>=0) && (j<TEXTURE_BLOCKS_STAT_COUNT_A)) ||
            ((j>=TEX_B_START_POINT) && (j<(TEX_B_START_POINT + TEXTURE_BLOCKS_STAT_COUNT_B))))
        {
          dst[TEXTURE_BLOCKS_STAT_COUNT_A + i] = dst[j];
        }
    }
}

short init_animating_texture_maps(void)
{
    SYNCDBG(8,"Starting");
    anim_start_frame = (get_gameturn() / 2) % TEXTURE_BLOCKS_ANIM_FRAMES;
    anim_counter = -1;
    return update_animating_texture_maps();
}

short update_animating_texture_maps(void)
{
  int32_t frame = (get_gameturn() / 2 + TEXTURE_BLOCKS_ANIM_FRAMES - anim_start_frame) % TEXTURE_BLOCKS_ANIM_FRAMES;
  if (frame == anim_counter) {
      return false;
  }
  SYNCDBG(18,"Starting");
  for (int f = 0; f < TEXTURE_VARIATIONS_COUNT; f++)
      animate_texture_set(f, frame);
  anim_counter = frame;
  return true;
}

static char *prepare_letter_one_file_path_for_mod(unsigned long tmapidx, char letter, LevelNumber lvnum, short fgroup, const struct ModConfigItem *mod_item)
{
    // Note that this is the reverse mods direction

    const struct ModExistState *mod_state = &mod_item->state;
    char* fname = NULL;
    char mod_dir[256] = {0};
    sprintf(mod_dir, "%s/%s", MODS_DIR_NAME, mod_item->name);

    if (mod_state->cmpg_lvls)
    {
        fname = prepare_file_fmtpath_mod(mod_dir, FGrp_CmpgLvls, "map%05lu.tmap%c%03d.dat", (unsigned long)lvnum, letter, tmapidx);
        if (fname[0] != 0 && LbFileExists(fname))
            return fname;
    }

    if (mod_state->cmpg_config)
    {
        fname = prepare_file_fmtpath_mod(mod_dir, FGrp_CmpgConfig, "tmap%c%03d.dat", letter, tmapidx);
        if (fname[0] != 0 && LbFileExists(fname))
            return fname;
    }

    if (mod_state->std_data)
    {
        fname = prepare_file_fmtpath_mod(mod_dir, FGrp_StdData, "tmap%c%03d.dat", letter, tmapidx);
        if (fname[0] != 0 && LbFileExists(fname))
            return fname;
    }

    return NULL;
}

static char *prepare_letter_one_file_path_for_mod_list(unsigned long tmapidx, char letter, LevelNumber lvnum, short fgroup, const struct ModConfigItem *mod_items, long mod_cnt)
{
    // Note that this is the reverse mods direction
    for (long i=mod_cnt-1; i>=0; i--)
    {
        const struct ModConfigItem *mod_item = mod_items + i;
        if (mod_item->state.mod_dir == 0)
            continue;

        char *fname = prepare_letter_one_file_path_for_mod(tmapidx, letter, fgroup, lvnum, mod_item);
        if (fname != NULL)
            return fname;
    }

    return NULL;
}

static char *prepare_letter_one_file_path(unsigned long tmapidx, char letter, LevelNumber lvnum, short fgroup)
{
    // Note that this is the reverse mods direction
    char* fname = NULL;
    if (mods_conf.after_map_cnt > 0)
    {
        fname = prepare_letter_one_file_path_for_mod_list(tmapidx, letter, lvnum, fgroup, mods_conf.after_map_item, mods_conf.after_map_cnt);
        if (fname != NULL)
            return fname;
    }

    fname = prepare_file_fmtpath(fgroup, "map%05lu.tmap%c%03d.dat",(unsigned long)lvnum, letter, tmapidx);
    if (LbFileExists(fname))
        return fname;

    if (mods_conf.after_campaign_cnt > 0)
    {
        fname = prepare_letter_one_file_path_for_mod_list(tmapidx, letter, lvnum, fgroup, mods_conf.after_campaign_item, mods_conf.after_campaign_cnt);
        if (fname != NULL)
            return fname;
    }

    fname = prepare_file_fmtpath(FGrp_CmpgConfig, "tmap%c%03d.dat", letter, tmapidx);
    if (LbFileExists(fname))
        return fname;

    if (mods_conf.after_base_cnt > 0)
    {
        fname = prepare_letter_one_file_path_for_mod_list(tmapidx, letter, lvnum, fgroup, mods_conf.after_base_item, mods_conf.after_base_cnt);
        if (fname != NULL)
            return fname;
    }

    fname = prepare_file_fmtpath(FGrp_StdData, "tmap%c%03d.dat", letter, tmapidx);
    return fname;
}

static TbBool load_letter_one_file(unsigned long tmapidx, char letter, void *dst, LevelNumber lvnum, short fgroup)
{
    SYNCDBG(9,"Starting");

    char* fname = prepare_letter_one_file_path(tmapidx, letter, lvnum, fgroup);
    if (!LbFileExists(fname))
    {
        SYNCDBG(10, "Texture file \"%s\" doesn't exist.",fname);
        return false;
    }

    if (LbFileLoadAt(fname, dst) < 1024)
    {
        WARNMSG("Texture file \"%s\" can't be loaded or is too small.",fname);
        return false;
    }
    SYNCDBG(6, "Texture file \"%s\" succesfully loaded.", fname);
    return true;
}

TbBool load_texture_map_file(unsigned long tmapidx, LevelNumber lvnum, short fgroup)
{
    SYNCDBG(7,"Starting");
    gate_leaf_loaded = false;
    memset(block_mem, 130, sizeof(block_mem));
    if (!load_letter_one_file(tmapidx,'a', block_mem,lvnum,fgroup))
    {
        return false;
    }
    unsigned char *dst = block_mem + (TEXTURE_BLOCKS_STAT_COUNT_A * 32 * 32);
    load_letter_one_file(tmapidx,'b', dst, lvnum, fgroup);
    /* Endless Keeper (2026-12-03): sets 1..31 (tmap000..030) are loaded the first time they are drawn
     * (texture_set_ensure), not here; until then they show the level's own */
    tex_tmapidx = tmapidx;
    tex_lvnum = lvnum;
    tex_fgroup = fgroup;
    for (int f = 1; f < TEXTURE_VARIATIONS_COUNT; f++)
    {
        block_set_loaded[f] = 0;
        point_texture_set(f, block_mem);
    }
    /* Endless Keeper: stock tiles that don't read (the blue keeper's mark on lavender stone) */
    world_texture_fixups(block_mem, 1, TEXTURE_SET_BYTES);
    if (anim_counter >= 0)
        for (int f = 0; f < TEXTURE_VARIATIONS_COUNT; f++)
            animate_texture_set(f, anim_counter);
    level_textures_ready = 1;
    level_textures_generation++;
    SYNCLOG("Textures: the level's tile set (tmap%03lu) loaded; the other %d load when first drawn",
            tmapidx, TEXTURE_VARIATIONS_COUNT - 1);
    /* Endless Keeper: what the level holds in video memory, once its textures and targets are made (~2 s) */
    RendererRequestVideoMemoryLog("level start", 120);
    return true;
}

/* Blackglass water uses tmap010. Keep the original ripples and lighting,
 * mapping each frame once into the game's dark red to rose palette ramp.
 * Leave the rest of the page alone for bridges and replacement floors. */
static void tint_pool_water(int set)
{
    unsigned char tiles[TEXTURE_BLOCKS_COUNT];
    unsigned char ramp[256];
    if (!engine_palette) return;
    world_grade_water_tiles(tiles, TEXTURE_BLOCKS_COUNT);
    for (int t = TEXTURE_BLOCKS_STAT_COUNT_A; t < TEX_B_START_POINT; t++)
    {
        if (!tiles[t]) continue;
        for (int f = 0; f < TEXTURE_BLOCKS_ANIM_FRAMES; f++)
        {
            int id = game.texture_animation[(t-TEXTURE_BLOCKS_STAT_COUNT_A)*TEXTURE_BLOCKS_ANIM_FRAMES+f];
            if (id >= 0 && id < TEXTURE_BLOCKS_COUNT) tiles[id] = 1;
        }
    }
    for (int i = 0; i < 256; i++)
    {
        const unsigned char *p = &engine_palette[i*3];
        int light = (p[0]*3 + p[1]*5 + p[2]*2) / 10;
        ramp[i] = (unsigned char)max(97, min(104, 93 + light/2));
    }
    for (int t = 0; t < TEXTURE_BLOCKS_COUNT; t++)
    {
        if (!tiles[t] || (t >= TEXTURE_BLOCKS_STAT_COUNT_A && t < TEX_B_START_POINT)) continue;
        unsigned char *block = block_ptrs[set*TEXTURE_BLOCKS_COUNT+t];
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 32; x++)
                block[256*y+x] = ramp[block[256*y+x]];
    }
}

TbBool eclipse_gate_texture_ready(void)
{
    return texture_set_ensure(ECLIPSE_GATE_SET) && gate_leaf_loaded;
}

TbBool texture_set_ensure(int set)
{
    if ((set <= 0) || (set >= TEXTURE_VARIATIONS_COUNT) || block_set_loaded[set])
        return true;
    if (!level_textures_ready)
        return false;
    block_set_loaded[set] = 1;   /* once a level, found or not */
    if (block_sets[set] == NULL)
    {
        block_sets[set] = (unsigned char *)malloc(TEXTURE_SET_BYTES);
        if (block_sets[set] == NULL)
        {
            WARNLOG("Textures: no memory for tile set %d; it shows the level's own", set);
            return false;
        }
    }
    unsigned char *mem = block_sets[set];
    memset(mem, 130, TEXTURE_SET_BYTES);
    const TbBool pool = set == BLOODY_POOL_SET && world_mode_active();
    const int source = pool ? 10 : set - 1;
    const TbBool gate = set == ECLIPSE_GATE_SET && world_mode_active();
    const TbBool found = load_letter_one_file(gate ? 0 : source, 'a', mem, tex_lvnum, tex_fgroup);
    const TbBool found_b = load_letter_one_file(source, 'b', mem + (TEXTURE_BLOCKS_STAT_COUNT_A * 32 * 32), tex_lvnum, tex_fgroup);
    if (gate) gate_leaf_loaded = found_b;
    world_texture_fixups(mem, 1, TEXTURE_SET_BYTES);
    point_texture_set(set, mem);
    if (pool) tint_pool_water(set);
    if (anim_counter >= 0)
        animate_texture_set(set, anim_counter);
    RendererTileSetChanged(set);
    int in_memory = 1;
    for (int f = 1; f < TEXTURE_VARIATIONS_COUNT; f++)
        in_memory += (block_set_loaded[f] != 0);
    SYNCLOG("Textures: tile set %d (tmap%03d) loaded when first drawn%s; %d of %d sets in use this level",
            set, source, found ? (pool ? " (Bloody Pool)" : "") : " (its file is missing)", in_memory, TEXTURE_VARIATIONS_COUNT);
    return true;
}
/******************************************************************************/
