/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file game_heap.c
 *     Definition of heap, used for storing memory-expensive sounds and graphics.
 * @par Purpose:
 *     Functions to create and maintain memory heap.
 * @par Comment:
 *     None.
 * @author   KeeperFX Team
 * @date     06 Apr 2021
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include <string.h>
#include "custom_sprites.h"
#include "custom_zip.h"
#include "kfx_jobs.h"
#include "creature_graphics.h"
#include "front_simple.h"
#include "engine_render.h"
#include "bflib_fileio.h"
#include "gui_draw.h"
#include "gui_msgs.h"
#include "config_strings.h"
#include "frontend.h"
#include "bflib_dernc.h"
#include "net_checksums.h"
#include "sprites.h"
#include "config_spritecolors.h"
#include <spng.h>
#include <json.h>
#include <json-dom.h>
#include <minizip/unzip.h>
#include "kfx/renderer/RendererManager.h" // RendererPhysicalWidth
#include "world_attract.h"
#include "builtin_server.h"
#include "config_campaigns.h"
#include "world_fill.h"
#include "world_expedition.h"
#include "world_progress.h"
#include "world_reaper.h"
#include "world_social.h"
#include "world_trade.h"
#include "bflib_datetm.h"
#define XXH_INLINE_ALL
#include "../deps/xxhash/xxhash.h"
#include <SDL3/SDL.h>
#include "post_inc.h"
#include "bflib_sprite.h"

// Performance tests
// #define OUTER
// #define INNER
#if defined(OUTER) || defined(INNER)
#include <SDL3/SDL.h>
#endif

// Each part of RGB tuple of palette file is 1-63 actually
#define MAX_COLOR_VALUE 64
static uint8_t * rgb_to_pal_table = NULL;
static int32_t next_free_sprite = 0;
static uint64_t frame_digest;
static int frame_check = -1;
enum SpriteTint { Tint_None, Tint_Silver, Tint_Night };
static unsigned char sprite_tint[KEEPERSPRITE_ADD_NUM];
const struct NightInk night_inks[NIGHT_COUNT] = {
    {89, 253, 16, 16, 24},
    {90, 2, 25, 25, 34},
    {91, 81, 36, 37, 48},
    {92, 82, 49, 50, 64},
    {93, 84, 64, 66, 81},
    {94, 86, 80, 84, 97},
    {95, 87, 102, 106, 121},
    {104, 83, 50, 38, 56},
    {105, 86, 68, 56, 86},
    {106, 88, 89, 78, 115},
    {107, 89, 112, 100, 142},
    {108, 91, 131, 121, 171},
    {109, 92, 158, 149, 197},
    {110, 94, 185, 179, 223},
    {111, 204, 212, 207, 245},
    {132, 96, 33, 19, 24},
    {133, 97, 48, 30, 34},
    {134, 98, 64, 39, 42},
    {135, 83, 76, 48, 50},
    {136, 85, 93, 57, 58},
    {137, 86, 109, 69, 69},
    {138, 87, 127, 81, 80},
    {139, 88, 146, 94, 89},
    {140, 89, 161, 108, 100},
    {141, 90, 184, 130, 120},
    {142, 217, 203, 154, 139},
    {143, 218, 227, 181, 164},
    {208, 90, 24, 103, 132},
    {209, 92, 48, 151, 175},
    {210, 94, 80, 197, 220},
    {211, 205, 132, 235, 249},
    {227, 31, 212, 250, 255},
    /* Abyss Wolf. Blood, eyes and the silver tips of the coat. */
    {160, 99, 99, 5, 14},
    {161, 101, 156, 7, 14},
    {162, 132, 210, 12, 18},
    {163, 133, 255, 24, 13},
    {164, 76, 255, 83, 42},
    {165, 88, 126, 132, 145},
    {166, 90, 153, 159, 172},
    {167, 92, 186, 193, 206},
};
const unsigned char sprite_silver_levels[SILVER_COUNT] = {
    59, 75, 94, 114, 130, 144, 154, 164, 173, 182, 191, 199
};

TbBool custom_sprite_uses_silver(int32_t sprite)
{
    if (sprite < KEEPERSPRITE_ADD_OFFSET || sprite >= KEEPERSPRITE_ADD_OFFSET + next_free_sprite)
        return false;
    return sprite_tint[sprite - KEEPERSPRITE_ADD_OFFSET] == Tint_Silver;
}

TbBool custom_sprite_uses_night(int32_t sprite)
{
    if (sprite < KEEPERSPRITE_ADD_OFFSET || sprite >= KEEPERSPRITE_ADD_OFFSET + next_free_sprite)
        return false;
    return sprite_tint[sprite - KEEPERSPRITE_ADD_OFFSET] == Tint_Night;
}
static short next_free_icon = 0;

struct TbSpriteSheet * gui_panel_sprites = NULL;
struct TbSpriteSheet * custom_sprites = NULL;

unsigned short td_to_fp_sprite_add[KEEPERSPRITE_ADD_NUM];
unsigned short fp_to_td_sprite_add[KEEPERSPRITE_ADD_NUM];

TbSpriteData keepersprite_add[KEEPERSPRITE_ADD_NUM] = {
        0
};

struct KeeperSprite creature_table_add[KEEPERSPRITE_ADD_NUM] = {
        {0}
};

struct SpriteContext
{
    struct TbHugeSprite sprite;

    unsigned long x, y;
    struct KeeperSprite *ksp_first;

    int32_t *id_ptr; // First person / Top down
    int32_t *id_sz_ptr; // First person / Top down

    int32_t td_id, td_sz;
    int32_t fp_id, fp_sz;

    TbBool rotatable;
};

static struct NamedCommand added_sprites[KEEPERSPRITE_ADD_NUM];
static struct NamedCommand added_icons[GUI_PANEL_SPRITES_NEW];
static unsigned char added_icon_frame_count[GUI_PANEL_SPRITES_NEW];
static int num_added_sprite = 0;
static int num_added_icons = 0;

#define MAX_CUSTOM_ENSIGNS 64

struct CustomEnsignData
{
    char *zip_path;
    char **files;
    int file_count;
    int sheet_index;
};

static struct NamedCommand added_ensigns[MAX_CUSTOM_ENSIGNS];
static struct CustomEnsignData custom_ensign_data[MAX_CUSTOM_ENSIGNS];
static int num_added_ensigns = 0;

#define MAX_LENS_OVERLAYS 64
static struct LensOverlayData added_lens_overlays[MAX_LENS_OVERLAYS];
static int num_added_lens_overlays = 0;

#define MAX_LENS_MISTS 64
static struct LensMistData added_lens_mists[MAX_LENS_MISTS];
static int num_added_lens_mists = 0;

unsigned char base_pal[PALETTE_SIZE];

TbBigChecksum required_sprite_zip_checksums[REQUIRED_SPRITE_ZIP_COUNT];

// Indicates what custom assets to load
enum CustomLoadFlags {
    /// @brief Custom sprites
    CLF_Sprites = 0x1,
    /// @brief Custom icons
    CLF_Icons = 0x2,
    /// @brief Lens overlays
    CLF_LensOverlays = 0x4,
    /// @brief Lens mists
    CLF_LensMists = 0x8,
    CLF_Ensigns = 0x10
};

static unsigned char big_scratch_data[1024*1024*16] = {0};
unsigned char *big_scratch = big_scratch_data;

static size_t compress_raw(struct TbHugeSprite *sprite, unsigned char *src_buf, int x, int y, int w, int h, const uint8_t *conversion_table);
static uint8_t *create_rgb_to_pal_table(const uint8_t *palette);
struct SheetLoadContext
{
    struct TbSpriteSheet *sheet;
    const uint8_t *conversion_table;
};
static TbBool add_custom_sprite(const char *path);

static TbBool add_custom_json(const char *path, const char *name, TbBool (*process)(const char *path, unzFile zip, VALUE *root));
static TbBool add_custom_json_with_data(const char *path, const char *name, TbBool (*process)(const char *path, unzFile zip, VALUE *root, void *data), void *data);
static size_t decode_png_to_sprite(unzFile zip, const char *path, const char *subpath, struct TbHugeSprite *sprite, const uint8_t *conversion_table);
static TbBool process_sheet(const char *path, unzFile zip, VALUE *root, void *data);
static TbBool process_lens_overlay(const char *path, unzFile zip, VALUE *root);
static TbBool process_lens_mist(const char *path, unzFile zip, VALUE *root);
static TbBool process_ensign(const char *path, unzFile zip, VALUE *root);

static TbBool process_icon(const char *path, unzFile zip, VALUE *root);

static int cmp_named_command(const void *a, const void *b);

static void clear_lens_assets(void)
{
    for (int i = 0; i < num_added_lens_overlays; i++) {
        free(added_lens_overlays[i].name);
        free(added_lens_overlays[i].data);
    }
    for (int i = 0; i < num_added_lens_mists; i++) {
        free(added_lens_mists[i].name);
        free(added_lens_mists[i].data);
    }
    num_added_lens_overlays = 0;
    num_added_lens_mists = 0;
    memset(added_lens_overlays, 0, sizeof(added_lens_overlays));
    memset(added_lens_mists, 0, sizeof(added_lens_mists));
}

static unsigned char bad_icon_data[] = // 16x16
        {
                16, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 0,
                16, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 0,
                16, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 0,
                16, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 0,
                16, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 0,
                16, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 0,
                16, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 0,
                16, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 0,
                16, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 0,
                16, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 0,
                16, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 0,
                16, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 0,
                16, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 0,
                16, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 0,
                16, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 0,
                16, 17, 17, 17, 17, 255, 255, 255, 255, 17, 17, 17, 17, 255, 255, 255, 255, 0,
        };

const struct TbSprite bad_icon = { bad_icon_data, 16, 16 };
short bad_icon_id = INT16_MAX;

const unsigned int normal_load_flags = CLF_Sprites | CLF_Icons | CLF_LensOverlays | CLF_LensMists;
const unsigned int campaign_load_flags = CLF_Ensigns;

static int cmp_named_command(const void *a, const void *b)
{

    const struct NamedCommand *val_a = a;
    const struct NamedCommand *val_b = b;
    return strcasecmp(val_a->name, val_b->name);
}

/* Later definitions override earlier ones, including within the same ZIP.
 * Keep the name index sorted at each insertion. Pixel IDs stay in load order. */
static struct NamedCommand *sprite_name_slot(struct NamedCommand *table, int *count, int capacity, const char *name)
{
    if (!name || !*name) return NULL;
    int lo = 0, hi = *count;
    while (lo < hi)
    {
        const int mid = lo + (hi - lo) / 2;
        const int order = strcasecmp(name, table[mid].name);
        if (!order) return &table[mid];
        if (order < 0) hi = mid;
        else lo = mid + 1;
    }
    if (*count >= capacity) return NULL;
    char *copy = strdup(name);
    if (!copy) return NULL;
    if (lo < *count)
        memmove(&table[lo + 1], &table[lo], (size_t)(*count - lo) * sizeof(*table));
    table[lo].name = copy;
    table[lo].num = *count;
    ++*count;
    return &table[lo];
}

struct TbSpriteSheet *load_custom_sheet_from_zip(const char *path, const unsigned char *palette) {
    if (path == NULL || path[0] == '\0' || palette == NULL) return NULL;
    struct TbSpriteSheet *sheet = create_spritesheet();

    if (sheet == NULL)
        return NULL;
    const uint8_t *conversion_table = create_rgb_to_pal_table(palette);
        if (conversion_table == NULL)
        {
            free_spritesheet(&sheet);
            return NULL;
        }

    struct SheetLoadContext context = {
        .sheet = sheet,
        .conversion_table = conversion_table,
        };

    if (!add_custom_json_with_data(path, "ensigns.json", process_sheet, &context))
    {
        ERRORLOG("add_custom_json_with_data failed");
        free((void *)conversion_table);
        free_spritesheet(&sheet);
        return NULL;
    }
    free((void *)conversion_table);
    return sheet;
}


static int load_file_sprites(const char *path, const char *file_desc, unsigned int load_flags)
{
    SYNCDBG(8, "Starting");
    int add_flag = 0;
    fastUnzHoldCache(path); /* Endless Keeper: the zip's list of files is made once for all its passes below */
    if (load_flags & CLF_Sprites && add_custom_sprite(path))
    {
        add_flag |= CLF_Sprites;
    }
    if (load_flags & CLF_Icons && add_custom_json(path, "icons.json", &process_icon))
    {
        add_flag |= CLF_Icons;
    }

    if (load_flags & CLF_Ensigns && add_custom_json(path, "ensigns.json", &process_ensign))
    {
        add_flag |= CLF_Ensigns;
    }

    if (load_flags & CLF_LensOverlays && add_custom_json(path, "lenses.json", &process_lens_overlay))
    {
        add_flag |= CLF_LensOverlays;
    }

    if (load_flags & CLF_LensMists && add_custom_json(path, "mists.json", &process_lens_mist))
    {
        add_flag |= CLF_LensMists;
    }
    fastUnzReleaseCache();

    if (file_desc != NULL)
    {
        if (add_flag & CLF_Sprites)
        {
            JUSTLOG("Loaded per-map sprites from %s", file_desc);
        }
        else
        {
            SYNCDBG(0, "Unable to load per-map sprites from %s", file_desc);
        }

        if (add_flag & CLF_Icons)
        {
            JUSTLOG("Loaded per-map icons from %s", file_desc);
        }
        else
        {
            SYNCDBG(0, "Unable to load per-map icons from %s", file_desc);
        }
        if (add_flag & CLF_Ensigns)
        {
            SYNCDBG(8,"Loaded custom ensign definitions from %s", file_desc);
        }
        else
        {
            SYNCDBG(0, "Unable to load custom ensign definitions from %s", file_desc);
        }

        if (add_flag & CLF_LensOverlays)
        {
            JUSTLOG("Loaded lens overlays from %s", file_desc);
        }
        else
        {
            SYNCDBG(0, "Unable to load lens overlays from %s", file_desc);
        }
        if (add_flag & CLF_LensMists)
        {
            JUSTLOG("Loaded lens mists from %s", file_desc);
        }
        else
        {
            SYNCDBG(0, "Unable to load lens mists from %s", file_desc);
        }
    }

    return add_flag;
}

