/** @file dm_maps.c
 * Endless Keeper: sample once on the host. The preview and generator share that immutable terrain.
 */
#include "pre_inc.h"
#include "dm_lobby.h"
#include "world_gen.h"
#include "slab_data.h"
#include "config.h"
#include <stdlib.h>
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
#include "post_inc.h"

static void install_board(const struct DmBoard *board, const char *map, uint32_t seed)
{
    struct DmRoster *r = &dm_room.roster;
    dm_room.board = *board;
    r->seed = seed;
    if (map) r->map_type = DmMapCustom;
    else if (r->map_type != DmMapSeed) r->map_type = DmMapProcedural;
    snprintf(r->map, sizeof(r->map), "%s", map ? map : "");
    for (int i = 0; i < r->count; ++i)
        r->member[i].spot = r->member[i].order = 0;
    dm_changed(true);
}

TbBool dm_generate_board(int side, int biome, uint32_t seed)
{
    if (!dm_room.host || dm_room.loading || side < DmMinSide || side > DmMaxSide ||
        biome < 0 || biome > WgB_COUNT) return false;
    struct DmBoard b = { .side = side, .biome = biome };
    wg_dm_generate(&b,seed);
    install_board(&b, NULL, seed);
    return true;
}

/* Community maps supply terrain and starting locations, never scripts or executable content.
 * Read unpacked square KeeperFX .slb files and compact chunk grids in multiplayer packs. */
static struct MapEntry {
    struct DmMapInfo info;
    char path[512];
} catalog[DmMapLimit];

/* A downloaded board has already been sealed by the host. Its file is
 * data only. In particular no host string ever becomes a local path. */
struct SavedBoard {
    char version[4], title[64];
    struct DmMapMetadata meta;
    uint32_t checksum;
    struct DmBoard board;
};
static const char *const map_folders[DmFavorites] = {
    "multiplayer/classic", "multiplayer/community", "multiplayer/developer"
};
static uint32_t board_id(const struct DmBoard *b)
{
    return SDL_crc32(0,b,sizeof(*b));
}

static TbBool valid_field(const char *text, size_t capacity)
{
    if (text[capacity-1]) return false;
    while (*text) {
        Uint32 cp = SDL_StepUTF8(&text,NULL);
        if (cp < 32 || cp == 127 || cp == 0xfffd) return false;
    }
    return true;
}

TbBool dm_valid_metadata(const struct DmMapMetadata *m)
{
#define FIELD_OK(s) valid_field(s,sizeof(s))
    if (!FIELD_OK(m->author) || !FIELD_OK(m->version) || !FIELD_OK(m->created) ||
        !FIELD_OK(m->updated) || !FIELD_OK(m->description)) return false;
    for (int i = 0; i < DmSeatLimit; ++i)
        if (m->start_colour[i] > DmFamilies) return false;
    for (int i = 0; i < DmMapLanguages; ++i)
        if (!FIELD_OK(m->translation[i].code) || !FIELD_OK(m->translation[i].text)) return false;
#undef FIELD_OK
    return true;
}

const char *dm_map_description(const struct DmMapMetadata *meta, const char *language)
{
    for (int i = 0; i < DmMapLanguages; ++i)
        if (meta->translation[i].text[0] && !SDL_strcasecmp(meta->translation[i].code,language))
            return meta->translation[i].text;
    return meta->description;
}

