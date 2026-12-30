/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_setpiece.c
 *     Endless world: set pieces, whole maps placed at random in a generated world (see world_setpiece.h).
 * @par Purpose:
 *     The user, 2026-11-25: "a player could create a map of any size in the standard of the original game and place
 *     them into Endless to spawn randomly. Scripts and everything. The biomes options are fine. Needs a chance or
 *     weight input." Special boxes, spellbooks, spells and traps that endless worlds turn off stay off ("Drop them");
 *     enemies are graded like the rest of the world; pieces come only in generator version 9 worlds ("v9"); the maps
 *     blend in, "so no unnatural edges". (This replaces the 2026-11-13 31x31 piece loader, never merged.)
 *
 *     A piece is a folder levels/endless_cfgs/setpieces/<folder>/ holding one map's files (any name: the first .slb
 *     found gives the others' name; .slb and .own needed; .lof/.lif MAPSIZE, .inf, .slx, .tngfx or .tng, .clm + .dat
 *     read when there) and setpiece.cfg:
 *       NAME <word>                  default: the folder's name
 *       BIOMES all | <biome> ...     worldgen.py's names (earthen, rocky, volcanic, ...); default all
 *       WEIGHT <n>                   how often it is picked against the other pieces; default 10
 *       CHANCE <percent>             how often it then goes down when picked (else the region stays empty); 100
 *       CIRCLES <from> <to>          1-9; default 1 9
 *       ONCE 1                     reserve a single site in the specified circle (1-8)
 *     The creator's own pieces are in setpieces/official/<folder>/, read only with keeperfx.cfg OFFICIAL_SET_PIECES.
 *
 *     What becomes of a map:
 *     - Blending: the map's outer slab, and all of the plain rock and earth joined to it, is the land's own (the
 *       world's ground shows there); what is left is the piece. Round the piece, in a ring 2-5 slabs wide whose width
 *       wanders with the place, the land's rock becomes earth, so it can be dug to and its outline is the map's own.
 *     - Players: each player 1-7 with a dungeon heart is a keeper of the world's (the endless keepers' brain,
 *       world_keeper_ai.c, and the world's rules for them); player 0 is whoever comes: its ground, rooms and
 *       creatures are nobody's (its heart is left as floor); a player without a heart is nobody's; the heroes stay
 *       heroes. The heroes and keepers' creatures are graded by the circle they land in (world_stream.c's
 *       circles_grade_chunk runs after the pieces).
 *     - Endless rules: special boxes endless worlds don't have are left out (only Steal Hero, Multiply, Increase
 *       Level, Make Safe and Heal All stay); a spellbook of a power that stays off is left out, any other becomes an
 *       endless research book; rooms that stay off become claimed floor; hearts and their flames are made by their
 *       slabs; effect generators are left out (a world's chunk keeps none).
 *     - Columns, bridges and lights: a map's own columns (.clm/.dat), the liquid under its bridges (.wlb) and its static
 *       lights (.lgtfx/.lgt; dynamic ones are left out) go back on its slabs whenever they are put on the engine map
 *       and are still as the piece made them (world_setpiece_columns_box). Each light is attached to its slab, so a
 *       chunk that freezes, or a slab placed again (dug, claimed, built on), takes its light with it, as a torch's.
 *     The world is cut into SP_REGION-slab regions; SP_REGION_CHANCE% of them may hold a piece, at the first of
 *     SP_SITES seeded places where the piece picked (by WEIGHT among those its biome and circle allow, then its
 *     CHANCE) fits clear of the generator's keepers (rival pairs too) and fortresses, the start and its copies, and
 *     only on ground never made. Portals and reward caves under a piece give way to it; the heroes outposts keep off
 *     the pieces (decided before them). A region is decided the first time it is asked about; the decision (the piece's name and
 *     the hash of its files, its place) is saved: XTR2 record "SPC2". A piece edited or removed afterwards builds
 *     nothing more of itself.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_setpiece.h"
#include "world_crowns.h"
#include "world_threat.h"
#include "world_daynight.h"
#include "dungeon_data.h"
#include "tasks_list.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "replay_rewind.h"
#include "world_setpiece_script.h"
#include "world_boss.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <limits.h>
#include <math.h>
#ifdef _WIN32
#include <io.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

#include "world_outpost.h"
#include "world_undead.h"
#include "world_stream.h"
#include "world_gen.h"
#include "world_circles.h"
#include "world_progress.h"
#include "bflib_basics.h"
#include "bflib_fileio.h"
#include "builtin_server.h"
#include "config.h"
#include "config_creature.h"
#include "config_objects.h"
#include "config_terrain.h"
#include "config_trapdoor.h"
#include "config_magic.h"
#include "creature_control.h"
#include "creature_states.h"
#include "creature_states_hero.h"
#include "creature_states_combt.h"
#include "custom_sprites.h"
#include "frontmenu_ingame_map.h"
#include "game_legacy.h"
#include "light_data.h"
#include "map_blocks.h"
#include "map_columns.h"
#include "map_data.h"
#include "net_state.h"
#include "player_data.h"
#include "player_instances.h"
#include "room_data.h"
#include "room_util.h"
#include "slab_data.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_doors.h"
#include "thing_effects.h"
#include "thing_factory.h"
#include "thing_list.h"
#include "thing_objects.h"
#include "thing_stats.h"
#include "value_util.h"
#include <toml.h>
#include "gui_soundmsgs.h"
#include "world_seek.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
#define SP_MAX_SIDE 320          /* Endless set pieces can span up to 320 slabs per side (e.g. 60x300) */
#define SP_CASTLE_DESIGNS 24
#define SP_MAX_PIECES (128+SP_CASTLE_DESIGNS)
#define SP_MAX_THINGS 4096
#define SP_REGION 320
#define SP_REGION_CHANCE 40
#define SP_SITES 4
#define SP_FRINGE 5              /* the widest blending ring */
#define SP_CLEAR 6               /* room kept round the ring (to the generator's small structures) */
#define SP_KEEPER_CLEAR 24       /* to a generator keeper (and the rival pairs' battlefields) */
#define SP_FORT_CLEAR ((world_gen_version() >= WG_STRONGHOLDS_VERSION) ? 38 : 26)
#define SP_START_DIST 160        /* the piece's nearest slab to the world's start */
#define SP_MAX_KEEPERS 7
#define SP_DEFAULT_MONEY 3000
#define SP_MAX_LIGHTS 512
#define SP_MAX_HGOALS 32
#define SP_MAX_HCLEARS 12
#define SP_MAX_HMIDGUARDS 8
#define SP_MAX_EYE_SHIELDS 8

TbBool world_official_setpieces = false;

struct SpHeroGoal {
    uint8_t kind;               /* ShO_Sword .. ShO_Altar */
    uint8_t group;              /* seal group 1..255 (0 = global objective only) */
    uint16_t x, y;              /* piece slab coords 0..SP_MAX_SIDE-1 */
};

struct SpHeroSeal {
    uint8_t group;              /* seal group 1..255, or 0 = ALL objectives in piece */
    uint16_t x, y;              /* piece slab coords 0..SP_MAX_SIDE-1 (Hero door or Hero Dungeon Heart) */
};

struct SpHeroClear {
    uint8_t group;              /* seal group 1..255, or 0 = global objective */
    uint16_t x1, y1, x2, y2;    /* piece slab box that must be cleared of living Heroes */
};

struct SpHeroMidGuard {
    uint16_t x1, y1, x2, y2;    /* piece slab box where Heroes/Undead are promoted to Mid-size Champions */
};

struct SpEyeShield {
    uint16_t ex, ey;            /* piece slab of Eye Stalk protected by Shield Orb (TAF_HeartShield) */
    uint16_t x1, y1, x2, y2;    /* piece slab room box whose defenders must fall to clear the Shield Orb */
};

struct SpHeroState {
    uint8_t ready;
    uint16_t clears_seen;       /* bitmask: clear zones where defenders were observed alive */
    uint16_t clears_done;       /* bitmask: clear zones subsequently cleared of all defenders */
    uint8_t heart_seen;         /* 1 once Heart Sanctum was loaded with living defenders inside */
    uint8_t heart_open;         /* 1 once all Heart Sanctum defenders fell -> TAF_HeartShield dropped */
    uint8_t eye_seen;           /* bitmask: EYE_SHIELD rooms where defenders were observed alive */
    uint8_t eye_open;           /* bitmask: EYE_SHIELD rooms subsequently cleared -> Shield Orb dropped */
    uint8_t extra[SP_MAX_HGOALS]; /* Fountain: corrupted keeper+1; Cage: released count */
    uint16_t hp[SP_MAX_HGOALS];
    uint32_t seals_opened;        /* bitmask of seals already broken open */
};

struct SpThing {
    int32_t x, y;               /* map coordinates from the piece's top left */
    uint8_t oclass, owner, level;   /* owner: the map's player number; level 1..10 */
    uint16_t model;
    uint16_t extra;
    uint32_t gold;
};

struct SpLight {
    int32_t x, y, z;            /* map coordinates from the piece's top left */
    uint16_t radius;
    uint8_t intensity, flags;
};

struct SpKeeper {
    uint8_t player;             /* the map's player number */
    int hx, hy;                 /* heart, piece slabs */
    int bx1, by1, bx2, by2;     /* its owned slabs */
};

struct SpPiece {
    struct WardPlan wards;
    int nhgoals, nhseals, nhclears, nhmids, neyeshields;
    uint32_t guarded_wards;
    TbBool eclipse;
    TbBool crowns;
    int hero_boss;
    struct SpHeroGoal hgoals[SP_MAX_HGOALS];
    struct SpHeroSeal hseals[SP_MAX_HGOALS];
    struct SpHeroClear hclears[SP_MAX_HCLEARS];
    struct SpHeroMidGuard hmids[SP_MAX_HMIDGUARDS];
    struct SpEyeShield eyeshields[SP_MAX_EYE_SHIELDS];
    TbBool bloody_pool_temples;
    TbBool has_heart_shield;
    uint16_t hhx, hhy, hhx1, hhy1, hhx2, hhy2;
    TbBool garrison;
    int elite_x1, elite_y1, elite_x2, elite_y2;
    ThingModel trap_cycle[3];
    char name[SETPIECE_NAME_LEN];
    char where[160];            /* the folder, for the log */
    uint32_t hash;
    int w, h;
    uint8_t *kind;              /* w*h engine slab kinds (after the endless rules) */
    uint8_t *owner;             /* w*h: SPO_Neutral, SPO_Heroes or SPO_Keeper0 + piece keeper index */
    uint8_t *tex;               /* w*h texture packs */
    uint8_t *door;              /* w*h door models (kind is claimed floor) */
    uint8_t *wlb;               /* w*h what is under a bridge (.wlb), or NULL */
    uint8_t *mask;              /* w*h: 1 the piece's, 0 the land's own */
    uint8_t *dist;              /* (w+2F)*(h+2F): thirds of a slab to the nearest piece slab (255: far) */
    uint16_t *dat;              /* (3w+1)*(3h+1) column index into clm, or NULL */
    struct Column *clm;
    int nclm;
    int nthings;
    struct SpThing *things;
    int nlights;
    struct SpLight *lights;     /* its static lights (on its own slabs) */
    int nkeepers;
    struct SpKeeper keepers[SP_MAX_KEEPERS];
    int cx1, cy1, cx2, cy2;     /* the piece slabs' box */
    struct SpScript *script;    /* its map script (world_setpiece_script.c), or NULL */
    int naps, ngates;
    struct SpScriptPoint aps[64], gates[16];
    uint32_t biomes;            /* bit per biome; 0: all */
    int cmin, cmax, weight, chance;
    TbBool once;
};

static struct SpPiece *sp_pieces;
static int sp_count;
static TbBool sp_loaded;

struct SpState {
    int64_t rx, ry;
    uint32_t piece;             /* its hash; 0: none */
    int64_t x0, y0;             /* world slab of the map's top left */
    ThingIndex boss_idx;
    struct SpScriptRun *run;    /* its script's state (once it ran) */
    struct SpHeroState *hero;   /* hero breakable wards/objectives state (once loaded) */
};
static struct SpState *sp_states;
static int sp_state_count, sp_state_cap;
/* sp_states can grow during streaming. Keep an index, never a pointer into it. */
kfx_rewindable static uint8_t crown_colour[PLAYERS_MAX];
static TbBool crown_near, crown_ready;
static TbBool sp_playtest_immortal;
static int eclipse_index = -1;
static int crown_index = -1;
static const struct SpPiece *crown_map;

/******************************************************************************/
static uint64_t sp_mix(uint64_t x)
{
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

struct SpRng {
    uint64_t s;
};

static int sp_rand(struct SpRng *r, int n)
{
    r->s = sp_mix(r->s);
    return (n > 0) ? (int)(r->s % (uint64_t)n) : 0;
}

static int64_t sp_floor_div(int64_t a, int64_t b)
{
    int64_t q = a / b;
    if (((a % b) != 0) && ((a < 0) != (b < 0)))
        q--;
    return q;
}

static uint32_t sp_fnv(uint32_t h, const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

static TbBool sp_active(void)
{
    struct WgWorld *gen = world_generator();
    return (gen != NULL) && (wg_world_version(gen) >= WORLD_SETPIECES_FROM_VERSION);
}

/******************************************************************************/
/* files */
static uint8_t *sp_read(const char *path, size_t *len)
{
    *len = 0;
    FILE *fh = fopen(path, "rb");
    if (fh == NULL)
        return NULL;
    fseek(fh, 0, SEEK_END);
    long n = ftell(fh);
    fseek(fh, 0, SEEK_SET);
    if ((n < 0) || (n > 64L * 1024 * 1024))
    {
        fclose(fh);
        return NULL;
    }
    uint8_t *buf = (uint8_t *)malloc((size_t)n + 1);
    if (buf == NULL)
    {
        fclose(fh);
        return NULL;
    }
    *len = fread(buf, 1, (size_t)n, fh);
    fclose(fh);
    buf[*len] = 0;
    return buf;
}

static int sp_name_cmp(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/** The folders (or with want_dirs false, the files ending in ext) in dir, sorted by name; returns how many. */
static int sp_list(const char *dir, TbBool want_dirs, const char *ext, char **names, int max)
{
    int n = 0;
#ifdef _WIN32
    char pat[400];
    snprintf(pat, sizeof(pat), "%s/*", dir);
    struct _finddata_t fd;
    const intptr_t hf = _findfirst(pat, &fd);
    if (hf == -1)
        return 0;
    do {
        const TbBool is_dir = (fd.attrib & _A_SUBDIR) != 0;
        const char *nm = fd.name;
#else
    DIR *dh = opendir(dir);
    if (dh == NULL)
        return 0;
    struct dirent *de;
    while ((de = readdir(dh)) != NULL)
    {
        const char *nm = de->d_name;
        char full[600];
        snprintf(full, sizeof(full), "%s/%s", dir, nm);
        struct stat stt;
        const TbBool is_dir = (stat(full, &stt) == 0) && S_ISDIR(stt.st_mode);
#endif
        if ((nm[0] == '.') || (is_dir != want_dirs))
            continue;
        if (!want_dirs)
        {
            const size_t ln = strlen(nm), le = strlen(ext);
            if ((ln <= le) || (strcasecmp(nm + ln - le, ext) != 0))
                continue;
        }
        if (n < max)
        {
            names[n] = strdup(nm);
            if (names[n] != NULL)
                n++;
        }
#ifdef _WIN32
    } while (_findnext(hf, &fd) == 0);
    _findclose(hf);
#else
    }
    closedir(dh);
#endif
    qsort(names, (size_t)n, sizeof(names[0]), sp_name_cmp);
    return n;
}

/******************************************************************************/
/* setpiece.cfg */
static void sp_parse_cfg(const char *text, const char *where, struct SpPiece *p)
{
    const char *s = text;
    int line_no = 0;
    while ((s != NULL) && *s)
    {
        const char *e = strchr(s, '\n');
        size_t n = (e != NULL) ? (size_t)(e - s) : strlen(s);
        char line[256];
        if (n >= sizeof(line))
            n = sizeof(line) - 1;
        memcpy(line, s, n);
        line[n] = 0;
        s = (e != NULL) ? e + 1 : NULL;
        line_no++;
        char *c = strchr(line, ';');
        if (c != NULL)
            *c = 0;
        for (char *q = line; *q; q++)
            if ((*q == '=') || (*q == '\r') || (*q == '\t'))
                *q = ' ';
        char word[32] = "", a[64] = "", b[64] = "";
        const int got = sscanf(line, "%31s %63s %63s", word, a, b);
        if (got <= 0)
            continue;
        if (strcasecmp(word, "NAME") == 0)
            snprintf(p->name, sizeof(p->name), "%s", a);
        else if (strcasecmp(word, "WEIGHT") == 0)
            p->weight = max(0, atoi(a));
        else if (strcasecmp(word, "CHANCE") == 0)
            p->chance = max(0, min(100, atoi(a)));
        else if (!strcasecmp(word, "ONCE"))
            p->once = atoi(a) != 0;
        else if (!strcasecmp(word, "GARRISON"))
        {
            if (sscanf(line, "%*s%d%d%d%d", &p->elite_x1, &p->elite_y1, &p->elite_x2, &p->elite_y2) == 4 &&
                p->elite_x1 >= 0 && p->elite_y1 >= 0 && p->elite_x2 >= p->elite_x1 && p->elite_y2 >= p->elite_y1)
                p->garrison = true;
            else
                WARNLOG("Invalid GARRISON rectangle in %s", where);
        }
        else if (!strcasecmp(word, "TRAP_CYCLE"))
        {
            char third[64];
            if (sscanf(line,"%*s%63s%63s%63s",a,b,third) == 3)
            {
                long first = get_id(trap_desc,a), second = get_id(trap_desc,b), last = get_id(trap_desc,third);
                if (first > 0 && second > 0 && last > 0)
                {
                    p->trap_cycle[0] = first;
                    p->trap_cycle[1] = second;
                    p->trap_cycle[2] = last;
                }
                else WARNLOG("Unknown trap in %s",where);
            }
        }
        else if (!strcasecmp(word, "EYE") || !strcasecmp(word, "SEAL"))
        {
            int group, x, y;
            if (sscanf(line, "%*s%d%d%d", &group, &x, &y) == 3 && group > 0 && group <= 255 &&
                x >= 0 && x < SP_MAX_SIDE && y >= 0 && y < SP_MAX_SIDE && p->wards.count < UD_POINTS)
                p->wards.point[p->wards.count++] = (struct WardPoint){(uint8_t)x, (uint8_t)y, (uint8_t)group, (uint8_t)!strcasecmp(word, "SEAL")};
            else
                WARNLOG("Invalid ward in %s at line %d", where, line_no);
        }
        else if (!strcasecmp(word, "LAST_ECLIPSE"))
        {
            p->eclipse = true;
            if (got != 3 || atoi(a) != 150 || atoi(b) != 278) p->weight = 0;
        }
        else if (!strcasecmp(word, "FIVE_CROWNS"))
        {
            /* This controller is for the authored 300-square layout only. */
            if (got != 3 || atoi(a) != 150 || atoi(b) != 150)
            {
                WARNLOG("Invalid Five Crowns pedestal in %s at line %d", where, line_no);
                p->weight = 0;
            }
            p->crowns = true;
        }
        else if (!strcasecmp(word, "HERO_BOSS"))
        {
            p->hero_boss = get_id(creature_desc, a);
            if (p->hero_boss <= 0)
                p->hero_boss = -1;
        }
        else if (!strcasecmp(word, "HERO_WARD") || !strcasecmp(word, "HERO_SWORD") || !strcasecmp(word, "HERO_GUARDED_WARD"))
        {
            int group, x, y;
            if (sscanf(line, "%*s%d%d%d", &group, &x, &y) == 3 && group > 0 && group <= 255 &&
                x >= 0 && x < SP_MAX_SIDE && y >= 0 && y < SP_MAX_SIDE && p->nhgoals < SP_MAX_HGOALS)
            {
                if (!strcasecmp(word, "HERO_GUARDED_WARD"))
                    p->guarded_wards |= 1u << p->nhgoals;
                p->hgoals[p->nhgoals++] = (struct SpHeroGoal){ShO_Sword, (uint8_t)group, (uint16_t)x, (uint16_t)y};
            }
            else
                WARNLOG("Invalid HERO_WARD in %s at line %d", where, line_no);
        }
        else if (!strcasecmp(word, "HERO_SEAL"))
        {
            char gstr[32] = "";
            int x = -1, y = -1;
            if (sscanf(line, "%*s%31s%d%d", gstr, &x, &y) == 3 &&
                x >= 0 && x < SP_MAX_SIDE && y >= 0 && y < SP_MAX_SIDE && p->nhseals < SP_MAX_HGOALS)
            {
                const int group = (strcasecmp(gstr, "ALL") == 0) ? 0 : atoi(gstr);
                if (group >= 0 && group <= 255 && (group > 0 || strcasecmp(gstr, "ALL") == 0 || strcmp(gstr, "0") == 0))
                    p->hseals[p->nhseals++] = (struct SpHeroSeal){(uint8_t)group, (uint16_t)x, (uint16_t)y};
                else
                    WARNLOG("Invalid HERO_SEAL group in %s at line %d", where, line_no);
            } else
                WARNLOG("Invalid HERO_SEAL in %s at line %d", where, line_no);
        }
        else if (!strcasecmp(word, "HERO_GOAL"))
        {
            char kind_nm[32] = "";
            int x = -1, y = -1, group = -1;
            const int nread = sscanf(line, "%*s%31s%d%d%d", kind_nm, &x, &y, &group);
            if (nread >= 3 && x >= 0 && x < SP_MAX_SIDE && y >= 0 && y < SP_MAX_SIDE && p->nhgoals < SP_MAX_HGOALS)
            {
                static const char *const knames[ShO_COUNT] = {"SWORD", "STANDARD", "BELL", "FOUNTAIN", "RACK", "CAGE", "ALTAR"};
                int kind = -1;
                for (int ki = 0; ki < ShO_COUNT; ki++)
                    if (strcasecmp(kind_nm, knames[ki]) == 0)
                        kind = ki;
                if (kind >= 0)
                {
                    const int gval = (nread >= 4 && group >= 0 && group <= 255) ? group : (kind == ShO_Sword ? 1 : 0);
                    p->hgoals[p->nhgoals++] = (struct SpHeroGoal){(uint8_t)kind, (uint8_t)gval, (uint16_t)x, (uint16_t)y};
                }
                else
                    WARNLOG("Unknown HERO_GOAL kind '%s' in %s at line %d", kind_nm, where, line_no);
            } else
                WARNLOG("Invalid HERO_GOAL in %s at line %d", where, line_no);
        }
        else if (!strcasecmp(word, "HERO_CLEAR"))
        {
            int group = -1, x1 = -1, y1 = -1, x2 = -1, y2 = -1;
            if (sscanf(line, "%*s%d%d%d%d%d", &group, &x1, &y1, &x2, &y2) == 5 &&
                group >= 0 && group <= 255 && x1 >= 0 && y1 >= 0 && x2 >= x1 && y2 >= y1 &&
                x2 < SP_MAX_SIDE && y2 < SP_MAX_SIDE && p->nhclears < SP_MAX_HCLEARS)
                p->hclears[p->nhclears++] = (struct SpHeroClear){(uint8_t)group, (uint16_t)x1, (uint16_t)y1, (uint16_t)x2, (uint16_t)y2};
            else
                WARNLOG("Invalid HERO_CLEAR in %s at line %d", where, line_no);
        }
        else if (!strcasecmp(word, "HERO_MIDGUARD"))
        {
            int x1 = -1, y1 = -1, x2 = -1, y2 = -1;
            if (sscanf(line, "%*s%d%d%d%d", &x1, &y1, &x2, &y2) == 4 &&
                x1 >= 0 && y1 >= 0 && x2 >= x1 && y2 >= y1 &&
                x2 < SP_MAX_SIDE && y2 < SP_MAX_SIDE && p->nhmids < SP_MAX_HMIDGUARDS)
                p->hmids[p->nhmids++] = (struct SpHeroMidGuard){(uint16_t)x1, (uint16_t)y1, (uint16_t)x2, (uint16_t)y2};
            else
                WARNLOG("Invalid HERO_MIDGUARD in %s at line %d", where, line_no);
        }
        else if (!strcasecmp(word, "HERO_HEART_SHIELD"))
        {
            int hx = -1, hy = -1, x1 = -1, y1 = -1, x2 = -1, y2 = -1;
            if (sscanf(line, "%*s%d%d%d%d%d%d", &hx, &hy, &x1, &y1, &x2, &y2) == 6 &&
                hx >= 0 && hx < SP_MAX_SIDE && hy >= 0 && hy < SP_MAX_SIDE &&
                x1 >= 0 && y1 >= 0 && x2 >= x1 && y2 >= y1 && x2 < SP_MAX_SIDE && y2 < SP_MAX_SIDE)
            {
                p->has_heart_shield = true;
                p->hhx = (uint16_t)hx; p->hhy = (uint16_t)hy;
                p->hhx1 = (uint16_t)x1; p->hhy1 = (uint16_t)y1;
                p->hhx2 = (uint16_t)x2; p->hhy2 = (uint16_t)y2;
            } else
                WARNLOG("Invalid HERO_HEART_SHIELD in %s at line %d", where, line_no);
        }
        else if (!strcasecmp(word, "EYE_SHIELD"))
        {
            int ex = -1, ey = -1, x1 = -1, y1 = -1, x2 = -1, y2 = -1;
            if (sscanf(line, "%*s%d%d%d%d%d%d", &ex, &ey, &x1, &y1, &x2, &y2) == 6 &&
                ex >= 0 && ex < SP_MAX_SIDE && ey >= 0 && ey < SP_MAX_SIDE &&
                x1 >= 0 && y1 >= 0 && x2 >= x1 && y2 >= y1 && x2 < SP_MAX_SIDE && y2 < SP_MAX_SIDE &&
                p->neyeshields < SP_MAX_EYE_SHIELDS)
                p->eyeshields[p->neyeshields++] = (struct SpEyeShield){(uint16_t)ex, (uint16_t)ey, (uint16_t)x1, (uint16_t)y1, (uint16_t)x2, (uint16_t)y2};
            else
                WARNLOG("Invalid EYE_SHIELD in %s at line %d", where, line_no);
        }
        else if (!strcasecmp(word, "BLOODY_POOL_TEMPLES"))
        {
            p->bloody_pool_temples = true;
        }
        else if (strcasecmp(word, "CIRCLES") == 0)
        {
            p->cmin = max(1, atoi(a));
            p->cmax = (got >= 3) ? min(9, atoi(b)) : p->cmin;
        }
        else if (strcasecmp(word, "BIOMES") == 0)
        {
            const char *q = line;
            while (*q == ' ')
                q++;
            q += strlen(word);
            char nm[32];
            int used;
            p->biomes = 0;
            while (sscanf(q, "%31s%n", nm, &used) == 1)
            {
                q += used;
                if (strcasecmp(nm, "all") == 0)
                {
                    p->biomes = 0;
                    break;
                }
                TbBool known = false;
                for (int bi = 0; bi < WgB_COUNT; bi++)
                    if (strcasecmp(nm, wg_biome_name(bi)) == 0)
                    {
                        p->biomes |= 1u << bi;
                        known = true;
                    }
                if (!known)
                    WARNLOG("World: set piece %s, setpiece.cfg line %d: unknown biome %s", where, line_no, nm);
            }
        }
        else
            WARNLOG("World: set piece %s, setpiece.cfg line %d: unknown line \"%s\"", where, line_no, word);
    }
}

/** MAPSIZE from a .lof or .lif ("MAPSIZE = 120 80"); false when none. */
static TbBool sp_mapsize(const char *text, int *w, int *h)
{
    const char *s = text;
    while ((s != NULL) && *s)
    {
        while ((*s == ' ') || (*s == '\t'))
            s++;
        if (strncasecmp(s, "MAPSIZE", 7) == 0)
        {
            const char *q = s + 7;
            while ((*q == ' ') || (*q == '\t') || (*q == '='))
                q++;
            int a = 0, b = 0;
            if (sscanf(q, "%d %d", &a, &b) >= 1)
            {
                *w = a;
                *h = (b > 0) ? b : a;
                return true;
            }
        }
        s = strchr(s, '\n');
        if (s != NULL)
            s++;
    }
    return false;
}

/******************************************************************************/
/* the endless rules for a map's things and slabs */
static TbBool sp_box_allowed(ThingModel model)
{
    static const char *const allowed[] = {"SPECBOX_STEALHR", "SPECBOX_INCLEV", "SPECBOX_MKSAFE",
        "SPECBOX_HEALALL"};
    for (size_t i = 0; i < sizeof(allowed) / sizeof(allowed[0]); i++)
        if (get_id(object_desc, allowed[i]) == (long)model)
            return true;
    return false;
}

static TbBool sp_fixed_trap(ThingModel model)
{
    const char *name=trap_code_name(model);
    return name && (!strcmp(name,"SAHUAGIN_TRAP") || !strcmp(name,"GELATINOUS_CUBE_TRAP"));
}

static TbBool sp_is_heart_object(ThingModel model)
{
    const char *nm = object_code_name(model);
    return (model == ObjMdl_SoulCountainer) || ((nm != NULL) && (strncasecmp(nm, "HEARTFLAME", 10) == 0));
}

/** What an object of the map becomes in an endless world: its model, or 0 to leave it out. */
static ThingModel sp_object_rule(ThingModel model, int *dropped_box, int *dropped_book, int *turned_book)
{
    if ((model <= 0) || (model >= game.conf.object_conf.object_types_count))
        return 0;
    if (sp_is_heart_object(model))
        return 0;
    const struct ObjectConfigStats *objst = get_object_model_stats(model);
    if (objst->genre == OCtg_LairTotem)
        return 0; /* a creature makes its own lair (one from the map has no creature that owns it) */
    if (objst->genre == OCtg_SpecialBox)
    {
        if (sp_box_allowed(model))
            return model;
        (*dropped_box)++;
        return 0;
    }
    if (objst->genre == OCtg_Spellbook)
    {
        const ThingModel book = world_progress_book_model();
        if ((book > 0) && (model == book))
            return model;
        const PowerKind pw = game.conf.object_conf.object_to_power_artifact[model];
        if ((pw > 0) && world_progress_power_banned(pw))
        {
            (*dropped_book)++;
            return 0;
        }
        if (world_progress_books_active() && (book > 0))
        {
            (*turned_book)++;
            return book;
        }
        return model;
    }
    return model;
}

static SlabKind sp_slab_rule(SlabKind kind)
{
    const RoomKind rk = slab_corresponding_room(kind);
    if ((rk > 0) && world_progress_room_banned(rk))
        return SlbT_CLAIMED;
    if (kind == SlbT_SCAVENGER_WALL)
        return SlbT_WALLDRAPE;
    return kind;
}

/******************************************************************************/
/* reading a map */
static TbBool sp_read_things_tng(struct SpPiece *p, const uint8_t *buf, size_t len, const uint8_t *own_of, int *bad)
{
    if (len < 2)
        return false;
    const unsigned total = (unsigned)(buf[0] | (buf[1] << 8));
    const size_t rec = 21;
    for (unsigned k = 0; (k < total) && (2 + (k + 1) * rec <= len); k++)
    {
        const uint8_t *r = buf + 2 + k * rec;
        if (p->nthings >= SP_MAX_THINGS)
        {
            (*bad)++;
            break;
        }
        struct SpThing *t = &p->things[p->nthings];
        memset(t, 0, sizeof(*t));
        t->x = r[0] | (r[1] << 8);
        t->y = r[2] | (r[3] << 8);
        t->oclass = r[6];
        t->model = r[7];
        t->owner = r[8];
        const uint8_t *params = r + 13;
        if (t->oclass == TCls_Creature)
            t->level = (uint8_t)max(1, min(10, (int)params[1] + 1));
        else if (t->oclass == TCls_Door)
            t->extra = params[1]; /* locked */
        else if (t->oclass == TCls_Object)
            t->extra = params[1]; /* hero gate number */
        (void)own_of;
        p->nthings++;
    }
    return true;
}

static TbBool sp_read_things_tngfx(struct SpPiece *p, uint8_t *buf, const char *where, int *bad)
{
    VALUE root, *rp = &root;
    char err[255] = "";
    if (toml_parse((char *)buf, err, sizeof(err), rp))
    {
        WARNLOG("World: set piece %s: its .tngfx can't be read: %s", where, err);
        return false;
    }
    VALUE *arr = value_dict_get(rp, "thing");
    int total = 0;
    VALUE *common = value_dict_get(rp, "common");
    if (value_type(arr) == VALUE_ARRAY)
        total = value_array_size(arr);
    else
    {
        arr = NULL;
        total = (common != NULL) ? value_int32(value_dict_get(common, "ThingsCount")) : 0;
    }
    for (int k = 0; k < total; k++)
    {
        VALUE *sec;
        if (arr != NULL)
            sec = value_array_get(arr, k);
        else
        {
            char key[32];
            snprintf(key, sizeof(key), "thing%d", k);
            sec = value_dict_get(rp, key);
        }
        if (value_type(sec) != VALUE_DICT)
            continue;
        const int oclass = value_parse_class(value_dict_get(sec, "ThingType"));
        if (oclass < 0)
            continue;
        int model = value_int32(value_dict_get(sec, "Subtype"));
        VALUE *sid = value_dict_get(sec, "SubtypeStringID");
        if ((sid != NULL) && (value_type(sid) == VALUE_STRING))
            model = value_parse_model(oclass, sid);
        if (model <= 0)
        {
            (*bad)++;
            continue;
        }
        if (p->nthings >= SP_MAX_THINGS)
        {
            (*bad)++;
            break;
        }
        struct SpThing *t = &p->things[p->nthings];
        memset(t, 0, sizeof(*t));
        t->oclass = (uint8_t)oclass;
        t->model = (uint16_t)model;
        const int owner = value_int32(value_dict_get(sec, "Ownership"));
        t->owner = (uint8_t)((owner >= 0) ? owner : PLAYER_NEUTRAL);
        t->x = (int32_t)value_read_stl_coord(value_dict_get(sec, "SubtileX"));
        t->y = (int32_t)value_read_stl_coord(value_dict_get(sec, "SubtileY"));
        if (oclass == TCls_Creature)
        {
            const int lv = value_int32(value_dict_get(sec, "CreatureLevel"));
            t->level = (uint8_t)((lv >= 1) && (lv <= 10) ? lv : 1);
            const int gold = value_int32(value_dict_get(sec, "CreatureGold"));
            t->gold = (gold > 0) ? (uint32_t)gold : 0;
        }
        else if (oclass == TCls_Door)
        {
            const int lk = value_int32(value_dict_get(sec, "DoorLocked"));
            t->extra = (lk > 0) ? 1 : 0;
        }
        else if (oclass == TCls_Object)
        {
            const int gate = value_int32(value_dict_get(sec, "HerogateNumber"));
            t->extra = (uint16_t)((gate > 0) ? gate : 0);
            const int gold = value_int32(value_dict_get(sec, "GoldValue"));
            t->gold = (gold > 0) ? (uint32_t)gold : 0;
        }
        p->nthings++;
    }
    value_fini(rp);
    return true;
}

static void sp_free_piece(struct SpPiece *p)
{
    free(p->kind);
    free(p->owner);
    free(p->tex);
    free(p->door);
    free(p->wlb);
    free(p->mask);
    free(p->dist);
    free(p->dat);
    free(p->clm);
    free(p->things);
    free(p->lights);
    sp_script_free(p->script);
    memset(p, 0, sizeof(*p));
}

/** The piece's own slabs (mask) and the distance field the blending ring is cut from. */
static void sp_blend(struct SpPiece *p)
{
    const int w = p->w, h = p->h;
    /* the outer slab, and plain rock and earth joined to it, are the land's own */
    uint8_t *seen = (uint8_t *)calloc((size_t)w * h, 1);
    int *queue = (int *)malloc(sizeof(int) * (size_t)w * h);
    if ((seen == NULL) || (queue == NULL))
    {
        free(seen);
        free(queue);
        memset(p->mask, 1, (size_t)w * h);
        return;
    }
    int qh = 0, qt = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if ((x == 0) || (y == 0) || (x == w - 1) || (y == h - 1))
            {
                seen[y * w + x] = 1;
                queue[qt++] = y * w + x;
            }
    while (qh < qt)
    {
        const int i = queue[qh++];
        const int x = i % w, y = i / w;
        static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
        for (int d = 0; d < 4; d++)
        {
            const int nx = x + dx[d], ny = y + dy[d];
            if ((nx < 0) || (ny < 0) || (nx >= w) || (ny >= h))
                continue;
            const int j = ny * w + nx;
            if (seen[j])
                continue;
            const SlabKind k = p->kind[j];
            if (((k == SlbT_ROCK) || (k == SlbT_EARTH) || (k == SlbT_TORCHDIRT)) && (p->owner[j] == SPO_Neutral))
            {
                seen[j] = 1;
                queue[qt++] = j;
            }
        }
    }
    p->cx1 = w;
    p->cy1 = h;
    p->cx2 = -1;
    p->cy2 = -1;
    for (int i = 0; i < w * h; i++)
    {
        p->mask[i] = seen[i] ? 0 : 1;
    }
    /* The eclipse causeway meets the southern edge. Its connected rock
     * foundations are structural, including both concealed prison doors.
     * Leave the editor's outer hard border to the world's blend. */
    if (p->eclipse)
        for (int y=2; y<h-2; ++y)
            for (int x=2; x<w-2; ++x)
                if (p->kind[y*w+x] == SlbT_ROCK)
                    p->mask[y*w+x] = 1;
    /* Keep intentional SlbT_ROCK door jambs (within 2 slabs of any door) and HERO_SEAL anti-dig ROCK barrier belts
     * inside the piece mask so SP_FRINGE blending never replaces solid door jambs or barrier rock with diggable EARTH. */
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            if (p->door[y * w + x] == 0)
                continue;
            for (int dy = -2; dy <= 2; dy++)
                for (int dx = -2; dx <= 2; dx++)
                {
                    const int nx = x + dx, ny = y + dy;
                    if (nx > 0 && ny > 0 && nx < w - 1 && ny < h - 1 && p->kind[ny * w + nx] == SlbT_ROCK)
                        p->mask[ny * w + nx] = 1;
                }
        }
    for (int s = 0; s < p->nhseals && s < SP_MAX_HGOALS; s++)
    {
        const int sy = (int)p->hseals[s].y;
        for (int dy = -1; dy <= 1; dy++)
        {
            const int ny = sy + dy;
            if (ny <= 2 || ny >= h - 3)
                continue;
            for (int nx = 3; nx < w - 3; nx++)
                if (p->kind[ny * w + nx] == SlbT_ROCK)
                    p->mask[ny * w + nx] = 1;
        }
    }
    for (int s = 0; s < p->wards.count && s < UD_POINTS; s++)
    {
        if (!p->wards.point[s].door)
            continue;
        const int sy = (int)p->wards.point[s].y;
        for (int dy = -1; dy <= 1; dy++)
        {
            const int ny = sy + dy;
            if (ny <= 2 || ny >= h - 3)
                continue;
            for (int nx = 3; nx < w - 3; nx++)
                if (p->kind[ny * w + nx] == SlbT_ROCK)
                    p->mask[ny * w + nx] = 1;
        }
    }
    for (int i = 0; i < w * h; i++)
    {
        if (p->mask[i])
        {
            p->cx1 = min(p->cx1, i % w);
            p->cy1 = min(p->cy1, i / w);
            p->cx2 = max(p->cx2, i % w);
            p->cy2 = max(p->cy2, i / w);
        }
    }
    free(seen);
    free(queue);
    /* distance to the nearest piece slab (3/4 chamfer, in thirds of a slab), out to the ring's widest */
    const int ew = w + 2 * SP_FRINGE, eh = h + 2 * SP_FRINGE;
    uint16_t *d = (uint16_t *)malloc(sizeof(uint16_t) * (size_t)ew * eh);
    if (d == NULL)
        return;
    for (int y = 0; y < eh; y++)
        for (int x = 0; x < ew; x++)
        {
            const int u = x - SP_FRINGE, v = y - SP_FRINGE;
            d[y * ew + x] = ((u >= 0) && (v >= 0) && (u < w) && (v < h) && p->mask[v * w + u]) ? 0 : 60000;
        }
    for (int pass = 0; pass < 2; pass++)
    {
        const int y0 = pass ? eh - 1 : 0, y1 = pass ? -1 : eh, sy = pass ? -1 : 1;
        const int x0 = pass ? ew - 1 : 0, x1 = pass ? -1 : ew, sx = pass ? -1 : 1;
        for (int y = y0; y != y1; y += sy)
            for (int x = x0; x != x1; x += sx)
            {
                uint16_t best = d[y * ew + x];
                const int nb[4][3] = {{-sx, 0, 3}, {0, -sy, 3}, {-sx, -sy, 4}, {sx, -sy, 4}};
                for (int k = 0; k < 4; k++)
                {
                    const int nx = x + nb[k][0], ny = y + nb[k][1];
                    if ((nx < 0) || (ny < 0) || (nx >= ew) || (ny >= eh))
                        continue;
                    const int c = d[ny * ew + nx] + nb[k][2];
                    if (c < best)
                        best = (uint16_t)c;
                }
                d[y * ew + x] = best;
            }
    }
    for (int i = 0; i < ew * eh; i++)
        p->dist[i] = (uint8_t)min(255, (int)d[i]);
    free(d);
}

/** Reads the piece in folder dir (a full path); false (and a warning) when it isn't usable. */
static TbBool sp_load_folder(const char *dir, const char *folder, struct SpPiece *p)
{
    memset(p, 0, sizeof(*p));
    snprintf(p->where, sizeof(p->where), "%s", folder);
    snprintf(p->name, sizeof(p->name), "%s", folder);
    p->cmin = 1;
    p->cmax = 9;
    p->weight = 10;
    p->chance = 100;
    char path[600];
    size_t len;
    uint32_t hash = 2166136261u;
    snprintf(path, sizeof(path), "%s/setpiece.cfg", dir);
    uint8_t *cfg = sp_read(path, &len);
    if (cfg == NULL)
    {
        WARNLOG("World: set piece %s: no setpiece.cfg: left out", folder);
        return false;
    }
    sp_parse_cfg((const char *)cfg, folder, p);
    hash = sp_fnv(hash, cfg, len);
    free(cfg);
    if (p->once && (p->cmin != p->cmax || p->cmin > 9))
    {
        WARNLOG("World: set piece %s: ONCE needs one circle (1-9)", folder);
        return false;
    }
    char *maps[4];
    const int nmaps = sp_list(dir, false, ".slb", maps, 4);
    if (nmaps <= 0)
    {
        WARNLOG("World: set piece %s: no map (.slb) in its folder: left out", folder);
        return false;
    }
    char base[300];
    snprintf(base, sizeof(base), "%s/%.*s", dir, (int)(strlen(maps[0]) - 4), maps[0]);
    for (int i = 0; i < nmaps; i++)
        free(maps[i]);
    /* the size */
    int w = 85, h = 85;
    for (int e = 0; e < 2; e++)
    {
        snprintf(path, sizeof(path), "%s.%s", base, e ? "lif" : "lof");
        uint8_t *t = sp_read(path, &len);
        if (t == NULL)
            continue;
        const TbBool got = sp_mapsize((const char *)t, &w, &h);
        free(t);
        if (got)
            break;
    }
    if ((w < 3) || (h < 3) || (w > SP_MAX_SIDE) || (h > SP_MAX_SIDE))
    {
        WARNLOG("World: set piece %s: map size %dx%d is not 3-%d slabs a side: left out", folder, w, h, SP_MAX_SIDE);
        return false;
    }
    p->w = w;
    p->h = h;
    const int sw = 3 * w + 1, sh = 3 * h + 1;
    snprintf(path, sizeof(path), "%s.slb", base);
    uint8_t *slb = sp_read(path, &len);
    if ((slb == NULL) || (len < (size_t)2 * w * h))
    {
        WARNLOG("World: set piece %s: its .slb is not %dx%d slabs: left out", folder, w, h);
        free(slb);
        return false;
    }
    hash = sp_fnv(hash, slb, len);
    snprintf(path, sizeof(path), "%s.own", base);
    size_t olen;
    uint8_t *own = sp_read(path, &olen);
    if ((own == NULL) || (olen < (size_t)sw * sh))
    {
        WARNLOG("World: set piece %s: its .own is missing or short: left out", folder);
        free(slb);
        free(own);
        return false;
    }
    hash = sp_fnv(hash, own, olen);
    p->kind = (uint8_t *)malloc((size_t)w * h);
    p->owner = (uint8_t *)calloc((size_t)w * h, 1);
    p->tex = (uint8_t *)calloc((size_t)w * h, 1);
    p->door = (uint8_t *)calloc((size_t)w * h, 1);
    p->mask = (uint8_t *)calloc((size_t)w * h, 1);
    p->dist = (uint8_t *)malloc((size_t)(w + 2 * SP_FRINGE) * (h + 2 * SP_FRINGE));
    p->things = (struct SpThing *)malloc(sizeof(struct SpThing) * SP_MAX_THINGS);
    uint8_t *player_of = (uint8_t *)malloc((size_t)w * h);
    if (!p->kind || !p->owner || !p->tex || !p->door || !p->mask || !p->dist || !p->things || !player_of)
    {
        free(slb);
        free(own);
        free(player_of);
        sp_free_piece(p);
        return false;
    }
    for (int i = 0; i < w * h; i++)
    {
        unsigned k = (unsigned)(slb[2 * i] | (slb[2 * i + 1] << 8));
        if (k >= (unsigned)game.conf.slab_conf.slab_types_count)
            k = SlbT_ROCK;
        p->kind[i] = (uint8_t)k;
        const int x = i % w, y = i / w;
        player_of[i] = own[(3 * y + 1) * sw + 3 * x + 1];
    }
    free(slb);
    free(own);
    /* textures: the .slx per slab, else the map's own (.inf) */
    int inf_tex = 0;
    snprintf(path, sizeof(path), "%s.inf", base);
    uint8_t *inf = sp_read(path, &len);
    if ((inf != NULL) && (len >= 1))
        inf_tex = inf[0];
    free(inf);
    snprintf(path, sizeof(path), "%s.slx", base);
    uint8_t *slx = sp_read(path, &len);
    for (int i = 0; i < w * h; i++)
        p->tex[i] = (uint8_t)(((slx != NULL) && (len >= (size_t)w * h) && slx[i]) ? slx[i] : inf_tex);
    if (slx != NULL)
        hash = sp_fnv(hash, slx, len);
    free(slx);
    /* things */
    int bad = 0;
    snprintf(path, sizeof(path), "%s.tngfx", base);
    uint8_t *tng = sp_read(path, &len);
    if (tng != NULL)
    {
        hash = sp_fnv(hash, tng, len);
        sp_read_things_tngfx(p, tng, folder, &bad);
    } else
    {
        snprintf(path, sizeof(path), "%s.tng", base);
        tng = sp_read(path, &len);
        if (tng != NULL)
        {
            hash = sp_fnv(hash, tng, len);
            sp_read_things_tng(p, tng, len, NULL, &bad);
        }
    }
    free(tng);
    /* action points (.aptfx, else .apt) and hero gates, for the map's script */
    snprintf(path, sizeof(path), "%s.aptfx", base);
    uint8_t *apt = sp_read(path, &len);
    if (apt != NULL)
    {
        hash = sp_fnv(hash, apt, len);
        VALUE root, *rp = &root;
        char err[255] = "";
        if (toml_parse((char *)apt, err, sizeof(err), rp) == 0)
        {
            VALUE *arr = value_dict_get(rp, "actionpoint");
            VALUE *common = value_dict_get(rp, "common");
            const int total = (value_type(arr) == VALUE_ARRAY) ? value_array_size(arr) :
                ((common != NULL) ? value_int32(value_dict_get(common, "ActionPointsCount")) : 0);
            for (int k = 0; (k < total) && (p->naps < 64); k++)
            {
                VALUE *sec = arr;
                char key[32];
                if (value_type(arr) == VALUE_ARRAY)
                    sec = value_array_get(arr, k);
                else
                {
                    snprintf(key, sizeof(key), "actionpoint%d", k);
                    sec = value_dict_get(rp, key);
                }
                if (value_type(sec) != VALUE_DICT)
                    continue;
                struct SpScriptPoint *ap = &p->aps[p->naps++];
                ap->num = (uint16_t)max(0, value_int32(value_dict_get(sec, "PointNumber")));
                ap->x = (int32_t)value_read_stl_coord(value_dict_get(sec, "SubtileX"));
                ap->y = (int32_t)value_read_stl_coord(value_dict_get(sec, "SubtileY"));
                ap->range = (int32_t)value_read_stl_coord(value_dict_get(sec, "PointRange"));
            }
            value_fini(rp);
        }
        free(apt);
    } else
    {
        snprintf(path, sizeof(path), "%s.apt", base);
        apt = sp_read(path, &len);
        if ((apt != NULL) && (len >= 4))
        {
            hash = sp_fnv(hash, apt, len);
            const uint32_t total = (uint32_t)(apt[0] | (apt[1] << 8) | (apt[2] << 16) | ((uint32_t)apt[3] << 24));
            for (uint32_t k = 0; (k < total) && (4 + (k + 1) * 8 <= len) && (p->naps < 64); k++)
            {
                const uint8_t *r = apt + 4 + k * 8;
                struct SpScriptPoint *ap = &p->aps[p->naps++];
                ap->x = r[0] | (r[1] << 8);
                ap->y = r[2] | (r[3] << 8);
                ap->range = r[4] | (r[5] << 8);
                ap->num = (uint16_t)(r[6] | (r[7] << 8));
            }
        }
        free(apt);
    }
    for (int t = 0; (t < p->nthings) && (p->ngates < 16); t++)
    {
        const struct SpThing *th = &p->things[t];
        if ((th->oclass == TCls_Object) && (th->model > 0) && (th->model < game.conf.object_conf.object_types_count) &&
            (get_object_model_stats(th->model)->genre == OCtg_HeroGate))
        {
            struct SpScriptPoint *g = &p->gates[p->ngates++];
            g->num = th->extra;
            g->x = th->x;
            g->y = th->y;
            g->range = COORD_PER_STL * 3;
        }
    }
    /* the script (.txt); a .lua is left out (KeeperFX's Lua speaks to the whole level) */
    int script_kept = 0, script_dropped = 0;
    snprintf(path, sizeof(path), "%s.txt", base);
    uint8_t *txt = sp_read(path, &len);
    if (txt != NULL)
    {
        hash = sp_fnv(hash, txt, len);
        p->script = sp_script_parse((const char *)txt, folder, &script_kept, &script_dropped);
        free(txt);
    }
    snprintf(path, sizeof(path), "%s.lua", base);
    if (LbFileExists(path))
        WARNLOG("World: set piece %s: its Lua script is left out (set pieces run DK scripts, .txt)", folder);
    /* static lights (.lgtfx, else .lgt); dynamic ones are left out (a light that moves belongs to a thing) */
    int dynamic_lights = 0;
    p->lights = (struct SpLight *)malloc(sizeof(struct SpLight) * SP_MAX_LIGHTS);
    snprintf(path, sizeof(path), "%s.lgtfx", base);
    uint8_t *lgt = sp_read(path, &len);
    if ((lgt != NULL) && (p->lights != NULL))
    {
        hash = sp_fnv(hash, lgt, len);
        VALUE root, *rp = &root;
        char err[255] = "";
        if (toml_parse((char *)lgt, err, sizeof(err), rp) == 0)
        {
            VALUE *arr = value_dict_get(rp, "light");
            VALUE *common = value_dict_get(rp, "common");
            const int total = (value_type(arr) == VALUE_ARRAY) ? value_array_size(arr) :
                ((common != NULL) ? value_int32(value_dict_get(common, "LightsCount")) : 0);
            for (int k = 0; (k < total) && (p->nlights < SP_MAX_LIGHTS); k++)
            {
                VALUE *sec;
                char key[32];
                if (value_type(arr) == VALUE_ARRAY)
                    sec = value_array_get(arr, k);
                else
                {
                    snprintf(key, sizeof(key), "light%d", k);
                    sec = value_dict_get(rp, key);
                }
                if (value_type(sec) != VALUE_DICT)
                    continue;
                if (value_coerce_bool(value_dict_get(sec, "Dynamic")))
                {
                    dynamic_lights++;
                    continue;
                }
                struct SpLight *l = &p->lights[p->nlights++];
                l->x = (int32_t)value_read_stl_coord(value_dict_get(sec, "SubtileX"));
                l->y = (int32_t)value_read_stl_coord(value_dict_get(sec, "SubtileY"));
                l->z = (int32_t)value_read_stl_coord(value_dict_get(sec, "SubtileZ"));
                l->radius = (uint16_t)value_read_stl_coord(value_dict_get(sec, "LightRange"));
                l->intensity = (uint8_t)value_uint32(value_dict_get(sec, "LightIntensity"));
                l->flags = 0;
            }
            value_fini(rp);
        }
    } else if (p->lights != NULL)
    {
        free(lgt);
        snprintf(path, sizeof(path), "%s.lgt", base);
        lgt = sp_read(path, &len);
        if ((lgt != NULL) && (len >= 4))
        {
            hash = sp_fnv(hash, lgt, len);
            const uint32_t total = (uint32_t)(lgt[0] | (lgt[1] << 8) | (lgt[2] << 16) | ((uint32_t)lgt[3] << 24));
            for (uint32_t k = 0; (k < total) && (4 + (k + 1) * 20 <= len) && (p->nlights < SP_MAX_LIGHTS); k++)
            {
                const uint8_t *r = lgt + 4 + k * 20; /* LegacyInitLight */
                if (r[17] != 0)
                {
                    dynamic_lights++;
                    continue;
                }
                struct SpLight *l = &p->lights[p->nlights++];
                l->radius = (uint16_t)(r[0] | (r[1] << 8));
                l->intensity = r[2];
                l->flags = r[3];
                l->x = r[10] | (r[11] << 8);
                l->y = r[12] | (r[13] << 8);
                l->z = r[14] | (r[15] << 8);
            }
        }
    }
    free(lgt);
    /* what is under the bridges (the world's chunks don't keep it: world_setpiece_columns_box puts it back) */
    snprintf(path, sizeof(path), "%s.wlb", base);
    uint8_t *wlb = sp_read(path, &len);
    if ((wlb != NULL) && (len >= (size_t)w * h))
    {
        p->wlb = wlb;
        wlb = NULL;
    }
    free(wlb);
    /* columns */
    snprintf(path, sizeof(path), "%s.clm", base);
    uint8_t *clm = sp_read(path, &len);
    snprintf(path, sizeof(path), "%s.dat", base);
    size_t dlen;
    uint8_t *dat = sp_read(path, &dlen);
    if ((clm != NULL) && (dat != NULL) && (len >= 8) && (dlen >= (size_t)2 * sw * sh))
    {
        int total = (int)(clm[0] | (clm[1] << 8) | (clm[2] << 16) | ((uint32_t)clm[3] << 24));
        const int fit = (int)((len - 8) / sizeof(struct Column));
        if ((total < 0) || (total > fit))
            total = fit;
        p->clm = (struct Column *)malloc(sizeof(struct Column) * (size_t)max(total, 1));
        p->dat = (uint16_t *)malloc(sizeof(uint16_t) * (size_t)sw * sh);
        if ((p->clm != NULL) && (p->dat != NULL))
        {
            memcpy(p->clm, clm + 8, sizeof(struct Column) * (size_t)total);
            p->nclm = total;
            for (int i = 0; i < sw * sh; i++)
                p->dat[i] = (uint16_t)(-(int)(dat[2 * i] | (dat[2 * i + 1] << 8)));
            hash = sp_fnv(hash, clm, len);
            hash = sp_fnv(hash, dat, dlen);
        } else
        {
            free(p->clm);
            free(p->dat);
            p->clm = NULL;
            p->dat = NULL;
        }
    }
    free(clm);
    free(dat);
    /* the keepers: players 1-7 with a heart (not the heroes, nor nobody) */
    for (int pl = 1; pl < PLAYERS_COUNT && p->nkeepers < SP_MAX_KEEPERS; pl++)
    {
        if ((pl == PLAYER_GOOD) || (pl == PLAYER_NEUTRAL))
            continue;
        int n = 0;
        long sx = 0, sy = 0;
        int bx1 = w, by1 = h, bx2 = -1, by2 = -1;
        for (int i = 0; i < w * h; i++)
        {
            if (player_of[i] != pl)
                continue;
            bx1 = min(bx1, i % w);
            by1 = min(by1, i / w);
            bx2 = max(bx2, i % w);
            by2 = max(by2, i / w);
            if (p->kind[i] == SlbT_DUNGHEART)
            {
                sx += i % w;
                sy += i / w;
                n++;
            }
        }
        if (n == 0)
            continue;
        struct SpKeeper *k = &p->keepers[p->nkeepers++];
        k->player = (uint8_t)pl;
        k->hx = (int)(sx / n);
        k->hy = (int)(sy / n);
        k->bx1 = bx1;
        k->by1 = by1;
        k->bx2 = bx2;
        k->by2 = by2;
    }
    /* owners and the endless rules on slabs */
    for (int i = 0; i < w * h; i++)
    {
        const int pl = player_of[i];
        uint8_t o = SPO_Neutral;
        if (pl == PLAYER_GOOD)
            o = SPO_Heroes;
        for (int k = 0; k < p->nkeepers; k++)
            if (p->keepers[k].player == pl)
                o = (uint8_t)(SPO_Keeper0 + k);
        SlabKind kind = sp_slab_rule((SlabKind)p->kind[i]);
        if (p->bloody_pool_temples && (kind == SlbT_TEMPLE) && (o >= SPO_Keeper0) &&
            (SlbT_BLOODY_POOL < game.conf.slab_conf.slab_types_count))
            kind = SlbT_BLOODY_POOL;
        if ((kind == SlbT_DUNGHEART) && (o == SPO_Neutral))
            kind = (p->crowns || p->eclipse) ? SlbT_ROCK_FLOOR : SlbT_CLAIMED; /* player 0's heart, or a heart nobody keeps: floor (the heroes keep theirs) */
        if (slab_kind_has_no_ownership(kind))
            o = SPO_Neutral;
        p->kind[i] = (uint8_t)kind;
        p->owner[i] = o;
    }
    free(player_of);
    /* things: owners, doors onto their slabs, the endless rules */
    int boxes = 0, books = 0, turned = 0, gens = 0, kept = 0;
    int trap_slot = 0;
    const long braced = get_id(door_desc, "BRACED");
    for (int t = 0; t < p->nthings; t++)
    {
        struct SpThing th = p->things[t];
        const int sx = th.x / (COORD_PER_STL * STL_PER_SLB), sy = th.y / (COORD_PER_STL * STL_PER_SLB);
        if ((sx < 0) || (sy < 0) || (sx >= w) || (sy >= h))
            continue;
        uint8_t o = SPO_Neutral;
        if (th.owner == PLAYER_GOOD)
            o = SPO_Heroes;
        for (int k = 0; k < p->nkeepers; k++)
            if (p->keepers[k].player == th.owner)
                o = (uint8_t)(SPO_Keeper0 + k);
        if (th.oclass == TCls_Door)
        {
            p->door[sy * w + sx] = (uint8_t)th.model;
            continue;
        }
        if (th.oclass == TCls_Object)
        {
            const ThingModel m = sp_object_rule((ThingModel)th.model, &boxes, &books, &turned);
            if (m <= 0)
                continue;
            th.model = (uint16_t)m;
        }
        else if (th.oclass == TCls_Trap)
        {
            /* Number these before chunk clipping so a castle has just one rotation. */
            th.extra = p->trap_cycle[0] && !sp_fixed_trap(th.model) ? trap_slot++ : max(get_trap_model_stats(th.model)->shots, 1);
        }
        else if (th.oclass == TCls_Creature && p->garrison && th.owner == 7 && sx < 128 && sy < 128)
        {
            const TbBool elite = sx >= p->elite_x1 && sx <= p->elite_x2 && sy >= p->elite_y1 && sy <= p->elite_y2;
            th.extra = UD_POST | (elite ? UD_ELITE : 0) | (sy << 7) | sx;
        }
        else if (th.oclass != TCls_Creature)
        {
            gens++;
            continue;
        }
        if (p->eclipse && th.oclass == TCls_Creature && th.owner == PLAYER_GOOD)
        {
            if (sx == 31 && sy == 197) th.extra = SH_TRIAL;
            if (sx == 270 && sy == 206) th.extra = SH_TRIAL+1;
            if (sx == 270 && sy == 93) th.extra = SH_TRIAL+2;
        }
        th.owner = o;
        p->things[kept++] = th;
    }
    p->nthings = kept;
    if (p->crowns)
    {
        unsigned gates = 0;
        for (int i = 0; i < p->ngates; ++i)
            if (p->gates[i].num >= 1 && p->gates[i].num <= 5)
                gates |= 1u << (p->gates[i].num-1);
        /* The loader sorts by map owner. Never treat a missing gate as a bit index. */
        if (!p->once || w != 300 || h != 300 || p->nkeepers != 5 || p->ngates != 5 || gates != 31 ||
            p->keepers[0].player != 1 || p->keepers[1].player != 2 || p->keepers[2].player != 3 ||
            p->keepers[3].player != 6 || p->keepers[4].player != 8 || get_id(creature_desc, "DROW") <= 0 || p->script)
        {
            WARNLOG("World: %s requires the five Crown owners, gates 1-5, Drow and no script", folder);
            sp_free_piece(p);
            return false;
        }
    }
    if (p->eclipse && (!p->once || p->cmin != 9 || p->cmax != 9 || w != 300 || h != 300 ||
        p->nkeepers != 2 || p->keepers[1].player != 7 || p->ngates != 6 || !p->script ||
        get_id(creature_desc,"DROW") <= 0 || get_id(creature_desc,"EARTH_ELEMENTAL") <= 0))
    {
        WARNLOG("World: incomplete Last Eclipse map or creature pack in %s",folder);
        sp_free_piece(p);
        return false;
    }
    if (p->hero_boss)
    {
        int bosses = 0;
        for (int i = 0; i < kept; i++)
            if (p->things[i].oclass == TCls_Creature && p->things[i].owner == SPO_Heroes && p->things[i].model == p->hero_boss)
                bosses++;
        if (bosses != 1 || !p->script || !p->has_heart_shield)
        {
            WARNLOG("World: set piece %s needs one HERO_BOSS, a script and HERO_HEART_SHIELD", folder);
            sp_free_piece(p);
            return false;
        }
    }
    /* a door slab with no door thing on it gets the door its kind says (braced when it says nothing) */
    for (int i = 0; i < w * h; i++)
    {
        if (!slab_kind_is_door((SlabKind)p->kind[i]))
            continue;
        if (p->door[i] == 0)
            p->door[i] = (uint8_t)((braced > 0) ? braced : 2);
        p->kind[i] = SlbT_CLAIMED;
    }
    /* Preserve the original SPC2 reservation across the steel and lectern exports. */
    if (p->eclipse && (hash == 0x8fe43678u || hash == 0x40be6e14u)) hash = 0xb51baf86u;
    p->hash = (hash == 0) ? 1 : hash;
    sp_blend(p);
    {
        /* a light on the land's own ground (outside the piece's shape) is left out */
        int kept_lights = 0;
        for (int k = 0; k < p->nlights; k++)
        {
            const int u = p->lights[k].x / (COORD_PER_STL * STL_PER_SLB), v = p->lights[k].y / (COORD_PER_STL * STL_PER_SLB);
            if ((u >= 0) && (v >= 0) && (u < w) && (v < h) && p->mask[v * w + u])
                p->lights[kept_lights++] = p->lights[k];
        }
        p->nlights = kept_lights;
    }
    if (p->cx2 < 0)
    {
        WARNLOG("World: set piece %s: nothing left of the map once its rock and earth joined to the edge are the land's: left out", folder);
        sp_free_piece(p);
        return false;
    }
    SYNCLOG("World: set piece %s (%s): %dx%d slabs, its own %dx%d of them, %d keepers, %d things (left out: %d special "
        "boxes and %d spellbooks endless worlds don't have, %d effect generators; %d spellbooks made research books)%s%s; "
        "%d static lights (%d dynamic left out), %d action points, %d hero gates, script: %d commands kept, %d left out",
        p->name, folder, w, h, p->cx2 - p->cx1 + 1, p->cy2 - p->cy1 + 1, p->nkeepers, p->nthings, boxes, books, gens,
        turned, (p->clm != NULL) ? ", own columns" : "", (bad > 0) ? ", some things unreadable" : "", p->nlights,
        dynamic_lights, p->naps, p->ngates,
        script_kept, script_dropped);
    return true;
}

static void sp_load_scope(const char *dir, const char *scope)
{
    char *names[SP_MAX_PIECES];
    const int n = sp_list(dir, true, NULL, names, SP_MAX_PIECES);
    for (int i = 0; i < n; i++)
    {
        if ((scope[0] == 0) && (strcasecmp(names[i], "official") == 0))
        {
            free(names[i]);
            continue;
        }
        if (sp_count < SP_MAX_PIECES-SP_CASTLE_DESIGNS)
        {
            char full[500], where[200];
            snprintf(full, sizeof(full), "%s/%s", dir, names[i]);
            snprintf(where, sizeof(where), "%s%s", scope, names[i]);
            struct SpPiece *p = &sp_pieces[sp_count];
            if (sp_load_folder(full, where, p))
            {
                TbBool taken = false;
                for (int j = 0; j < sp_count; j++)
                    taken = taken || (strcmp(sp_pieces[j].name, p->name) == 0);
                if (taken)
                {
                    WARNLOG("World: set piece %s: the name %s is taken already: left out", where, p->name);
                    sp_free_piece(p);
                } else
                    sp_count++;
            }
        }
        free(names[i]);
    }
}

static int sp_authored;
#include "world_castle.inc"
static void sp_reserve_once(const struct SpPiece *p);
static int sp_near_switch(void);
static void sp_load_pieces(void)
{
    if (sp_loaded)
        return;
    sp_loaded = true;
    for (int i = 0; i < sp_count; i++)
        sp_free_piece(&sp_pieces[i]);
    sp_count = 0;
    if (sp_pieces == NULL)
        sp_pieces = (struct SpPiece *)calloc(SP_MAX_PIECES, sizeof(struct SpPiece));
    if (sp_pieces == NULL)
        return;
    char dir[400];
    snprintf(dir, sizeof(dir), "%s", prepare_file_path(FGrp_VarLevels, "endless_cfgs/setpieces"));
    sp_load_scope(dir, "");
    const int own = sp_count;
    if (world_official_setpieces)
    {
        char odir[460];
        snprintf(odir, sizeof(odir), "%s/official", dir);
        sp_load_scope(odir, "official/");
    }
    sp_authored=sp_count;
    for (int i = 0; i < sp_authored; ++i)
    {
        const struct SpPiece *p = &sp_pieces[i];
        if (sp_near_switch() < 0) sp_reserve_once(p);
        if (p->eclipse)
            for (int j = 0; j < sp_state_count; ++j)
                if (sp_states[j].piece == p->hash)
                    eclipse_index = j;
        if (p->crowns)
            for (int j = 0; j < sp_state_count; j++)
                if (sp_states[j].piece == p->hash)
                {
                    crown_index = j;
                    crown_map = p;
                    break;
                }
    }
    if (world_gen_version()>=WG_FOREST_VERSION && get_id(creature_desc,"VAMPIRE_LORD")>0 &&
        get_id(creature_desc,"ZOMBIE")>0) {
        for (int i=0; i<SP_CASTLE_DESIGNS; i++)
            if (world_gen_version()>=WG_BLEND_VERSION)
                castle_key(&sp_pieces[sp_count++],i);
            else if (castle_piece(&sp_pieces[sp_count],i,0,0)) sp_count++;
    }
    SYNCLOG("World: %d set pieces (%d generated, %d of the player's own, %d of the creator's%s)",
        sp_count, sp_count-sp_authored, own, sp_authored-own,
        world_official_setpieces ? "" : ": the creator's are off in keeperfx.cfg, OFFICIAL_SET_PIECES");
}

static int sp_find(uint32_t hash)
{
    for (int i = 0; i < sp_count; i++)
        if (sp_pieces[i].hash == hash)
            return i;
    return -1;
}

/******************************************************************************/
/* what was decided */
static struct SpState *sp_state(int64_t rx, int64_t ry, TbBool add)
{
    for (int i = 0; i < sp_state_count; i++)
        if ((sp_states[i].rx == rx) && (sp_states[i].ry == ry))
            return &sp_states[i];
    if (!add)
        return NULL;
    if (sp_state_count >= sp_state_cap)
    {
        const int ncap = (sp_state_cap > 0) ? sp_state_cap * 2 : 32;
        struct SpState *n = (struct SpState *)realloc(sp_states, (size_t)ncap * sizeof(*n));
        if (n == NULL)
            return NULL;
        sp_states = n;
        sp_state_cap = ncap;
    }
    struct SpState *st = &sp_states[sp_state_count++];
    memset(st, 0, sizeof(*st));
    st->rx = rx;
    st->ry = ry;
    return st;
}

void world_setpieces_reset(void)
{
    for (int i = 0; i < sp_state_count; i++)
    {
        free(sp_states[i].run);
        free(sp_states[i].hero);
    }
    free(sp_states);
    sp_states = NULL;
    sp_state_count = sp_state_cap = 0;
    memset(crown_colour, 0, sizeof(crown_colour));
    crown_near = crown_ready = false;
    eclipse_index = -1;
    game.lion_scene=game.lion_rift=0;
    sp_playtest_immortal = false;
    crown_index = -1;
    crown_map = NULL;
    castle_forget();
    sp_loaded = false; /* read again (a file may have come) */
}

/******************************************************************************/
/* where */

/** The box of world slabs a piece placed at (x0, y0) changes, its blending ring included. */
static void sp_extent(const struct SpPiece *p, int64_t x0, int64_t y0, int64_t *x1, int64_t *y1, int64_t *x2, int64_t *y2)
{
    *x1 = x0 + p->cx1 - SP_FRINGE;
    *y1 = y0 + p->cy1 - SP_FRINGE;
    *x2 = x0 + p->cx2 + SP_FRINGE;
    *y2 = y0 + p->cy2 + SP_FRINGE;
}

static TbBool sp_box_made(int64_t x1, int64_t y1, int64_t x2, int64_t y2, int32_t skip_cx, int32_t skip_cy)
{
    for (int64_t cy = sp_floor_div(y1, WG_CHUNK); cy <= sp_floor_div(y2, WG_CHUNK); cy++)
        for (int64_t cx = sp_floor_div(x1, WG_CHUNK); cx <= sp_floor_div(x2, WG_CHUNK); cx++)
        {
            if ((cx == skip_cx) && (cy == skip_cy))
                continue;
            if (world_chunk_made((int32_t)cx, (int32_t)cy))
                return true;
        }
    return false;
}

/* why places were refused (the survey logs them) */
static int sp_why[8];
enum { SpW_Start = 0, SpW_Stamp, SpW_Keeper, SpW_Fortress, SpW_Land, SpW_Made };

/** Test switch KFX_WORLD_SETPIECENEAR=slabs (a played session, a test world only): pieces may stand from this far
 *  from the start (their nearest slab; else SP_START_DIST), and every region may hold one (else SP_REGION_CHANCE%). */
static int sp_near_switch(void)
{
    static int near = -2;
    if (near == -2)
    {
        const char *v = getenv("KFX_WORLD_SETPIECENEAR");
        near = (v != NULL) ? max(0, atoi(v)) : -1;
    }
    return near;
}

/* Mark the four contiguous panels during placement. Normal unsupported
 * doors would otherwise collapse before the first four-turn script tick. */
int world_eclipse_gate(MapSlabCoord x, MapSlabCoord y, int *step)
{
    if (eclipse_index < 0 || eclipse_index >= sp_state_count) return false;
    int64_t wx,wy;
    world_slab_to_world(x,y,&wx,&wy);
    const struct SpState *st = &sp_states[eclipse_index];
    const int64_t u = wx-st->x0, v = wy-st->y0;
    if (u<148 || u>151 || (v!=278 && v!=58)) return 0;
    *step = st->run ? st->run->flags[3][v==58] : 0;
    return (int)(u-147);
}

TbBool world_eclipse_reserved(int64_t x, int64_t y, int radius)
{
    if (eclipse_index < 0 || eclipse_index >= sp_state_count) return false;
    const struct SpState *st = &sp_states[eclipse_index];
    return x+radius >= st->x0-SP_FRINGE && x-radius < st->x0+300+SP_FRINGE &&
           y+radius >= st->y0-SP_FRINGE && y-radius < st->y0+300+SP_FRINGE;
}

TbBool world_crown_reserved(int64_t x, int64_t y, int radius)
{
    if (crown_index < 0)
        return false;
    const struct SpState *st = &sp_states[crown_index];
    return x+radius >= st->x0-SP_FRINGE && x-radius < st->x0+300+SP_FRINGE &&
           y+radius >= st->y0-SP_FRINGE && y-radius < st->y0+300+SP_FRINGE;
}

static TbBool sp_place_clear(int64_t x1, int64_t y1, int64_t x2, int64_t y2, TbBool reserve_fortresses)
{
    struct WgWorld *gen = world_generator();
    struct WgStructRef refs[2];
    /* the start: no slab of the piece within SP_START_DIST of it */
    struct WgStructRef start;
    wg_start_ref(gen, &start);
    const int64_t nx = max(x1, min(start.heart_x, x2)), ny = max(y1, min(start.heart_y, y2));
    if ((nx - start.heart_x) * (nx - start.heart_x) + (ny - start.heart_y) * (ny - start.heart_y) <
        (int64_t)((sp_near_switch() >= 0) ? sp_near_switch() : SP_START_DIST) *
        ((sp_near_switch() >= 0) ? sp_near_switch() : SP_START_DIST))
        return (sp_why[SpW_Start]++, false);
    if (world_stamps_overlap(x1 - SP_CLEAR, y1 - SP_CLEAR, x2 + SP_CLEAR, y2 + SP_CLEAR))
        return (sp_why[SpW_Stamp]++, false);
    /* (the heroes outposts keep off the pieces, which are decided first; portals and reward caves under a piece give
       way to it: in version 9 a portal stands about every 111 slabs, so nearly every whole map would cover one) */
    /* keepers (a rival pair is two of them, with its battlefield between) and fortresses keep further off */
    if (wg_structures_in(gen, x1 - SP_KEEPER_CLEAR, y1 - SP_KEEPER_CLEAR, x2 + SP_KEEPER_CLEAR, y2 + SP_KEEPER_CLEAR,
        1u << WgT_Keeper, refs, 2) > 0)
        return (sp_why[SpW_Keeper]++, false);
    /* From v13 fortress sites are proposals. They yield to this reservation in sh_clear_site. */
    if ((!reserve_fortresses || world_gen_version() < WG_BLEND_VERSION) &&
        wg_structures_in(gen, x1 - SP_FORT_CLEAR, y1 - SP_FORT_CLEAR, x2 + SP_FORT_CLEAR, y2 + SP_FORT_CLEAR,
        1u << WgT_Fortress, refs, 2) > 0)
        return (sp_why[SpW_Fortress]++, false);
    if (!world_land_fits(x1, y1, x2, y2, false))
        return (sp_why[SpW_Land]++, false);
    return true;
}

/* Keep each objective in the same circle as the site, including multi-Keeper maps. */
static TbBool sp_once_in_circle(const struct SpPiece *p, int64_t x0, int64_t y0)
{
    if (p->eclipse)
    {
        struct WgStructRef origin;
        wg_start_ref(world_generator(),&origin);
        if (world_circle_at_world(clamp(origin.heart_x,x0,x0+299),clamp(origin.heart_y,y0,y0+299)) != 9)
            return false;
    }
    if (world_circle_at_world(x0 + p->w/2, y0 + p->h/2) != p->cmin ||
        (p->has_heart_shield && world_circle_at_world(x0 + p->hhx, y0 + p->hhy) != p->cmin))
        return false;
    for (int i = 0; i < p->nkeepers; ++i)
        if (world_circle_at_world(x0 + p->keepers[i].hx, y0 + p->keepers[i].hy) != p->cmin)
            return false;
    return true;
}

/* A unique map gets a seeded site before the first regional roll. Its ordinary
 * SPC2 record survives streaming, destruction of its Heart and save/load. */
static void sp_reserve_once(const struct SpPiece *p)
{
    struct WgWorld *gen = world_generator();
    if (!p->once || !wg_value(wg_options(gen), WoPiece) || p->weight <= 0 || p->chance <= 0)
        return;
    for (int i = 0; i < sp_state_count; ++i)
        if (sp_states[i].piece == p->hash)
            return;
    struct SpRng rng = {wg_world_seed(gen) ^ sp_mix(p->hash)};
    if (sp_rand(&rng, 100) >= p->chance)
        return;
    const int pad = SP_CLEAR + SP_FRINGE;
    const int dx = SP_REGION - 2*pad - (p->cx2 - p->cx1);
    const int dy = SP_REGION - 2*pad - (p->cy2 - p->cy1);
    if (dx <= 0 || dy <= 0)
        return;
    struct WgStructRef start;
    wg_start_ref(gen, &start);
    /* Circle nine has no outer end. Search a belt beyond the eighth boundary. */
    const int radius = wg_circle_end(wg_options(gen), p->cmin) / SP_REGION + (p->cmin == 9 ? 7 : 1);
    const int side = 2*radius + 1;
    const int regions = side*side;
    /* A stride coprime to side visits the entire square, in seed order. */
    int r = sp_rand(&rng, regions);
    const int step = side * sp_rand(&rng, side) + 1;
    for (int n = 0; n < regions; ++n, r = (r + step) % regions)
    {
        const int64_t rx = sp_floor_div(start.heart_x, SP_REGION) + r%side - radius;
        const int64_t ry = sp_floor_div(start.heart_y, SP_REGION) + r/side - radius;
        if (sp_state(rx, ry, false))
            continue;
        /* Sample the available slack in both dimensions. Long narrow maps can
         * have just a few viable columns between a fortress and a keeper. */
        const int nx = (dx-1)/8 + 1, ny = (dy-1)/8 + 1;
        for (int k = 0; k < nx*ny; ++k)
        {
            const int64_t x0 = rx*SP_REGION + pad - p->cx1 + (dx-1)%8/2 + 8*(k%nx);
            const int64_t y0 = ry*SP_REGION + pad - p->cy1 + (dy-1)%8/2 + 8*(k/nx);
            const int64_t mx = x0 + p->w/2, my = y0 + p->h/2;
            if (!sp_once_in_circle(p, x0, y0))
                continue;
            const int biome = wg_biome_at(gen, mx, my);
            if (p->biomes && (biome < 0 || biome >= 32 || !(p->biomes & (1u << biome))))
                continue;
            int64_t x1, y1, x2, y2;
            sp_extent(p, x0, y0, &x1, &y1, &x2, &y2);
            if (sp_box_made(x1, y1, x2, y2, INT32_MIN, INT32_MIN) || !sp_place_clear(x1, y1, x2, y2, p->crowns || p->eclipse))
                continue;
            struct SpState *st = sp_state(rx, ry, true);
            if (!st)
                return;
            st->piece = p->hash;
            st->x0 = x0;
            st->y0 = y0;
            SYNCLOG("World: reserved %s in circle %d at (%lld,%lld)", p->name, p->cmin, (long long)x0, (long long)y0);
            return;
        }
    }
    WARNLOG("World: no suitable site for %s in circle %d", p->name, p->cmin);
}

/** The piece for a place: by weight among those its biome and circle allow and that fit in the region; -1 none. */
static int sp_pick(struct SpRng *rng, int64_t mx, int64_t my)
{
    struct WgWorld *gen = world_generator();
    const int biome = wg_biome_at(gen, mx, my);
    const int circle = world_circle_at_world(mx, my);
    /* In a named near-start playtest a different castle can otherwise win
     * the only reachable region. Ordinary worlds keep their weighted draw. */
    const char *reveal = sp_near_switch() >= 0 ? getenv("KFX_WORLD_SETPIECEREVEAL") : NULL;
    const char *play = sp_near_switch() >= 0 ? getenv("KFX_WORLD_SETPIECEPLAY") : NULL;
    const char *rc = reveal ? strchr(reveal, ',') : NULL;
    const char *want_name = (rc && rc[1]) ? (rc + 1) : ((play && play[0]) ? play : NULL);
    int total = 0;
    for (int pass = 0; pass < 2; pass++)
    {
        int r = pass ? sp_rand(rng, total) : 0;
        for (int i = 0; i < sp_count; i++)
        {
            const struct SpPiece *p = &sp_pieces[i];
            if (p->once && !want_name)
                continue;
            if (want_name && strcmp(want_name, p->name) != 0)
                continue;
            if ((p->biomes != 0) && ((biome < 0) || (biome >= 32) || !(p->biomes & (1u << biome))))
                continue;
            if (sp_black(p) && (circle<2 || get_id(creature_desc,"VAMPIRE_LORD")<=0 ||
                get_id(creature_desc,"ZOMBIE")<=0)) continue;
            /* A named near-start preview deliberately stages the encounter outside its circle. */
            if ((!(p->once && want_name) && (circle < p->cmin || circle > p->cmax)) || p->weight <= 0)
                continue;
            /* The generated family has a combined weight of four. Adding
             * designs must not crowd every authored map out of the draw. */
            int weight=p->weight;
            if (i>=sp_authored && !want_name) {
                if (i!=sp_authored) continue;
                weight=4;
            }
            if (pass == 0)
                total += weight;
            else if (r < weight) {
                if (i==sp_authored && !want_name)
                    return i+(world_gen_version()>=WG_BLEND_VERSION ? castle_choice(rng,mx,my,biome) :
                        sp_rand(rng,sp_count-sp_authored));
                return i;
            } else
                r -= weight;
        }
        if (total <= 0)
            return -1;
    }
    return -1;
}

static struct SpState *sp_decide(int64_t rx, int64_t ry, int32_t gen_cx, int32_t gen_cy)
{
    sp_load_pieces();
    struct SpState *st = sp_state(rx, ry, false);
    if (st != NULL)
        return st;
    struct WgWorld *gen = world_generator();
    struct SpRng rng;
    rng.s = wg_world_seed(gen) ^ sp_mix((uint64_t)rx * 0x2127599BF4325C37ULL) ^
        sp_mix((uint64_t)ry * 0x880355F21E6D1965ULL + 0x53504332ULL);
    const int region_roll = sp_rand(&rng,100);
    const int castle_rate = wg_value(wg_options(gen),WoCastle), piece_rate = wg_value(wg_options(gen),WoPiece);
    const TbBool may = (region_roll*100 < SP_REGION_CHANCE*max(castle_rate,piece_rate)) || (sp_near_switch() >= 0);
    st = sp_state(rx, ry, true);
    if ((st == NULL) || !may || (sp_count <= 0))
        return st;
    for (int k = 0; k < SP_SITES; k++)
    {
        const int64_t mx = rx * SP_REGION + SP_REGION / 8 + sp_rand(&rng, SP_REGION * 3 / 4);
        const int64_t my = ry * SP_REGION + SP_REGION / 8 + sp_rand(&rng, SP_REGION * 3 / 4);
        const int pi = sp_pick(&rng, mx, my);
        const int roll = sp_rand(&rng, 100);
        if (pi < 0)
            continue;
        const struct SpPiece *p = sp_site(pi,rx,ry);
        if (!p) continue;
        if (sp_near_switch()<0 && region_roll*100 >= SP_REGION_CHANCE*(sp_black(p) ? castle_rate : piece_rate))
            continue;
        if (roll >= p->chance)
            continue;
        /* the piece's own slabs centred on the place, the whole of it (ring and room) inside the region */
        int64_t x0 = mx - (p->cx1 + p->cx2) / 2, y0 = my - (p->cy1 + p->cy2) / 2;
        /* Named solo previews can nudge the start region's castle before normal placement checks. */
        if ((rx == 0) && (ry == 0) && (sp_near_switch() >= 0))
        {
            const char *offset = getenv("KFX_WORLD_SETPIECEOFFSET");
            const char *reveal = getenv("KFX_WORLD_SETPIECEREVEAL");
            const char *name = reveal ? strchr(reveal, ',') : NULL;
            int dx, dy;
            if (offset && name && (strcmp(name + 1, p->name) == 0) && (sscanf(offset, "%d,%d", &dx, &dy) == 2))
            {
                x0 += dx;
                y0 += dy;
            }
        }
        int64_t x1, y1, x2, y2;
        sp_extent(p, x0, y0, &x1, &y1, &x2, &y2);
        const int64_t lo_x = rx * SP_REGION + SP_CLEAR, hi_x = rx * SP_REGION + SP_REGION - 1 - SP_CLEAR;
        const int64_t lo_y = ry * SP_REGION + SP_CLEAR, hi_y = ry * SP_REGION + SP_REGION - 1 - SP_CLEAR;
        if (x2 - x1 > hi_x - lo_x || y2 - y1 > hi_y - lo_y)
            continue;
        if (x1 < lo_x) { x0 += lo_x - x1; }
        if (x2 > hi_x) { x0 -= x2 - hi_x; }
        if (y1 < lo_y) { y0 += lo_y - y1; }
        if (y2 > hi_y) { y0 -= y2 - hi_y; }
        sp_extent(p, x0, y0, &x1, &y1, &x2, &y2);
        if (sp_black(p) && !castle_outside_first(p,x0,y0)) continue;
        if (sp_box_made(x1, y1, x2, y2, gen_cx, gen_cy))
        {
            sp_why[SpW_Made]++;
            continue;
        }
        if ((p->crowns && crown_index >= 0) || !sp_place_clear(x1, y1, x2, y2, p->crowns || p->eclipse))
            continue;
        st = sp_state(rx, ry, false);
        st->piece = p->hash;
        st->x0 = x0;
        st->y0 = y0;
        if (p->eclipse) eclipse_index = (int)(st-sp_states);
        if (p->crowns)
        {
            crown_index = (int)(st-sp_states);
            crown_map = p;
        }
        SYNCLOG("World: set piece %s at world slabs (%lld,%lld)-(%lld,%lld), place %d of region (%lld,%lld)", p->name,
            (long long)(x0 + p->cx1), (long long)(y0 + p->cy1), (long long)(x0 + p->cx2), (long long)(y0 + p->cy2), k,
            (long long)rx, (long long)ry);
        return st;
    }
    return sp_state(rx, ry, false);
}

/******************************************************************************/
/* the chunks */

/** The blending ring's width at a world slab, in thirds of a slab: 2-5 slabs, wandering smoothly with the place. */
static int sp_ring_at(int64_t wx, int64_t wy)
{
    const int64_t cell = 7;
    const int64_t gx = sp_floor_div(wx, cell), gy = sp_floor_div(wy, cell);
    const int fx = (int)(wx - gx * cell), fy = (int)(wy - gy * cell);
    const uint64_t salt = wg_world_seed(world_generator()) ^ 0x52494E47ULL;
    int v[4];
    for (int k = 0; k < 4; k++)
        v[k] = (int)(sp_mix(salt ^ sp_mix((uint64_t)(gx + (k & 1)) * 0x9E3779B1ULL) ^ ((uint64_t)(gy + (k >> 1)) * 0x85EBCA77ULL)) % 1000);
    const int top = v[0] * (int)(cell - fx) + v[1] * fx, bot = v[2] * (int)(cell - fx) + v[3] * fx;
    const int n = (top * (int)(cell - fy) + bot * fy) / (int)(cell * cell); /* 0..999 */
    return 6 + (n * 9) / 1000; /* 6..15 thirds: 2..5 slabs */
}

static int sp_keeper_slot(struct SetPieceOverlay *ov, const struct SpPiece *p, int k, int64_t x0, int64_t y0)
{
    const struct SpKeeper *pk = &p->keepers[k];
    const int64_t hx = x0 + pk->hx, hy = y0 + pk->hy;
    for (int i = 0; i < ov->keeper_count; i++)
        if ((ov->keepers[i].heart_x == hx) && (ov->keepers[i].heart_y == hy))
            return i;
    if (ov->keeper_count >= SETPIECE_CHUNK_KEEPERS)
        return -1;
    struct SetPieceKeeper *sk = &ov->keepers[ov->keeper_count];
    sk->origin_x = x0;
    sk->origin_y = y0;
    sk->undead = pk->player == 7 ? &p->wards : NULL;
    sk->heart_x = hx;
    sk->heart_y = hy;
    sk->bbox_x1 = x0 + pk->bx1;
    sk->bbox_y1 = y0 + pk->by1;
    sk->bbox_x2 = x0 + pk->bx2;
    sk->bbox_y2 = y0 + pk->by2;
    const int half = max(pk->bx2 - pk->bx1, pk->by2 - pk->by1) / 2;
    sk->threat_radius = max(24, half + 12);
    sk->money = SP_DEFAULT_MONEY;
    return ov->keeper_count++;
}

static uint8_t sp_owner_in(struct SetPieceOverlay *ov, const struct SpPiece *p, uint8_t o, int64_t x0, int64_t y0)
{
    if (o < SPO_Keeper0)
        return o;
    const int slot = sp_keeper_slot(ov, p, o - SPO_Keeper0, x0, y0);
    return (slot >= 0) ? (uint8_t)(SPO_Keeper0 + slot) : (uint8_t)SPO_Neutral;
}

static int sp_overlay_state(const struct SpState *st, int32_t cx, int32_t cy, struct SetPieceOverlay *ov)
{
    const int pi = sp_find(st->piece);
    if (pi < 0)
        return 0;
    const struct SpPiece *p = sp_site(pi,st->rx,st->ry);
    if (!p) return 0;
    const int64_t wx1 = (int64_t)cx * WG_CHUNK, wy1 = (int64_t)cy * WG_CHUNK;
    const int ew = p->w + 2 * SP_FRINGE;
    const uint64_t castle = sp_mix(world_seed() ^ sp_mix(st->x0) ^ sp_mix(st->y0 + 73));
    int decided = 0;
    for (int j = 0; j < WG_CHUNK; j++)
        for (int i = 0; i < WG_CHUNK; i++)
        {
            const int64_t gx = wx1 + i, gy = wy1 + j;
            const int64_t u = gx - st->x0, v = gy - st->y0;
            if ((u < -SP_FRINGE) || (v < -SP_FRINGE) || (u >= p->w + SP_FRINGE) || (v >= p->h + SP_FRINGE))
                continue;
            const int c = j * WG_CHUNK + i;
            if ((u >= 0) && (v >= 0) && (u < p->w) && (v < p->h) && p->mask[v * p->w + u])
            {
                const int s = (int)(v * p->w + u);
                ov->set[c] = 1;
                ov->kind[c] = p->kind[s];
                ov->owner[c] = sp_owner_in(ov, p, p->owner[s], st->x0, st->y0);
                ov->texture[c] = p->tex[s];
                ov->door[c] = p->door[s];
                decided++;
                continue;
            }
            const int d = p->dist[(v + SP_FRINGE) * ew + (u + SP_FRINGE)];
            if ((d > 0) && (d <= sp_ring_at(gx, gy)) && (ov->set[c] == 0))
            {
                ov->set[c] = 2;
                ov->kind[c] = SlbT_EARTH;
                decided++;
            }
        }
    for (int t = 0; t < p->nthings; t++)
    {
        const struct SpThing *th = &p->things[t];
        const int64_t wxm = st->x0 * (COORD_PER_STL * STL_PER_SLB) + th->x, wym = st->y0 * (COORD_PER_STL * STL_PER_SLB) + th->y;
        const int64_t rxm = wxm - wx1 * (COORD_PER_STL * STL_PER_SLB), rym = wym - wy1 * (COORD_PER_STL * STL_PER_SLB);
        if ((rxm < 0) || (rym < 0) || (rxm >= WG_CHUNK * COORD_PER_STL * STL_PER_SLB) ||
            (rym >= WG_CHUNK * COORD_PER_STL * STL_PER_SLB) || (ov->thing_count >= SETPIECE_OVERLAY_THINGS))
            continue;
        const int sx = th->x / (COORD_PER_STL * STL_PER_SLB), sy = th->y / (COORD_PER_STL * STL_PER_SLB);
        if (!p->mask[sy * p->w + sx])
            continue; /* on the land's own ground */
        struct SetPieceThing *o = &ov->things[ov->thing_count++];
        memset(o, 0, sizeof(*o));
        o->oclass = th->oclass;
        o->model = th->model;
        o->owner = sp_owner_in(ov, p, th->owner, st->x0, st->y0);
        o->level = th->level;
        o->x = (int32_t)rxm;
        o->y = (int32_t)rym;
        o->extra = th->extra;
        o->gold = th->gold;
        if (th->oclass == TCls_Trap && p->trap_cycle[0] && !sp_fixed_trap(th->model))
        {
            /* Rotate complete trios independently, including the old boulder positions. */
            const uint64_t spin = sp_mix(castle + th->extra / 3);
            o->model = p->trap_cycle[(spin % 3 + th->extra % 3) % 3];
            o->extra = max(1, get_trap_model_stats(o->model)->shots);
        }
        if (th->oclass == TCls_Creature && (th->extra & UD_POST))
        {
            static const char *const kinds[] = {"SKELETON", "GHOST", "VAMPIRE", "ZOMBIE"};
            struct SpRng rng = {sp_mix(castle ^ ((uint64_t)th->x << 32) ^ th->y)};
            /* Zombies refuse research. A Library post needs a worker who accepts that duty. */
            const int choices = p->kind[sy * p->w + sx] == SlbT_LIBRARY ? 3 : 4;
            const int kind = (th->extra & UD_ELITE) ? 2 : sp_rand(&rng, choices);
            long model = get_id(creature_desc, kinds[kind]);
            if (model > 0) o->model = model;
            o->level = sp_rand(&rng, 3); /* same -1 / 0 / +1 roll as a fortress */
        }
    }
    return decided;
}

/** The regions whose pieces may reach into the box. */
static void sp_regions_of(int64_t x1, int64_t y1, int64_t x2, int64_t y2, int64_t *rx1, int64_t *ry1, int64_t *rx2, int64_t *ry2)
{
    *rx1 = sp_floor_div(x1, SP_REGION);
    *ry1 = sp_floor_div(y1, SP_REGION);
    *rx2 = sp_floor_div(x2, SP_REGION);
    *ry2 = sp_floor_div(y2, SP_REGION);
}

int world_setpiece_overlay(int32_t cx, int32_t cy, struct SetPieceOverlay *ov)
{
    memset(ov, 0, sizeof(*ov));
    if (!sp_active())
        return 0;
    const int64_t wx1 = (int64_t)cx * WG_CHUNK, wy1 = (int64_t)cy * WG_CHUNK;
    int64_t rx1, ry1, rx2, ry2;
    sp_regions_of(wx1, wy1, wx1 + WG_CHUNK - 1, wy1 + WG_CHUNK - 1, &rx1, &ry1, &rx2, &ry2);
    int decided = 0;
    for (int64_t ry = ry1; ry <= ry2; ry++)
        for (int64_t rx = rx1; rx <= rx2; rx++)
        {
            const struct SpState *st = sp_decide(rx, ry, cx, cy);
            if ((st != NULL) && (st->piece != 0))
                decided += sp_overlay_state(st, cx, cy, ov);
        }
    return decided;
}

TbBool world_setpiece_mark(int64_t wx, int64_t wy, int64_t *mx, int64_t *my)
{
    /* Look up an existing site only. Scouting must never roll a new piece. */
    const struct SpState *st = sp_state(sp_floor_div(wx,SP_REGION), sp_floor_div(wy,SP_REGION), false);
    if (!st || !st->piece)
        return false;
    const struct SpPiece *p = sp_site(sp_find(st->piece),st->rx,st->ry);
    if (!p || !sp_black(p))
        return false;
    const int x = wx-st->x0, y = wy-st->y0;
    if (x < 0 || y < 0 || x >= p->w || y >= p->h || !p->mask[y*p->w+x])
        return false;
    *mx = st->x0 + (p->cx1+p->cx2)/2;
    *my = st->y0 + (p->cy1+p->cy2)/2;
    return true;
}

TbBool world_setpiece_in_box(int64_t x1, int64_t y1, int64_t x2, int64_t y2)
{
    if (!sp_active())
        return false;
    int64_t rx1, ry1, rx2, ry2;
    sp_regions_of(x1, y1, x2, y2, &rx1, &ry1, &rx2, &ry2);
    for (int64_t ry = ry1; ry <= ry2; ry++)
        for (int64_t rx = rx1; rx <= rx2; rx++)
        {
            const struct SpState *st = sp_decide(rx, ry, INT32_MIN, INT32_MIN);
            if ((st == NULL) || (st->piece == 0))
                continue;
            const int pi = sp_find(st->piece);
            if (pi < 0)
                continue;
            int64_t bx1, by1, bx2, by2;
            const struct SpPiece *p=sp_site(pi,st->rx,st->ry);
            if (!p) continue;
            sp_extent(p, st->x0, st->y0, &bx1, &by1, &bx2, &by2);
            if ((bx1 <= x2) && (x1 <= bx2) && (by1 <= y2) && (y1 <= by2))
                return true;
        }
    return false;
}

/******************************************************************************/
/* the pieces' own columns */
/* map_blocks.c, not in a header */
void place_column_on_map_element(struct Column *ncol, MapSubtlCoord stl_x, MapSubtlCoord stl_y);
/** Is this static light (attached to that slab, at that place) on the map already? */
static TbBool sp_light_there(SlabCodedCoords slbnum, const struct Coord3d *pos)
{
    long i = game.thing_lists[TngList_StaticLights].index;
    for (unsigned long k = 0; (i > 0) && (k <= LIGHTS_COUNT); k++)
    {
        const struct Light *lgt = &game.lish.lights[i];
        i = lgt->next_in_list;
        if ((lgt->attached_slb == slbnum) && (lgt->mappos.x.val == pos->x.val) && (lgt->mappos.y.val == pos->y.val))
            return true;
    }
    return false;
}

/** A placed piece's static lights on the engine slabs of the box that are still as the piece made them. Each is
 *  attached to its slab: a slab put away (its chunk freezes) or placed again (dug, claimed, built on) takes its light
 *  with it, as a torch's; the next time the slab comes in as the piece made it, the light comes back. */
static int sp_lights_box(const struct SpState *st, const struct SpPiece *p, MapSlabCoord ex1, MapSlabCoord ey1,
    MapSlabCoord ex2, MapSlabCoord ey2)
{
    int made = 0;
    for (int k = 0; k < p->nlights; k++)
    {
        const struct SpLight *l = &p->lights[k];
        const int u = l->x / (COORD_PER_STL * STL_PER_SLB), v = l->y / (COORD_PER_STL * STL_PER_SLB);
        MapSlabCoord ex, ey;
        if (!world_engine_slab(st->x0 + u, st->y0 + v, &ex, &ey) || (ex < ex1) || (ex > ex2) || (ey < ey1) || (ey > ey2))
            continue;
        const struct SlabMap *slb = get_slabmap_block(ex, ey);
        if (slabmap_block_invalid(slb) || (slb->kind != p->kind[v * p->w + u]))
            continue;
        struct InitLight il;
        memset(&il, 0, sizeof(il));
        il.mappos.x.val = (MapCoord)(ex * COORD_PER_STL * STL_PER_SLB + l->x % (COORD_PER_STL * STL_PER_SLB));
        il.mappos.y.val = (MapCoord)(ey * COORD_PER_STL * STL_PER_SLB + l->y % (COORD_PER_STL * STL_PER_SLB));
        il.mappos.z.val = (MapCoord)l->z;
        il.attached_slb = get_slab_number(ex, ey);
        if (sp_light_there(il.attached_slb, &il.mappos))
            continue;
        if (light_count_lights() >= LIGHTS_COUNT * 3 / 4)
        {
            static GameTurn told = (GameTurn)-1;
            if (told != game.play_gameturn)
                WARNLOG("World: set piece %s: the map's lights are left out here: %d of %d lights are in use", p->name,
                    light_count_lights(), LIGHTS_COUNT);
            told = game.play_gameturn;
            break;
        }
        il.radius = (short)l->radius;
        il.intensity = l->intensity;
        il.flags = l->flags;
        il.is_dynamic = 0;
        if (light_create_light(&il) > 0)
            made++;
    }
    return made;
}

void world_setpiece_columns_box(MapSlabCoord ex1, MapSlabCoord ey1, MapSlabCoord ex2, MapSlabCoord ey2)
{
    if (!sp_active() || (sp_state_count <= 0))
        return;
    int placed = 0, lights = 0;
    for (int n = 0; n < sp_state_count; n++)
    {
        const struct SpState *st = &sp_states[n];
        if (st->piece == 0)
            continue;
        const int pi = sp_find(st->piece);
        if (pi < 0)
            continue;
        const struct SpPiece *p = &sp_pieces[pi];
        lights += sp_lights_box(st, p, ex1, ey1, ex2, ey2);
        if ((p->dat == NULL) && (p->wlb == NULL))
            continue;
        const int sw = 3 * p->w + 1;
        for (MapSlabCoord ey = ey1; ey <= ey2; ey++)
            for (MapSlabCoord ex = ex1; ex <= ex2; ex++)
            {
                int64_t wx, wy;
                world_slab_to_world(ex, ey, &wx, &wy);
                const int64_t u = wx - st->x0, v = wy - st->y0;
                if ((u < 0) || (v < 0) || (u >= p->w) || (v >= p->h) || !p->mask[v * p->w + u])
                    continue;
                struct SlabMap *slb = get_slabmap_block(ex, ey);
                if (slabmap_block_invalid(slb) || (slb->kind != p->kind[v * p->w + u]) || (p->door[v * p->w + u] != 0))
                    continue; /* dug, claimed, built on: the engine's own columns */
                if ((p->wlb != NULL) && (p->wlb[v * p->w + u] != 0) && (slabmap_wlb(slb) == 0))
                    slabmap_set_wlb(slb, p->wlb[v * p->w + u]); /* the liquid under the map's bridge */
                if (p->dat == NULL)
                    continue;
                for (int sy = 0; sy < STL_PER_SLB; sy++)
                    for (int sx = 0; sx < STL_PER_SLB; sx++)
                    {
                        const int ci = p->dat[(3 * v + sy) * sw + 3 * u + sx];
                        if ((ci <= 0) || (ci >= p->nclm))
                            continue;
                        const MapSubtlCoord stl_x = ex * STL_PER_SLB + sx, stl_y = ey * STL_PER_SLB + sy;
                        struct Column col = p->clm[ci];
                        col.use = 0;
                        col.bitfields &= ~CLF_ACTIVE;
                        const struct Column *now = get_column_at(stl_x, stl_y);
                        if (!column_invalid(now) && (memcmp(now->cubes, col.cubes, sizeof(col.cubes)) == 0) &&
                            (now->floor_texture == col.floor_texture) && (now->orient == col.orient))
                            continue;
                        place_column_on_map_element(&col, stl_x, stl_y);
                        placed++;
                    }
            }
    }
    if (placed + lights > 0)
    {
        SYNCDBG(8, "World: set pieces: %d of their own columns and %d lights back on slabs (%d,%d)-(%d,%d)", placed, lights,
            (int)ex1, (int)ey1, (int)ex2, (int)ey2);
    }
}

/******************************************************************************/
void world_setpiece_survey(int64_t range)
{
    if (!sp_active())
    {
        SYNCLOG("World: set pieces: none in a world of generator version %d (from %d on)",
            (world_generator() != NULL) ? wg_world_version(world_generator()) : 0, WORLD_SETPIECES_FROM_VERSION);
        return;
    }
    sp_load_pieces();
    int regions = 0, with = 0;
    int by_piece[SP_MAX_PIECES] = {0};
    for (int64_t ry = sp_floor_div(-range, SP_REGION); ry <= sp_floor_div(range, SP_REGION); ry++)
        for (int64_t rx = sp_floor_div(-range, SP_REGION); rx <= sp_floor_div(range, SP_REGION); rx++)
        {
            regions++;
            const struct SpState *st = sp_decide(rx, ry, INT32_MIN, INT32_MIN);
            if ((st == NULL) || (st->piece == 0))
                continue;
            with++;
            const int pi = sp_find(st->piece);
            if (pi >= 0)
                by_piece[pi]++;
        }
    char text[800];
    int len = 0;
    text[0] = 0;
    for (int i = 0; (i < sp_count) && (len < (int)sizeof(text) - 48); i++)
        len += snprintf(text + len, sizeof(text) - (size_t)len, " %s %d", sp_pieces[i].name, by_piece[i]);
    SYNCLOG("World: set pieces within %lld slabs: %d of %d regions:%s; places refused for the start %d, start copies %d, "
        "keepers %d, fortresses %d, the land %d, ground made %d", (long long)range, with, regions, text,
        sp_why[SpW_Start], sp_why[SpW_Stamp], sp_why[SpW_Keeper], sp_why[SpW_Fortress], sp_why[SpW_Land], sp_why[SpW_Made]);
}

/******************************************************************************/
/* the test hook */

/** Test hook KFX_WORLD_TESTSETPIECE="T[,name]" (only read in endless worlds): the set piece nearest the start (of
 *  that name if one is given, out to 8 regions). T: its chunks load; the slabs and things on its own slabs are logged
 *  next to the piece's own counts, and how many of the land's slabs round it the ring turned to earth. T+700 (its
 *  chunks have frozen before then): they load again and are logged again. */
static int64_t spt_x0, spt_y0, spt_rx, spt_ry;
static int spt_piece = -1;

/** The engine slab of the piece's corner, found from the middle of its own slabs (the corner is the land's own ground
 *  and may not be loaded; the window is one block, so the offset holds). */
static TbBool spt_engine_origin(const struct SpPiece *p, MapSlabCoord *ex0, MapSlabCoord *ey0)
{
    const int u = (p->cx1 + p->cx2) / 2, v = (p->cy1 + p->cy2) / 2;
    MapSlabCoord ex, ey;
    if (!world_engine_slab(spt_x0 + u, spt_y0 + v, &ex, &ey))
        return false;
    *ex0 = (MapSlabCoord)(ex - u);
    *ey0 = (MapSlabCoord)(ey - v);
    return true;
}

static void spt_scan(const char *when)
{
    if ((spt_piece < 0) || (spt_piece >= sp_count))
        return;
    const struct SpPiece *p=sp_site(spt_piece,spt_rx,spt_ry);
    if (!p) return;
    int same = 0, differ = 0, unloaded = 0, owned = 0, cols = 0, colsame = 0;
    for (int v = 0; v < p->h; v++)
        for (int u = 0; u < p->w; u++)
        {
            if (!p->mask[v * p->w + u])
                continue;
            MapSlabCoord ex, ey;
            if (!world_engine_slab(spt_x0 + u, spt_y0 + v, &ex, &ey))
            {
                unloaded++;
                continue;
            }
            const struct SlabMap *slb = get_slabmap_block(ex, ey);
            const SlabKind want = (SlabKind)p->kind[v * p->w + u];
            if ((slb->kind == want) || (p->door[v * p->w + u] && slab_kind_is_door(slb->kind)) ||
                ((want == SlbT_EARTH) && (slb->kind == SlbT_TORCHDIRT)) || slab_kind_is_room_wall(slb->kind))
                same++;
            else
                differ++;
            if (slabmap_owner(slb) != game.neutral_player_num)
                owned++;
            if ((p->dat != NULL) && (slb->kind == want))
                for (int k = 0; k < 9; k++)
                {
                    const int ci = p->dat[(3 * v + k / 3) * (3 * p->w + 1) + 3 * u + k % 3];
                    if ((ci <= 0) || (ci >= p->nclm))
                        continue;
                    cols++;
                    const struct Column *now = get_column_at(ex * STL_PER_SLB + k % 3, ey * STL_PER_SLB + k / 3);
                    if (!column_invalid(now) && (memcmp(now->cubes, p->clm[ci].cubes, sizeof(now->cubes)) == 0))
                        colsame++;
                }
        }
    int ring = 0, ring_rock = 0;
    for (int64_t v = -SP_FRINGE; v < p->h + SP_FRINGE; v++)
        for (int64_t u = -SP_FRINGE; u < p->w + SP_FRINGE; u++)
        {
            if ((u >= 0) && (v >= 0) && (u < p->w) && (v < p->h) && p->mask[v * p->w + u])
                continue;
            const int d = p->dist[(v + SP_FRINGE) * (p->w + 2 * SP_FRINGE) + (u + SP_FRINGE)];
            if ((d == 0) || (d > sp_ring_at(spt_x0 + u, spt_y0 + v)))
                continue;
            MapSlabCoord ex, ey;
            if (!world_engine_slab(spt_x0 + u, spt_y0 + v, &ex, &ey))
                continue;
            ring++;
            const struct SlabMap *slb = get_slabmap_block(ex, ey);
            if (slb->kind == SlbT_ROCK)
                ring_rock++;
        }
    int lights_here = 0;
    {
        MapSlabCoord lx0, ly0;
        if (spt_engine_origin(p, &lx0, &ly0))
        {
            long i = game.thing_lists[TngList_StaticLights].index;
            for (unsigned long k = 0; (i > 0) && (k <= LIGHTS_COUNT); k++)
            {
                const struct Light *lgt = &game.lish.lights[i];
                i = lgt->next_in_list;
                const int u = subtile_slab(lgt->mappos.x.stl.num) - lx0, v = subtile_slab(lgt->mappos.y.stl.num) - ly0;
                if ((u >= 0) && (v >= 0) && (u < p->w) && (v < p->h) && p->mask[v * p->w + u] &&
                    (lgt->attached_slb == get_slab_number(lx0 + u, ly0 + v)))
                    lights_here++;
            }
        }
    }
    int pc = 0, po = 0, pt = 0, things[3] = {0, 0, 0};
    for (int t = 0; t < p->nthings; t++)
    {
        const int c = p->things[t].oclass;
        if (c == TCls_Creature) pc++; else if (c == TCls_Object) po++; else if (c == TCls_Trap) pt++;
    }
    MapSlabCoord ex0, ey0;
    if (spt_engine_origin(p, &ex0, &ey0))
    {
        const ThingClass classes[3] = {TCls_Creature, TCls_Object, TCls_Trap};
        for (int c = 0; c < 3; c++)
        {
            const struct StructureList *slist = get_list_for_thing_class(classes[c]);
            long guard = 0;
            for (long i = slist->index; (i > 0) && (guard++ <= (long)slist->count);)
            {
                struct Thing *thing = thing_get(i);
                if (thing_is_invalid(thing))
                    break;
                i = thing->next_of_class;
                const int u = subtile_slab(thing->mappos.x.stl.num) - ex0, v = subtile_slab(thing->mappos.y.stl.num) - ey0;
                if ((u < 0) || (v < 0) || (u >= p->w) || (v >= p->h) || !p->mask[v * p->w + u])
                    continue;
                if ((classes[c] == TCls_Object) && (thing_is_dungeon_heart(thing) || object_is_infant_food(thing)))
                    continue;
                things[c]++;
            }
        }
    }
    SYNCLOG("World test: set piece %s %s: its own slabs %d as made, %d otherwise, %d not loaded, %d owned; ring %d slabs "
        "of the land, %d still rock; columns %d of %d its own; creatures %d (the piece has %d), objects %d (%d, and room "
        "and slab objects), traps %d (%d); static lights on its slabs %d (the map has %d, and slab objects' own)", p->name,
        when, same, differ, unloaded, owned, ring, ring_rock, colsame, cols, things[0], pc, things[1], po, things[2], pt,
        lights_here, p->nlights);
}

void world_setpiece_test_turn(void)
{
    static long base = -2;
    static char want[SETPIECE_NAME_LEN];
    if (base == -2)
    {
        const char *v = getenv("KFX_WORLD_TESTSETPIECE");
        base = (v != NULL) ? atol(v) : -1;
        const char *comma = (v != NULL) ? strchr(v, ',') : NULL;
        snprintf(want, sizeof(want), "%s", (comma != NULL) ? comma + 1 : "");
    }
    if ((base < 0) || !sp_active())
        return;
    const long t = (long)game.play_gameturn - base;
    if ((t == 1) || (t == 690))
    {
        /* the lights in use with the piece's chunks loaded, and once they have frozen (its lights must go with them) */
        SYNCLOG("World test: set piece: %d lights in use %s", light_count_lights(), (t == 1) ? "with its chunks loaded" :
            "with its chunks frozen");
        return;
    }
    if ((t != 0) && (t != 700))
        return;
    if (t == 700)
    {
        const struct SpPiece *p=sp_site(spt_piece,spt_rx,spt_ry);
        if (!p) return;
        world_load_chunks_round_world(spt_x0 + (p->cx1 + p->cx2) / 2, spt_y0 + (p->cy1 + p->cy2) / 2,
            1 + max(p->cx2 - p->cx1, p->cy2 - p->cy1) / (2 * WG_CHUNK));
        spt_scan("after its chunks froze and came back");
        return;
    }
    sp_load_pieces();
    int64_t best_d = -1;
    for (int r = 0; r <= 8; r++)
    {
        for (int ry = -r; ry <= r; ry++)
            for (int rx = -r; rx <= r; rx++)
            {
                if ((abs(rx) != r) && (abs(ry) != r))
                    continue;
                const struct SpState *st = sp_decide(rx, ry, INT32_MIN, INT32_MIN);
                if ((st == NULL) || (st->piece == 0))
                    continue;
                const int pi = sp_find(st->piece);
                if ((pi < 0) || ((want[0] != 0) && (strcmp(want, sp_pieces[pi].name) != 0)))
                    continue;
                const struct SpPiece *site=sp_site(pi,st->rx,st->ry);
                if (!site) continue;
                const int64_t mx=st->x0+site->w/2, my=st->y0+site->h/2;
                const int64_t d = mx * mx + my * my;
                if ((best_d < 0) || (d < best_d))
                {
                    best_d = d;
                    spt_x0 = st->x0;
                    spt_y0 = st->y0;
                    spt_rx = st->rx;
                    spt_ry = st->ry;
                    spt_piece = pi;
                }
            }
        if (best_d >= 0)
            break;
    }
    if (best_d < 0)
    {
        SYNCLOG("World test: set piece: no %s near the start", (want[0] != 0) ? want : "piece");
        base = -1;
        return;
    }
    const struct SpPiece *p=sp_site(spt_piece,spt_rx,spt_ry);
    if (!p) return;
    const int n = world_load_chunks_round_world(spt_x0 + (p->cx1 + p->cx2) / 2, spt_y0 + (p->cy1 + p->cy2) / 2,
        1 + max(p->cx2 - p->cx1, p->cy2 - p->cy1) / (2 * WG_CHUNK));
    p=sp_site(spt_piece,spt_rx,spt_ry);
    if (!p) return;
    SYNCLOG("World test: set piece %s at world slab (%lld,%lld): %d chunks loaded", p->name, (long long)spt_x0,
        (long long)spt_y0, n);
    spt_scan("as found");
}

/** Test switch KFX_WORLD_SETPIECEREVEAL=T[,name] (a played session): at T the set piece nearest the start (that name if
 *  given) is decided, its ground with its blending ring and the ground between it and the start are loaded and revealed
 *  to player 0, as if seen, and this machine's camera goes to the piece. Nothing else changes. */
static TbBool spr_keep;
static int64_t spr_x1, spr_y1, spr_x2, spr_y2;

/** With KFX_WORLD_SETPIECEREVEAL: the revealed piece's ground and its ring stay loaded for the rest of the session (a
 *  played look at it; the way from the start freezes as usual). Not saved. */
void world_setpiece_want_chunks(void (*want)(int64_t wx, int64_t wy, int r))
{
    if (crown_near && crown_index >= 0)
    {
        const int64_t x0 = sp_states[crown_index].x0, y0 = sp_states[crown_index].y0;
        for (int y = 0; y < 315; y += 16)
            for (int x = 0; x < 315; x += 16)
                want(x0+min(x,299), y0+min(y,299), 0);
    }
    if (!spr_keep)
        return;
    for (int64_t y = spr_y1; y <= spr_y2 + 15; y += 16)
        for (int64_t x = spr_x1; x <= spr_x2 + 15; x += 16)
            want(min(x, spr_x2), min(y, spr_y2), 0);
}

static void sp_playtest_turn(void);

void world_setpiece_reveal_turn(void)
{
    sp_playtest_turn();
    static long at = -2;
    static char want[SETPIECE_NAME_LEN];
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_SETPIECEREVEAL");
        at = (v != NULL) ? max(2L, atol(v)) : -1;
        const char *comma = (v != NULL) ? strchr(v, ',') : NULL;
        snprintf(want, sizeof(want), "%s", (comma != NULL) ? comma + 1 : "");
    }
    if ((at < 0) || ((long)game.play_gameturn != at) || !sp_active())
        return;
    sp_load_pieces();
    int64_t best_d = -1, bx0 = 0, by0 = 0, brx = 0, bry = 0;
    int best = -1;
    for (int r = 0; (r <= 4) && (best_d < 0); r++)
        for (int ry = -r; ry <= r; ry++)
            for (int rx = -r; rx <= r; rx++)
            {
                if ((abs(rx) != r) && (abs(ry) != r))
                    continue;
                const struct SpState *st = sp_decide(rx, ry, INT32_MIN, INT32_MIN);
                if ((st == NULL) || (st->piece == 0))
                    continue;
                const int pi = sp_find(st->piece);
                if ((pi < 0) || ((want[0] != 0) && (strcmp(want, sp_pieces[pi].name) != 0)))
                    continue;
                const struct SpPiece *site=sp_site(pi,st->rx,st->ry);
                if (!site) continue;
                const int64_t mx=st->x0+site->w/2, my=st->y0+site->h/2;
                const int64_t d = mx * mx + my * my;
                if ((best_d < 0) || (d < best_d))
                {
                    best_d = d;
                    bx0 = st->x0;
                    by0 = st->y0;
                    brx = st->rx;
                    bry = st->ry;
                    best = pi;
                }
            }
    const struct Thing *heart = find_players_dungeon_heart(PLAYER0);
    if ((best < 0) || !thing_exists(heart))
    {
        SYNCLOG("World set piece reveal: no %s near the start, or no heart", (want[0] != 0) ? want : "piece");
        return;
    }
    const struct SpPiece *p=sp_site(best,brx,bry);
    if (!p) return;
    int64_t sx, sy;
    world_slab_to_world(subtile_slab(heart->mappos.x.stl.num), subtile_slab(heart->mappos.y.stl.num), &sx, &sy);
    const int64_t x1 = min(bx0 + p->cx1, sx - 10) - SP_FRINGE - 2, y1 = min(by0 + p->cy1, sy - 10) - SP_FRINGE - 2;
    const int64_t x2 = max(bx0 + p->cx2, sx + 10) + SP_FRINGE + 2, y2 = max(by0 + p->cy2, sy + 10) + SP_FRINGE + 2;
    if ((x2 - x1 > 400) || (y2 - y1 > 400))
    {
        SYNCLOG("World set piece reveal: %s is too far to reveal the way (%ld x %ld slabs)", p->name, (long)(x2 - x1),
            (long)(y2 - y1));
        return;
    }
    int loaded = 0;
    /* Cover both end chunks even when the span ends just short of a stride.
     * Missing the far corner let the test castle freeze during the assault. */
    for (int64_t y = y1; y <= y2 + 31; y += 32)
        for (int64_t x = x1; x <= x2 + 31; x += 32)
            loaded += world_load_chunks_round_world(min(x,x2), min(y,y2), 1);
    MapSlabCoord ex1, ey1, ex2, ey2;
    if (!world_engine_slab(x1, y1, &ex1, &ey1) || !world_engine_slab(x2, y2, &ex2, &ey2))
    {
        SYNCLOG("World set piece reveal: the box did not load (%d chunks loaded)", loaded);
        return;
    }
    reveal_map_area(PLAYER0, slab_subtile(ex1, 0), slab_subtile(ex2, 2), slab_subtile(ey1, 0), slab_subtile(ey2, 2));
    panel_map_update(slab_subtile(ex1, 0), slab_subtile(ey1, 0), slab_subtile(ex2 - ex1 + 1, 0),
        slab_subtile(ey2 - ey1 + 1, 0));
    /* Loading distant chunks may have reused the regional plan cache. */
    p=sp_site(best,brx,bry);
    if (!p) return;
    spr_x1 = bx0 + p->cx1 - SP_FRINGE - 2;
    spr_y1 = by0 + p->cy1 - SP_FRINGE - 2;
    spr_x2 = bx0 + p->cx2 + SP_FRINGE + 2;
    spr_y2 = by0 + p->cy2 + SP_FRINGE + 2;
    spr_keep = true;
    MapSlabCoord mx, my;
    const int64_t view_x = bx0 + (p->cx1 + p->cx2) / 2;
    const int64_t view_y = by0 + (p->cy1 + p->cy2) / 2;
    if (!netstate_dedicated() && world_engine_slab(view_x, view_y, &mx, &my))
        world_user_view_to(subtile_coord_center(slab_subtile_center(mx)), subtile_coord_center(slab_subtile_center(my)));
    SYNCLOG("World set piece reveal: %s at world slabs (%lld,%lld)-(%lld,%lld), %.0f slabs from the heart; world slabs "
        "(%ld,%ld)-(%ld,%ld) revealed to player 0, %d chunks loaded", p->name, (long long)(bx0 + p->cx1),
        (long long)(by0 + p->cy1), (long long)(bx0 + p->cx2), (long long)(by0 + p->cy2),
        hypot((double)(bx0 + (p->cx1 + p->cx2) / 2 - sx), (double)(by0 + (p->cy1 + p->cy2) / 2 - sy)), (long)x1, (long)y1,
        (long)x2, (long)y2, loaded);
}

TbBool world_setpiece_play_protected(const struct Thing *t)
{
    return sp_playtest_immortal && t->owner==PLAYER0 && t->class_id==TCls_Creature;
}

/** Test switch KFX_WORLD_SETPIECEPLAY=<name> (playtest session): removes Player 0's Dungeon Heart (HEARTREQUIRED off),
 *  claims a small staging pad at the piece's south entrance, spawns an assault squad scaled to the piece's circle,
 *  unlocks tactical powers + gold, reveals the entrance, and points Player 0's camera straight at it. */
static void sp_playtest_turn(void)
{
    static int stage = -2;
    static char want[SETPIECE_NAME_LEN];
    static int64_t sx0 = 0, sy0 = 0;
    static int piece_w = 0, piece_h = 0;
    static GameTurn stage_turn = 0;
    if (stage == -2)
    {
        const char *v = getenv("KFX_WORLD_SETPIECEPLAY");
        if (v != NULL && v[0] != 0)
        {
            snprintf(want, sizeof(want), "%s", v);
            stage = 0;
        } else
        {
            stage = -1;
        }
    }
    if (stage < 0)
        return;
    /* Keep heart_required off on BOTH server and thin client so hand pickup & spells work without a Dungeon Heart */
    if (sp_active())
        game.conf.rules[PLAYER0].gameplay.heart_required = false;
    /* mp: test */
    if (stage >= 4 || !sp_active() || netstate_is_client())
        return;
    const PlayerNumber p = PLAYER0;
    const int owner_user = builtin_server_owner_user();
    if (netstate_dedicated() && owner_user < 0)
        return;
    if (game.play_gameturn < 45)
        return;
    if (stage == 0)
    {
        int nw = 0, ns = 0;
        if (!world_setpiece_hero_ward_info(want, &sx0, &sy0, &piece_w, &piece_h, &nw, &ns))
        {
            sp_load_pieces();
            for (int r = 0; r <= 4; r++)
                for (int ry = -r; ry <= r; ry++)
                    for (int rx = -r; rx <= r; rx++)
                    {
                        if ((abs(rx) != r) && (abs(ry) != r))
                            continue;
                        sp_decide(rx, ry, INT32_MIN, INT32_MIN);
                    }
            if (!world_setpiece_hero_ward_info(want, &sx0, &sy0, &piece_w, &piece_h, &nw, &ns))
                return;
        }
        /* Only the played fixture starts with the five southern keys. The
         * internal objectives and northern gate still use the live rules. */
        if (strcmp(want,"Citadel_of_the_Last_Eclipse")==0)
            for (int c=4; c<=8; ++c) world_seek_grant(p,c);
        const char *immortal=getenv("KFX_WORLD_SETPIECEIMMORTAL");
        sp_playtest_immortal=immortal && !strcmp(immortal,"1");
        SYNCLOG("World set piece playtest: player 0 immortal %d keys %u",sp_playtest_immortal,(unsigned)world_seek_keys(p));
        /* Cleanly end intro PI_HeartZoom (remove spectator thing and re-enable mouse & keyboard!) before removing Heart */
        if (owner_user >= 0)
        {
            struct UserState *u = get_user_state(owner_user);
            if (!user_state_invalid(u))
            {
                if (u->controlled_thing_idx != 0)
                {
                    struct Thing *ct = thing_get(u->controlled_thing_idx);
                    if (thing_exists(ct))
                    {
                        leave_creature_as_controller((NetUserId)owner_user, ct);
                        delete_thing_structure(ct, 0);
                    }
                    u->controlled_thing_idx = 0;
                    u->controlled_thing_creatrn = 0;
                }
                set_user_instance((NetUserId)owner_user, PI_Unset, true);
                u->view_type = PVT_DungeonTop;
                u->init_flags &= ~(UsrIF_KeyboardInputDisabled | UsrIF_MouseInputDisabled);
            }
        }
        /* Playtest without a Player 0 Dungeon Heart (HEARTREQUIRED off) */
        game.conf.rules[p].gameplay.heart_required = false;
        struct Dungeon *dungeon = get_players_num_dungeon(p);
        struct Thing *heart = find_players_dungeon_heart(p);
        if (thing_exists(heart))
        {
            const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num);
            const MapSlabCoord hy = subtile_slab(heart->mappos.y.stl.num);
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                {
                    delete_room_slab(hx + dx, hy + dy, true);
                    replace_slab_from_script(hx + dx, hy + dy, SlbT_EARTH);
                }
            if (thing_exists(heart))
                delete_thing_structure(heart, 0);
            if (!dungeon_invalid(dungeon))
                dungeon->dnheart_idx = 0;
        }
        /* Remove starter diggers left back at origin so all creatures are cleanly at the Citadel entrance */
        const struct StructureList *clist = get_list_for_thing_class(TCls_Creature);
        long guard = 0;
        for (ThingIndex idx = clist->index; idx && ++guard <= THINGS_COUNT;)
        {
            struct Thing *ct = thing_get(idx);
            if (thing_is_invalid(ct))
                break;
            idx = ct->next_of_class;
            if (ct->owner == p)
                delete_thing_structure(ct, 0);
        }
        /* Load chunks around the Citadel south entrance */
        const int64_t ex_w = sx0 + piece_w / 2 - 1;
        const int64_t ey_w = sy0 + piece_h - 14;
        world_load_chunks_round_world(ex_w, ey_w, 3);
        stage_turn = game.play_gameturn;
        stage = 1;
        SYNCLOG("World set piece playtest: %s at (%lld,%lld), removing player 0 heart and loading entrance (%lld,%lld)",
            want, (long long)sx0, (long long)sy0, (long long)ex_w, (long long)ey_w);
        return;
    }
    if (stage == 1 && game.play_gameturn >= stage_turn + 8)
    {
        const int64_t ex_w = sx0 + piece_w / 2 - 1;
        const int64_t ey_w = sy0 + piece_h - 10;
        world_load_chunks_round_world(ex_w, ey_w - 4, 3);
        MapSlabCoord cx, cy;
        if (!world_engine_slab(ex_w, ey_w, &cx, &cy))
            return;
        /* Claim a 7x5 staging pad for Player 0 right at the Citadel entrance (no Dungeon Heart) */
        for (int dy = -2; dy <= 2; dy++)
            for (int dx = -3; dx <= 3; dx++)
            {
                const MapSlabCoord sx = cx + dx, sy = cy + dy;
                if (sx > 1 && sy > 1 && sx < game.map_tiles_x - 2 && sy < game.map_tiles_y - 2)
                {
                    replace_slab_from_script(sx, sy, SlbT_CLAIMED);
                    change_slab_owner_from_script(sx, sy, p);
                }
            }
        struct Dungeon *dungeon = get_players_num_dungeon(p);
        if (!dungeon_invalid(dungeon))
        {
            dungeon->essential_pos.x.val = subtile_coord_center(slab_subtile_center(cx));
            dungeon->essential_pos.y.val = subtile_coord_center(slab_subtile_center(cy));
            dungeon->essential_pos.z.val = get_floor_height_at(&dungeon->essential_pos);
            dungeon->max_creatures_attracted = 64;
        }
        /* Unlock tactical spells and grant generous gold */
        static const PowerKind powers[] = {
            PwrK_HAND, PwrK_SLAP, PwrK_POSSESS, PwrK_CALL2ARMS, PwrK_SIGHT,
            PwrK_SPEEDCRTR, PwrK_OBEY, PwrK_PROTECT, PwrK_CONCEAL, PwrK_DISEASE,
            PwrK_LIGHTNING, PwrK_HEALCRTR, PwrK_MKDIGGER, PwrK_CAVEIN,
        };
        for (size_t i = 0; i < sizeof(powers) / sizeof(powers[0]); i++)
            set_power_available(p, powers[i], true, true);
        player_add_offmap_gold(p, 250000);
        /* Spawn a well-rounded assault team graded to the Citadel's Circle level */
        int circle = 1;
        const int base_lvl = world_circles_level_at_world(ex_w, ey_w - 20, 10, &circle);
        const int team_lvl = max(10, min(CREATURE_MAX_LEVEL_LIMIT, base_lvl + 2));
        static const char *const squad[] = {
            "HORNY", "BILE_DEMON", "BILE_DEMON", "ORC", "ORC",
            "DARK_MISTRESS", "DARK_MISTRESS", "SORCEROR", "SORCEROR",
            "VAMPIRE", "VAMPIRE", "DRAGON", "DRAGON", "TROLL", "TROLL",
            "VAMPIRE_LORD", "IMP", "IMP", "IMP", "IMP", "IMP",
        };
        int spawned = 0;
        for (size_t i = 0; i < sizeof(squad) / sizeof(squad[0]); i++)
        {
            long model = get_id(creature_desc, squad[i]);
            if (model <= 0 && strcmp(squad[i], "VAMPIRE_LORD") == 0)
                model = get_id(creature_desc, "SKELETON");
            if (model <= 0)
                continue;
            const int col = (int)(i % 7) - 3;
            const int row = (int)(i / 7) - 1;
            struct Coord3d pos;
            pos.x.val = subtile_coord_center(slab_subtile_center(cx + col));
            pos.y.val = subtile_coord_center(slab_subtile_center(cy + row));
            pos.z.val = get_floor_height_at(&pos);
            struct Thing *cr = create_creature(&pos, (ThingModel)model, p);
            if (thing_exists(cr))
            {
                const int lv = (strcmp(squad[i], "IMP") == 0) ? max(8, base_lvl) : team_lvl;
                init_creature_level(cr, (CrtrExpLevel)(lv - 1));
                spawned++;
            }
        }
        /* Reveal the entrance bridge, staging area, and Barbican gates */
        reveal_map_area(p, slab_subtile(cx - 12, 0), slab_subtile(cx + 12, 2),
            slab_subtile(cy - 22, 0), slab_subtile(cy + 4, 2));
        panel_map_update(slab_subtile(cx - 12, 0), slab_subtile(cy - 22, 0), 25 * STL_PER_SLB, 27 * STL_PER_SLB);
        stage_turn = game.play_gameturn;
        stage = 2;
        SYNCLOG("World set piece playtest: spawned %d creatures (level %d, circle %d) for player %d at entrance (no heart)",
            spawned, team_lvl, circle, (int)p);
    }
    /* A late join packet can overwrite the initial jump during paging.
     * Check once after the first streamed view settles. */
    if (stage == 2 || (stage == 3 && game.play_gameturn >= stage_turn+24))
    {
        MapSlabCoord cx, cy;
        const TbBool court=!strcmp(want,"Citadel_of_the_Last_Eclipse");
        if (world_engine_slab(sx0 + piece_w / 2 - (court ? 0 : 1), sy0 + piece_h - (court ? 18 : 11), &cx, &cy))
        {
            const MapCoord cam_x = subtile_coord_center(slab_subtile_center(cx));
            const MapCoord cam_y = subtile_coord_center(slab_subtile_center(cy));
            if (owner_user >= 0)
            {
                struct UserState *u = get_user_state(owner_user);
                if (!user_state_invalid(u))
                {
                    if (u->instance_num == PI_HeartZoom || u->instance_num == PI_HeartZoomOut)
                        set_user_instance((NetUserId)owner_user, PI_Unset, true);
                    u->view_type = PVT_DungeonTop;
                    u->init_flags &= ~(UsrIF_KeyboardInputDisabled | UsrIF_MouseInputDisabled);
                    if (stage==3 && labs(u->dungeon_camera.x-cam_x)<20*COORD_PER_SLB &&
                        labs(u->dungeon_camera.y-cam_y)<20*COORD_PER_SLB)
                    {
                        stage=4;
                        return;
                    }
                    if (court) u->dungeon_camera.zoom[false]=2080;
                    u->dungeon_camera.x = cam_x;
                    u->dungeon_camera.y = cam_y;
                    user_camera_jump((NetUserId)owner_user, CJmp_Pose);
                }
            }
            if (!netstate_dedicated())
                world_user_view_to(cam_x, cam_y);
            stage = (court && stage==2 && owner_user>=0) ? 3 : 4;
        }
    }
}

/******************************************************************************/
/* the endless rules, for the scripts (world_setpiece_script.c) */
ThingModel world_setpiece_object_endless(ThingModel model)
{
    int boxes = 0, books = 0, turned = 0;
    return sp_object_rule(model, &boxes, &books, &turned);
}

SlabKind world_setpiece_slab_endless(SlabKind kind)
{
    return sp_slab_rule(kind);
}

/******************************************************************************/
/* hero breakable wards and stronghold objectives on placed set pieces */
static ThingIndex sp_sh_targets[SP_MAX_HGOALS * 8];
static int sp_sh_ntargets;

static uint16_t sp_hero_full_hp(int kind)
{
    static const uint16_t hp[ShO_COUNT] = {480, 340, 320, 400, 370, 320, 610};
    return (kind >= 0 && kind < ShO_COUNT) ? hp[kind] : 320;
}

static TbBool sp_hero_keeper_owner(int player)
{
    return (player >= 0) && (player < PLAYERS_COUNT) && (player != PLAYER_GOOD) && (player != game.neutral_player_num);
}

static struct SpHeroState *sp_hero_ensure(struct SpState *st, const struct SpPiece *p)
{
    if (st->hero == NULL)
    {
        st->hero = (struct SpHeroState *)calloc(1, sizeof(struct SpHeroState));
        if (st->hero == NULL)
            return NULL;
    }
    if (!st->hero->ready)
    {
        for (int i = 0; i < p->nhgoals && i < SP_MAX_HGOALS; i++)
            st->hero->hp[i] = sp_hero_full_hp(p->hgoals[i].kind);
        st->hero->ready = 1;
    }
    return st->hero;
}

static struct Thing *sp_hero_heart_at(MapSlabCoord sx, MapSlabCoord sy)
{
    struct Map *block = get_map_block_at(slab_subtile_center(sx), slab_subtile_center(sy));
    if (map_block_invalid(block))
        return INVALID_THING;
    int guard = 0;
    for (ThingIndex i = get_mapwho_thing_index(block); i && ++guard <= THINGS_COUNT;)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        if (t->class_id == TCls_Object && t->owner == PLAYER_GOOD && thing_is_dungeon_heart(t))
            return t;
        i = t->next_on_mapblk;
    }
    return INVALID_THING;
}