static void load_dir_sprites(const char *dir_path, const char *dir_desc, unsigned int load_flags)
{
    SYNCDBG(8, "Starting");
    if (dir_path == NULL || dir_path[0] == 0) {
        return;
    }
    char full_path[1024] = {0};
    sprintf(full_path, "%s/%s", dir_path, "*.zip");
    struct TbFileEntry fe;
    struct TbFileFind *ff = LbFileFindFirst(full_path, &fe);
    int cnt_zip = 0, cnt_sprite = 0, cnt_icon = 0, cnt_ensign = 0;
    if (ff) {
        do {
            sprintf(full_path, "%s/%s", dir_path, fe.Filename);
            int add_flag = load_file_sprites(full_path, NULL, load_flags);
            if (add_flag & CLF_Sprites) {
                cnt_sprite++;
            }
            if (add_flag & CLF_Icons) {
                cnt_icon++;
            }
            if (add_flag & CLF_Ensigns) {
                cnt_ensign++;
            }
            cnt_zip++;
        } while (LbFileFindNext(ff, &fe) >= 0);
        LbFileFindEnd(ff);

        if (dir_desc != NULL) {
            LbJustLog("Found %d sprite zip file(s) from %s, loaded %d with animations, %d with icons and %d with ensigns. Used %d/%d sprite slots.\n", cnt_zip, dir_desc, cnt_sprite, cnt_icon, cnt_ensign, next_free_sprite, KEEPERSPRITE_ADD_NUM);
        }
    }
}

void show_ignored_fxdata_zip_messages(void)
{
    char *dname = prepare_file_path(FGrp_FxData, NULL);
    if (dname == NULL || dname[0] == 0) {
        return;
    }
    char full_path[1024] = {0};
    sprintf(full_path, "%s/%s", dname, "*.zip");
    struct TbFileEntry fe;
    struct TbFileFind *ff = LbFileFindFirst(full_path, &fe);
    if (ff == NULL) {
        return;
    }
    do {
        int zip_is_required = 0;
        for (int i = 0; i < REQUIRED_SPRITE_ZIP_COUNT; i++) {
            if (strcasecmp(fe.Filename, required_sprite_zips[i]) == 0) {
                zip_is_required = 1;
                break;
            }
        }
        if (zip_is_required != 0) {
            continue;
        }
        WARNLOG("/fxdata/%s was not loaded. Please install it as a mod inside the /mods/ folder.", fe.Filename);
        message_add(MsgType_Blank, 0, get_string(GUIStr_FxdataZipInstallAsMod));
        message_add_fmt(MsgType_Blank, 0, get_string(GUIStr_FxdataZipNotLoaded), fe.Filename);
    } while (LbFileFindNext(ff, &fe) >= 0);
    LbFileFindEnd(ff);
}

void load_sprites_for_multi_front(LevelNumber lvnum)
{
    char *fname = prepare_file_fmtpath(get_level_fgroup(lvnum), "map%05lu.zip", lvnum);
    if (LbFileExists(fname))
        load_file_sprites(fname, "lof map file", campaign_load_flags);
}

/* @comment
 *     The loading items of init_custom_sprites and load_sprites_for_mod need to be consistent.
 */
static void load_sprites_for_mod(LevelNumber lvnum, const struct ModConfigItem *mod_item, unsigned int load_flags)
{

    const struct ModExistState *mod_state = &mod_item->state;
    char* fname = NULL, *dname = NULL;
    char mod_dir[256] = {0}, desc[256] = {0};;
    sprintf(mod_dir, "%s/%s", MODS_DIR_NAME, mod_item->name);

    if (mod_state->fx_data)
    {
        dname = prepare_file_path_mod(mod_dir, FGrp_FxData, NULL);
        if (strlen(dname) > 0)
        {
            sprintf(desc, "Mod[%s] FxData dir", mod_item->name);
            load_dir_sprites(dname, desc, load_flags);
        }
    }

    if (mod_state->cmpg_config)
    {
        dname = prepare_file_path_mod(mod_dir, FGrp_CmpgConfig, NULL);
        if (strlen(dname) > 0)
        {
            sprintf(desc, "Mod[%s] CmpgConfig dir", mod_item->name);
            load_dir_sprites(dname, desc, load_flags);
        }
    }

    if (mod_state->cmpg_lvls)
    {
        fname = get_mod_file_path_fmt(mod_dir, FGrp_CmpgLvls, "map%05lu.zip", lvnum);
        if (fname && *fname && LbFileExists(fname))
        {
            sprintf(desc, "Mod[%s] CmpgLvls file", mod_item->name);
            load_file_sprites(fname, desc, load_flags);
        }
    }
}

static void load_sprites_for_mod_list(LevelNumber lvnum, const struct ModConfigItem *mod_items, long mod_cnt, unsigned int load_flags)
{
    for (long i=0; i<mod_cnt; i++)
    {
        const struct ModConfigItem *mod_item = mod_items + i;
        if (mod_item->state.mod_dir == 0)
            continue;

        load_sprites_for_mod(lvnum, mod_item, load_flags);
    }
}

/* @comment
 *     The loading items of init_custom_sprites and load_sprites_for_mod need to be consistent.
 */
static void clear_custom_ensigns(void)
{
    for (int i = 0; i < num_added_ensigns; i++)
    {
        if (added_ensigns[i].name != NULL)
        {
            free((char *) added_ensigns[i].name);
            added_ensigns[i].name = NULL;
        }
        free(custom_ensign_data[i].zip_path);
        for (int j = 0; j < custom_ensign_data[i].file_count; j++)
            free(custom_ensign_data[i].files[j]);
        free(custom_ensign_data[i].files);
    }
    num_added_ensigns = 0;
    memset(added_ensigns, 0, sizeof(added_ensigns));
    memset(custom_ensign_data, 0, sizeof(custom_ensign_data));
}

void init_custom_campaign_sprites(const char *dir_path, const char *dir_desc)
{    
    clear_custom_ensigns();
    load_dir_sprites(dir_path, dir_desc, campaign_load_flags);
    if (mods_conf.after_campaign_cnt > 0)
    {
        load_sprites_for_mod_list(-1, mods_conf.after_campaign_item, mods_conf.after_campaign_cnt, campaign_load_flags);
    }
}

/* Keep whole tables only for the same ordered files, including their contents.
 * Network checksums retain their original format. Never publish a partial key. */
static TbBool sc_valid;
static uint64_t sc_archive_digest(const char *path)
{
    size_t size;
    const unsigned char *held = fastUnzHeldBytes(path, &size);
    if (held) return XXH64(held, size, 0);
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    XXH64_state_t state;
    XXH64_reset(&state, 0);
    unsigned char buf[32768];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) != 0)
        XXH64_update(&state, buf, n);
    uint64_t key = ferror(fp) ? 0 : XXH64_digest(&state);
    fclose(fp);
    return key;
}

static uint64_t sc_fnv(uint64_t h, const void *p, size_t n)
{
    const unsigned char *b = (const unsigned char *)p;
    for (size_t i = 0; i < n; i++)
        h = (h ^ b[i]) * 1099511628211ull;
    return h;
}
static uint64_t sc_str(uint64_t h, const char *t)
{
    return sc_fnv(h, (t != NULL) ? t : "", (t != NULL) ? strlen(t) + 1 : 1);
}
static uint64_t sc_archive(uint64_t h, const char *path)
{
    const uint64_t digest = sc_archive_digest(path);
    if (!digest) sc_valid = false;
    return sc_fnv(sc_str(h, path), &digest, sizeof(digest));
}

/** The zips a folder holds, in the order load_dir_sprites would read them. */
static uint64_t sc_dir(uint64_t h, const char *dname)
{
    if ((dname == NULL) || (dname[0] == 0))
        return h; /* (no folder reads as a folder with no zips) */
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dname, "*.zip");
    struct TbFileEntry fe;
    struct TbFileFind *ff = LbFileFindFirst(path, &fe);
    if (ff)
    {
        do {
            char zp[1024];
            snprintf(zp, sizeof(zp), "%s/%s", dname, fe.Filename);
            h = sc_archive(h, zp);
        } while (LbFileFindNext(ff, &fe) >= 0);
        LbFileFindEnd(ff);
    }
    return h;
}
/** What load_sprites_for_mod_list would read for these mods (their folders' zips, their level zip). */
static uint64_t sc_mods(uint64_t h, const struct ModConfigItem *items, long cnt, LevelNumber lvnum)
{
    h = sc_fnv(h, &cnt, sizeof(cnt));
    for (long i = 0; i < cnt; i++)
    {
        const struct ModExistState *st = &items[i].state;
        if (st->mod_dir == 0)
            continue;
        char mod_dir[256];
        snprintf(mod_dir, sizeof(mod_dir), "%s/%s", MODS_DIR_NAME, items[i].name);
        h = sc_str(h, items[i].name);
        if (st->fx_data)
            h = sc_dir(h, prepare_file_path_mod(mod_dir, FGrp_FxData, NULL));
        if (st->cmpg_config)
            h = sc_dir(h, prepare_file_path_mod(mod_dir, FGrp_CmpgConfig, NULL));
        if (st->cmpg_lvls)
        {
            const char *f = prepare_file_fmtpath_mod(mod_dir, FGrp_CmpgLvls, "map%05lu.zip", lvnum);
            if (f && *f && LbFileExists(f))
                h = sc_archive(h, f);
        }
    }
    return h;
}
static uint64_t sprites_input_key(LevelNumber lvnum, TbBigChecksum *zip_sums)
{
    sc_valid = true;
    uint64_t h = 1469598103934665603ull;
    char path[1024];
    const char *dname = prepare_file_path(FGrp_FxData, NULL);
    for (int i = 0; i < REQUIRED_SPRITE_ZIP_COUNT; i++)
    {
        snprintf(path, sizeof(path), "%s/%s", (dname != NULL) ? dname : "", required_sprite_zips[i]);
        zip_sums[i] = LbFileExists(path) ? calculate_file_checksum(path) : 0;
        h = sc_fnv(h, &zip_sums[i], sizeof(zip_sums[i]));
        h = sc_archive(h, path);
    }
    const char *cdir = prepare_file_path(FGrp_CmpgConfig, NULL);
    h = sc_dir(h, cdir);
    /* prepare_file_fmtpath shares a static buffer with the mod lookups below. */
    const char *mzip = get_game_file_path_fmt(get_level_fgroup(lvnum), "map%05lu.zip", lvnum);
    const TbBool have_map = mzip && *mzip && LbFileExists(mzip);
    if (have_map)
        h = sc_archive(h, mzip);
    h = sc_mods(h, mods_conf.after_base_item, mods_conf.after_base_cnt, lvnum);
    h = sc_mods(h, mods_conf.after_campaign_item, mods_conf.after_campaign_cnt, lvnum);
    h = sc_mods(h, mods_conf.after_map_item, mods_conf.after_map_cnt, lvnum);
    if (getenv("KFX_SPRITE_TIMING") != NULL) {
        const long mzlen = have_map ? LbFileLengthRnc(mzip) : -1;
        JUSTLOG("Sprite key: campaign dir %s, level zip %s (%ld), mods %ld/%ld/%ld, key %016llx", cdir ? cdir : "-", mzip ? mzip : "-", mzlen, (long)mods_conf.after_base_cnt, (long)mods_conf.after_campaign_cnt, (long)mods_conf.after_map_cnt, (unsigned long long)h);
    }
    return h;
}
static uint64_t sprites_tables_digest(void)
{
    uint64_t h = 1469598103934665603ull;
    h = sc_fnv(h, &next_free_sprite, sizeof(next_free_sprite));
    h = sc_fnv(h, &num_added_sprite, sizeof(num_added_sprite));
    h = sc_fnv(h, &num_added_icons, sizeof(num_added_icons));
    h = sc_fnv(h, creature_table_add, sizeof(creature_table_add));
    h = sc_fnv(h, td_to_fp_sprite_add, sizeof(td_to_fp_sprite_add));
    h = sc_fnv(h, fp_to_td_sprite_add, sizeof(fp_to_td_sprite_add));
    for (int i = 0; i < num_added_sprite; i++)
    {
        h = sc_str(h, added_sprites[i].name);
        h = sc_fnv(h, &added_sprites[i].num, sizeof(added_sprites[i].num));
    }
    for (int i = 0; i < num_added_icons; i++)
    {
        h = sc_str(h, added_icons[i].name);
        h = sc_fnv(h, &added_icons[i].num, sizeof(added_icons[i].num));
    }
    return h;
}
static uint64_t sc_last_key;
static int sc_last_sprites = -1, sc_last_added = -1, sc_last_icons = -1;

static void frames_retire(void);
static void frames_release_retired(void);
static TbBool sc_deferred;

TbBool custom_sprites_deferred(void)
{
    return sc_deferred;
}