static void read_lof(const char *path, struct DmMapInfo *info)
{
    char lof[512], line[1024];
    const int stem = (int)(strrchr(path,'.')-path);
    if (snprintf(lof,sizeof(lof),"%.*s.lof",stem,path) >= (int)sizeof(lof)) return;
    FILE *f = fopen(lof,"rb");
    if (!f) return;
    struct DmMapMetadata *m = &info->meta;
    int translations = 0;
    for (int row = 0; row < 256 && fgets(line,sizeof(line),f); ++row) {
        char *key = line+strspn(line," \t");
        char *eq = strchr(key,'=');
        if (!eq || *key == ';') continue;
        *eq++ = 0;
        key[strcspn(key," \t")] = 0;
        char *value = eq+strspn(eq," \t");
        size_t n = strcspn(value,"\r\n");
        while (n && (value[n-1] == ' ' || value[n-1] == '\t')) --n;
        value[n] = 0;
        if (!n || !SDL_strcasecmp(value,"NO") || !valid_field(value,n+1)) continue;
#define READ_FIELD(k,s) if (!SDL_strcasecmp(key,k)) SDL_utf8strlcpy(s,value,sizeof(s))
        READ_FIELD("NAME_TEXT",info->name);
        else READ_FIELD("AUTHOR",m->author);
        else READ_FIELD("VERSION",m->version);
        else READ_FIELD("DATE",m->created);
        else READ_FIELD("UPDATED",m->updated);
        else READ_FIELD("DESCRIPTION",m->description);
        else if (!SDL_strncasecmp(key,"DESCRIPTION_",12) && strlen(key+12) == 3 && translations < DmMapLanguages) {
            SDL_strlcpy(m->translation[translations].code,key+12,4);
            SDL_utf8strlcpy(m->translation[translations].text,value,sizeof(m->translation[0].text));
            ++translations;
        }
#undef READ_FIELD
    }
    fclose(f);
}

/* Each .own byte is a subtile. Sample the original Heart centre before
 * Deathmatch moves it to a chunk centre. Never use this to assign seats. */
static void read_owners(const char *path, int side, const int *centres, int count, struct DmMapMetadata *meta)
{
    char own[512];
    const int stem = (int)(strrchr(path,'.')-path);
    if (snprintf(own,sizeof(own),"%.*s.own",stem,path) >= (int)sizeof(own)) return;
    FILE *f = fopen(own,"rb");
    if (!f) return;
    const int pitch = 3*side+1;
    // KeeperFX IDs are red, blue, green, yellow, heroes, neutral, purple, black, orange.
    static const uint8_t colours[] = {1,2,3,4,8,0,5,6,7};
    if (fseek(f,0,SEEK_END) == 0 && ftell(f) == pitch*pitch) {
        for (int i = 0; i < count; ++i) {
            const int x = centres[i]%side, y = centres[i]/side;
            if (fseek(f,(3*y+1)*pitch+3*x+1,SEEK_SET) != 0) break;
            int owner = fgetc(f);
            if (owner >= 0 && owner < (int)sizeof(colours)) meta->start_colour[i] = colours[owner];
        }
    }
    fclose(f);
}