static TbBool sp_hero_goal_done(const struct SpHeroGoal *g, const struct SpHeroState *hs, int idx)
{
    if (hs->hp[idx] == 0)
        return true;
    return (g->kind == ShO_Fountain) && (hs->extra[idx] != 0);
}

static TbBool sp_hero_group_goals_alive(const struct SpPiece *p, const struct SpHeroState *hs, uint8_t group)
{
    for (int i = 0; i < p->nhgoals && i < SP_MAX_HGOALS; i++)
    {
        if (group != 0 && p->hgoals[i].group != group)
            continue;
        if (!sp_hero_goal_done(&p->hgoals[i], hs, i))
            return true;
    }
    return false;
}

static PlayerNumber sp_keeper_player(const struct SpState *st, const struct SpPiece *p, int keeper_idx)
{
    if (keeper_idx < 0 || keeper_idx >= p->nkeepers)
        return -1;
    const struct SpKeeper *pk = &p->keepers[keeper_idx];
    const int64_t whx = st->x0 + pk->hx, why = st->y0 + pk->hy;
    for (PlayerNumber pl = 0; pl < PLAYERS_COUNT; pl++)
    {
        struct WorldKeeperInfo info;
        if (world_keeper_of_player(pl, &info) && info.heart_x == whx && info.heart_y == why)
            return pl;
    }
    MapSlabCoord hx, hy;
    if (world_engine_slab(whx, why, &hx, &hy))
    {
        const PlayerNumber owner = slabmap_owner(get_slabmap_block(hx, hy));
        if ((owner != game.neutral_player_num) && (owner != PLAYER_GOOD))
            return owner;
    }
    return -1;
}

