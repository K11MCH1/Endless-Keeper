/** @file dm_maps.c
 * Endless Keeper: sample once on the host. The preview and generator share that immutable terrain.
 */
#include "pre_inc.h"
#include "dm_lobby.h"
#include "world_gen.h"
#include "slab_data.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
#include "post_inc.h"

static void install_board(const struct DmBoard *board, const char *map, uint32_t seed)
{
    struct DmRoster *r = &dm_room.roster;
    dm_room.board = *board;
    r->seed = seed;
    r->custom = map != NULL;
    snprintf(r->map, sizeof(r->map), "%s", map ? map : "");
    for (int i = 0; i < r->count; ++i)
        r->member[i].spot = r->member[i].order = 0;
    dm_changed(true);
}

TbBool dm_generate_board(int side, int biome, uint32_t seed)
{
    if (!dm_room.host || dm_room.loading || (side != 96 && side != 128 && side != 160) ||
        biome < 0 || biome > WgB_COUNT) return false;
    struct WgOptions opts = {0};
    wg_set(&opts, WoSingle, biome);
    struct WgWorld *w = wg_world_custom(seed, WG_GENERATOR_LATEST, &opts);
    if (!w) return false;
    struct DmBoard b = { .side = side, .biome = biome, .count = DmSeatLimit };
    /* Walk the perimeter in opposite pairs. Leave a diggable approach between every pair of bases,
       including in ocean biomes. Neutral ground between approaches is the actual Endless terrain. */
    const int last = side / WG_CHUNK - 1;
    for (int i = 0; i < b.count; ++i) {
        int t = (i % 7) * 2 * last / 7 + (i / 7) * 2 * last;
        int d = t % last;
        b.x[i] = t < last ? d : t < 2*last ? last : t < 3*last ? last-d : 0;
        b.y[i] = t < last ? 0 : t < 2*last ? d : t < 3*last ? last : last-d;
    }
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            int tile = wg_terrain_at(w, x + 1024, y + 1024);
            int dx = min(x,side-1-x), dy = min(y,side-1-y);
            if ((dx >= 6 && dx <= 9) || (dy >= 6 && dy <= 9) ||
                abs(x - side/2) < 2 || abs(y - side/2) < 2)
                if (tile != WgS_Gold && tile != WgS_DenseGold) tile = WgS_Earth;
            b.ground[y*side+x] = tile;
        }
    }
    wg_world_destroy(w);
    install_board(&b, NULL, seed);
    return true;
}

/* Community maps supply terrain and starting locations, never scripts or executable content.
 * Read unpacked square KeeperFX .slb files and compact chunk grids in multiplayer packs. */
static char paths[256][512], names[256][64];
static int maps;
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
            if (n < 4 || n > 10 || y >= n || (y && n*WG_CHUNK != b->side)) goto bad;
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
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) {
                const int i = 2*(y*side+x);
                const int kind = data[i] + 256*data[i+1];
                int tile = WgS_Earth;
                switch (kind) {
                case SlbT_ROCK: tile = WgS_Rock; break;
                case SlbT_GOLD: tile = WgS_Gold; break;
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
                        b->x[b->count] = cx;
                        b->y[b->count++] = cy;
                    }
                    break;
                }
                b->ground[(y+pad)*b->side+x+pad] = tile;
            }
    }
    fclose(f);
    return b->count >= 2;
bad:
    fclose(f);
    return false;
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
            SDL_strlcpy(paths[maps],path,sizeof(paths[0]));
            snprintf(names[maps],sizeof(names[0]),"%.*s",(int)min(63,ext-file),file);
            ++maps;
        }
    }
    return SDL_ENUM_CONTINUE;
}

int dm_list_maps(void)
{
    maps = 0;
    SDL_EnumerateDirectory("multiplayer",scan_maps,NULL);
    return maps;
}

const char *dm_map_name(int i)
{
    return i >= 0 && i < maps ? names[i] : "";
}

TbBool dm_select_map(int i)
{
    struct DmBoard board;
    if (!dm_room.host || dm_room.loading || i < 0 || i >= maps || !read_map(paths[i],&board) ||
        board.count < dm_room.roster.count) return false;
    install_board(&board,names[i],dm_room.roster.seed);
    return true;
}