static int maps;
static TbBool read_map(const char *path, struct DmBoard *b, struct DmMapInfo *info)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    memset(b, 0, sizeof(*b));
    if (!SDL_strcasecmp(strrchr(path,'.'), ".dmboard")) {
        struct SavedBoard saved;
        const TbBool ok = fread(&saved,sizeof(saved),1,f) == 1 && fgetc(f) == EOF &&
            !memcmp(saved.version,"DMB1",4) && saved.title[0] && valid_field(saved.title,sizeof(saved.title)) &&
            dm_valid_metadata(&saved.meta) &&
            !saved.board.inset && dm_valid_board(&saved.board) && saved.checksum == board_id(&saved.board);
        fclose(f);
        if (!ok) return false;
        *b = saved.board;
        if (info) {
            SDL_strlcpy(info->name,saved.title,sizeof(info->name));
            info->meta = saved.meta;
        }
        return true;
    }
    if (SDL_strcasecmp(strrchr(path,'.'), ".dmap") == 0) {
        char line[32];
        int y = 0;
        while (fgets(line,sizeof(line),f)) {
            const int n = (int)strcspn(line,"\r\n");
            if (n < 4 || n > DmMaxSide/WG_CHUNK || y >= n || (y && n*WG_CHUNK != b->side)) goto bad;
            b->side = n*WG_CHUNK;
            for (int x = 0; x < n; ++x) {
                const char *keys = "#gG*.pHL~i";
                const uint8_t values[] = {WgS_Rock,WgS_Gold,WgS_DenseGold,WgS_Gems,WgS_Earth,
                    WgS_Path,WgS_Earth,WgS_Lava,WgS_Water,WgS_Ice};
                const char *key = strchr(keys,line[x]);
                if (!key) goto bad;
                if (line[x] == 'H') {
                    if (b->count == DmSeatLimit) goto bad;
                    b->x[b->count] = x;
                    b->y[b->count++] = y;
                }
                for (int j = 0; j < WG_CHUNK; ++j)
                    memset(&b->ground[(y*WG_CHUNK+j)*b->side+x*WG_CHUNK],values[key-keys],WG_CHUNK);
            }
            ++y;
        }
        if (y*WG_CHUNK != b->side) goto bad;
    } else {
        uint8_t data[DmMaxSide*DmMaxSide*2];
        size_t len = fread(data,1,sizeof(data),f);
        if (fgetc(f) != EOF) goto bad;
        int side = 32;
        while (side <= DmMaxSide && (size_t)side*side*2 < len) ++side;
        if (side > DmMaxSide || (size_t)side*side*2 != len) goto bad;
        b->side = ((side+15)/16)*16;
        const int pad = (b->side-side)/2;
        int centres[DmSeatLimit];
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) {
                const int i = 2*(y*side+x);
                const int kind = data[i] + 256*data[i+1];
                int tile = WgS_Earth;
                switch (kind) {
                case SlbT_ROCK: tile = WgS_Rock; break;
                case SlbT_ENTRANCE: tile = WgS_Portal; break;
                case SlbT_GOLD: tile = WgS_Gold; break;
                case SlbT_DENSEGOLD: tile = WgS_DenseGold; break;
                case SlbT_GEMS: tile = WgS_Gems; break;
                case SlbT_WATER: tile = WgS_Water; break;
                case SlbT_LAVA: tile = WgS_Lava; break;
                case SlbT_PATH: case SlbT_CLAIMED: tile = WgS_Path; break;
                case SlbT_DUNGHEART:
                    if (x && y && x+1 < side && y+1 < side &&
                        data[i-2] == kind && data[i+2] == kind && data[i-2*side] == kind && data[i+2*side] == kind) {
                        int cx = (x+pad)/16, cy = (y+pad)/16;
                        for (int j = 0; j < b->count; ++j)
                            if (b->x[j] == cx && b->y[j] == cy) goto bad;
                        if (b->count == DmSeatLimit) goto bad;
                        centres[b->count] = y*side+x;
                        b->x[b->count] = cx;
                        b->y[b->count++] = cy;
                    }
                    break;
                }
                b->ground[(y+pad)*b->side+x+pad] = tile;
            }
        if (info && b->count) read_owners(path,side,centres,b->count,&info->meta);
    }
    fclose(f);
    if (b->count < 2) return false;
    if (info) read_lof(path,info);
    wg_dm_border(b, SDL_crc32(0,b->ground,b->side*b->side));
    return true;
bad:
    fclose(f);
    return false;
}

static int map_group(const char *folder, const char *file)
{
    if (!SDL_strcasecmp(folder,"classic") || !SDL_strcasecmp(folder,"original")) return DmClassicMaps;
    if (!SDL_strcasecmp(folder,"developer")) return DmDeveloperMaps;
    /* Older installs put the two bundled levels in the general pack. */
    if (!SDL_strcasecmp(folder,"deathmatch") && (!SDL_strcasecmp(file,"The Crucible.dmap") ||
        !SDL_strcasecmp(file,"The Crossing.dmap"))) return DmDeveloperMaps;
    return DmCommunityMaps;
}