static TbBool sp_piece_enemy_owner(const struct SpState *st, const struct SpPiece *p, PlayerNumber owner)
{
    if (p->eclipse)
        return owner == PLAYER_GOOD || undead_keeper(owner);
    if (sp_black(p))
    {
        const PlayerNumber kp = sp_keeper_player(st, p, 0);
        return (kp >= 0) ? (owner == kp) : undead_keeper(owner);
    }
    return owner == PLAYER_GOOD;
}

static TbBool sp_hero_group_alive(const struct SpState *st, const struct SpPiece *p, const struct SpHeroState *hs, uint8_t group)
{
    if (p->eclipse)
    {
        if (group == 255) return world_seek_slots() != 31;
        /* Trials require actual deaths, even if the defenders leave or freeze. */
        if (!st->run || (group == 0 && st->run->flags[2][0] != 7) ||
            (group == 2 && !(st->run->flags[2][0] & 1)) ||
            (group == 3 && !(st->run->flags[2][0] & 2))) return true;
    }
    if (sp_hero_group_goals_alive(p, hs, group))
        return true;
    for (int c = 0; c < p->nhclears && c < SP_MAX_HCLEARS; c++)
    {
        if (group != 0 && p->hclears[c].group != group)
            continue;
        if (!(hs->clears_done & (uint16_t)(1u << c)))
            return true;
    }
    if (group == 0 && sp_black(p) && p->wards.count > 0)
    {
        const PlayerNumber kp = sp_keeper_player(st, p, 0);
        if (kp < 0 || undead_castle_wards_alive(kp))
            return true;
    }
    return false;
}

