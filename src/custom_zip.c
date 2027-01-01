/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file custom_zip.c
 *     Shared helpers for reading named entries out of a level's mapNNNNN.zip
 *     bundle (custom sprites/icons/lenses, and custom sounds/speech).
 * @par Purpose:
 *     Factored out of custom_sprites.c so non-sprite consumers (sound_manager,
 *     gui_soundmsgs) don't need to depend on the sprite/icon/lens loading code
 *     just to read a single zip entry.
 * @par Comment:
 *     None.
 * @author   KeeperFX Team
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "custom_zip.h"
#include "bflib_basics.h"
#include "bflib_fileio.h"
#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <json.h>
#include <json-dom.h>
#include "post_inc.h"

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/*
 * Speedup zip stuff
 * We postulate only one zip file loaded at once
 */
static VALUE zip_cache_v;
static VALUE *zip_cache = &zip_cache_v;

/* Endless Keeper: a zip's cache can be held across several passes over that zip (load_file_sprites reads up to five
   json files out of each sprite zip, and each pass built the whole cache again: a tenth of a second of every sprite
   load). While held, building it again for the same zip keeps it, and clearing it waits for the release. */
static TbBool cache_held = false, held_cache_built = false;
static ZPOS64_T held_entries = 0;
static uLong held_comment_size = 0;

/* One immutable sprite archive per load. Each minizip handle, including
 * the PNG workers, gets a private cursor. This avoids a seek and many
 * tiny file reads per PNG. Large files and allocation failures use stdio. */
static struct {
    unsigned char *bytes;
    size_t size;
    char path[PATH_MAX];
} held_zip;

static voidpf ZCALLBACK sprite_open(voidpf opaque, const void *name, int mode)
{
    (void)opaque;
    (void)name;
    if ((mode & ZLIB_FILEFUNC_MODE_READWRITEFILTER) != ZLIB_FILEFUNC_MODE_READ)
        return NULL;
    return calloc(1, sizeof(size_t));
}

static uLong ZCALLBACK sprite_read(voidpf opaque, voidpf stream, void *buf, uLong size)
{
    (void)opaque;
    size_t *pos = stream;
    size_t left = held_zip.size - *pos;
    if (size > left) size = (uLong)left;
    if (size) memcpy(buf, held_zip.bytes + *pos, size);
    *pos += size;
    return size;
}

static ZPOS64_T ZCALLBACK sprite_tell(voidpf opaque, voidpf stream)
{
    (void)opaque;
    return *(size_t *)stream;
}

static long ZCALLBACK sprite_seek(voidpf opaque, voidpf stream, ZPOS64_T offset, int origin)
{
    (void)opaque;
    size_t *pos = stream, base;
    switch (origin) {
    case ZLIB_FILEFUNC_SEEK_SET: base = 0; break;
    case ZLIB_FILEFUNC_SEEK_CUR: base = *pos; break;
    case ZLIB_FILEFUNC_SEEK_END: base = held_zip.size; break;
    default: return -1;
    }
    if (offset <= held_zip.size - base)
        *pos = base + (size_t)offset;
    else if ((ZPOS64_T)0 - offset <= base)
        *pos = base - (size_t)((ZPOS64_T)0 - offset);
    else
        return -1;
    return 0;
}

static int ZCALLBACK sprite_close(voidpf opaque, voidpf stream)
{
    (void)opaque;
    free(stream);
    return 0;
}

static int ZCALLBACK sprite_error(voidpf opaque, voidpf stream)
{
    (void)opaque;
    (void)stream;
    return 0;
}

const unsigned char *fastUnzHeldBytes(const char *path, size_t *size)
{
    if (!held_zip.bytes || strcmp(path, held_zip.path) != 0) return NULL;
    *size = held_zip.size;
    return held_zip.bytes;
}

unzFile fastUnzOpen(const char *path)
{
    if (!held_zip.bytes || strcmp(path, held_zip.path) != 0)
        return unzOpen(path);
    zlib_filefunc64_def io = {0};
    io.zopen64_file = sprite_open;
    io.zread_file = sprite_read;
    io.ztell64_file = sprite_tell;
    io.zseek64_file = sprite_seek;
    io.zclose_file = sprite_close;
    io.zerror_file = sprite_error;
    return unzOpen2_64(path, &io);
}

void fastUnzHoldCache(const char *path)
{
    fastUnzReleaseCache();
    cache_held = true;
    const char *enable = getenv("KFX_FRAME_CACHE");
    if ((enable && !atoi(enable)) || strlen(path) >= sizeof(held_zip.path)) return;
    FILE *file = fopen(path, "rb");
    if (!file) return;
    long len = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    if (len > 0 && len <= 24L * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0) {
        unsigned char *bytes = malloc((size_t)len);
        if (bytes && fread(bytes, 1, (size_t)len, file) == (size_t)len && fgetc(file) == EOF && !ferror(file)) {
            held_zip.bytes = bytes;
            held_zip.size = (size_t)len;
            strcpy(held_zip.path, path);
        } else {
            free(bytes);
        }
    }
    fclose(file);
}