static void init_custom_sprites_load(LevelNumber lvnum, const TbBigChecksum *sums);
void init_custom_sprites(LevelNumber lvnum)
{
    static int cache = -1;
    if (cache < 0)
    {
        const char *v = getenv("KFX_SPRITE_CACHE");
        cache = ((v == NULL) || (strcmp(v, "0") != 0)) ? 1 : 0;
    }
    const TbBool timing = (getenv("KFX_SPRITE_TIMING") != NULL);
    LevelNumber eff = (lvnum == SPRITE_LAST_LEVEL) ? game.last_level : lvnum;
    TbBigChecksum sums[REQUIRED_SPRITE_ZIP_COUNT];
    sc_deferred = (world_attract_active() || builtin_server_child()) && eff <= 0 && !is_campaign_loaded();
    /* Backgrounds load a single level. They still compute each required ZIP
       checksum below, but never need the whole-table reload key. */
    const TbBool scan = (cache || timing) && !sc_deferred && !world_attract_active();
    const uint64_t key = scan ? sprites_input_key(eff, sums) : 0;
    if (cache && scan && sc_valid && (key == sc_last_key) && (sc_last_sprites == next_free_sprite) &&
        (sc_last_added == num_added_sprite) && (sc_last_icons == num_added_icons))
    {
        if ((lvnum != SPRITE_LAST_LEVEL) && (lvnum > 0))
            game.last_level = lvnum;
        JUSTLOG("Custom sprites: the same files as loaded: kept (tables %016llx)", (unsigned long long)sprites_tables_digest());
        return;
    }
    frames_retire();
    init_custom_sprites_load(lvnum, scan ? sums : NULL);
    frames_release_retired();
    sc_last_key = key;
    sc_last_sprites = scan && sc_valid ? next_free_sprite : -1;
    sc_last_added = num_added_sprite;
    sc_last_icons = num_added_icons;
    if (timing || cache)
        JUSTLOG("Custom sprites: loaded (tables %016llx)", (unsigned long long)sprites_tables_digest());
}

static void init_custom_sprites_load(LevelNumber lvnum, const TbBigChecksum *sums)
{
    SYNCDBG(8, "Starting");
    free_spritesheet(&custom_sprites);
    custom_sprites = create_spritesheet();
    memset(required_sprite_zip_checksums, 0, sizeof(required_sprite_zip_checksums));
    // This is a workaround because get_selected_level_number is zeroed on res change
    if (lvnum == SPRITE_LAST_LEVEL)
    {
        lvnum = game.last_level;
    }
    else if (lvnum > 0)
    {
        game.last_level = lvnum;
    }
    else
    {
        ERRORLOG("Invalid level number %d for loading custom sprites", lvnum);
    }
    // Clear sprite data
    for (int i = 0; i < KEEPERSPRITE_ADD_NUM; i++)
    {
        if (keepersprite_add[i] != NULL)
        {
            free(keepersprite_add[i]);
            keepersprite_add[i] = NULL;
        }
    }
    // Clear added sprites
    for (int i = 0; i < num_added_sprite; i++)
    {
        if (added_sprites[i].name != NULL)
        {
            free((char *) added_sprites[i].name);
        }
    }
    num_added_sprite = 0;
    memset(added_sprites, 0, sizeof(added_sprites));

    // Clear added icons
    for (int i = 0; i < num_added_icons; i++)
    {
        if (added_icons[i].name != NULL)
        {
            free((char *) added_icons[i].name);
            added_icons[i].name = NULL;
        }
    }
    num_added_icons = 0;
    memset(added_icons, 0, sizeof(added_icons));
    next_free_icon = 0;

    clear_lens_assets();

    // Clear creature table (there sprites live)
    memset(creature_table_add, 0, sizeof(creature_table_add));
    memset(td_to_fp_sprite_add, 0, sizeof(td_to_fp_sprite_add));
    memset(fp_to_td_sprite_add, 0, sizeof(fp_to_td_sprite_add));
    next_free_sprite = 0;
    memset(sprite_tint, 0, sizeof(sprite_tint));

    if (sc_deferred)
    {
        /* Neither hidden process has a menu. Load the campaign's complete tables once
           the world is known. The client and server still build the same ordered IDs. */
        SYNCLOG("Custom sprites: deferred until the level in a hidden process");
        return;
    }

    char *dname = prepare_file_path(FGrp_FxData, NULL);
    if (dname == NULL || dname[0] == 0) {
        ERRORLOG("Required Main FxData dir is missing");
    } else {
        char full_path[1024] = {0};
        char loaded_zip_names[1024] = {0};
        int loaded_zip_names_len = 0;
        const char *loaded_zip_name_sep = "";
        int cnt_sprite = 0, cnt_icon = 0;
        for (int i = 0; i < REQUIRED_SPRITE_ZIP_COUNT; i++) {
            sprintf(full_path, "%s/%s", dname, required_sprite_zips[i]);
            if (!LbFileExists(full_path)) {
                ERRORLOG("Required /fxdata/%s is missing", required_sprite_zips[i]);
                continue;
            }
            /* test switch KFX_SPRITE_TIMING (streaming study, 2026-11-28): what each zip's checksum and load cost */
            const int64_t st0 = (getenv("KFX_SPRITE_TIMING") != NULL) ? get_time_tick_ns() : 0;
            required_sprite_zip_checksums[i] = sums ? sums[i] : calculate_file_checksum(full_path);
            const int64_t st1 = (st0 != 0) ? get_time_tick_ns() : 0;
            int add_flag = load_file_sprites(full_path, NULL, normal_load_flags);
            if (st0 != 0)
                JUSTLOG("Sprite timing: %s: checksum %.1f ms, load %.1f ms", required_sprite_zips[i],
                    (double)(st1 - st0) / 1e6, (double)(get_time_tick_ns() - st1) / 1e6);
            if (add_flag & CLF_Sprites) {
                cnt_sprite++;
            }
            if (add_flag & CLF_Icons) {
                cnt_icon++;
            }
            if (loaded_zip_names_len < (int)sizeof(loaded_zip_names)) {
                loaded_zip_names_len += snprintf(&loaded_zip_names[loaded_zip_names_len], sizeof(loaded_zip_names) - loaded_zip_names_len, "%s%s", loaded_zip_name_sep, required_sprite_zips[i]);
            }
            loaded_zip_name_sep = ", ";
        }
        LbJustLog("Loaded /fxdata/ sprite zips: %s, sprite slots: %d/%d, animations: %d, icons: %d.\n", loaded_zip_names, next_free_sprite, KEEPERSPRITE_ADD_NUM, cnt_sprite, cnt_icon);
    }
    world_fill_register_icons(); /* endless worlds: the Fill room's icons (built into the program) */
    world_expedition_register_icons(); /* and the Expedition spell's */
    world_reaper_register_icons(); /* and the Reaper's pointer */
    world_progress_register_icons(); /* and the level-up lore book's map icon */
    world_social_register_icons(); /* and the Friend Request notice's */
    world_trade_register_icons(); /* and the Trade invite handshake notice's */

    if (mods_conf.after_base_cnt > 0)
    {
        load_sprites_for_mod_list(lvnum, mods_conf.after_base_item, mods_conf.after_base_cnt, normal_load_flags);
    }

    dname = prepare_file_path(FGrp_CmpgConfig, NULL);
    const int64_t sd0 = (getenv("KFX_SPRITE_TIMING") != NULL) ? get_time_tick_ns() : 0;
    load_dir_sprites(dname, "Main CmpgConfig dir", normal_load_flags);
    if (sd0 != 0)
        JUSTLOG("Sprite timing: campaign config dir %.1f ms", (double)(get_time_tick_ns() - sd0) / 1e6);

    if (mods_conf.after_campaign_cnt > 0)
    {
        load_sprites_for_mod_list(lvnum, mods_conf.after_campaign_item, mods_conf.after_campaign_cnt, normal_load_flags);
    }

    char *fname = get_game_file_path_fmt(get_level_fgroup(lvnum), "map%05lu.zip", lvnum);
    if (fname && LbFileExists(fname))
        load_file_sprites(fname, "Main CmpgLvls file", normal_load_flags);

    if (mods_conf.after_map_cnt > 0)
    {
        load_sprites_for_mod_list(lvnum, mods_conf.after_map_item, mods_conf.after_map_cnt, normal_load_flags);
    }

}

/**
 * Read from current file in zip archive (it should be opened already)
 * @param ctx
 * @param user
 * @param dst_src
 * @param length
 * @return
 */
static int zip_read_fn(spng_ctx *ctx, void *user, void *dst_src, size_t length)
{
    unzFile zip = user;

    return unzReadCurrentFile(zip, dst_src, length) != length;
}

/* Endless worlds: PNG icons built into the program (the Fill room's, world_fill.c) are read from memory */
static const unsigned char *mem_png_at = NULL;
static size_t mem_png_left = 0;

static int mem_read_fn(spng_ctx *ctx, void *user, void *dst_src, size_t length)
{
    if ((mem_png_at == NULL) || (length > mem_png_left))
        return SPNG_IO_EOF;
    memcpy(dst_src, mem_png_at, length);
    mem_png_at += length;
    mem_png_left -= length;
    return 0;
}

/**
 * Convert camera name (i.e. fprr) to camera #
 * @param camera_name
 * @return index of camera direction
 */
static int dir_from_camera_name(const char *camera_name)
{
    if (!camera_name || !camera_name[0] || !camera_name[1])
        return -1;
    if (camera_name[2] == 0)
        return 0;
    if (0 == strcasecmp(camera_name + 2, "rff"))
        return 0;
    if (0 == strcasecmp(camera_name + 2, "rf"))
        return 1;
    if (0 == strcasecmp(camera_name + 2, "r"))
        return 2;
    if (0 == strcasecmp(camera_name + 2, "br"))
        return 3;
    if (0 == strcasecmp(camera_name + 2, "b"))
        return 4;
    return -1;
}

/* A Blender export may contain several scenes and the ZIP order is arbitrary.
 * Collect the named fields first. A repeated field cannot supply a missing one. */
static int store_png_frame(const char *path, struct SpriteContext *context, const char *blender_filename,
                           const char *subpath, VALUE *node, const struct spng_text *text, uint32_t count)
{
    const char *scene = NULL, *camera = NULL, *frame = NULL;
    for (uint32_t i = 0; i < count; ++i)
    {
        if (strcmp(text[i].keyword, "Scene") == 0)
            scene = text[i].text;
        else if (strcmp(text[i].keyword, "Camera") == 0)
            camera = text[i].text;
        else if (strcmp(text[i].keyword, "Frame") == 0)
            frame = text[i].text;
    }
    if (!scene || strcmp(scene, blender_filename) || !camera || !frame)
        return 0;

    char *end;
    const long frame_no = strtol(frame, &end, 10);
    /* Blender numbers start at one. KeeperSprite.FramesCount is a byte. */
    if (end == frame || frame_no < 1 || frame_no > UINT8_MAX)
    {
        WARNLOG("Invalid Frame metadata at %s/%s", path, subpath);
        return 1;
    }
    const int lr_dir = dir_from_camera_name(camera);
    if (lr_dir < 0)
    {
        WARNLOG("Unknown frame: %s/%s dir:%s ", path, subpath, camera);
        return 1;
    }
    /* Even the second camera needs the five-direction array, including when
       it appears before the front view. Honour explicit rotation settings. */
    if (!context->rotatable && lr_dir > 0)
    {
        VALUE *rotated = value_dict_get_or_add(node, "rotatable");
        if (!rotated) return 1;
        switch (value_type(rotated))
        {
            case VALUE_NULL:
                if (value_init_bool(rotated, true)) return 1;
                break;
            case VALUE_BOOL:
                if (value_bool(rotated)) break;
                WARNLOG("Too many frames and Rotated is false");
                return 1;
            case VALUE_INT32:
            case VALUE_UINT32:
            case VALUE_INT64:
            case VALUE_UINT64:
            case VALUE_FLOAT:
            case VALUE_DOUBLE:
                if (value_int32(rotated)) break;
                WARNLOG("Too many frames and Rotated is false");
                return 1;
            default:
                WARNLOG("'rotatable' has unexpected value");
                return 1;
        }
        context->rotatable = true;
    }
    const TbBool is_fp = (strncasecmp(camera, "fp", 2) == 0);
    VALUE *view = value_dict_get_or_add(node, is_fp ? "fp" : "td");
    if (!view || (value_type(view) == VALUE_NULL && value_init_array(view)) || value_type(view) != VALUE_ARRAY)
        return 1;
    while (value_array_size(view) < (context->rotatable ? 5 : 1))
    {
        VALUE *direction = value_array_append(view);
        if (!direction || value_init_array(direction)) return 1;
    }

    VALUE *arr = value_array_get(view, lr_dir);
    if (!arr || value_type(arr) != VALUE_ARRAY) return 1;
    while (value_array_size(arr) < (size_t)frame_no)
        if (!value_array_append(arr)) return 1;
    VALUE *row = value_array_get(arr, frame_no - 1);
    if (!row || (value_type(row) == VALUE_NULL && value_init_dict(row)) || value_type(row) != VALUE_DICT)
    {
        ERRORLOG("Invalid frame record");
        return 1;
    }
    VALUE *dst = value_dict_get_or_add(row, "file");
    if (!dst) return 1;
    if (value_type(dst) != VALUE_NULL)
    {
        WARNLOG("Overriding frame %s/%s", path, subpath);
        value_fini(dst);
    }
    return value_init_string(dst, subpath) != 0;
}