static TbBool sp_hero_box_loaded(const struct SpState *st, int x1, int y1, int x2, int y2)
{
    MapSlabCoord ex, ey;
    /* Sample every <=12 slabs (< one 16-slab chunk) across the entire box plus all four corners so a frozen
     * interior chunk can never produce a false-zero Hero count. */
    for (int y = y1; y <= y2; y += 12)
        for (int x = x1; x <= x2; x += 12)
            if (!world_engine_slab(st->x0 + x, st->y0 + y, &ex, &ey))
                return false;
    return world_engine_slab(st->x0 + x2, st->y0 + y1, &ex, &ey) &&
        world_engine_slab(st->x0 + x1, st->y0 + y2, &ex, &ey) &&
        world_engine_slab(st->x0 + x2, st->y0 + y2, &ex, &ey);
}

static int sp_hero_count_in_box(const struct SpState *st, const struct SpPiece *p, int x1, int y1, int x2, int y2)
{
    int count = 0;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex id = list->index; id && ++guard <= THINGS_COUNT;)
    {
        const struct Thing *t = thing_get(id);
        if (thing_is_invalid(t))
            break;
        id = t->next_of_class;
        if (!sp_piece_enemy_owner(st, p, t->owner) || t->health <= 0 || creature_is_dying(t) || creature_is_being_unconscious(t))
            continue;
        int64_t wx, wy;
        world_slab_to_world(subtile_slab(t->mappos.x.stl.num), subtile_slab(t->mappos.y.stl.num), &wx, &wy);
        if (wx >= st->x0 + x1 && wx <= st->x0 + x2 && wy >= st->y0 + y1 && wy <= st->y0 + y2)
            count++;
    }
    return count;
}