static SDL_EnumerationResult scan_maps(void *folder, const char *dir, const char *file)
{
    char path[512];
    if (maps == DmMapLimit) return SDL_ENUM_SUCCESS;
    if (file[0] == '.' || snprintf(path,sizeof(path),"%s%s",dir,file) >= (int)sizeof(path)) return SDL_ENUM_CONTINUE;
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path,&info)) return SDL_ENUM_CONTINUE;
    const char *ext = strrchr(file,'.');
    if (info.type == SDL_PATHTYPE_DIRECTORY && !folder)
        SDL_EnumerateDirectory(path,scan_maps,(void *)file);
    else if (info.type == SDL_PATHTYPE_FILE && ext && (!SDL_strcasecmp(ext,".dmap") ||
        !SDL_strcasecmp(ext,".slb") || !SDL_strcasecmp(ext,".dmboard"))) {
        struct DmBoard board;
        struct MapEntry *entry = &catalog[maps];
        struct DmMapInfo *m = &entry->info;
        *m = (struct DmMapInfo){0};
        SDL_utf8strlcpy(m->name,file,min(sizeof(m->name),(size_t)(ext-file)+1));
        if (read_map(path,&board,m)) {
            m->players = board.count;
            m->group = map_group(folder ? (const char *)folder : "",file);
            m->checksum = board_id(&board);
            for (int i = 0; i < maps; ++i) {
                const struct DmMapInfo *other = &catalog[i].info;
                if (m->checksum == other->checksum && m->group == other->group && !strcmp(m->name,other->name)) {
                    // Prefer the current pack's metadata over an old bundled copy.
                    if (folder && !SDL_strcasecmp(folder,"developer")) {
                        catalog[i].info = *m;
                        SDL_strlcpy(catalog[i].path,path,sizeof(catalog[i].path));
                    }
                    return SDL_ENUM_CONTINUE;
                }
            }
            SDL_strlcpy(entry->path,path,sizeof(entry->path));
            ++maps;
        }
    }
    return SDL_ENUM_CONTINUE;
}

/* Favorites are local to the profile. Preserve entries from temporarily
 * uninstalled packs across edits and directory enumeration changes. */
struct Favorite { uint32_t group, checksum, title; };
static struct Favorite favorites[DmMapLimit];
static int favorite_count;

static int favorite_index(const struct DmMapInfo *m)
{
    for (int i = 0; i < favorite_count; ++i)
        if (favorites[i].group == m->group && favorites[i].checksum == m->checksum &&
            favorites[i].title == SDL_crc32(0,m->name,strlen(m->name))) return i;
    return -1;
}

static void load_favorites(void)
{
    char path[DISKPATH_SIZE];
    FILE *f = fopen(save_folder_file("deathmatch-favorites.bin",path,sizeof(path)),"rb");
    favorite_count = f ? (int)fread(favorites,sizeof(favorites[0]),DmMapLimit,f) : 0;
    if (f) fclose(f);
    for (int i = 0; i < maps; ++i)
        catalog[i].info.favorite = favorite_index(&catalog[i].info) >= 0;
}

TbBool dm_toggle_favorite(int i)
{
    if (!dm_room.host || i < 0 || i >= maps) return false;
    const struct DmMapInfo *m = &catalog[i].info;
    const int pos = favorite_index(m);
    if (pos >= 0) favorites[pos] = favorites[--favorite_count];
    else if (favorite_count < DmMapLimit) favorites[favorite_count++] =
        (struct Favorite){m->group,m->checksum,SDL_crc32(0,m->name,strlen(m->name))};
    else return false;
    char path[DISKPATH_SIZE], temp[DISKPATH_SIZE];
    save_folder_file("deathmatch-favorites.bin",path,sizeof(path));
    save_folder_file("deathmatch-favorites.tmp",temp,sizeof(temp));
    const TbBool ok = SDL_SaveFile(temp,favorites,favorite_count*sizeof(favorites[0])) && SDL_RenamePath(temp,path);
    load_favorites();
    return ok;
}

int dm_list_maps(void)
{
    maps = 0;
    SDL_EnumerateDirectory("multiplayer",scan_maps,NULL);
    load_favorites();
    return maps;
}

/* Only create empty pack directories on an explicit visit to Select map.
 * A match can still use existing packs on a read-only installation. */