static int read_png_info(unzFile zip, const char *path, struct SpriteContext *context, const char *blender_filename,
                         const char *subpath, VALUE *node)
{
    spng_ctx *ctx = spng_ctx_new(0);
    if (!ctx) return 1;
    const size_t limit = 2 * 1024 * 1024;
    spng_set_crc_action(ctx, SPNG_CRC_USE, SPNG_CRC_USE);
    spng_set_chunk_limits(ctx, limit, limit);
    struct spng_ihdr ihdr;
    struct spng_text *text = NULL;
    uint32_t count = 0;
    size_t out_size;
    int result = 1;
    if (spng_set_png_stream(ctx, zip_read_fn, (void *)zip) || spng_get_ihdr(ctx, &ihdr) ||
        ihdr.bit_depth != 8 || spng_decoded_image_size(ctx, SPNG_FMT_RGBA8, &out_size) || out_size > limit)
    {
        ERRORLOG("Unable to read sprite header for %s/%s", path, subpath);
        goto done;
    }
    int err = spng_get_text(ctx, NULL, &count);
    if (err == SPNG_ECHUNKAVAIL || (!err && !count))
    {
        result = 0; /* An unrelated image without Blender metadata. */
        goto done;
    }
    if (err) goto done;
    text = calloc(count, sizeof(*text));
    if (text && !spng_get_text(ctx, text, &count))
        result = store_png_frame(path, context, blender_filename, subpath, node, text, count);
done:
    free(text);
    spng_ctx_free(ctx);
    return result;
}

static size_t decode_png_to_sprite(unzFile zip, const char *path, const char *subpath, struct TbHugeSprite *sprite, const uint8_t *conversion_table)
{
    size_t out_size;

    if (sprite == NULL)
        return 0;

    memset(sprite, 0, sizeof(*sprite));

    spng_ctx *ctx = spng_ctx_new(0);
    if (ctx == NULL)
    {
        ERRORLOG("Unable to create PNG context for %s/%s", path, subpath);
        return 0;
    }

    spng_set_crc_action(ctx, SPNG_CRC_USE, SPNG_CRC_USE);

    size_t limit = 1024 * 1024 * 2;
    spng_set_chunk_limits(ctx, limit, limit);

    if (zip != NULL)
        spng_set_png_stream(ctx, zip_read_fn, (void *)zip);
    else
        spng_set_png_stream(ctx, mem_read_fn, NULL); /* an icon built into the program (custom_sprites_add_builtin_icon) */

    struct spng_ihdr ihdr;

    int r = spng_get_ihdr(ctx, &ihdr);
    if (r)
    {
        ERRORLOG("spng_get_ihdr() error for %s/%s: %s",
                 path, subpath, spng_strerror(r));
        spng_ctx_free(ctx);
        return 0;
    }

    if (ihdr.bit_depth != 8)
    {
        ERRORLOG("Wrong spec: %s/%s should be 8bit truecolor or indexed .png",
                 path, subpath);
        spng_ctx_free(ctx);
        return 0;
    }

    sprite->SWidth = ihdr.width;
    sprite->SHeight = ihdr.height;

    if (sprite->SWidth >= 255 || sprite->SHeight >= 255)
    {
        ERRORLOG("Sprites more than 255x255 are not supported: %s/%s",
                 path, subpath);
        spng_ctx_free(ctx);
        return 0;
    }

    int fmt = SPNG_FMT_RGBA8;

    r = spng_decoded_image_size(ctx, fmt, &out_size);
    if (r)
    {
        ERRORLOG("Unable to determine decoded size for %s/%s: %s",
                 path, subpath, spng_strerror(r));
        spng_ctx_free(ctx);
        return 0;
    }

    if (out_size > limit)
    {
        ERRORLOG("Decoded PNG is too large: %s/%s",
                 path, subpath);
        spng_ctx_free(ctx);
        return 0;
    }

    unsigned char *dst_buf = big_scratch;

    r = spng_decode_image(ctx, dst_buf, out_size, fmt, SPNG_DECODE_TRNS);
    if (r)
    {
        ERRORLOG("Unable to decode %s/%s: %s",
                 path, subpath, spng_strerror(r));
        spng_ctx_free(ctx);
        return 0;
    }

    // Alternating coverage can need a command per pixel plus a row end.
    const size_t capacity = (2 * sprite->SWidth + 1) * sprite->SHeight;

    sprite->Data = malloc(capacity);
    if (sprite->Data == NULL)
    {
        ERRORLOG("Unable to allocate sprite data for %s/%s",
                 path, subpath);
        spng_ctx_free(ctx);
        return 0;
    }

    const size_t sz = compress_raw(sprite, dst_buf, 0, 0, sprite->SWidth, sprite->SHeight, conversion_table);
    spng_ctx_free(ctx);
    if (!sz)
    {
        free(sprite->Data);
        sprite->Data = NULL;
    }
    return sz;
}

static int read_png_to_sheet(unzFile zip, const char *path, const char *subpath, struct TbSpriteSheet *sheet, const uint8_t *conversion_table)
{
    struct TbHugeSprite sprite = {0};
    size_t sz = decode_png_to_sprite(zip, path, subpath, &sprite, conversion_table);
    
    if (sz == 0)
        return 0;

    if (!add_sprite(sheet, sprite.SWidth, sprite.SHeight, sz, sprite.Data))
    {
        free(sprite.Data);
        return 0;
    }

    free(sprite.Data);

    return 1;
}

#pragma clang diagnostic push
#pragma ide diagnostic ignored "bugprone-branch-clone"
static void load_rgb_to_pal_table(void);
static const uint8_t *night_conversion(void);
static const uint8_t *silver_conversion(void);
#include "sprite_frames.inc"

/* Preserve specific RGB levels for the marked sprite only. Keep the standard RGB lookup
 * for every other colour, including the robe, the skin and any composite props. */
static const uint8_t *night_conversion(void)
{
    static uint8_t table[MAX_COLOR_VALUE * MAX_COLOR_VALUE * MAX_COLOR_VALUE];
    static TbBool ready;
    if (!ready)
    {
        load_rgb_to_pal_table();
        if (!rgb_to_pal_table)
            return NULL;
        memcpy(table, rgb_to_pal_table, sizeof(table));
        for (int i = 0; i < NIGHT_COUNT; i++)
        {
            const struct NightInk *ink = &night_inks[i];
            table[(ink->r >> 2) | ((ink->g >> 2) << 6) | ((ink->b >> 2) << 12)] = ink->index;
        }
        ready = true;
    }
    return table;
}

static const uint8_t *silver_conversion(void)
{
    static uint8_t table[MAX_COLOR_VALUE * MAX_COLOR_VALUE * MAX_COLOR_VALUE];
    static TbBool ready;
    if (!ready)
    {
        load_rgb_to_pal_table();
        if (!rgb_to_pal_table)
            return NULL;
        memcpy(table, rgb_to_pal_table, sizeof(table));
        for (int i = 0; i < SILVER_COUNT; i++)
        {
            const unsigned int v = sprite_silver_levels[i] >> 2;
            table[v | (v << 6) | (v << 12)] = SILVER_FIRST + i;
        }
        ready = true;
    }
    return table;
}

static int read_png_data(unzFile zip, const char *path, struct SpriteContext *context, const char *subpath,
                         int is_fp, VALUE *def, VALUE *itm, struct FrameJob *ready)
{
    struct TbHugeSprite *sprite = &context->sprite;
    size_t out_size;
    sprite->SHeight = 0;
    sprite->SWidth = 0;

    spng_ctx *ctx = NULL;
    unsigned char *dst_buf = big_scratch;
    if (ready) {
        sprite->SWidth = ready->w;
        sprite->SHeight = ready->h;
    } else {
        ctx = spng_ctx_new(0);
        if (!ctx) return 0;
        spng_set_crc_action(ctx, SPNG_CRC_USE, SPNG_CRC_USE);

        size_t limit = 1024 * 1024 * 2;
        spng_set_chunk_limits(ctx, limit, limit);

        spng_set_png_stream(ctx, zip_read_fn, (void *) zip);
        struct spng_ihdr ihdr;
        int r = spng_get_ihdr(ctx, &ihdr);

        if (r)
        {
            ERRORLOG("spng_get_ihdr() error: %s", spng_strerror(r));
            spng_ctx_free(ctx);
            return 0;
        }

        if (ihdr.bit_depth != 8)
        {
            ERRORLOG("Wrong spec: %s/%s should be 8bit truecolor or indexed .png", path, subpath);
            spng_ctx_free(ctx);
            return 0;
        }
        sprite->SWidth = ihdr.width;
        sprite->SHeight = ihdr.height;

        int fmt = SPNG_FMT_RGBA8; // for indexed should be SPNG_FMT_PNG

        r = spng_decoded_image_size(ctx, fmt, &out_size);
        if (r != 0 || limit < out_size) // Image is too big or unsupported.
        {
            ERRORLOG("Unable to decode %s error: %s", path, spng_strerror(r));
            spng_ctx_free(ctx);
            return 0;
        }

        if (spng_decode_image(ctx, dst_buf, out_size, fmt, SPNG_DECODE_TRNS))
        {
            ERRORLOG("Unable to decode %s/%s", path, subpath);
            spng_ctx_free(ctx);
            return 0;
        }

        spng_ctx_free(ctx);
    }
    int dst_w = (int) context->sprite.SWidth;
    int dst_h = (int) context->sprite.SHeight;

    if (dst_w >= 255 || dst_h >= 255)
    {
        ERRORLOG("Sprites more than 255x255 are not supported");
        return 0;
    }

    if (next_free_sprite >= KEEPERSPRITE_ADD_NUM)
    {
        ERRORLOG("Too many custom sprites allocated");
        return 0;
    }
    size_t sz = (size_t)(2 * dst_w + 1) * dst_h;
    const uint8_t *conversion = NULL;
    sprite_tint[next_free_sprite] = Tint_None;
    if (value_bool(value_dict_get(def, "night_ramp")) > 0)
    {
        sprite_tint[next_free_sprite] = Tint_Night;
        conversion = night_conversion();
    }
    else if (value_bool(value_dict_get(def, "silver_ramp")) > 0)
    {
        sprite_tint[next_free_sprite] = Tint_Silver;
        conversion = silver_conversion();
    }
    sprite->Data = ready ? ready->pixels : malloc(sz);
    if (!sprite->Data) return 0;
    if (ready) ready->pixels = NULL; /* ownership moves to keepersprite_add */
    else {
        sz = compress_raw(sprite, dst_buf, context->x, context->y, dst_w, dst_h, conversion);
        if (!sz) {
            free(sprite->Data);
            sprite->Data = NULL;
            return 0;
        }
        unsigned char *packed = realloc(sprite->Data, sz);
        if (packed) sprite->Data = packed;
    }
    if (frame_check > 0) {
        if (next_free_sprite == 0) frame_digest = 0;
        frame_digest = XXH64(sprite->Data, ready ? ready->len : sz, frame_digest);
    }
    int32_t sprite_idx = next_free_sprite++;
    keepersprite_add[sprite_idx] = sprite->Data;
    if (*context->id_ptr == 0) // First sprite for current view (FP/TD)
        *context->id_ptr = sprite_idx + KEEPERSPRITE_ADD_OFFSET;
    (*context->id_sz_ptr)++; // Add new sprite for current view (FP/TD)

    struct KeeperSprite *ksprite = &creature_table_add[sprite_idx];

    if (context->ksp_first == NULL)
    {
        context->ksp_first = ksprite;
    }
    else
    {
        context->ksp_first->FramesCount++;
    }

    ksprite->DataOffset = 0;
    // That is this actually?
    ksprite->SWidth = dst_w;
    ksprite->SHeight = dst_h;
    ksprite->Rotable = context->rotatable ? 2 : 0;
    ksprite->FramesCount = 1;

    VALUE *val;

#define READ_WITH_DEFAULT(dst, field, fp_def, td_def, def_val, fn) \
    val = value_dict_get(itm, field); \
    if (value_type(val) != VALUE_NULL) \
    { \
        ksprite-> dst = fn(val); \
    } \
    else if (val = value_dict_get(def, is_fp ? fp_def : td_def), \
            value_type(val) != VALUE_NULL \
            ) \
    {                                                              \
        ksprite-> dst = fn(val); \
    } \
    else \
    { \
        ksprite-> dst = def_val; \
    }

    READ_WITH_DEFAULT(FrameWidth, "frame_w", "fp_frame_w", "td_frame_w", dst_w, value_uint32)
    READ_WITH_DEFAULT(FrameHeight, "frame_h", "fp_frame_h", "td_frame_h", dst_h, value_uint32)
    READ_WITH_DEFAULT(FrameOffsW, "offset_w", "fp_offset_w", "td_offset_w", 0, value_int32)
    READ_WITH_DEFAULT(FrameOffsH, "offset_h", "fp_offset_h", "td_offset_h", 0, value_int32)
    READ_WITH_DEFAULT(offset_x, "offset_x", "fp_offset_x", "td_offset_x", -dst_w / 2, -value_int32)
    READ_WITH_DEFAULT(offset_y, "offset_y", "fp_offset_y", "td_offset_y", 1 - dst_h, -value_int32)

    READ_WITH_DEFAULT(shadow_offset, "shadow_offset", "fp_shadow_offset", "td_shadow_offset", (dst_h + ksprite->offset_y), value_int32)

    READ_WITH_DEFAULT(frame_flags, "frame_flags", "fp_frame_flags", "td_frame_flags", 0, value_uint32)

#undef READ_WITH_DEFAULT
    return 1;
}
#pragma clang diagnostic pop

static void convert_row(unsigned char *dst_buf, uint32_t *src_buf, int len, const uint8_t *conversion_table)
{
    for (int i = 0; i < len; i++)
    {
        const uint32_t color = *src_buf++;
        const uint32_t key =
            (((color >> 2) & (MAX_COLOR_VALUE - 1)) << 0) +
            (((color >> 10) & (MAX_COLOR_VALUE - 1)) << 6) +
            (((color >> 18) & (MAX_COLOR_VALUE - 1)) << 12);
        *dst_buf++ = conversion_table[key];
    }
}