static void sp_hero_seals_apply(struct SpState *st, const struct SpPiece *p)
{
    if (st->hero == NULL || p->nhseals <= 0)
        return;
    for (int j = 0; j < p->nhseals && j < SP_MAX_HGOALS; j++)
    {
        const struct SpHeroSeal *s = &p->hseals[j];
        MapSlabCoord sx, sy;
        if (!world_engine_slab(st->x0 + s->x, st->y0 + s->y, &sx, &sy))
            continue;
        const uint32_t bit = 1u << (unsigned)j;
        const TbBool still_alive = sp_hero_group_alive(st, p, st->hero, s->group);
        const TbBool locked = still_alive && !(st->hero->seals_opened & bit);
        struct Thing *door = get_door_for_position(slab_subtile_center(sx), slab_subtile_center(sy));
        if (thing_exists(door) && sp_piece_enemy_owner(st, p, door->owner))
        {
            if (p->eclipse && eclipse_door_bay(door))
            {
                /* A single saved clock per portcullis, including when its bays
                 * straddle a chunk boundary. Damage callbacks may also visit
                 * this routine, so advance time only in eclipse_turn. */
                if (!st->run) continue;
                int32_t *step = &st->run->flags[3][s->y==58];
                if (!locked && !*step) *step = 1;
                if (*step)
                    st->hero->seals_opened |= bit;
                set_eclipse_door_step(door,*step);
                continue;
            }
            if (locked)
            {
                seal_objective_door(door);
                /* The Last Eclipse uses the Undead blue field on every
                 * objective door. The wide gates manage it during their lift. */
                if (p->eclipse)
                    door->flags |= TAF_Sealed;
            }
            else
            {
                door->flags &= ~(TAF_ShSealed | TAF_Sealed);
                if (!(st->hero->seals_opened & bit))
                {
                    st->hero->seals_opened |= bit;
                    destroy_door(door);
                }
            }
        }
        struct Thing *heart = sp_hero_heart_at(sx, sy);
        if (thing_exists(heart))
        {
            if (still_alive)
                heart->flags |= TAF_ShSealed;
            else
            {
                heart->flags &= ~TAF_ShSealed;
                st->hero->seals_opened |= bit;
            }
        }
    }
}