void fastUnzReleaseCache(void)
{
    cache_held = false;
    free(held_zip.bytes);
    held_zip.bytes = NULL;
    if (held_cache_built)
    {
        held_cache_built = false;
        value_fini(zip_cache);
    }
}

int fastUnzGetFilePos(const char *szFileName, unz64_file_pos *file_pos)
{
    char seek_for[PATH_MAX];
    size_t len = strlen(szFileName);
    if (len >= sizeof(seek_for)) return UNZ_END_OF_LIST_OF_FILE;
    memcpy(seek_for, szFileName, len + 1);
    make_lowercase(seek_for);
    VALUE *rec = value_dict_get(zip_cache, seek_for);
    if (rec == NULL)
        return UNZ_END_OF_LIST_OF_FILE;
    file_pos->pos_in_zip_directory = value_int64(value_array_get(rec, 0));
    file_pos->num_of_file = value_int64(value_array_get(rec, 1));
    return UNZ_OK;
}

int fastUnzLocateFile(unzFile zip, const char *szFileName, int iCaseSensitivity)
{
    unz64_file_pos file_pos;
    int err = fastUnzGetFilePos(szFileName, &file_pos);
    return err == UNZ_OK ? unzGoToFilePos64(zip, &file_pos) : err;
}

/*
 * Construct a cache for files.
 * Also if there is no indexFile just return instead
 * */
int fastUnzConstructCache(unzFile zip)
{
    char szCurrentFileName[PATH_MAX];
    unz_global_info64 info = {0};
    const TbBool have_info = (unzGetGlobalInfo64(zip, &info) == UNZ_OK);
    if (cache_held && held_cache_built)
    {
        if (have_info && (info.number_entry == held_entries) && (info.size_comment == held_comment_size))
            return UNZ_OK; /* the zip held: its cache is there */
        held_cache_built = false; /* another zip after all: built anew */
        value_fini(zip_cache);
    }
    if (value_type(zip_cache) != VALUE_NULL)
    {
        ERRORLOG("Zip cache is not clear!");
    }
    value_init_dict(zip_cache);

    for (int err = unzGoToFirstFile(zip);
         err == UNZ_OK;
         err = unzGoToNextFile(zip))
    {
        if (UNZ_OK != unzGetCurrentFileInfo64(zip, NULL,
                                              szCurrentFileName, sizeof(szCurrentFileName) - 1,
                                              NULL, 0, NULL, 0)
                )
        {
            continue;
        }
        szCurrentFileName[sizeof(szCurrentFileName) - 1] = 0;
        make_lowercase(szCurrentFileName);

        unz64_file_pos file_pos;
        unzGetFilePos64(zip, &file_pos);

        VALUE *rec = value_dict_add(zip_cache, szCurrentFileName);
        value_init_array(rec);
        value_init_int64(value_array_append(rec), file_pos.pos_in_zip_directory);
        value_init_int64(value_array_append(rec), file_pos.num_of_file);
    }
    if (cache_held)
    {
        held_cache_built = true;
        held_entries = have_info ? info.number_entry : 0;
        held_comment_size = have_info ? info.size_comment : 0;
    }
    return UNZ_OK;
}

int fastUnzClearCache()
{
    if (cache_held)
        return 0; /* kept for the next pass over the zip held */
    value_fini(zip_cache);
    return 0;
}

/* end of zip stuff */

TbBool read_map_zip_entry(LevelNumber lvnum, const char *entry_name, unsigned char **out_data, size_t *out_size)
{
    if ((out_data == NULL) || (out_size == NULL) || (entry_name == NULL))
    {
        return false;
    }
    *out_data = NULL;
    *out_size = 0;

    char *fname = prepare_file_fmtpath(get_level_fgroup(lvnum), "map%05lu.zip", lvnum);
    if (!LbFileExists(fname))
    {
        return false;
    }

    unzFile zip = unzOpen(fname);
    if (zip == NULL)
    {
        return false;
    }

    TbBool ok = false;
    if (UNZ_OK == fastUnzConstructCache(zip))
    {
        if (UNZ_OK == fastUnzLocateFile(zip, entry_name, 0))
        {
            unz_file_info64 zip_info = {0};
            if (UNZ_OK == unzGetCurrentFileInfo64(zip, &zip_info, NULL, 0, NULL, 0, NULL, 0))
            {
                if (zip_info.uncompressed_size > 32 * 1024 * 1024)
                {
                    WARNLOG("Zip entry too large: '%s' in '%s'", entry_name, fname);
                }
                else
                {
                    unsigned char *data = malloc((size_t)zip_info.uncompressed_size);
                    if (data != NULL)
                    {
                        if (UNZ_OK == unzOpenCurrentFile(zip))
                        {
                            if (unzReadCurrentFile(zip, data, zip_info.uncompressed_size) == (int)zip_info.uncompressed_size)
                            {
                                *out_data = data;
                                *out_size = (size_t)zip_info.uncompressed_size;
                                ok = true;
                            }
                            else
                            {
                                WARNLOG("Failed to read '%s' from '%s'", entry_name, fname);
                                free(data);
                            }
                            unzCloseCurrentFile(zip);
                        }
                        else
                        {
                            free(data);
                        }
                    }
                }
            }
        }
        fastUnzClearCache();
    }
    unzClose(zip);
    return ok;
}