static uint8_t nearest_color(uint32_t value, const uint8_t * palette)
{
    // naive approach
    uint8_t nearest = 0;
    uint32_t nearest_delta = UINT32_MAX;
    const uint8_t vr = value & (MAX_COLOR_VALUE - 1);
    const uint8_t vg = (value >> 6) & (MAX_COLOR_VALUE - 1);
    const uint8_t vb = (value >> 12) & (MAX_COLOR_VALUE - 1);
    for (int i = 0; i < 256; ++i) {
        const uint8_t pr = palette[(i * 3) + 0];
        const uint8_t pg = palette[(i * 3) + 1];
        const uint8_t pb = palette[(i * 3) + 2];
        const uint32_t delta =
            (max(pr, vr) - min(pr, vr)) +
            (max(pg, vg) - min(pg, vg)) +
            (max(pb, vb) - min(pb, vb));
        if (delta < nearest_delta) {
            nearest = i;
            nearest_delta = delta;
        }
    }
    return nearest;
}
/* The palette metric is Manhattan distance on the six-bit RGB cube.
   Each forward/backward sweep minimizes one more axis. Rank by distance
   first, palette index second, exactly as the first match in nearest_color. */
static void palette_sweep(uint32_t *rank, unsigned count, unsigned stride)
{
    const unsigned span = stride * MAX_COLOR_VALUE;
    for (unsigned start = 0; start < count; start += span)
    {
        uint32_t *p = rank + start;
        for (unsigned i = stride; i < span; ++i)
            p[i] = min(p[i], p[i - stride] + 256u);
        for (unsigned i = span - stride; i-- > 0; )
            p[i] = min(p[i], p[i + stride] + 256u);
    }
}

static uint8_t *create_rgb_to_pal_table(const uint8_t *palette)
{
    const unsigned count = MAX_COLOR_VALUE * MAX_COLOR_VALUE * MAX_COLOR_VALUE;
    uint8_t *table = malloc(count);
    if (!table) {
        ERRORLOG("Cannot allocate rgb conversion table");
        return NULL;
    }
    uint32_t *rank = malloc(count * sizeof(*rank));
    if (!rank) {
        for (unsigned i = 0; i < count; ++i)
            table[i] = nearest_color(i, palette);
        return table;
    }

    memset(rank, 0x7f, count * sizeof(*rank));
    for (unsigned i = 0; i < 256; ++i)
    {
        /* A palette component outside the cube adds a constant distance
           to every candidate on this side of its boundary. */
        const uint8_t *rgb = palette + 3 * i;
        const unsigned r = min(rgb[0], MAX_COLOR_VALUE - 1);
        const unsigned g = min(rgb[1], MAX_COLOR_VALUE - 1);
        const unsigned b = min(rgb[2], MAX_COLOR_VALUE - 1);
        const unsigned excess = (rgb[0] - r) + (rgb[1] - g) + (rgb[2] - b);
        const unsigned at = r + MAX_COLOR_VALUE * (g + MAX_COLOR_VALUE * b);
        rank[at] = min(rank[at], excess * 256u + i);
    }
    palette_sweep(rank, count, 1);
    palette_sweep(rank, count, MAX_COLOR_VALUE);
    palette_sweep(rank, count, MAX_COLOR_VALUE * MAX_COLOR_VALUE);
    for (unsigned i = 0; i < count; ++i)
        table[i] = (uint8_t)rank[i];
    free(rank);
    return table;
}

static void load_rgb_to_pal_table()
{
    if (rgb_to_pal_table) {
        return; // already done, skip
    }
    // load palette
    const uint32_t table_size = MAX_COLOR_VALUE * MAX_COLOR_VALUE * MAX_COLOR_VALUE;
    rgb_to_pal_table = calloc(table_size, 1);
    if (!rgb_to_pal_table) {
        ERRORLOG("Cannot allocate rgb conversion table");
        return;
    }
    const char * fname = prepare_file_fmtpath(FGrp_StdData, "png_conv_pal.dat");
    if (!LbFileExists(fname))
    {
        WARNMSG("Palette file \"%s\" doesn't exist.", fname);
        return;
    }
    uint8_t palette[768];
    if (!LbFileLoadExact(fname, palette, sizeof(palette))) {
        ERRORLOG("Can't load palette file.");
        return;
    }
    // populate table
    uint8_t *table = create_rgb_to_pal_table(palette);
    if (table) {
        free(rgb_to_pal_table);
        rgb_to_pal_table = table;
    }
}

static size_t compress_raw(struct TbHugeSprite *sprite, unsigned char *inp_buf, int x, int y, int w, int h, const uint8_t *conversion_table)
{
    #define TEST_TRANSP(x) ((x & 0xFF000000u) < 0x40000000u)
    if (conversion_table == NULL)
    {
        load_rgb_to_pal_table();
        conversion_table = rgb_to_pal_table;
    }
    if (conversion_table == NULL)
    {
        return 0;
    }
    unsigned char *buf = sprite->Data;
    uint32_t *src_buf = (uint32_t *) inp_buf;
    TbBool is_transp;
    int len;
    int tail = sprite->SWidth - w;
    src_buf += y * sprite->SWidth;
    src_buf += x;
    for (int j = 0; j < h; j++)
    {
        is_transp = false;
        len = 0;
        for (int i = 0; i < w; i++, src_buf++)
        {
            if (is_transp)
            {
                if (!TEST_TRANSP(*src_buf) || len == 127)
                {
                    *buf = -len;
                    buf++;
                    len = 1;
                    is_transp = TEST_TRANSP(*src_buf);
                }
                else
                {
                    len++;
                }
            }
            else
            {
                if (TEST_TRANSP(*src_buf) || len == 127)
                {
                    if (len > 0)
                    {
                        *buf = len;
                        buf++;
                        convert_row(buf, src_buf - len, len, conversion_table);
                        buf += len;
                    }

                    is_transp = TEST_TRANSP(*src_buf);
                    len = 1;
                }
                else
                {
                    len++;
                }
            }
        }
        if ((len > 0) && !is_transp)
        {
            *buf = len;
            buf++;
            convert_row(buf, src_buf - len, len, conversion_table);
            buf += len;
        }
        *buf = 0;
        buf++;
        src_buf += tail;
    }
    #undef TEST_TRANSP
    return (size_t)(buf - sprite->Data);
}

#if BFDEBUG_LEVEL > 0
struct StrBuf
{
    char *ptr;
    size_t size;
};
#endif

#if BFDEBUG_LEVEL > 10
static int dump_callback(const char *str, size_t size, void *user_data)
{
    struct StrBuf *buf = user_data;
    buf->ptr = realloc(buf->ptr, buf->size + size + 1);
    memcpy(buf->ptr + buf->size, str, size);
    buf->size += size;
    buf->ptr[buf->size] = 0;
    return 0;
}
#endif

/**
 * Collect sprites from zipfile with specific blender_scene
 * @param zip - opened zip file
 */
static int
collect_sprites(const char *path, unzFile zip, const char *blender_scene, struct SpriteContext *context, VALUE *node)
{
    char szCurrentFileName[256];

    if (blender_scene != NULL) // Collect sprites by blender_scene
    {
        for (int err = unzGoToFirstFile(zip);
             err == UNZ_OK;
             err = unzGoToNextFile(zip))
        {
            unz_file_info64 info;
            if (UNZ_OK != unzGetCurrentFileInfo64(zip, &info, szCurrentFileName, sizeof(szCurrentFileName),
                                                  NULL, 0, NULL, 0) || info.size_filename >= sizeof(szCurrentFileName))
            {
                continue;
            }
            char *term = strrchr(szCurrentFileName, '.');
            if (term == NULL)
                continue;
            if (strcasecmp(term, ".png") != 0)
                continue;
            if (UNZ_OK != unzOpenCurrentFile(zip))
            {
                return 1;
            }
            err = read_png_info(zip, path, context, blender_scene, szCurrentFileName, node);
            if (UNZ_OK != unzCloseCurrentFile(zip))
            {
                return 1;
            }
            if (err)
            {
                return err;
            }
        }
    }

#if BFDEBUG_LEVEL > 10
    struct StrBuf buf = {0, 0};

    json_dom_dump(node, &dump_callback, &buf, 2, 0);

    fprintf(stderr, "%s", buf.ptr);
#endif
    context->rotatable = (value_bool(value_dict_get(node, "rotatable")) > 0);

    int prev_sz;
    VALUE *ud_lst;
    for (int is_fp = 0; is_fp < 2; is_fp++)
    {
        if (is_fp == 0)
        {
            ud_lst = value_dict_get(node, "td");
            prev_sz = value_array_size(value_array_get(ud_lst, 0));
            // first good loaded sprite will be loaded at this pointers (topdown in this case)
            context->id_ptr = &context->td_id;
            context->id_sz_ptr = &context->td_sz;
        }
        else
        {
            ud_lst = value_dict_get(node, "fp");
            context->id_ptr = &context->fp_id; // First person case
            context->id_sz_ptr = &context->fp_sz;
        }
        for (int lr = 0; lr < (context->rotatable ? 5 : 1); lr++) // If sprite is rotatable
        {
            VALUE *lr_list = value_array_get(ud_lst, lr);
            if (value_array_size(lr_list) > UINT8_MAX)
            {
                WARNLOG("Too many frames in one direction in %s", path);
                return 1;
            }
            // Each frame should keep valid frames count
            if (context->ksp_first != NULL)
            {
                for (int i = 1; i < context->ksp_first->FramesCount; i++)
                {
                    context->ksp_first[i].FramesCount = context->ksp_first->FramesCount;
                }
            }
            context->ksp_first = NULL;

            for (int frame = 0; frame < value_array_size(lr_list); frame++)
            {
                VALUE *itm = value_array_get(lr_list, frame);
                const char *name = value_string(value_dict_get(itm, "file"));
                if (name == NULL)
                {
                    WARNLOG("Invalid sprite file record in '%s/sprites.json'", path);
                    return 1;
                }
                if (frames.next < frames.n && frames.jobs[frames.next].name == name) {
                    if (!read_png_data(zip, path, context, name, is_fp, node, itm, &frames.jobs[frames.next++]))
                        return 1;
                    continue;
                }
                if (fastUnzLocateFile(zip, name, 0))
                {
                    WARNLOG("Png '%s' not found in '%s'", name, path);
                    return 1;
                }
                if (UNZ_OK != unzOpenCurrentFile(zip))
                {
                    WARNLOG("Unable to open '%s/%s'", path, name);
                    return 1;
                }
                int32_t store_p = *context->id_ptr;
                int32_t store_sz = *context->id_sz_ptr;
                struct KeeperSprite *store_ksp = context->ksp_first;
                unsigned char store_ksp_fc = 0;
                if (store_ksp)
                    store_ksp_fc = context->ksp_first->FramesCount;
#ifdef INNER
                fprintf(stderr, "F:%s/%s\n", path, name);
                fprintf(stderr, "A:%u\n", (unsigned)SDL_GetTicks());
#endif
                if (!read_png_data(zip, path, context, name, is_fp, node, itm, NULL))
                {
                    // Reverting possible changes
                    *context->id_ptr = store_p;
                    *context->id_sz_ptr = store_sz;
                    context->ksp_first = store_ksp;
                    if (store_ksp)
                        context->ksp_first->FramesCount = store_ksp_fc;

                    unzCloseCurrentFile(zip);
                    WARNLOG("Unable to read '%s/%s'", path, name);
                    return 1;
                }
#ifdef INNER
                fprintf(stderr, "B:%u\n", (unsigned)SDL_GetTicks());
#endif
                if (UNZ_OK != unzCloseCurrentFile(zip))
                {
                    return 1;
                }
            }
        }
    }
    // Each frame should keep valid frames count
    if (context->ksp_first != NULL)
    {
        for (int i = 1; i < context->ksp_first->FramesCount; i++)
        {
            context->ksp_first[i].FramesCount = context->ksp_first->FramesCount;
        }
    }

    if (prev_sz != value_array_size(value_array_get(ud_lst, 0)))
    {
        ERRORLOG("%s/sprite.json should have same amount of TD and FP frames", path);
        return 1;
    }
    if (context->fp_sz != context->td_sz)
    {
        ERRORLOG("%s/sprite.json should have same amount of TD and FP frames (2)", path);
        return 1;
    }
    // Installing frames into arrays ()
    for (int i = context->td_sz - 1; i >= 0; i--)
    {
        int32_t fp_id = context->fp_id + i;
        int32_t td_id = context->td_id + i;
        fp_to_td_sprite_add[fp_id - KEEPERSPRITE_ADD_OFFSET] = td_id;
        td_to_fp_sprite_add[fp_id - KEEPERSPRITE_ADD_OFFSET] = fp_id;
        td_to_fp_sprite_add[td_id - KEEPERSPRITE_ADD_OFFSET] = fp_id;
        fp_to_td_sprite_add[td_id - KEEPERSPRITE_ADD_OFFSET] = td_id;
    }
    return context->td_sz <= 0;
}

static int process_sprite_from_list(const char *path, unzFile zip, int idx, VALUE *root)
{
    VALUE *val;
    struct SpriteContext context = {0};

    val = value_dict_get(root, "name");
    if (value_type(val) != VALUE_STRING || !*value_string(val))
    {
        WARNLOG("Invalid name in %s/sprites.json[%d]", path, idx);
        return 0;
    }
    const char *name = value_string(val);
    const char *blend_scene = NULL;
    SYNCDBG(2, "found sprite: '%s/%s'", path,name);
    val = value_dict_get(root, "blender_scene");
    if ((val != NULL) && (value_type(val) == VALUE_STRING))
    {
        blend_scene = value_string(val);
    }

    const int first = next_free_sprite;
    const uint64_t digest = frame_digest;
    const int old_count = num_added_sprite;
    if (!collect_sprites(path, zip, blend_scene, &context, root))
    {
        /* The Blender importer may have added members to the dictionary. */
        name = value_string(value_dict_get(root, "name"));
        struct NamedCommand *spr = sprite_name_slot(added_sprites, &num_added_sprite, KEEPERSPRITE_ADD_NUM, name);
        if (spr)
        {
            if (old_count == num_added_sprite)
                JUSTLOG("Sprite '%s/%s' overwrites sprite with same name.", path, name);
            spr->num = context.td_id;
            return 1;
        }
    }
    /* Reject a partial animation as one unit. Only this definition's frames
       were transferred to the table, and failed packs are never retained. */
    while (next_free_sprite > first)
    {
        int i = --next_free_sprite;
        free(keepersprite_add[i]);
        keepersprite_add[i] = NULL;
        memset(&creature_table_add[i], 0, sizeof(creature_table_add[i]));
        sprite_tint[i] = Tint_None;
        fp_to_td_sprite_add[i] = td_to_fp_sprite_add[i] = 0;
    }
    frame_digest = digest;
    WARNLOG("Unable to collect sprites from %s", path);
    return 0;
}

