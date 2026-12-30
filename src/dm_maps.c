/** @file dm_maps.c
 * Endless Keeper: sample once on the host. The preview and generator share that immutable terrain.
 */
#include "pre_inc.h"
#include "dm_lobby.h"
#include "world_gen.h"
#include "slab_data.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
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
    wg_dm_generate(&b,seed,dm_resources(&dm_room.rules.generation));
    dm_room.map_key[0] = 0;
    dm_room.map_locks = 0;
    memset(&dm_room.credits,0,sizeof(dm_room.credits));
    install_board(&b, NULL, seed);
    return true;
}

/* Community maps supply terrain and starting locations, never scripts or executable content.
 * Read unpacked square KeeperFX .slb files and compact chunk grids in multiplayer packs. */
struct MapFile {
    struct DmMapInfo info;
    struct DmMapCredits credits;
    uint16_t locks;
    char path[512], stem[64], key[64];
};
static struct MapFile catalog[256];
static int maps;
static TbBool dm_pack(const char *path)
{
    return !SDL_strncasecmp(path,"multiplayer/deathmatch/",23) ||
           !SDL_strncasecmp(path,"multiplayer\\deathmatch\\",23);
}

static TbBool read_map(const char *path, struct DmBoard *b)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    memset(b, 0, sizeof(*b));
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
        const TbBool authored = dm_pack(path);
        int markers = 0;
        uint8_t density[DmMaxSide/WG_CHUNK][DmMaxSide/WG_CHUNK] = {0};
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
                case SlbT_BRIDGE: if (authored) tile = WgS_LavaBridge; break;
                case SlbT_PATH: tile = WgS_Path; break;
                case SlbT_CLAIMED: tile = authored ? DmHall : WgS_Path; break;
                case SlbT_BARRACKS_WALL: if (authored) tile = DmBanner; break;
                case SlbT_ENTRANCE_WALL: if (authored) tile = DmLantern; break;
                case SlbT_PRISON_WALL: if (authored) tile = DmFlag; break;
                case SlbT_WORKSHOP_WALL: if (authored) tile = DmBarrel; break;
                case SlbT_GRAVEYARD_WALL: if (authored) tile = DmGuardian; break;
                case SlbT_LAIR_WALL: if (authored) tile = DmCandle; break;
                /* Only DM packs opt into these placement symbols. Imported
                 * Classic rooms retain their existing terrain-only behaviour. */
                case SlbT_WALLTORCH: if (authored) tile = WgS_Wall; break;
                case SlbT_DOORWOOD1: case SlbT_DOORWOOD2:
                    if (authored) tile = WgS_DoorWood;
                    break;
                case SlbT_DOORBRACE1: case SlbT_DOORBRACE2:
                    if (authored) tile = WgS_DoorBrace;
                    break;
                case SlbT_LIBRARY_WALL: if (authored) tile = WgS_Library; break;
                case SlbT_TRAINING_WALL: if (authored) tile = WgS_Training; break;
                case SlbT_GUARDPOST: if (authored) tile = DmArcher; break;
                case SlbT_BARRACKS: if (authored) tile = DmBarbarian; break;
                case SlbT_LIBRARY: if (authored) tile = DmWizard; break;
                case SlbT_TRAINING: if (authored) tile = DmKnight; break;
                case SlbT_TEMPLE: if (authored) tile = DmChampion; break;
                case SlbT_TREASURE: if (authored) tile = DmChest; break;
                case SlbT_TORCHDIRT: if (authored) tile = DmTorch; break;
                case SlbT_TEMPLE_WALL: if (authored) tile = DmStatue; break;
                case SlbT_WALLDRAPE: if (authored) tile = DmPillar; break;
                case SlbT_PRISON: if (authored) tile = DmDwarfRecruit; break;
                case SlbT_DUNGHEART:
                    if (x && y && x+1 < side && y+1 < side &&
                        data[i-2] == kind && data[i+2] == kind && data[i-2*side] == kind && data[i+2*side] == kind) {
                        int cx = (x+pad)/16, cy = (y+pad)/16;
                        for (int j = 0; j < b->count; ++j)
                            if (b->x[j] == cx && b->y[j] == cy) goto bad;
                        if (b->count == DmSeatLimit) goto bad;
                        b->x[b->count] = cx;
                        b->y[b->count++] = cy;
                    }
                    break;
                }
                if (dm_marker(tile) && (++markers > DmMarkerLimit ||
                    ++density[(y+pad)/WG_CHUNK][(x+pad)/WG_CHUNK] > DmChunkMarkerLimit)) goto bad;
                b->ground[(y+pad)*b->side+x+pad] = tile;
            }
    }
    fclose(f);
    return b->count >= 2;