static void sp_promote_midguard(struct Thing *t, TbBool fresh)
{
    if (t->flags & TAF_ShCaptain) return;
    struct CreatureControl *cc = creature_control_get_from_thing(t);
    if (!creature_control_invalid(cc))
    {
        cc->max_health = (HitPoints)(cc->max_health * 5 / 2);
        if (fresh) t->health = cc->max_health;
    }
    const uint32_t cur_sz = (t->sprite_size > 0) ? (uint32_t)t->sprite_size : (uint32_t)game.conf.crtr_conf.sprite_size;
    const uint32_t big_sz = min(cur_sz * 135u / 100u, 900u);
    t->sprite_size = (uint16_t)big_sz;
    t->flags |= TAF_ShCaptain;
}

static void sp_hero_promote_midguards(const struct SpState *st, const struct SpPiece *p)
{
    if (p->nhmids <= 0)
        return;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex id = list->index; id && ++guard <= THINGS_COUNT;)
    {
        struct Thing *t = thing_get(id);
        if (thing_is_invalid(t))
            break;
        id = t->next_of_class;
        if (!sp_piece_enemy_owner(st, p, t->owner) || t->health <= 0 || (t->flags & TAF_ShCaptain))
            continue;
        int64_t wx, wy;
        world_slab_to_world(subtile_slab(t->mappos.x.stl.num), subtile_slab(t->mappos.y.stl.num), &wx, &wy);
        for (int m = 0; m < p->nhmids && m < SP_MAX_HMIDGUARDS; m++)
        {
            const struct SpHeroMidGuard *mg = &p->hmids[m];
            if (wx >= st->x0 + mg->x1 && wx <= st->x0 + mg->x2 && wy >= st->y0 + mg->y1 && wy <= st->y0 + mg->y2)
            {
                sp_promote_midguard(t, true);
                break;
            }
        }
    }
}