static TbBool add_custom_json_with_data(
    const char *path,
    const char *name,
    TbBool (*process)(const char *path, unzFile zip, VALUE *root, void *data),
    void *data)
    {
        SYNCDBG(8, "Starting");
        unz_file_info64 zip_info = {0};
        VALUE root;
        JSON_INPUT_POS json_input_pos;
        unzFile zip = fastUnzOpen(path);

        if (zip == NULL)
        {
            JUSTLOG("add_custom_json_with_data zip == NULL");
            return 0;
        }

        if (UNZ_OK != fastUnzConstructCache(zip))
        {
            JUSTLOG("add_custom_json_with_data UNZ_OK != fastUnzConstructCache(zip)");
            goto end;
        }

        JUSTLOG("add_custom_json_with_data name - %s",name);
        if (UNZ_OK != fastUnzLocateFile(zip, name, 0))
        {
            JUSTLOG("add_custom_json_with_data UNZ_OK != fastUnzLocateFile(zip, name, 0)");
            goto end;
        }

        if (UNZ_OK != unzGetCurrentFileInfo64(zip, &zip_info, NULL, 0, NULL, 0, NULL, 0))
        {
            JUSTLOG("add_custom_json_with_data UNZ_OK != unzGetCurrentFileInfo64(zip, &zip_info, NULL, 0, NULL, 0, NULL, 0)");
            goto end;
        }

        if (zip_info.uncompressed_size >= 1024 * 1024)
        {
            JUSTLOG("add_custom_json_with_data zip_info.uncompressed_size >= 1024 * 1024");
            WARNLOG("File too big %s/%s", path, name);
            goto end;
        }

        if (UNZ_OK != unzOpenCurrentFile(zip))
        {
            JUSTLOG("add_custom_json_with_data UNZ_OK != unzOpenCurrentFile(zip)");
            goto end;
        }

        if (unzReadCurrentFile(zip, big_scratch, zip_info.uncompressed_size) != zip_info.uncompressed_size)
        {
            JUSTLOG("add_custom_json_with_data unzReadCurrentFile(zip, big_scratch, zip_info.uncompressed_size) != zip_info.uncompressed_size");
            WARNLOG("Unable to read %s/%s", path, name);
            goto end;
        }
        big_scratch[zip_info.uncompressed_size] = 0;

        if (UNZ_OK != unzCloseCurrentFile(zip))
        {
            JUSTLOG("add_custom_json_with_data UNZ_OK != unzCloseCurrentFile(zip)");
            goto end;
        }

        int ret = json_dom_parse((char *) big_scratch, zip_info.uncompressed_size, NULL, 0, &root, &json_input_pos);
        if (ret)
        {
            JUSTLOG("add_custom_json_with_data ret");
            WARNLOG("Incorrect %s/%s line:%d col:%d", path, name, json_input_pos.line_number,
                    json_input_pos.column_number);
            goto end;
        }

        if (VALUE_ARRAY != value_type(&root))
        {
            WARNLOG("%s/%s should be array of dictionaries", path, name);
            goto end;
        }
        TbBool ret_ok = process(path, zip, &root, data);
        JUSTLOG("add_custom_json_with_data ret_ok - %i",ret_ok);    
        value_fini(&root);

        fastUnzClearCache();
        unzClose(zip);

        return ret_ok;
    end:
        fastUnzClearCache();
        unzClose(zip);
        return 0;
}

static TbBool
add_custom_json(const char *path, const char *name, TbBool (*process)(const char *path, unzFile zip, VALUE *root))
{
    SYNCDBG(8, "Starting");
    unz_file_info64 zip_info = {0};
    VALUE root;
    JSON_INPUT_POS json_input_pos;
    unzFile zip = fastUnzOpen(path);

    if (zip == NULL)
        return 0;

    if (UNZ_OK != fastUnzConstructCache(zip))
    {
        goto end;
    }
    
    if (UNZ_OK != fastUnzLocateFile(zip, name, 0))
    {
        goto end;
    }

    if (UNZ_OK != unzGetCurrentFileInfo64(zip, &zip_info, NULL, 0, NULL, 0, NULL, 0)
            )
    {
        goto end;
    }

    if (zip_info.uncompressed_size >= 1024 * 1024)
    {
        WARNLOG("File too big %s/%s", path, name);
        goto end;
    }

    if (UNZ_OK != unzOpenCurrentFile(zip))
    {
        goto end;
    }

    if (unzReadCurrentFile(zip, big_scratch, zip_info.uncompressed_size) != zip_info.uncompressed_size)
    {
        WARNLOG("Unable to read %s/%s", path, name);
        goto end;
    }
    big_scratch[zip_info.uncompressed_size] = 0;

    if (UNZ_OK != unzCloseCurrentFile(zip))
    {
        goto end;
    }

    int ret = json_dom_parse((char *) big_scratch, zip_info.uncompressed_size, NULL, 0, &root, &json_input_pos);
    if (ret)
    {

        WARNLOG("Incorrect %s/%s line:%d col:%d", path, name, json_input_pos.line_number,
                json_input_pos.column_number);
        goto end;
    }

    if (VALUE_ARRAY != value_type(&root))
    {
        WARNLOG("%s/%s should be array of dictionaries", path, name);
        goto end;
    }
    TbBool ret_ok = process(path, zip, &root);

    value_fini(&root);

    fastUnzClearCache();
    unzClose(zip);

    return ret_ok;
end:
    fastUnzClearCache();
    unzClose(zip);
    return 0;
}

// Forward declaration for internal PNG decoder
static unsigned char* decode_png_to_indexed_internal(unzFile zip, const char *file, const char *path,
                                                      int *out_width, int *out_height,
                                                      unz_file_info64 *zip_info, TbBool use_palette_conversion);

// Helper function to decode PNG from ZIP file to indexed palette format
// Returns indexed data on success, NULL on failure
// Caller must free the returned data
static unsigned char* decode_png_to_indexed(unzFile zip, const char *file, const char *path, 
                                             int *out_width, int *out_height, 
                                             unz_file_info64 *zip_info)
{
    return decode_png_to_indexed_internal(zip, file, path, out_width, out_height, zip_info, true);
}

static unsigned char* decode_png_to_indexed_no_palette(unzFile zip, const char *file, const char *path,
                                                        int *out_width, int *out_height,
                                                        unz_file_info64 *zip_info)
{
    return decode_png_to_indexed_internal(zip, file, path, out_width, out_height, zip_info, false);
}

static unsigned char* decode_png_to_indexed_internal(unzFile zip, const char *file, const char *path, 
                                             int *out_width, int *out_height, 
                                             unz_file_info64 *zip_info, TbBool use_palette_conversion)
{
    // Only load RGB to palette conversion table if needed for color images
    if (use_palette_conversion) {
        load_rgb_to_pal_table();
    }
    
    if (zip_info->uncompressed_size > 1024 * 1024 * 4)
    {
        WARNLOG("PNG file too large: '%s' in '%s'", file, path);
        return NULL;
    }

    unsigned char *png_buffer = malloc(zip_info->uncompressed_size);
    if (png_buffer == NULL)
    {
        ERRORLOG("Failed to allocate memory for PNG buffer");
        return NULL;
    }

    if (unzReadCurrentFile(zip, png_buffer, zip_info->uncompressed_size) != zip_info->uncompressed_size)
    {
        WARNLOG("Failed to read '%s' from '%s'", file, path);
        free(png_buffer);
        return NULL;
    }

    // Decode PNG using spng
    spng_ctx *ctx = spng_ctx_new(0);
    if (ctx == NULL)
    {
        ERRORLOG("Failed to create spng context");
        free(png_buffer);
        return NULL;
    }

    spng_set_crc_action(ctx, SPNG_CRC_USE, SPNG_CRC_USE);
    size_t limit = 1024 * 1024 * 4;
    spng_set_chunk_limits(ctx, limit, limit);

    if (spng_set_png_buffer(ctx, png_buffer, zip_info->uncompressed_size))
    {
        ERRORLOG("Failed to set PNG buffer for '%s'", file);
        spng_ctx_free(ctx);
        free(png_buffer);
        return NULL;
    }

    struct spng_ihdr ihdr;
    int r = spng_get_ihdr(ctx, &ihdr);
    if (r)
    {
        ERRORLOG("spng_get_ihdr() error: %s for '%s'", spng_strerror(r), file);
        spng_ctx_free(ctx);
        free(png_buffer);
        return NULL;
    }

    if (ihdr.width <= 0 || ihdr.height <= 0 || ihdr.width > 4096 || ihdr.height > 4096)
    {
        WARNLOG("Invalid image dimensions (%dx%d) in '%s'", ihdr.width, ihdr.height, file);
        spng_ctx_free(ctx);
        free(png_buffer);
        return NULL;
    }

    // Decode to RGBA8
    size_t out_size;
    int fmt = SPNG_FMT_RGBA8;
    if (spng_decoded_image_size(ctx, fmt, &out_size))
    {
        ERRORLOG("Failed to get decoded image size for '%s'", file);
        spng_ctx_free(ctx);
        free(png_buffer);
        return NULL;
    }

    unsigned char *rgba_buffer = malloc(out_size);
    if (rgba_buffer == NULL)
    {
        ERRORLOG("Failed to allocate memory for decoded image");
        spng_ctx_free(ctx);
        free(png_buffer);
        return NULL;
    }

    if (spng_decode_image(ctx, rgba_buffer, out_size, fmt, SPNG_DECODE_TRNS))
    {
        ERRORLOG("Failed to decode PNG '%s'", file);
        free(rgba_buffer);
        spng_ctx_free(ctx);
        free(png_buffer);
        return NULL;
    }

    spng_ctx_free(ctx);
    free(png_buffer);

    // Convert RGBA to indexed palette format
    size_t indexed_size = ihdr.width * ihdr.height;
    unsigned char *indexed_data = malloc(indexed_size);
    if (indexed_data == NULL)
    {
        ERRORLOG("Failed to allocate memory for indexed image data");
        free(rgba_buffer);
        return NULL;
    }



    // Convert RGBA to palette indices using rgb_to_pal_table
    for (size_t i = 0; i < indexed_size; i++)
    {
        unsigned char red = rgba_buffer[i * 4 + 0];
        unsigned char green = rgba_buffer[i * 4 + 1];
        unsigned char blue = rgba_buffer[i * 4 + 2];
        unsigned char alpha = rgba_buffer[i * 4 + 3];
        
        if (use_palette_conversion)
        {
            // Color image - convert RGB to palette index
            if (alpha < 128) {
                // Transparent pixel - use palette index 255 as transparency marker
                indexed_data[i] = 255;
            } else if (rgb_to_pal_table != NULL) {
                // Use lookup table for color conversion
                indexed_data[i] = rgb_to_pal_table[
                    ((red >> 2) << 12) | ((green >> 2) << 6) | (blue >> 2)
                ];
            } else {
                // Fallback: simple grayscale conversion
                indexed_data[i] = (red + green + blue) / 3;
            }
        }
        else
        {
            // Data image (mist/displacement) - preserve grayscale values as-is
            // Use the red channel as the index value (assuming grayscale PNG)
            indexed_data[i] = red;
        }
    }

    free(rgba_buffer);

    *out_width = ihdr.width;
    *out_height = ihdr.height;
    return indexed_data;
}