bad:
    fclose(f);
    return false;
}

/* KeeperFX overview text is optional. Never trust PLAYERS over real starts. */
static uint16_t map_locks_from_text(const char *list)
{
    static const struct { const char *name; uint16_t mask; } options[] = {
        {"DAY_NIGHT",1u << DmE_DayNight}, {"QUAKES",1u << DmE_Quakes},
        {"SEASONS",1u << DmE_Seasons}, {"SHOW_RESOURCES",DmLockReveal},
        {"FRIENDLY_FIRE",DmLockFire}, {"COMPUTER_ASSIST",DmLockAssist}
    };
    uint16_t mask = 0;
    const char *sep = ", \t";
    while (*list) {
        list += strspn(list,sep);
        const size_t n = strcspn(list,sep);
        if (!n) break;
        for (size_t i = 0; i < SDL_arraysize(options); ++i)
            if (strlen(options[i].name) == n && !SDL_strncasecmp(list,options[i].name,n))
                mask |= options[i].mask;
        list += n;
    }
    return mask;
}

static void read_overview(struct MapFile *entry)
{
    char path[512], line[512];
    struct DmMapCredits *c = &entry->credits;
    memset(c,0,sizeof(*c));
    entry->locks = 0;
    SDL_strlcpy(path,entry->path,sizeof(path));
    strcpy(strrchr(path,'.'),".lof"); /* Both supported extensions are at least four bytes. */
    FILE *f = fopen(path,"rb");
    if (!f) return;
    const struct { const char *key; char *dest; size_t size; } fields[] = {
        {"NAME_TEXT",entry->info.title,sizeof(entry->info.title)},
        {"AUTHOR",c->author,sizeof(c->author)}, {"VERSION",c->version,sizeof(c->version)},
        {"CREATED",c->created,sizeof(c->created)}, {"UPDATED",c->updated,sizeof(c->updated)},
        {"DATE",c->date,sizeof(c->date)},
        {"DESCRIPTION",c->description,sizeof(c->description)},
        {"DESCRIPTION_ES",c->description_es,sizeof(c->description_es)}
    };
    for (int row = 0; row < 128 && fgets(line,sizeof(line),f); ++row) {
        char *key = line;
        if (row == 0 && !strncmp(key,"\xef\xbb\xbf",3)) key += 3;
        key += strspn(key," \t");
        char *eq = strchr(key,'=');
        if (!eq || key == eq) continue;
        char *value = eq+1;
        while (eq > key && (eq[-1]==' ' || eq[-1]=='\t')) --eq;
        *eq = 0;
        value += strspn(value," \t");
        size_t len = strcspn(value,"\r\n");
        while (len && (value[len-1]==' ' || value[len-1]=='\t')) --len;
        value[len] = 0;
        if (!SDL_strcasecmp(key,"DM_DISABLE")) {
            entry->locks |= map_locks_from_text(value);
            continue;
        }
        if (!len || strpbrk(value,"\t")) continue;
        for (size_t i = 0; i < SDL_arraysize(fields); ++i)
            if (!SDL_strcasecmp(key,fields[i].key))
                SDL_utf8strlcpy(fields[i].dest,value,fields[i].size);
    }
    fclose(f);
    /* Legacy DATE has no creation/update semantics. */
    if (c->created[0] || c->updated[0]) c->date[0] = 0;
}

static int compare_maps(const void *left, const void *right)
{
    const struct MapFile *a = left, *b = right;
    if (a->info.category != b->info.category) return a->info.category - b->info.category;
    int order = SDL_strcasecmp(a->info.title,b->info.title);
    return order ? order : strcmp(a->path,b->path);
}