int dm_browse_maps(void)
{
    SDL_CreateDirectory(map_folders[DmCommunityMaps]);
    SDL_CreateDirectory(map_folders[DmDeveloperMaps]);
    return dm_list_maps();
}

const struct DmMapInfo *dm_map_info(int i)
{
    return i >= 0 && i < maps ? &catalog[i].info : NULL;
}

TbBool dm_read_board(int i, struct DmBoard *board)
{
    return i >= 0 && i < maps && read_map(catalog[i].path,board,NULL) && board_id(board) == catalog[i].info.checksum;
}

TbBool dm_select_map(int i)
{
    struct DmBoard board;
    if (!dm_room.host || dm_room.loading || !dm_read_board(i,&board) ||
        board.count < dm_room.roster.count) return false;
    dm_room.map_group = catalog[i].info.group;
    dm_room.map_meta = catalog[i].info.meta;
    install_board(&board,catalog[i].info.name,dm_room.roster.seed);
    return true;
}

static void map_key(char *key, size_t size, unsigned group, unsigned checksum, const char *name)
{
    snprintf(key,size,"@%u-%08x-%08x",group,checksum,(unsigned)SDL_crc32(0,name,strlen(name)));
}

void dm_map_key(char *key, size_t size)
{
    map_key(key,size,dm_room.map_group,board_id(&dm_room.board),dm_room.roster.map);
}

TbBool dm_restore_map(const char *saved)
{
    dm_list_maps();
    for (int i = 0; i < maps; ++i) {
        const struct MapEntry *entry = &catalog[i];
        char key[32];
        map_key(key,sizeof(key),entry->info.group,entry->info.checksum,entry->info.name);
        /* Settings written before the picker used the filename stem. */
        const char *file = SDL_strrchr(entry->path,'/');
        const char *back = SDL_strrchr(entry->path,'\\');
        if (!file || (back && back > file)) file = back;
        file = file ? file+1 : entry->path;
        size_t n = (size_t)(strrchr(file,'.')-file);
        if ((!strcmp(key,saved) || (strlen(saved) == n && !strncmp(file,saved,n))) && dm_select_map(i)) return true;
    }
    return false;
}

TbBool dm_store_received_map(void)
{
    const struct DmBoard *b = &dm_room.board;
    const int group = dm_room.map_group;
    if (dm_room.host || group < 0 || group >= DmFavorites || dm_room.roster.map_type != DmMapCustom ||
        b->inset || !dm_valid_board(b)) return false;
    const uint32_t crc = board_id(b);
    dm_list_maps();
    for (int i = 0; i < maps; ++i)
        if (catalog[i].info.group == group && catalog[i].info.checksum == crc) return false;
    const char *folder = map_folders[group];
    char path[128], temp[128];
    snprintf(path,sizeof(path),"%s/arena-%08x.dmboard",folder,(unsigned)crc);
    snprintf(temp,sizeof(temp),"%s/arena-%08x.tmp",folder,(unsigned)crc);
    struct SavedBoard saved = { .version = {'D','M','B','1'}, .checksum = crc, .board = *b };
    saved.meta = dm_room.map_meta;
    SDL_strlcpy(saved.title,dm_room.roster.map,sizeof(saved.title));
    SDL_PathInfo existing;
    if (SDL_GetPathInfo(path,&existing)) return false;
    if (!SDL_CreateDirectory(folder) || !SDL_SaveFile(temp,&saved,sizeof(saved)) || !SDL_RenamePath(temp,path)) {
        WARNLOG("Deathmatch: could not save received map: %s",SDL_GetError());
        return false;
    }
    SYNCLOG("Deathmatch: saved verified map to %s",path);
    return true;
}

TbBool dm_default_board(void)
{
    const int count = dm_list_maps();
    for (int i = 0; i < count; ++i)
        if (catalog[i].info.group == DmDeveloperMaps && !SDL_strcasecmp(catalog[i].info.name,"The Crucible") &&
            dm_select_map(i)) return true;
    for (int i = 0; i < count; ++i)
        if (dm_select_map(i)) return true;
    return false;
}