/* HERO_BOSS reserves PLAYER0 FLAG5 (max HP), FLAG6 (scaled to the arriving army)
 * and FLAG7 (fifths lost). SPS1 already saves these and the one-shot wave commands.
 * The transient thing index is rebound after streaming, never persisted. */
static struct SpState *sp_boss_site(const struct Thing *t)
{
    if (!t || !(t->flags & TAF_ShCaptain) || t->class_id != TCls_Creature || t->owner != PLAYER_GOOD)
        return NULL;
    for (int i = 0; i < sp_state_count; i++)
    {
        struct SpState *st = &sp_states[i];
        if (st->boss_idx != t->index || !st->run)
            continue;
        const int pi = sp_find(st->piece);
        if (pi >= 0 && sp_pieces[pi].hero_boss == t->model)
            return st;
    }
    return NULL;
}

#include "world_lionheart.inc"

static int eclipse_boss(const struct Thing *t);

TbBool world_setpiece_is_boss(const struct Thing *t)
{
    return world_lion_stage(t) || eclipse_boss(t) >= 0 || sp_boss_site(t) != NULL;
}

void world_setpiece_boss_died(const struct Thing *t)
{
    if (world_lion_knight(t))
    {
        int32_t *f = lion_flags();
        if (f) f[LionGuards] |= 1 << (creature_control_get_from_thing(t)->party.original_objective - SH_LION_KNIGHT);
        return;
    }
    const int trial = eclipse_boss(t);
    if (trial >= 0 && sp_states[eclipse_index].run)
    {
        sp_states[eclipse_index].run->flags[2][0] |= 1 << trial;
        return;
    }
    struct SpState *st = sp_boss_site(t);
    if (st)
    {
        st->run->flags[0][7] = -1; /* Queue death until the script tick. */
        st->boss_idx = 0;
    }
}

static void sp_hero_boss_turn(struct SpState *st, const struct SpPiece *p)
{
    if (!p->hero_boss || !st->run || st->run->flags[0][7] >= 5)
        return;
    int32_t *flags = st->run->flags[0];
    if (flags[7] == -1)
    {
        flags[7] = 5;
        return;
    }
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    struct Thing *boss = NULL;
    int64_t team = 0;
    long strongest = 0;
    ThingIndex id = list->index;
    for (uint32_t n = 0; id && n < list->count; n++)
    {
        struct Thing *t = thing_get(id);
        if (thing_is_invalid(t))
            break;
        id = t->next_of_class;
        const TbBool candidate = t->owner == PLAYER_GOOD && t->model == p->hero_boss;
        if (!candidate && (flags[6] || !world_player_is_human(t->owner) || t->health <= 0 || thing_is_picked_up(t)))
            continue;
        int64_t x, y;
        world_slab_to_world(subtile_slab(t->mappos.x.stl.num), subtile_slab(t->mappos.y.stl.num), &x, &y);
        x -= st->x0;
        y -= st->y0;
        if (candidate)
        {
            if (x >= 0 && y >= 0 && x < p->w && y < p->h)
                boss = t;
        }
        else if (x >= p->hhx1 && x <= p->hhx2 && y >= p->hhy1 && y <= p->hhy2 + 8)
        {
            const struct CreatureControl *cc = creature_control_get_from_thing(t);
            if (!creature_control_invalid(cc))
            {
                team += cc->max_health;
                strongest = max(strongest, cc->max_health);
            }
        }
    }
    if (!boss || boss->health <= 0)
        return; /* Frozen chunks and death animations never count as a kill. */
    st->boss_idx = boss->index;
    if (!flags[6] && (team || boss->health < flags[5]))
    {
        /* A ranged hit from outside the room also locks the scale. Never heal damage on entry. */
        if (team && boss->health >= flags[5])
            flags[5] = 0;
        flags[6] = 1;
    }
    flags[5] = world_boss_prepare_guard(boss, team, strongest, flags[5]);
    if (flags[5] > 0)
    {
        const int lost = (int)(5LL * (flags[5] - boss->health) / flags[5]);
        flags[7] = max(flags[7], lost);
    }
}

static void sp_hero_update_clears_and_heart(struct SpState *st, const struct SpPiece *p, struct SpHeroState *hs)
{
    /* Check last tick's phase before the script gets its chance to summon the last pair. */
    const TbBool boss_done = !p->hero_boss || (st->run && st->run->flags[0][7] == 5);
    sp_hero_boss_turn(st, p);
    sp_hero_promote_midguards(st, p);
    for (int c = 0; c < p->nhclears && c < SP_MAX_HCLEARS; c++)
    {
        const uint16_t bit = (uint16_t)(1u << c);
        if (hs->clears_done & bit)
            continue;
        const struct SpHeroClear *cl = &p->hclears[c];
        if (!sp_hero_box_loaded(st, cl->x1, cl->y1, cl->x2, cl->y2))
            continue;
        const int alive = sp_hero_count_in_box(st, p, cl->x1, cl->y1, cl->x2, cl->y2);
        if (alive > 0)
            hs->clears_seen |= bit;
        else if (hs->clears_seen & bit)
            hs->clears_done |= bit;
    }
    const ThingModel eye_model = (p->neyeshields > 0) ? (ThingModel)get_id(object_desc, "SCAVENGE_EYE") : 0;
    const PlayerNumber kp = sp_black(p) ? sp_keeper_player(st, p, 0) : PLAYER_GOOD;
    for (int e = 0; e < p->neyeshields && e < SP_MAX_EYE_SHIELDS; e++)
    {
        const uint8_t bit = (uint8_t)(1u << e);
        const struct SpEyeShield *es = &p->eyeshields[e];
        MapSlabCoord ex, ey;
        struct Thing *eye = (eye_model > 0 && kp >= 0 && world_engine_slab(st->x0 + es->ex, st->y0 + es->ey, &ex, &ey))
            ? get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(ex), slab_subtile_center(ey), eye_model, kp)
            : INVALID_THING;
        if (!(hs->eye_open & bit))
        {
            if (thing_exists(eye) && eye->health > 0)
                eye->flags |= TAF_HeartShield;
            if (sp_hero_box_loaded(st, es->x1, es->y1, es->x2, es->y2))
            {
                const int alive = sp_hero_count_in_box(st, p, es->x1, es->y1, es->x2, es->y2);
                if (alive > 0)
                    hs->eye_seen |= bit;
                else if (hs->eye_seen & bit)
                {
                    hs->eye_open |= bit;
                    if (thing_exists(eye))
                    {
                        eye->flags &= ~TAF_HeartShield;
                        create_effect(&eye->mappos, TngEff_RoomSparkeMedium, eye->owner);
                    }
                    SYNCLOG("World: set piece %s: Eye Stalk (%u,%u) room cleared, shield orb dissipates",
                        p->name, (unsigned)es->ex, (unsigned)es->ey);
                }
            }
        } else if (thing_exists(eye))
        {
            eye->flags &= ~TAF_HeartShield;
        }
    }
    if (p->has_heart_shield)
    {
        MapSlabCoord hx, hy;
        struct Thing *heart = world_engine_slab(st->x0 + p->hhx, st->y0 + p->hhy, &hx, &hy) ? sp_hero_heart_at(hx, hy) : INVALID_THING;
        if (!hs->heart_open)
        {
            if (thing_exists(heart))
                heart->flags |= TAF_HeartShield;
            if (sp_hero_box_loaded(st, p->hhx1, p->hhy1, p->hhx2, p->hhy2))
            {
                const int alive = sp_hero_count_in_box(st, p, p->hhx1, p->hhy1, p->hhx2, p->hhy2);
                if (alive > 0)
                    hs->heart_seen = 1;
                else if (boss_done && hs->heart_seen && !sp_hero_group_alive(st, p, hs, 0))
                {
                    hs->heart_open = 1;
                    if (thing_exists(heart))
                    {
                        heart->flags &= ~TAF_HeartShield;
                        create_effect(&heart->mappos, TngEff_RoomSparkeMedium, PLAYER_GOOD);
                    }
                    SYNCLOG("World: set piece %s: Heart Sanctum cleared, shield orb dissipates", p->name);
                }
            }
        } else if (thing_exists(heart))
        {
            heart->flags &= ~TAF_HeartShield;
        }
    }
}

static void sp_hero_sync_script_flags(struct SpState *st, const struct SpPiece *p, const struct SpHeroState *hs)
{
    if (st->run == NULL)
        return;
    /* Mirror group key-object completion to PLAYER_GOOD FLAG1..7 (stops continuous Hero Portal spawners),
     * and full Citadel objective completion to PLAYER_GOOD FLAG0 (and PLAYER7 FLAG0 for Undead castles). */
    const int all_done = sp_hero_group_alive(st, p, hs, 0) ? 0 : 1;
    st->run->flags[PLAYER_GOOD][0] = all_done;
    if (sp_black(p))
        st->run->flags[7][0] = all_done;
    for (int g = 1; g < SPS_FLAGS; g++)
        st->run->flags[PLAYER_GOOD][g] = sp_hero_group_goals_alive(p, hs, (uint8_t)g) ? 0 : 1;
}

static void sp_hero_cage_release(struct SpHeroState *hs, int idx, MapSlabCoord sx, MapSlabCoord sy, int level)
{
    while (hs->extra[idx] < 2 && creature_count_below_map_limit(0))
    {
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile(sx, hs->extra[idx] * 2));
        pos.y.val = subtile_coord_center(slab_subtile_center(sy));
        pos.z.val = get_floor_height_at(&pos);
        const long model = get_id(creature_desc, hs->extra[idx] ? "ORC" : "TROLL");
        if (model <= 0)
            break;
        struct Thing *c = create_thing_at_position_then_move_to_valid_and_add_light(&pos, TCls_Creature,
            (ThingModel)model, game.neutral_player_num);
        if (!thing_exists(c))
            break;
        init_creature_level(c, level-1);
        struct CreatureControl *cc = creature_control_get_from_thing(c);
        if (!creature_control_invalid(cc))
            cc->party.original_objective = SH_FREED;
        hs->extra[idx]++;
    }
}

static void sp_hero_fountain(struct SpHeroState *hs, int idx, MapSlabCoord sx, MapSlabCoord sy)
{
    static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    if (!hs->extra[idx])
    {
        for (int i = 0; i < 4; i++)
        {
            const int player = slabmap_owner(get_slabmap_block(sx + dx[i], sy + dy[i]));
            if (!sp_hero_keeper_owner(player))
                continue;
            int held = 0;
            for (int j = 0; j < 4; j++)
                held += (slabmap_owner(get_slabmap_block(sx + dx[j], sy + dy[j])) == player) ? 1 : 0;
            if (held >= 3)
            {
                hs->extra[idx] = (uint8_t)(player + 1);
                break;
            }
        }
    }
    if ((game.play_gameturn % 24) != 0)
        return;
    const int target_owner = hs->extra[idx] ? (int)hs->extra[idx] - 1 : PLAYER_GOOD;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    int limit = (int)list->count + 1;
    for (ThingIndex id = list->index; id && --limit >= 0;)
    {
        struct Thing *t = thing_get(id);
        if (thing_is_invalid(t))
            break;
        id = t->next_of_class;
        if (t->owner != target_owner || t->health <= 0 || thing_is_picked_up(t))
            continue;
        struct CreatureControl *cc = creature_control_get_from_thing(t);
        if (creature_control_invalid(cc) || t->health >= cc->max_health || creature_is_kept_in_custody(t))
            continue;
        const int dist = abs(subtile_slab(t->mappos.x.stl.num) - sx) + abs(subtile_slab(t->mappos.y.stl.num) - sy);
        if (dist <= 3)
            apply_health_to_thing_and_display_health(t, max(1L, cc->max_health * 4 / 100));
    }
}