static SDL_EnumerationResult scan_maps(void *depth, const char *dir, const char *file)
{
    char path[512];
    if (maps == 256) return SDL_ENUM_SUCCESS;
    if (file[0] == '.' || snprintf(path,sizeof(path),"%s%s",dir,file) >= (int)sizeof(path)) return SDL_ENUM_CONTINUE;
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path,&info)) return SDL_ENUM_CONTINUE;
    const char *ext = strrchr(file,'.');
    if (info.type == SDL_PATHTYPE_DIRECTORY && !depth)
        SDL_EnumerateDirectory(path,scan_maps,&info);
    else if (info.type == SDL_PATHTYPE_FILE && ext && (!SDL_strcasecmp(ext,".dmap") || !SDL_strcasecmp(ext,".slb"))) {
        struct DmBoard board;
        if (read_map(path,&board)) {
            struct MapFile *entry = &catalog[maps++];
            SDL_strlcpy(entry->path,path,sizeof(entry->path));
            SDL_utf8strlcpy(entry->stem,file,min(sizeof(entry->stem),(size_t)(ext-file)+1));
            SDL_strlcpy(entry->info.title,entry->stem,sizeof(entry->info.title));
            entry->info.side = board.side;
            entry->info.players = board.count;
            /* Handcrafted DM arenas may use .slb for single-slab precision. */
            entry->info.category = !SDL_strcasecmp(ext,".dmap") || dm_pack(path)
                ? DmCatalogDeathmatch : DmCatalogClassic;
            read_overview(entry);
            const char *relative = path+strlen("multiplayer/");
            if (SDL_strlcpy(entry->key,relative,sizeof(entry->key)) >= sizeof(entry->key))
                snprintf(entry->key,sizeof(entry->key),"map-%08x",SDL_crc32(0,relative,strlen(relative)));
        }
    }
    return SDL_ENUM_CONTINUE;
}

int dm_list_maps(void)
{
    maps = 0;
    SDL_EnumerateDirectory("multiplayer",scan_maps,NULL);
    qsort(catalog,maps,sizeof(catalog[0]),compare_maps);
    /* Only repeated titles need the source pack in the visible name. */
    for (int i = 0; i < maps;) {
        int end = i+1;
        while (end < maps && !SDL_strcasecmp(catalog[i].info.title,catalog[end].info.title)) ++end;
        if (end > i+1) {
            for (int j = i; j < end; ++j) {
                char label[160];
                snprintf(label,sizeof(label),"%s (%s)",catalog[j].info.title,catalog[j].key);
                SDL_utf8strlcpy(catalog[j].info.title,label,sizeof(catalog[j].info.title));
            }
        }
        i = end;
    }
    return maps;
}

const char *dm_map_name(int i)
{
    return i >= 0 && i < maps ? catalog[i].stem : "";
}

const char *dm_map_key(int i)
{
    return i >= 0 && i < maps ? catalog[i].key : "";
}

const struct DmMapInfo *dm_map_info(int i)
{
    return i >= 0 && i < maps ? &catalog[i].info : NULL;
}

TbBool dm_select_map(int i)
{
    struct DmBoard board;
    if (!dm_room.host || dm_room.loading || i < 0 || i >= maps || !read_map(catalog[i].path,&board) ||
        board.count < dm_room.roster.count) return false;
    wg_dm_border(&board, SDL_crc32(0,board.ground,board.side*board.side));
    SDL_strlcpy(dm_room.map_key,catalog[i].key,sizeof(dm_room.map_key));
    dm_room.credits = catalog[i].credits;
    dm_room.map_locks = catalog[i].locks;
    install_board(&board,catalog[i].info.title,dm_room.roster.seed);
    return true;
}

TbBool dm_default_board(void)
{
    /* Prefer the bundled sixteen-start arena over filesystem enumeration order. */
    const int count = dm_list_maps();
    for (int i = 0; i < count; ++i)
        if (catalog[i].info.category == DmCatalogDeathmatch && !SDL_strcasecmp(catalog[i].stem,"The Crucible") && dm_select_map(i)) return true;
    for (int i = 0; i < count; ++i)
        if (dm_select_map(i)) return true;
    return false;
}
