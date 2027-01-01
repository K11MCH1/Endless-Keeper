/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_grade.c
 *     Endless worlds: the colour grade of each biome (see world_grade.h).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_grade.h"

#include <math.h>
#include <stdint.h>
#include <string.h>
#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "config_cubes.h"
#include "globals.h"
#include "game_legacy.h"
#include "engine_camera.h"
#include "local_camera.h"
#include "map_data.h"
#include "player_data.h"
#include "slab_data.h"
#include "world_gen.h"
#include "world_stream.h"
#include "net_main.h"
#include "net_game.h"
#include "net_state.h"
#include "replay_rewind.h"
#include "thing_data.h"
#include "post_inc.h"

/* Each biome's mood (enum WgBiome order). Small numbers on purpose: the game's own colours stay recognisable. The haze
   colour (the last field) is filled from biome_fog below. */
static const struct WorldGrade biome_grade[WgB_COUNT] = {
    /* Earthen: warm earth */          { { 0.010f, 0.006f, 0.000f }, { 1.04f, 1.00f, 0.94f }, 1.05f, 1.05f, { 0.0f, 0.0f, 0.0f } },
    /* Rocky: cool grey stone */       { { 0.000f, 0.004f, 0.012f }, { 0.98f, 1.00f, 1.03f }, 0.85f, 1.08f, { 0.0f, 0.0f, 0.0f } },
    /* Volcanic: heat and ember */     { { 0.022f, 0.004f, -0.004f }, { 1.08f, 0.98f, 0.88f }, 1.10f, 1.12f, { 0.0f, 0.0f, 0.0f } },
    /* Flooded: damp teal */           { { -0.004f, 0.012f, 0.014f }, { 0.95f, 1.02f, 1.02f }, 0.92f, 1.00f, { 0.0f, 0.0f, 0.0f } },
    /* Frozen: cold blue */            { { 0.006f, 0.014f, 0.026f }, { 0.94f, 1.00f, 1.08f }, 0.80f, 0.96f, { 0.0f, 0.0f, 0.0f } },
    /* Sandstone: golden dust */       { { 0.016f, 0.010f, 0.000f }, { 1.08f, 1.03f, 0.90f }, 1.08f, 1.04f, { 0.0f, 0.0f, 0.0f } },
    /* Crystal: violet shine */        { { 0.012f, 0.000f, 0.022f }, { 1.02f, 0.97f, 1.08f }, 1.18f, 1.06f, { 0.0f, 0.0f, 0.0f } },
    /* Ruins: faded sepia */           { { 0.012f, 0.010f, 0.006f }, { 1.03f, 1.00f, 0.92f }, 0.75f, 1.02f, { 0.0f, 0.0f, 0.0f } },
    /* Lava ocean: fiercer heat */     { { 0.030f, 0.004f, -0.006f }, { 1.10f, 0.97f, 0.85f }, 1.12f, 1.15f, { 0.0f, 0.0f, 0.0f } },
    /* Flooded ocean: deep blue */     { { -0.006f, 0.010f, 0.022f }, { 0.93f, 1.01f, 1.06f }, 0.90f, 1.00f, { 0.0f, 0.0f, 0.0f } },
    /* Lava rivers */                  { { 0.024f, 0.006f, -0.004f }, { 1.08f, 0.98f, 0.88f }, 1.10f, 1.12f, { 0.0f, 0.0f, 0.0f } },
    /* Flooded rivers */               { { -0.002f, 0.012f, 0.016f }, { 0.95f, 1.02f, 1.03f }, 0.93f, 1.00f, { 0.0f, 0.0f, 0.0f } },
    /* Dead Man's: sickly green */     { { 0.004f, 0.012f, 0.000f }, { 0.96f, 1.02f, 0.90f }, 0.70f, 1.10f, { 0.0f, 0.0f, 0.0f } },
    [WgB_DarkForest] = {{0.003f,0.012f,0.009f}, {0.87f,0.98f,0.92f}, 0.88f,1.04f,{0,0,0}},
};
/* each biome's haze (the depth fog's colour, enum WgBiome order): dark, so the dungeon stays a dungeon */
static const float biome_fog[WgB_COUNT][3] = {
    { 0.090f, 0.070f, 0.050f },  /* Earthen */
    { 0.070f, 0.075f, 0.085f },  /* Rocky */
    { 0.160f, 0.050f, 0.020f },  /* Volcanic */
    { 0.040f, 0.080f, 0.090f },  /* Flooded */
    { 0.080f, 0.100f, 0.140f },  /* Frozen */
    { 0.120f, 0.090f, 0.050f },  /* Sandstone */
    { 0.090f, 0.050f, 0.130f },  /* Crystal */
    { 0.090f, 0.085f, 0.070f },  /* Ruins */
    { 0.180f, 0.050f, 0.020f },  /* Lava ocean */
    { 0.030f, 0.070f, 0.110f },  /* Flooded ocean */
    { 0.150f, 0.050f, 0.020f },  /* Lava rivers */
    { 0.040f, 0.080f, 0.100f },  /* Flooded rivers */
    { 0.060f, 0.090f, 0.050f },  /* Dead Man's */
    [WgB_DarkForest] = {0.035f, 0.085f, 0.072f},
};
/* outside endless worlds */
static const struct WorldGrade neutral_grade = { { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, 1.03f, 1.04f,
                                                 { 0.070f, 0.065f, 0.060f } };

static struct WorldGrade grade_now, grade_target;
static TbBool grade_started = false;
static TbClockMSec grade_clock = 0;
static long grade_slab_x = -1, grade_slab_y = -1;
static int grade_view_biome = -2; /* a joined game's: the last biome its server sent (-2: none yet) */

/* The biome under each keeper's view as its server finds it (biome + 1; 0: none known), for a joined game (2026-12-09,
   audit 13-1): a joined game's own generator is the level script's stub world, as it is never sent the world's seed
   (which would give the whole map away), so its own lookup gave another world's biomes: single player's game is joined to
   its built-in server. kfx_rewindable: the thin-client stream sends these statics to every joined game. */
kfx_rewindable static uint8_t view_biome[PLAYERS_MAX];

/** Server, each turn (world_process_turn): the biome under each seated keeper's view (its camera, or the creature it
 *  controls), every 8 turns. */
void world_grade_server_turn(void)
{
    if (!netstate_is_server() || ((game.play_gameturn & 7) != 0))
        return;
    /* each keeper's own user (an unused user slot's player_id is 0 too: going by the users wrote player 0's biome from
       empty slots' cameras), and its view as the chunk streaming takes it (world_user_view_slab) */
    const int count = PLAYERS_COUNT; /* A nine-slot save still has a full-size view_biome array. */
    for (PlayerNumber p = 0; p < count; p++)
    {
        const struct PlayerInfo *player = get_player(p);
        if (!player_exists(player))
            continue;
        const NetUserId u = get_player_primary_user(player);
        if ((u <= SERVER_ID) || (u >= MAX_NET_USERS))
            continue;
        MapSlabCoord sx, sy;
        if (!world_user_view_slab(u, &sx, &sy))
            continue;
        const int biome = world_biome_at_engine_slab(sx, sy);
        const uint8_t was = view_biome[p];
        view_biome[p] = ((biome >= 0) && (biome < WgB_COUNT)) ? (uint8_t)(biome + 1) : 0;
        if (view_biome[p] != was)
            SYNCLOG("Colour grade: player %d's view (slab %d,%d) is in %s", (int)p, (int)sx, (int)sy,
                (view_biome[p] != 0) ? wg_biome_name(biome) : "no biome");
    }
}

int world_grade_biome_used(void)
{
    return grade_view_biome;
}

void world_grade_current(struct WorldGrade *out)
{
    /* the target: the biome under the camera, looked up again only when the camera reaches another slab */
    if (!world_mode_active())
    {
        grade_target = neutral_grade;
        grade_slab_x = grade_slab_y = -1;
        grade_view_biome = -2;
    }
    else if (netstate_is_client()) /* mp: server */
    {
        /* a joined game: the biome its server found under this keeper's view (view_biome) */
        const int biome = (my_player_number < PLAYERS_COUNT) ? (int)view_biome[my_player_number] - 1 : -1;
        if (biome != grade_view_biome)
        {
            SYNCLOG("Colour grade: this joined game grades by %s (its server's biome under the view)",
                ((biome >= 0) && (biome < WgB_COUNT)) ? wg_biome_name(biome) : "nothing yet");
            grade_view_biome = biome;
            if ((biome >= 0) && (biome < WgB_COUNT))
            {
                grade_target = biome_grade[biome];
                for (int i = 0; i < 3; i++)
                    grade_target.fog[i] = biome_fog[biome][i];
            }
            else
                grade_target = neutral_grade;
        }
    }
    else
    {
        struct Camera *cam = get_local_active_camera();
        if (cam != NULL)
        {
            const long sx = subtile_slab(cam->mappos.x.stl.num), sy = subtile_slab(cam->mappos.y.stl.num);
            if ((sx != grade_slab_x) || (sy != grade_slab_y))
            {
                grade_slab_x = sx;
                grade_slab_y = sy;
                const int biome = world_biome_at_engine_slab((MapSlabCoord)sx, (MapSlabCoord)sy);
                if ((biome >= 0) && (biome < WgB_COUNT))
                {
                    grade_target = biome_grade[biome];
                    for (int i = 0; i < 3; i++)
                        grade_target.fog[i] = biome_fog[biome][i];
                }
                else
                    grade_target = neutral_grade;
            }
        }
    }
    /* eased towards it over about a second */
    const TbClockMSec now = LbTimerClock();
    if (!grade_started)
    {
        grade_now = grade_target;
        grade_started = true;
    }
    else
    {
        float dt = (float)(now - grade_clock);
        if (dt < 0.0f)
            dt = 0.0f;
        const float k = 1.0f - expf(-dt / 700.0f);
        for (int i = 0; i < 3; i++)
        {
            grade_now.lift[i] += (grade_target.lift[i] - grade_now.lift[i]) * k;
            grade_now.gain[i] += (grade_target.gain[i] - grade_now.gain[i]) * k;
            grade_now.fog[i] += (grade_target.fog[i] - grade_now.fog[i]) * k;
        }
        grade_now.saturation += (grade_target.saturation - grade_now.saturation) * k;
        grade_now.contrast += (grade_target.contrast - grade_now.contrast) * k;
    }
    grade_clock = now;
    *out = grade_now;
}

/* Endless Keeper (WATER_EFFECTS): which texture blocks are water (cubes.cfg), for the ripples and glints */
/* The blue keeper's wall-top mark in texture set 2 (user 2026-12-02: "Blue Keeper's emblem on fortified walls are still
 * very faint"). The game's palette has no real blue: the blue keeper is its lavender ramp (88-95), and set 2 (tmapa002)
 * is lavender stone, so tile 108 (earth_player_mark_blue's top) shows lavender on lavender. Where that stock tile is
 * loaded, its four-dot mark is redrawn in the dark end of the same ramp, shaped and shaded as the red mark beside it
 * (pairs of texel, palette index; made once by a script from tile 107); a modded tile has another hash and is left. */
#define BLUE_MARK_SET2_HASH 0x4AF6ECE46F5B713FULL
static const unsigned short blue_mark_set2[][2] = {
    {233,92}, {234,92}, {236,91}, {237,90}, {238,88}, {239,88}, {240,88}, {241,88},
    {243,90}, {244,90}, {269,88}, {270,87}, {271,87}, {272,87}, {273,87}, {274,88},
    {275,90}, {300,90}, {301,88}, {302,87}, {303,87}, {304,87}, {305,87}, {306,88},
    {307,90}, {332,90}, {333,88}, {334,87}, {335,87}, {336,87}, {337,87}, {338,89},
    {364,90}, {365,88}, {366,87}, {367,87}, {368,87}, {369,87}, {370,89}, {391,90},
    {392,89}, {393,89}, {394,89}, {396,90}, {398,88}, {399,88}, {400,87}, {401,87},
    {406,90}, {407,89}, {424,87}, {425,87}, {426,87}, {427,88}, {429,90}, {434,89},
    {435,90}, {438,88}, {439,88}, {440,90}, {455,88}, {456,87}, {457,87}, {458,87},
    {459,87}, {460,88}, {466,88}, {467,87}, {468,87}, {469,87}, {470,87}, {471,87},
    {472,88}, {487,88}, {488,87}, {489,87}, {490,87}, {491,87}, {492,88}, {498,88},
    {499,87}, {500,87}, {501,87}, {502,87}, {503,87}, {504,88}, {519,88}, {520,87},
    {521,87}, {522,87}, {523,87}, {524,88}, {525,90}, {530,88}, {531,87}, {532,87},
    {533,87}, {534,87}, {535,87}, {536,88}, {551,88}, {552,87}, {553,87}, {554,87},
    {555,87}, {556,88}, {558,92}, {559,91}, {562,88}, {563,88}, {564,87}, {565,87},
    {566,87}, {567,87}, {568,88}, {583,89}, {584,87}, {585,88}, {586,88}, {587,88},
    {588,90}, {589,91}, {590,91}, {591,90}, {592,89}, {593,88}, {594,88}, {595,89},
    {596,88}, {597,88}, {598,88}, {599,88}, {600,90}, {616,89}, {617,89}, {618,89},
    {619,89}, {622,89}, {623,88}, {624,88}, {625,87}, {626,89}, {627,88}, {628,88},
    {629,89}, {630,89}, {631,90}, {632,90}, {648,90}, {652,89}, {653,88}, {654,87},
    {655,87}, {656,87}, {657,87}, {658,87}, {659,89}, {685,88}, {686,87}, {687,87},
    {688,87}, {689,87}, {690,88}, {691,89}, {692,90}, {717,87}, {718,87}, {719,87},
    {720,87}, {721,87}, {722,88}, {723,90}, {749,87}, {750,87}, {751,87}, {752,87},
    {753,87}, {754,88}, {781,89}, {782,88}, {783,88}, {784,88}, {785,88}, {790,91},
};

void world_texture_fixups(unsigned char *mem, int variations, long variation_bytes)
{
    if ((mem == NULL) || (variations <= 0) || (variation_bytes < 109L * 1024L))
        return;
    int fixed = 0;
    for (int v = 0; v < variations; v++)
    {
        const int t = 108;
        unsigned char *tile = mem + (size_t)v * (size_t)variation_bytes + (size_t)((t / 8) * 32) * 256 + (size_t)(t % 8) * 32;
        uint64_t h = 0xCBF29CE484222325ULL;
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 32; x++)
            {
                h ^= tile[y * 256 + x];
                h *= 0x100000001B3ULL;
            }
        if (h != BLUE_MARK_SET2_HASH)
            continue;
        for (size_t i = 0; i < sizeof(blue_mark_set2) / sizeof(blue_mark_set2[0]); i++)
        {
            const int p = blue_mark_set2[i][0];
            tile[(p / 32) * 256 + (p % 32)] = (unsigned char)blue_mark_set2[i][1];
        }
        fixed++;
    }
    if (fixed > 0)
        SYNCLOG("Textures: the blue keeper's wall-top mark redrawn darker in %d texture set(s) (lavender on lavender)", fixed);
}