static struct Thing *sp_hero_materialise(const struct SpHeroGoal *g, MapSlabCoord sx, MapSlabCoord sy, uint16_t hp, uint8_t keeper)
{
    static const char *const art[ShO_COUNT] = {"SH_SWORD", "SH_STANDARD", "SH_BELL", "SH_FOUNTAIN", "SH_RACK", "SH_CAGE", "SH_ALTAR"};
    const long model = get_id(object_desc, "STATUE2");
    if (model <= 0 || g->kind >= ShO_COUNT)
        return INVALID_THING;
    const MapSubtlCoord x = slab_subtile_center(sx), y = slab_subtile_center(sy);
    struct Thing *t = get_object_at_subtile_of_model_and_owned_by(x, y, (ThingModel)model, -1);
    if (!hp)
    {
        if (thing_exists(t) && (t->flags & TAF_ShObjective))
            t->health = -1;
        return INVALID_THING;
    }
    if (thing_is_invalid(t))
    {
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(x);
        pos.y.val = subtile_coord_center(y);
        pos.z.val = get_floor_height_at(&pos);
        t = create_object(&pos, (ThingModel)model, PLAYER_GOOD, -1);
        if (thing_is_invalid(t))
            return INVALID_THING;
    }
    const PlayerNumber owner = keeper ? (PlayerNumber)(keeper - 1) : PLAYER_GOOD;
    if (!(t->flags & TAF_ShObjective) || t->owner != owner || (keeper && t->anim_sprite != get_anim_id_("SH_TAINTED")))
    {
        t->owner = owner;
        const int anim = get_anim_id_(keeper ? "SH_TAINTED" : art[g->kind]);
        if (anim > 0)
            set_thing_animation(t, anim, 160);
    }
    t->flags |= TAF_ShObjective;
    t->valuable.unusedparam = g->kind;
    t->valuable.gold_stored = sp_hero_full_hp(g->kind);
    t->movement_flags |= TMvF_Immobile;
    t->health = hp;
    t->sprite_size = 260;
    t->solid_size_xy = t->clipbox_size_xy = 176;
    t->solid_size_z = t->clipbox_size_z = 384;
    if (sp_sh_ntargets < (int)(sizeof(sp_sh_targets) / sizeof(sp_sh_targets[0])))
        sp_sh_targets[sp_sh_ntargets++] = t->index;
    return t;
}

#include "world_eclipse.inc"

static void sp_hero_turn_one(struct SpState *st, const struct SpPiece *p)
{
    if (p->nhgoals <= 0 && p->nhseals <= 0 && p->nhclears <= 0 && p->nhmids <= 0 && p->neyeshields <= 0 && !p->has_heart_shield)
        return;
    struct SpHeroState *hs = sp_hero_ensure(st, p);
    if (hs == NULL)
        return;
    if (p->eclipse && st->run) eclipse_turn(st,p,hs);
    sp_hero_update_clears_and_heart(st, p, hs);
    sp_hero_seals_apply(st, p);
    for (int i = 0; i < p->nhgoals && i < SP_MAX_HGOALS; i++)
    {
        const struct SpHeroGoal *g = &p->hgoals[i];
        MapSlabCoord sx, sy;
        if (!world_engine_slab(st->x0 + g->x, st->y0 + g->y, &sx, &sy))
            continue;
        if (g->kind == ShO_Cage && hs->hp[i] == 0)
            sp_hero_cage_release(hs, i, sx, sy, 5);
        if (g->kind == ShO_Fountain && hs->hp[i] > 0)
            sp_hero_fountain(hs, i, sx, sy);
        struct Thing *target = sp_hero_materialise(g, sx, sy, hs->hp[i], (g->kind == ShO_Fountain) ? hs->extra[i] : 0);
        if ((p->guarded_wards & (1u << i)) && thing_exists(target))
        {
            TbBool guarded = false;
            for (int c = 0; c < p->nhclears; c++)
                if (p->hclears[c].group == g->group && !(hs->clears_done & (1u << c)))
                    guarded = true;
            if (guarded)
                target->flags |= TAF_HeartShield | TAF_ShSealed;
            else
                target->flags &= ~(TAF_HeartShield | TAF_ShSealed);
        }
    }
    sp_hero_sync_script_flags(st, p, hs);
}

long world_setpiece_sh_damage(struct Thing *t, long hit)
{
    if (!sp_active() || hit <= 0 || !thing_exists(t) || t->health <= 0 || (t->flags & TAF_ShSealed))
        return 0;
    int64_t wx, wy;
    world_slab_to_world(subtile_slab(t->mappos.x.stl.num), subtile_slab(t->mappos.y.stl.num), &wx, &wy);
    for (int n = 0; n < sp_state_count; n++)
    {
        struct SpState *st = &sp_states[n];
        if (st->piece == 0 || st->hero == NULL)
            continue;
        const int pi = sp_find(st->piece);
        if (pi < 0)
            continue;
        const struct SpPiece *p = sp_site(pi, st->rx, st->ry);
        if (p == NULL || p->nhgoals <= 0)
            continue;
        if (wx < st->x0 || wy < st->y0 || wx >= st->x0 + p->w || wy >= st->y0 + p->h)
            continue;
        const int64_t lx = wx - st->x0, ly = wy - st->y0;
        for (int i = 0; i < p->nhgoals && i < SP_MAX_HGOALS; i++)
        {
            const struct SpHeroGoal *g = &p->hgoals[i];
            if (g->x != lx || g->y != ly || st->hero->hp[i] == 0)
                continue;
            const long dealt = min(hit, (long)st->hero->hp[i]);
            st->hero->hp[i] = (uint16_t)(st->hero->hp[i] - dealt);
            t->health = st->hero->hp[i];
            t->last_turn_damaged = game.play_gameturn;
            if (t->health > 0)
                return dealt;
            create_effect(&t->mappos, TngEff_ImpSpangleYellow, PLAYER_GOOD);
            t->health = -1;
            sp_hero_seals_apply(st, p);
            sp_hero_sync_script_flags(st, p, st->hero);
            if (g->kind == ShO_Cage)
            {
                MapSlabCoord sx, sy;
                if (world_engine_slab(wx, wy, &sx, &sy))
                    sp_hero_cage_release(st->hero, i, sx, sy, 5);
            }
            return dealt;
        }
    }
    return 0;
}

struct Thing *world_setpiece_sh_target(struct Thing *c, struct Thing *best, long *best_dist)
{
    if (!sp_active() || c == NULL || c->owner == PLAYER_GOOD)
        return best;
    /* The ossuary and the pens are hostile to white troops, but should
     * never complete the player's objectives in an unattended wing. */
    if (eclipse_index >= 0 && !world_player_is_human(c->owner))
    {
        int64_t x,y;
        world_slab_to_world(subtile_slab(c->mappos.x.stl.num),subtile_slab(c->mappos.y.stl.num),&x,&y);
        if (world_eclipse_reserved(x,y,0)) return best;
    }
    long distance = (best_dist != NULL) ? *best_dist : 12 * COORD_PER_STL;
    for (int i = 0; i < sp_sh_ntargets; i++)
    {
        struct Thing *t = thing_get(sp_sh_targets[i]);
        if (!thing_exists(t) || !(t->flags & TAF_ShObjective) || (t->flags & TAF_ShSealed) ||
            t->health <= 0 || !players_are_enemies(c->owner, t->owner))
            continue;
        const long d = get_2d_distance(&c->mappos, &t->mappos);
        if (d < distance && creature_can_have_combat_with_object(c, t, d, 1, 0) != AttckT_Unset)
        {
            distance = d;
            best = t;
        }
    }
    if (best_dist != NULL)
        *best_dist = distance;
    return best;
}

TbBool world_setpiece_hero_ward_info(const char *name, int64_t *x0, int64_t *y0, int *w, int *h, int *nwards, int *nseals)
{
    if (!sp_active())
        return false;
    for (int n = 0; n < sp_state_count; n++)
    {
        const struct SpState *st = &sp_states[n];
        if (st->piece == 0)
            continue;
        const int pi = sp_find(st->piece);
        if (pi < 0)
            continue;
        const struct SpPiece *p = sp_site(pi, st->rx, st->ry);
        if (p == NULL)
            continue;
        if (name != NULL && name[0] != 0 && strcmp(p->name, name) != 0)
            continue;
        if (!p->crowns && p->nhgoals <= 0 && p->nhseals <= 0 && p->wards.count <= 0 && p->neyeshields <= 0)
            continue;
        int eyes = 0, useals = 0;
        for (int wi = 0; wi < p->wards.count && wi < UD_POINTS; wi++)
            if (p->wards.point[wi].door) useals++; else eyes++;
        if (x0) *x0 = st->x0;
        if (y0) *y0 = st->y0;
        if (w) *w = p->w;
        if (h) *h = p->h;
        if (nwards) *nwards = p->nhgoals + eyes;
        if (nseals) *nseals = p->nhseals + useals;
        return true;
    }
    return false;
}

TbBool world_setpiece_hero_finish_remaining(const char *name)
{
    if (!sp_active())
        return false;
    for (int n = 0; n < sp_state_count; n++)
    {
        struct SpState *st = &sp_states[n];
        if (st->piece == 0)
            continue;
        const int pi = sp_find(st->piece);
        if (pi < 0)
            continue;
        const struct SpPiece *p = sp_site(pi, st->rx, st->ry);
        if (p == NULL || (name != NULL && name[0] != 0 && strcmp(p->name, name) != 0))
            continue;
        struct SpHeroState *hs = sp_hero_ensure(st, p);
        if (hs == NULL)
            return false;
        for (int i = 0; i < p->nhgoals && i < SP_MAX_HGOALS; i++)
            hs->hp[i] = 0;
        for (int c = 0; c < p->nhclears && c < SP_MAX_HCLEARS; c++)
            hs->clears_done |= (uint16_t)(1u << c);
        if (sp_black(p) && p->wards.count > 0)
        {
            const PlayerNumber kp = sp_keeper_player(st, p, 0);
            if (kp >= 0)
                undead_castle_finish_wards(kp);
        }
        sp_hero_seals_apply(st, p);
        sp_hero_sync_script_flags(st, p, hs);
        return true;
    }
    return false;
}

static TbBool sp_piece_any_loaded(const struct SpState *st, const struct SpPiece *p)
{
    MapSlabCoord ex, ey;
    /* Step at most 24 slabs (< one 32-slab chunk) so ANY loaded chunk inside a 200x200 piece is detected */
    for (int y = p->cy1; y <= p->cy2; y += 24)
        for (int x = p->cx1; x <= p->cx2; x += 24)
            if (world_engine_slab(st->x0 + x, st->y0 + y, &ex, &ey))
                return true;
    return world_engine_slab(st->x0 + p->cx2, st->y0 + p->cy2, &ex, &ey);
}

/******************************************************************************/
/* the scripts & hero wards: each placed piece, every SP_SCRIPT_EVERY turns while its ground is loaded */
/* Bind bearings and Key drops to authored identities, not arbitrary maps in the same ring. */
TbBool world_seek_site(int circle, int64_t *x, int64_t *y)
{
    static const char *const names[] = {
        "Keep_of_the_Thorn_Crown", "Citadel_of_the_Gilded_Sun", "Sanctum_of_the_Crimson_Pale",
        "Castle_of_the_Cinder_Crown", "War_of_the_Five_Crowns"
    };
    if (!sp_active() || circle < 4 || circle > 8) return false;
    sp_load_pieces();
    for (int i = 0; i < sp_authored; ++i)
    {
        const struct SpPiece *p = &sp_pieces[i];
        if (!p->once || p->cmin != circle || strcmp(p->name, names[circle-4])) continue;
        for (int j = 0; j < sp_state_count; ++j)
        {
            const struct SpState *st = &sp_states[j];
            if (st->piece != p->hash) continue;
            if (p->crowns) {
                *x = st->x0 + p->w/2;
                *y = st->y0 + p->h/2;
            } else if (p->has_heart_shield) {
                *x = st->x0 + p->hhx;
                *y = st->y0 + p->hhy;
            } else if (p->nkeepers == 1) {
                *x = st->x0 + p->keepers[0].hx;
                *y = st->y0 + p->keepers[0].hy;
            } else return false;
            return true;
        }
        break;
    }
    return false;
}

#include "world_crowns.inc"
#define SP_SCRIPT_EVERY 4

void world_setpieces_turn(void)
{
    /* mp: server */
    if (!sp_active() || netstate_is_client() || (sp_state_count <= 0) || ((game.play_gameturn % SP_SCRIPT_EVERY) != 0))
        return;
    lion_death_playtest(); /* test switch KFX_LION_DEATH_PLAY */
    sp_sh_ntargets = 0;
    crown_near = crown_ready = false;
    for (int n = 0; n < sp_state_count; n++)
    {
        struct SpState *st = &sp_states[n];
        const int pi = (st->piece != 0) ? sp_find(st->piece) : -1;
        if (pi < 0)
            continue;
        const struct SpPiece *p = sp_site(pi, st->rx, st->ry);
        if (p == NULL)
            continue;
        if (!sp_piece_any_loaded(st, p))
            continue; /* its ground is not loaded: it waits */
        if ((p->script != NULL || p->crowns) && st->run == NULL)
            st->run = (struct SpScriptRun *)calloc(1, sizeof(struct SpScriptRun));
        if (p->crowns && st->run && n == crown_index)
        {
            crown_turn(st, p);
            continue;
        }
        if (p->nhgoals > 0 || p->nhseals > 0 || p->nhclears > 0 || p->nhmids > 0 || p->neyeshields > 0 || p->has_heart_shield)
            sp_hero_turn_one(st, p);
        if (p->script == NULL || st->run == NULL)
            continue;
        struct SpScriptPlace pl;
        memset(&pl, 0, sizeof(pl));
        pl.name = p->name;
        pl.full_circle_level = p->eclipse;
        pl.x0 = st->x0;
        pl.y0 = st->y0;
        pl.w = p->w;
        pl.h = p->h;
        pl.aps = p->aps;
        pl.naps = p->naps;
        pl.gates = p->gates;
        pl.ngates = p->ngates;
        for (int k = 0; k < SPS_PLAYERS; k++)
            pl.keeper_of[k] = -1;
        for (int k = 0; k < p->nkeepers; k++)
        {
            const struct SpKeeper *pk = &p->keepers[k];
            if (pk->player >= SPS_PLAYERS)
                continue;
            pl.heart_x[pk->player] = st->x0 + pk->hx;
            pl.heart_y[pk->player] = st->y0 + pk->hy;
            pl.keeper_of[pk->player] = sp_keeper_player(st, p, k);
        }
        sp_script_run(p->script, &pl, st->run);
    }
}

/* saves: "SPW1" in XTR2: count, then per region with hero/undead wards/objectives:
 * rx, ry (int64), ready, seals_opened, clears_seen(u16), clears_done(u16), heart_seen, heart_open, eye_seen, eye_open, extra[32], hp[32] */
#define SP_WARD_SAVED (16 + 1 + 4 + 8 + SP_MAX_HGOALS + 2 * SP_MAX_HGOALS)
size_t world_setpiece_wards_save_size(void)
{
    size_t n = 0;
    for (int i = 0; i < sp_state_count; i++)
        n += (sp_states[i].hero != NULL) ? 1 : 0;
    return (n > 0) ? 4 + n * SP_WARD_SAVED : 0;
}

void world_setpiece_wards_save(uint8_t *buf)
{
    uint32_t n = 0;
    uint8_t *b = buf + 4;
    for (int i = 0; i < sp_state_count; i++)
    {
        if (sp_states[i].hero == NULL)
            continue;
        const struct SpHeroState *hs = sp_states[i].hero;
        memcpy(b, &sp_states[i].rx, 8);
        memcpy(b + 8, &sp_states[i].ry, 8);
        b[16] = hs->ready;
        memcpy(b + 17, &hs->seals_opened, 4);
        memcpy(b + 21, &hs->clears_seen, 2);
        memcpy(b + 23, &hs->clears_done, 2);
        b[25] = hs->heart_seen;
        b[26] = hs->heart_open;
        b[27] = hs->eye_seen;
        b[28] = hs->eye_open;
        memcpy(b + 29, hs->extra, SP_MAX_HGOALS);
        memcpy(b + 29 + SP_MAX_HGOALS, hs->hp, 2 * SP_MAX_HGOALS);
        b += SP_WARD_SAVED;
        n++;
    }
    memcpy(buf, &n, 4);
}

TbBool world_setpiece_wards_load(const uint8_t *buf, size_t len)
{
    uint32_t n;
    if (len < 4)
        return false;
    memcpy(&n, buf, 4);
    if (n > (len - 4) / SP_WARD_SAVED)
        return false;
    for (uint32_t i = 0; i < n; i++)
    {
        const uint8_t *b = buf + 4 + (size_t)i * SP_WARD_SAVED;
        int64_t rx, ry;
        memcpy(&rx, b, 8);
        memcpy(&ry, b + 8, 8);
        struct SpState *st = sp_state(rx, ry, false);
        if (st == NULL)
            continue;
        if (st->hero == NULL)
            st->hero = (struct SpHeroState *)calloc(1, sizeof(struct SpHeroState));
        if (st->hero != NULL)
        {
            st->hero->ready = b[16];
            memcpy(&st->hero->seals_opened, b + 17, 4);
            memcpy(&st->hero->clears_seen, b + 21, 2);
            memcpy(&st->hero->clears_done, b + 23, 2);
            st->hero->heart_seen = b[25];
            st->hero->heart_open = b[26];
            st->hero->eye_seen = b[27];
            st->hero->eye_open = b[28];
            memcpy(st->hero->extra, b + 29, SP_MAX_HGOALS);
            memcpy(st->hero->hp, b + 29 + SP_MAX_HGOALS, 2 * SP_MAX_HGOALS);
        }
    }
    return true;
}

void world_setpiece_wards_reset(void)
{
    sp_sh_ntargets = 0;
    /* (the hero states go with the regions: world_setpieces_reset) */
}

/* saves: "SPS1" in XTR2: count, then per region whose piece's script has run: rx, ry (int64), its state */
#define SP_RUN_SAVED (16 + (size_t)sizeof(struct SpScriptRun))
size_t world_setpiece_scripts_save_size(void)
{
    size_t n = 0;
    for (int i = 0; i < sp_state_count; i++)
        n += (sp_states[i].run != NULL) ? 1 : 0;
    return (n > 0) ? 4 + n * SP_RUN_SAVED : 0;
}

void world_setpiece_scripts_save(uint8_t *buf)
{
    uint32_t n = 0;
    uint8_t *b = buf + 4;
    for (int i = 0; i < sp_state_count; i++)
    {
        if (sp_states[i].run == NULL)
            continue;
        memcpy(b, &sp_states[i].rx, 8);
        memcpy(b + 8, &sp_states[i].ry, 8);
        memcpy(b + 16, sp_states[i].run, sizeof(struct SpScriptRun));
        b += SP_RUN_SAVED;
        n++;
    }
    memcpy(buf, &n, 4);
}

/** (read after SPC2, which has made the regions) */
TbBool world_setpiece_scripts_load(const uint8_t *buf, size_t len)
{
    uint32_t n;
    if (len < 4)
        return false;
    memcpy(&n, buf, 4);
    if (n > (len - 4) / SP_RUN_SAVED)
        return false;
    for (uint32_t i = 0; i < n; i++)
    {
        const uint8_t *b = buf + 4 + (size_t)i * SP_RUN_SAVED;
        int64_t rx, ry;
        memcpy(&rx, b, 8);
        memcpy(&ry, b + 8, 8);
        struct SpState *st = sp_state(rx, ry, false);
        if (st == NULL)
            continue;
        if (st->run == NULL)
            st->run = (struct SpScriptRun *)calloc(1, sizeof(struct SpScriptRun));
        if (st->run != NULL) {
            memcpy(st->run, b + 16, sizeof(struct SpScriptRun));
            if (eclipse_index>=0 && st==&sp_states[eclipse_index]) lion_bind_rift(st);
        }
    }
    return true;
}

void world_setpiece_scripts_reset(void)
{
    /* (the runs go with the regions: world_setpieces_reset) */
}

/******************************************************************************/
/* saves: "SPC2" in XTR2: count, then per decided region rx, ry (int64), the piece's hash (0: none), x0, y0 (int64) */
#define SP_SAVED 36
size_t world_setpieces_save_size(void)
{
    return (sp_state_count > 0) ? 4 + (size_t)sp_state_count * SP_SAVED : 0;
}

void world_setpieces_save(uint8_t *buf)
{
    const uint32_t n = (uint32_t)sp_state_count;
    memcpy(buf, &n, 4);
    buf += 4;
    for (int i = 0; i < sp_state_count; i++)
    {
        memcpy(buf, &sp_states[i].rx, 8);
        memcpy(buf + 8, &sp_states[i].ry, 8);
        memcpy(buf + 16, &sp_states[i].piece, 4);
        memcpy(buf + 20, &sp_states[i].x0, 8);
        memcpy(buf + 28, &sp_states[i].y0, 8);
        buf += SP_SAVED;
    }
}

TbBool world_setpieces_load(const uint8_t *buf, size_t len)
{
    world_setpieces_reset();
    uint32_t n;
    if (len < 4)
        return false;
    memcpy(&n, buf, 4);
    if (n > (len - 4) / SP_SAVED)
        return false;
    for (uint32_t i = 0; i < n; i++)
    {
        const uint8_t *b = buf + 4 + (size_t)i * SP_SAVED;
        int64_t rx, ry;
        memcpy(&rx, b, 8);
        memcpy(&ry, b + 8, 8);
        struct SpState *st = sp_state(rx, ry, true);
        if (st == NULL)
            return false;
        memcpy(&st->piece, b + 16, 4);
        memcpy(&st->x0, b + 20, 8);
        memcpy(&st->y0, b + 28, 8);
    }
    return true;
}

#ifdef __cplusplus
}
#endif