static int process_lens_overlay_from_list(const char *path, unzFile zip, int idx, VALUE *root)
{
    VALUE *val;

    val = value_dict_get(root, "name");
    if (val == NULL)
    {
        WARNLOG("Invalid lens overlay %s/lenses.json[%d]: no \"name\" key", path, idx);
        return 0;
    }
    const char *name = value_string(val);
    SYNCDBG(2, "found lens overlay: '%s/%s'", path, name);

    VALUE *file_value = value_dict_get(root, "file");
    if (file_value == NULL)
    {
        WARNLOG("Invalid lens overlay %s/lenses.json[%d]: no \"file\" key", path, idx);
        return 0;
    }

    const char *file = NULL;
    if (value_type(file_value) == VALUE_STRING)
    {
        file = value_string(file_value);
    }
    else if (value_type(file_value) == VALUE_ARRAY && value_array_size(file_value) > 0)
    {
        file = value_string(value_array_get(file_value, 0));
    }
    else
    {
        WARNLOG("Invalid lens overlay %s/lenses.json[%d]: invalid \"file\" value", path, idx);
        return 0;
    }

    if (fastUnzLocateFile(zip, file, 0))
    {
        WARNLOG("File '%s' not found in '%s'", file, path);
        return 0;
    }

    unz_file_info64 zip_info = {0};
    if (UNZ_OK != unzGetCurrentFileInfo64(zip, &zip_info, NULL, 0, NULL, 0, NULL, 0))
    {
        WARNLOG("Failed to get file info for '%s' in '%s'", file, path);
        return 0;
    }

    if (UNZ_OK != unzOpenCurrentFile(zip))
    {
        return 0;
    }

    // Check if this is a RAW file (256x256 = 65536 bytes)
    const size_t raw_size = 256 * 256;
    const char *ext = strrchr(file, '.');
    TbBool is_raw = (zip_info.uncompressed_size == raw_size) && ext && (strcasecmp(ext, ".raw") == 0);

    if (is_raw && zip_info.uncompressed_size == raw_size)
    {
        // Load RAW format directly (256x256 8-bit indexed palette data)
        unsigned char *indexed_data = malloc(raw_size);
        if (indexed_data == NULL)
        {
            ERRORLOG("Failed to allocate memory for RAW overlay");
            unzCloseCurrentFile(zip);
            return 0;
        }

        if (unzReadCurrentFile(zip, indexed_data, raw_size) != raw_size)
        {
            WARNLOG("Failed to read RAW file '%s' from '%s'", file, path);
            free(indexed_data);
            unzCloseCurrentFile(zip);
            return 0;
        }

        unzCloseCurrentFile(zip);

        // Check if overlay with this name already exists
        struct LensOverlayData *existing = NULL;
        for (int i = 0; i < num_added_lens_overlays; i++)
        {
            if (strcasecmp(added_lens_overlays[i].name, name) == 0)
            {
                existing = &added_lens_overlays[i];
                break;
            }
        }

        if (existing)
        {
            // Override existing overlay
            free(existing->data);
            existing->data = indexed_data;
            existing->width = 256;
            existing->height = 256;
        }
        else
        {
            // Add new overlay
            if (num_added_lens_overlays >= MAX_LENS_OVERLAYS)
            {
                ERRORLOG("Too many lens overlays (max %d)", MAX_LENS_OVERLAYS);
                free(indexed_data);
                return 0;
            }

            added_lens_overlays[num_added_lens_overlays].name = strdup(name);
            added_lens_overlays[num_added_lens_overlays].data = indexed_data;
            added_lens_overlays[num_added_lens_overlays].width = 256;
            added_lens_overlays[num_added_lens_overlays].height = 256;
            num_added_lens_overlays++;
            SYNCDBG(8, "Added RAW lens overlay '%s' (256x256)", name);
        }

        return 1;
    }

    // PNG format handling - use shared helper
    int width, height;
    unsigned char *indexed_data = decode_png_to_indexed(zip, file, path, &width, &height, &zip_info);
    if (indexed_data == NULL)
    {
        WARNLOG("Failed to decode PNG '%s' from '%s'", file, path);
        return 0;
    }

    if (width <= 0 || height <= 0 || width > 4096 || height > 4096)
    {
        WARNLOG("Invalid lens overlay dimensions (%dx%d) in '%s'", width, height, file);
        free(indexed_data);
        return 0;
    }

    // Check if overlay with this name already exists
    struct LensOverlayData *existing = NULL;
    for (int i = 0; i < num_added_lens_overlays; i++)
    {
        if (strcasecmp(added_lens_overlays[i].name, name) == 0)
        {
            existing = &added_lens_overlays[i];
            break;
        }
    }

    if (existing)
    {
        // Override existing overlay
        free(existing->data);
        existing->data = indexed_data;
        existing->width = width;
        existing->height = height;
    }
    else
    {
        // Add new overlay
        if (num_added_lens_overlays >= MAX_LENS_OVERLAYS)
        {
            ERRORLOG("Too many lens overlays (max %d)", MAX_LENS_OVERLAYS);
            free(indexed_data);
            return 0;
        }
        
        added_lens_overlays[num_added_lens_overlays].name = strdup(name);
        added_lens_overlays[num_added_lens_overlays].data = indexed_data;
        added_lens_overlays[num_added_lens_overlays].width = width;
        added_lens_overlays[num_added_lens_overlays].height = height;
        num_added_lens_overlays++;
        SYNCDBG(8, "Added PNG lens overlay '%s' (%dx%d)", name, width, height);
    }

    return 1;
}

/* Accept single filenames and lists without replacing the JSON string or
 * allocating a temporary array. Validate the whole list before decoding. */
static const char *sprite_filename(const VALUE *files, int i)
{
    return value_string(value_type(files) == VALUE_STRING ? files : value_array_get(files, i));
}

static int sprite_file_count(const VALUE *files)
{
    if (value_type(files) == VALUE_STRING) return *value_string(files) ? 1 : 0;
    if (value_type(files) != VALUE_ARRAY) return 0;
    const size_t count = value_array_size(files);
    if (count > INT_MAX) return 0;
    for (int i = 0; i < (int)count; ++i)
    {
        const char *file = sprite_filename(files, i);
        if (!file || !*file) return 0;
    }
    return (int)count;
}

/* Keep an icon or flag animation contiguous. Count even an appended frame
   whose final ZIP check fails, so callers can undo the entire animation. */
static TbBool append_zip_frame(unzFile zip, const char *path, const char *file, struct TbSpriteSheet *sheet,
                               const uint8_t *conversion, int *appended)
{
    if (fastUnzLocateFile(zip, file, 0) || unzOpenCurrentFile(zip) != UNZ_OK)
    {
        WARNLOG("Unable to open '%s' in '%s'", file, path);
        return false;
    }
    const TbBool added = read_png_to_sheet(zip, path, file, sheet, conversion);
    if (added) ++*appended;
    return unzCloseCurrentFile(zip) == UNZ_OK && added;
}

/* Only publish an icon's name, index and frame count after all its images
   have been loaded. Built-in variants are separate icons, not animation frames. */
static int publish_icon(const char *name, int appended, int frames_count)
{
    const int old_count = num_added_icons;
    struct NamedCommand *spr = sprite_name_slot(added_icons, &num_added_icons, GUI_PANEL_SPRITES_NEW, name);
    if (!spr)
    {
        discard_appended_sprites(custom_sprites, appended);
        return 0;
    }
    if (old_count == num_added_icons)
        JUSTLOG("Overriding icon '%s'", name);
    spr->num = next_free_icon + GUI_PANEL_SPRITES_COUNT;
    added_icon_frame_count[next_free_icon] = frames_count;
    next_free_icon += appended;
    return spr->num;
}

static int process_icon_from_list(const char *path, unzFile zip, int idx, VALUE *root)
{
    const char *name = value_string(value_dict_get(root, "name"));
    if (!name || !*name)
    {
        WARNLOG("Invalid name in %s/icons.json[%d]", path, idx);
        return 0;
    }
    SYNCDBG(2, "found icon: '%s/%s'", path, name);

    TbBool is_lowres = (RendererPhysicalWidth() <= LOWRES_SCREEN_SIZE);
    const char *file_key = is_lowres ? "lowres" : "file";

    VALUE *file_value = value_dict_get(root, file_key);
    if ((file_value == NULL) && (is_lowres))
    {
        WARNLOG("No lowres icons for '%s' in '%s'", name, path);
        //no lowres -> use hires
        file_value = value_dict_get(root, "file");
    }

    const int icons_count = sprite_file_count(file_value);
    if (!icons_count || icons_count > UINT8_MAX)
    {
        WARNLOG("Invalid sprite %s/icons.json[%d]: invalid value for %s", path, idx, file_key);
        return 0;
    }

    if (icons_count > GUI_PANEL_SPRITES_NEW - next_free_icon)
    {
        WARNLOG("Too many custom icons in %s", path);
        return 0;
    }
    int appended = 0;
    for (int i = 0; i < icons_count; i++)
    {
        if (!append_zip_frame(zip, path, sprite_filename(file_value, i), custom_sprites, NULL, &appended))
        {
            discard_appended_sprites(custom_sprites, appended);
            return 0;
        }
    }
    return publish_icon(name, appended, icons_count) != 0;
}

static int process_sheet_from_list(const char *path, unzFile zip, int idx, VALUE *root, struct TbSpriteSheet *sheet, const uint8_t *conversion_table)
{
    
    JUSTLOG("inside process_sheet_from_list");
    const char *file_key = "file";
    VALUE *file_value = value_dict_get(root, file_key);

    if (file_value == NULL)
    {
        WARNLOG("Invalid sprite %s/icons.json[%d]: no \"%s\" key",
                path, idx, file_key);
        return 0;
    }

    const int files_count = sprite_file_count(file_value);
    if (!files_count)
    {
        WARNLOG("Invalid sprite %s/icons.json[%d]: invalid value for %s", path, idx, file_key);
        return 0;
    }
    int appended = 0;
    for (int i = 0; i < files_count; ++i)
    {
        if (!append_zip_frame(zip, path, sprite_filename(file_value, i), sheet, conversion_table, &appended))
        {
            discard_appended_sprites(sheet, appended);
            return 0;
        }
    }
    return 1;
}

static int process_ensign_from_list(const char *path, unzFile zip, int idx, VALUE *root)
{
    const char *name = value_string(value_dict_get(root, "name"));
    const VALUE *files = value_dict_get(root, "file");
    const int count = sprite_file_count(files);
    if (!name || !*name || !count)
    {
        WARNLOG("Invalid name or file in %s/ensigns.json[%d]", path, idx);
        return 0;
    }
    /* The campaign palette is available later. Confirm every entry exists
       now, while the archive is open and the old definition is still usable. */
    for (int i = 0; i < count; ++i)
    {
        const char *file = sprite_filename(files, i);
        if (fastUnzLocateFile(zip, file, 0))
        {
            WARNLOG("Png '%s' not found in '%s'", file, path);
            return 0;
        }
    }

    struct CustomEnsignData replacement = {.file_count = count, .sheet_index = -1};
    replacement.zip_path = strdup(path);
    replacement.files = calloc((size_t)count, sizeof(char *));
    if (!replacement.zip_path || !replacement.files) goto fail;
    for (int i = 0; i < count; ++i)
    {
        replacement.files[i] = strdup(sprite_filename(files, i));
        if (!replacement.files[i]) goto fail;
    }
    struct NamedCommand *entry = sprite_name_slot(added_ensigns, &num_added_ensigns, MAX_CUSTOM_ENSIGNS, name);
    if (!entry) goto fail;
    struct CustomEnsignData *data = &custom_ensign_data[entry->num];
    free(data->zip_path);
    for (int i = 0; i < data->file_count; ++i)
        free(data->files[i]);
    free(data->files);
    *data = replacement;
    return 1;

fail:
    if (replacement.files)
        for (int i = 0; i < count; ++i)
            free(replacement.files[i]);
    free(replacement.files);
    free(replacement.zip_path);
    WARNLOG("Unable to register custom ensign '%s'", name);
    return 0;
}

static TbBool process_ensign(const char *path, unzFile zip, VALUE *root)
{
    TbBool ret_ok = true;

    for (int i = 0; i < value_array_size(root); i++)
    {
        VALUE *val =value_array_get(root, i);

        if (!process_ensign_from_list(path, zip, i, val))
        {
            ret_ok = false;
        }
    }

    return ret_ok;
}

static TbBool load_custom_ensign_data(struct TbSpriteSheet *sheet, struct CustomEnsignData *data, const uint8_t *conversion_table)
{
    if (sheet == NULL ||
        data == NULL ||
        data->zip_path == NULL ||
        data->files == NULL ||
        data->file_count <= 0)
    {
        return false;
    }

    unzFile zip = fastUnzOpen(data->zip_path);

    if (zip == NULL)
    {
        ERRORLOG("Unable to open custom ensign ZIP '%s'",data->zip_path);
        return false;
    }

    if (UNZ_OK != fastUnzConstructCache(zip))
    {
        unzClose(zip);
        return false;
    }

    const int start = num_sprites(sheet);
    int appended = 0;
    TbBool ok = true;
    for (int i = 0; i < data->file_count; ++i)
    {
        if (!append_zip_frame(zip, data->zip_path, data->files[i], sheet, conversion_table, &appended))
        {
            discard_appended_sprites(sheet, appended);
            ok = false;
            break;
        }
    }
    fastUnzClearCache();
    unzClose(zip);
    if (ok) data->sheet_index = start;
    return ok;
}

struct TbSpriteSheet *load_custom_ensigns_into_sheet(struct TbSpriteSheet *sheet, const unsigned char *palette)
{
    for (int i = 0; i < num_added_ensigns; ++i)
        custom_ensign_data[i].sheet_index = -1;
    if (!sheet || !palette) return sheet;

    const uint8_t *conversion_table =
        create_rgb_to_pal_table(palette);

    if (conversion_table == NULL)
    {
        ERRORLOG("Unable to load custom ensign , failed to process palette");
        return sheet;
    }

    for (int i = 0; i < num_added_ensigns; i++)
    {
        int ensign_id = added_ensigns[i].num;

        if (ensign_id < 0 || ensign_id >= MAX_CUSTOM_ENSIGNS)
        {
            continue;
        }

        if (!load_custom_ensign_data(sheet, &custom_ensign_data[ensign_id], conversion_table))
            WARNLOG("Unable to load custom ensign '%s'", added_ensigns[i].name);
    }

    free((void *)conversion_table);

    return sheet;
}

short get_ensign_id(const char *name)
{
    if (name == NULL || name[0] == '\0')    
        return -1;
    
    char *end;
    long value = strtol(name, &end, 10);

    if (end != name && *end == '\0')
    {
        if (value >= 0 && value < MAX_CUSTOM_ENSIGNS)
        {
            return (short)value;
        }

        return -1;
    }

    struct NamedCommand key = {
        name,
        0
    };

    struct NamedCommand *val =
        bsearch(
            &key,
            added_ensigns,
            num_added_ensigns,
            sizeof(added_ensigns[0]),
            &cmp_named_command);

    if (val != NULL)
    {
        return (short)val->num;
    }

    return -1;
}