void world_grade_water_tiles(unsigned char *out, int count)
{
    memset(out, 0, (size_t)count);
    const int cubes = game.conf.cube_conf.cube_types_count;
    for (int i = 0; (i < cubes) && (i < CUBE_ITEMS_MAX); i++)
    {
        const struct CubeConfigStats *cubest = get_cube_model_stats(i);
        if ((cubest == NULL) || ((cubest->properties_flags & CPF_IsWater) == 0))
            continue;
        for (int k = 0; k < CUBE_TEXTURES; k++)
            if (cubest->texture_id[k] < count)
                out[cubest->texture_id[k]] = 1;
    }
}

int world_grade_ground_mask(unsigned char *bin, int n, long x0, long x1, long y0, long y1)
{
    int changed = 0;
    for (long y = y0; y < y1; y++)
    {
        unsigned char *row = bin + (size_t)(((y % n) + n) % n) * (size_t)n;
        for (long x = x0; x < x1; x++)
        {
            unsigned char v = 0;
            struct SlabMap *slb = get_slabmap_block(x, y);
            if (!slabmap_block_invalid(slb) &&
                map_block_revealed(get_map_block_at(slab_subtile_center(x), slab_subtile_center(y)), my_player_number))
            {
                if (slb->kind == SlbT_ICE)
                    v = 1;
                else if (slb->kind == SlbT_CRACKED_ICE)
                    v = 3;
                else if (slb->kind == SlbT_PATH)
                {
                    /* the texture pack: the slab's own, else the level's; WINTER (pack 3) is variation 2 */
                    const unsigned char ext = (*slab_ext_ptr(get_slab_number(x, y))) & 0x1F;
                    const int variation = (ext == 0) ? (int)game.texture_id : (ext - 1);
                    if (variation == 2)
                        v = 2;
                }
            }
            unsigned char *t = row + (((x % n) + n) % n);
            if (*t != v)
            {
                *t = v;
                changed++;
            }
        }
    }
    return changed;
}

void world_grade_ice_tiles(unsigned char *out, int count)
{
    memset(out, 0, (size_t)count);
    const int cubes = game.conf.cube_conf.cube_types_count;
    for (int i = 0; (i < cubes) && (i < CUBE_ITEMS_MAX); i++)
    {
        const struct CubeConfigStats *cubest = get_cube_model_stats(i);
        if ((cubest == NULL) || (strncmp(cubest->code_name, "ICE", 3) != 0))
            continue;
        for (int k = 0; k < CUBE_TEXTURES; k++)
            if (cubest->texture_id[k] < count)
                out[cubest->texture_id[k]] = 1;
    }
}

void world_grade_heat_tiles(unsigned char *out, int count)
{
    memset(out, 0, (size_t)count);
    const int cubes = game.conf.cube_conf.cube_types_count;
    for (int i = 0; (i < cubes) && (i < CUBE_ITEMS_MAX); i++)
    {
        const struct CubeConfigStats *cubest = get_cube_model_stats(i);
        if ((cubest == NULL) || ((cubest->properties_flags & CPF_IsLava) == 0))
            continue;
        for (int k = 0; k < CUBE_TEXTURES; k++)
            if (cubest->texture_id[k] < count)
                out[cubest->texture_id[k]] = 1;
    }
}