const struct TbSprite *get_custom_ensign_sprite(
    struct TbSpriteSheet *sheet,
    short ensign_id,
    int frame)
{
    if (ensign_id < 0 || ensign_id >= num_added_ensigns)
        return &bad_icon;

    struct CustomEnsignData *data = &custom_ensign_data[ensign_id];

    if (data->sheet_index < 0 || frame < 0 || frame >= data->file_count)
        return &bad_icon;

    const struct TbSprite *spr = get_sprite(sheet, data->sheet_index + frame);
    return spr ? spr : &bad_icon;
}

int get_custom_icon_frame_count(short icon_idx)
{
    int frame_idx = icon_idx - GUI_PANEL_SPRITES_COUNT;
    if (frame_idx >= 0 && frame_idx < GUI_PANEL_SPRITES_NEW) {
        return added_icon_frame_count[frame_idx];
    }
    return 0;
}

static TbBool process_lens_overlay(const char *path, unzFile zip, VALUE *root)
{
    int array_size = value_array_size(root);
    TbBool ret_ok = true;
    for (int i = 0; i < array_size; i++)
    {
        VALUE *val = value_array_get(root, i);
        if (!process_lens_overlay_from_list(path, zip, i, val))
        {
            ret_ok = false;
            continue;
        }
    }
    return ret_ok;
}

static int process_lens_mist_from_list(const char *path, unzFile zip, int idx, VALUE *root)
{
    VALUE *val;

    val = value_dict_get(root, "name");
    if (val == NULL)
    {
        WARNLOG("Invalid lens mist %s/mists.json[%d]: no \"name\" key", path, idx);
        return 0;
    }
    const char *name = value_string(val);
    SYNCDBG(2, "found lens mist: '%s/%s'", path, name);

    VALUE *file_value = value_dict_get(root, "file");
    if (file_value == NULL)
    {
        WARNLOG("Invalid lens mist %s/mists.json[%d]: no \"file\" key", path, idx);
        return 0;
    }

    const char *file = NULL;
    if (value_type(file_value) == VALUE_STRING)
    {
        file = value_string(file_value);
    }
    else if (value_type(file_value) == VALUE_ARRAY && value_array_size(file_value) > 0)
    {
        file = value_string(value_array_get(file_value, 0));
    }
    else
    {
        WARNLOG("Invalid lens mist %s/mists.json[%d]: invalid \"file\" value", path, idx);
        return 0;
    }

    if (fastUnzLocateFile(zip, file, 0))
    {
        WARNLOG("File '%s' not found in '%s'", file, path);
        return 0;
    }

    unz_file_info64 zip_info = {0};
    if (UNZ_OK != unzGetCurrentFileInfo64(zip, &zip_info, NULL, 0, NULL, 0, NULL, 0))
    {
        WARNLOG("Failed to get file info for '%s' in '%s'", file, path);
        return 0;
    }

    if (UNZ_OK != unzOpenCurrentFile(zip))
    {
        return 0;
    }

    unsigned char *mist_data = NULL;
    const size_t mist_size = 256 * 256;

    // Try PNG format first
    if (zip_info.uncompressed_size != mist_size)
    {
        // Not RAW format, try PNG
        int width, height;
        mist_data = decode_png_to_indexed_no_palette(zip, file, path, &width, &height, &zip_info);
        if (mist_data == NULL)
        {
            // Already closed by decode function on failure
            return 0;
        }

        // Validate mist dimensions (must be 256x256)
        if (width != 256 || height != 256)
        {
            WARNLOG("Invalid mist dimensions for '%s' in '%s': expected 256x256, got %dx%d", 
                    file, path, width, height);
            free(mist_data);
            return 0;
        }

        SYNCDBG(7, "Loaded PNG mist '%s' from '%s'", file, path);
    }
    else
    {
        // RAW format (256x256 = 65536 bytes)
        mist_data = malloc(mist_size);
        if (mist_data == NULL)
        {
            ERRORLOG("Failed to allocate memory for mist data");
            unzCloseCurrentFile(zip);
            return 0;
        }

        if (unzReadCurrentFile(zip, mist_data, mist_size) != mist_size)
        {
            WARNLOG("Failed to read mist file '%s' from '%s'", file, path);
            free(mist_data);
            unzCloseCurrentFile(zip);
            return 0;
        }

        unzCloseCurrentFile(zip);
        SYNCDBG(7, "Loaded RAW mist '%s' from '%s'", file, path);
    }

    // Check if mist with this name already exists
    struct LensMistData *existing = NULL;
    for (int i = 0; i < num_added_lens_mists; i++)
    {
        if (strcasecmp(added_lens_mists[i].name, name) == 0)
        {
            existing = &added_lens_mists[i];
            break;
        }
    }

    if (existing)
    {
        // Override existing mist
        free(existing->data);
        existing->data = mist_data;
        JUSTLOG("Overriding lens mist '%s/%s'", path, name);
    }
    else
    {
        // Add new mist
        if (num_added_lens_mists >= MAX_LENS_MISTS)
        {
            ERRORLOG("Too many lens mists (max %d)", MAX_LENS_MISTS);
            free(mist_data);
            return 0;
        }

        added_lens_mists[num_added_lens_mists].name = strdup(name);
        added_lens_mists[num_added_lens_mists].data = mist_data;
        num_added_lens_mists++;
        SYNCDBG(8, "Added lens mist '%s' (256x256)", name);
    }

    return 1;
}

static TbBool process_lens_mist(const char *path, unzFile zip, VALUE *root)
{
    TbBool ret_ok = true;
    for (int i = 0; i < value_array_size(root); i++)
    {
        VALUE *val = value_array_get(root, i);
        if (!process_lens_mist_from_list(path, zip, i, val))
        {
            ret_ok = false;
            continue;
        }
    }
    return ret_ok;
}

static TbBool process_icon(const char *path, unzFile zip, VALUE *root)
{
    TbBool ret_ok = true;
    for (int i = 0; i < value_array_size(root); i++)
    {
        VALUE *val = value_array_get(root, i);
        if (!process_icon_from_list(path, zip, i, val))
        {
            ret_ok = false;
            continue;
        }
    }

    return ret_ok;
}

static TbBool process_sprite(const char *path, unzFile zip, VALUE *root)
{
    if (frame_check < 0) frame_check = getenv("KFX_PERF_CHECK") != NULL;
    frames_begin(path, root);
    TbBool ret_ok = true;
    for (int i = 0; i < value_array_size(root); i++)
    {
        VALUE *val = value_array_get(root, i);
        if (!process_sprite_from_list(path, zip, i, val))
        {
            ret_ok = false;
            continue;
        }
    }

    if (frame_check) JUSTLOG("Frame check: %d %016llx", next_free_sprite, (unsigned long long)frame_digest);
    if (ret_ok) frames_remember();
    frames_end();
    return ret_ok;
}

static TbBool process_sheet(const char *path, unzFile zip, VALUE *root, void *data)
{

    JUSTLOG("inside process_sheet");
    struct SheetLoadContext *context = data;
    struct TbSpriteSheet* sheet = context->sheet;
    TbBool ret_ok = true;

    for (int i = 0; i < value_array_size(root); i++)
    {
        VALUE *val = value_array_get(root, i);

        if (!process_sheet_from_list(path, zip, i, val, sheet, context->conversion_table))
        {            
            JUSTLOG("process_sheet_from_list failed");
            ret_ok = false;
            continue;
        }
    }

    return ret_ok;
}

static TbBool add_custom_sprite(const char *path)
{
    return add_custom_json(path, "sprites.json", &process_sprite);
}

int32_t get_icon_id(const char *name)
{
    int32_t ret = atoi(name);
    struct NamedCommand key = {name, 0};

    if (ret != 0)
        return ret;

    struct NamedCommand *val = bsearch(&key, added_icons, num_added_icons, sizeof(added_icons[0]),
                                       &cmp_named_command);
    if (val)
        return val->num;

    if (0 == strcmp(name, "0"))
        return 0;

    return bad_icon_id; // -1 is used by SPELLBOOK_POSS etc
}

int32_t get_anim_id(const char *name, struct ObjectConfigStats *objst)
{
    int32_t ret = atoi(name);
    struct NamedCommand key = {name, 0};

    if (ret > 0)
        return ret;

    struct NamedCommand *val = bsearch(&key, added_sprites, num_added_sprite, sizeof(added_sprites[0]),
                                       &cmp_named_command);
    if (val)
        return val->num;

    if (0 == strcmp(name, "0"))
        return 0;

    if (strrchr(name, ':') != NULL)
    {
        char *name2 = strdup(name);
        char *P = strchr(name2, ':');
        *P = 0; // removing :
        P++;
        key.name = name2;

        val = bsearch(&key, added_sprites, num_added_sprite, sizeof(added_sprites[0]),
                      &cmp_named_command);
        if (!val)
        {
            ERRORLOG("Unable to find sprite %s", name);
            free(name2);
            return 0;
        }
        if (0 == strcmp(P, "NORTH"))
        {
            objst->rotation_flag = 0;
        }
        else if (0 == strcmp(P, "NORTHEAST"))
        {
            objst->rotation_flag = 1;
        }
        else if (0 == strcmp(P, "EAST"))
        {
            objst->rotation_flag = 2;
        }
        else if (0 == strcmp(P, "SOUTHEAST"))
        {
            objst->rotation_flag = 3;
        }
        else if (0 == strcmp(P, "SOUTH"))
        {
            objst->rotation_flag = 4;
        }
        else if (0 == strcmp(P, "SOUTHWEST"))
        {
            objst->rotation_flag = 5;
        }
        else if (0 == strcmp(P, "WEST"))
        {
            objst->rotation_flag = 6;
        }
        else if (0 == strcmp(P, "NORTHWEST"))
        {
            objst->rotation_flag = 7;
        }
        else
        {
            ERRORLOG("Unexpected Anim direction: %s", P);
        }

        free(name2);
        return val->num;
    }
    return 0;
}

int32_t get_anim_id_(const char* word_buf)
{
    struct ObjectConfigStats obj_tmp;
    return get_anim_id(word_buf, &obj_tmp);
}

const struct TbSprite *get_button_sprite_for_player(short sprite_idx, PlayerNumber plyr_idx)
{
    return get_button_sprite(get_player_colored_button_sprite_idx(sprite_idx, plyr_idx));
}

const struct TbSprite *get_button_sprite(short sprite_idx)
{
    if ((sprite_idx >= 0) && (sprite_idx < GUI_BUTTON_SPRITES_COUNT)) {
        return get_sprite(button_sprites, sprite_idx);
    }
    sprite_idx -= GUI_PANEL_SPRITES_COUNT;
    if ((sprite_idx >= 0) && (sprite_idx < num_sprites(custom_sprites))) {
        return get_sprite(custom_sprites, sprite_idx);
    }
    return &bad_icon;
}

const struct TbSprite *get_frontend_sprite(short sprite_idx)
{
    if ((sprite_idx >= 0) && (sprite_idx < num_sprites(frontend_sprite))) {
        return get_sprite(frontend_sprite, sprite_idx);
    }
    sprite_idx -= GUI_PANEL_SPRITES_COUNT;
    if ((sprite_idx >= 0) && (sprite_idx < num_sprites(custom_sprites))) {
        return get_sprite(custom_sprites, sprite_idx);
    }
    return &bad_icon;
}

const struct TbSprite *get_new_icon_sprite(short sprite_idx)
{
    sprite_idx -= GUI_PANEL_SPRITES_COUNT;
    if ((sprite_idx >= 0) && (sprite_idx < num_sprites(custom_sprites))) {
        return get_sprite(custom_sprites, sprite_idx);
    }
    return &bad_icon;
}

const struct TbSprite *get_panel_sprite(short sprite_idx)
{
    if ((sprite_idx >= 0) && (sprite_idx < num_sprites(gui_panel_sprites))) {
        return get_sprite(gui_panel_sprites, sprite_idx);
    }
    sprite_idx -= GUI_PANEL_SPRITES_COUNT;
    if ((sprite_idx >= 0) && (sprite_idx < num_sprites(custom_sprites))) {
        return get_sprite(custom_sprites, sprite_idx);
    }
    return &bad_icon;
}

int is_custom_icon(short icon_idx)
{
    icon_idx -= GUI_PANEL_SPRITES_COUNT;
    return (icon_idx >= 0) && (icon_idx < num_sprites(custom_sprites));
}

const struct LensOverlayData* get_lens_overlay_data(const char *name)
{
    if (name == NULL || name[0] == '\0')
        return NULL;

    for (int i = 0; i < num_added_lens_overlays; i++)
    {
        if (strcasecmp(added_lens_overlays[i].name, name) == 0)
        {
            return &added_lens_overlays[i];
        }
    }
    return NULL;
}

const struct LensMistData* get_lens_mist_data(const char *name)
{
    if (name == NULL || name[0] == '\0')
        return NULL;

    for (int i = 0; i < num_added_lens_mists; i++)
    {
        if (strcasecmp(added_lens_mists[i].name, name) == 0)
        {
            return &added_lens_mists[i];
        }
    }
    return NULL;
}

/** Endless worlds: icons kept in the program as PNG files (world_fill.c), added as an icons.json entry would add them:
 *  the name for the first, the others right after it (a greyed button is the next icon). Returns the first icon. */
int custom_sprites_add_builtin_icon(const char *name, const unsigned char *const pngs[], const unsigned int lengths[], int count)
{
    if (!name || !*name || !pngs || !lengths || count <= 0 || count > GUI_PANEL_SPRITES_NEW - next_free_icon)
        return 0;
    for (int i = 0; i < count; i++)
    {
        mem_png_at = pngs[i];
        mem_png_left = lengths[i];
        const TbBool added = read_png_to_sheet(NULL, "(built in)", name, custom_sprites, NULL);
        mem_png_at = NULL;
        mem_png_left = 0;
        if (!added)
        {
            discard_appended_sprites(custom_sprites, i);
            return 0;
        }
    }
    return publish_icon(name, count, 1);
}
