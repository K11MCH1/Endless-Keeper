/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_attract.c
 *     Endless Keeper: the launcher's background (see world_attract.h).
 * @par Purpose:
 *     The director: beside the keeper's start dungeon it digs out a cave, and there it stages one battle after
 *     another - the keeper's creatures against a rival keeper's, heroes, both, two rivals, or the wild creatures of
 *     the night - with creatures of any level up to 100, dropped in as a keeper's hand drops them. The camera circles
 *     the fight slowly, moving in and out. Between battles the picture fades through black.
 *     For the game's own main menu (2026-12-07, the shared memory's mode ATTRACT_MODE_SCENERY) it plays quiet scenes
 *     of the world instead: see "the scenery director" below.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_attract.h"

#include <math.h>
#include <SDL3/SDL_endian.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif
#include "bflib_basics.h"
#include "globals.h"
#include "config_creature.h"
#include "config_rules.h"
#include "config_terrain.h"
#include "creature_control.h"
#include "creature_states.h"
#include "creature_states_hero.h"
#include "dungeon_data.h"
#include "engine_camera.h"
#include "engine_render.h"
#include "engine_textures.h"
#include "frontend.h"
#include "game_legacy.h"
#include "kfx/renderer/RendererManager.h"
#include "local_camera.h"
#include "bflib_datetm.h"
#include "config_keeperfx.h"
#include "map_blocks.h"
#include "map_data.h"
#include "net_game.h"
#include "player_data.h"
#include "player_computer.h"
#include "player_instances.h"
#include "player_utils.h"
#include "map_columns.h"
#include "power_hand.h"
#include "room_data.h"
#include "room_util.h"
#include "slab_data.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_factory.h"
#include "thing_list.h"
#include "thing_navigate.h"
#include "thing_objects.h"
#include "world_gen.h"
#include "world_stream.h"
#include "post_inc.h"

static TbBool attract_on = false;
static TbBool scenery_on = false; /* (the mode is read once: the host doesn't change it while the game runs) */
static struct AttractShared *shared = NULL;
static unsigned char *pictures = NULL;
#ifdef _WIN32
static HANDLE launcher_process = NULL;
#else
static pid_t launcher_pid = 0;
#endif

int world_attract_active(void)
{
    return attract_on;
}

int world_attract_scenery(void)
{
    return attract_on && scenery_on;
}

double world_attract_frame_rate(int cap)
{
    if (world_attract_scenery() && shared && cap > 0)
    {
        const uint32_t rate = shared->scenery_millihz;
        if (rate >= 30000 && rate <= 90000 && (int)(rate / 1000) == cap)
            return rate / 1000.0;
    }
    return cap;
}

/* the start's steps: milliseconds since this process began (Windows knows when), for the log line at the first scene */
#define ATTRACT_MARKS 32
static struct { const char *what; uint32_t ms; } marks[ATTRACT_MARKS];
static volatile long mark_count = 0;
static TbBool marks_written = false;

static uint32_t ms_since_process_began(void)
{
#ifdef _WIN32
    FILETIME made, ended, kernel, user, now;
    if (!GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user))
        return 0;
    typedef void (WINAPI *PreciseTime)(LPFILETIME);
    static PreciseTime precise = NULL;
    static TbBool looked = false;
    if (!looked)
    {
        looked = true;
        precise = (PreciseTime)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetSystemTimePreciseAsFileTime");
    }
    if (precise != NULL)
        precise(&now);
    else
        GetSystemTimeAsFileTime(&now);
    const unsigned long long a = ((unsigned long long)made.dwHighDateTime << 32) | made.dwLowDateTime;
    const unsigned long long b = ((unsigned long long)now.dwHighDateTime << 32) | now.dwLowDateTime;
    return (b > a) ? (uint32_t)((b - a) / 10000ull) : 0;
#else
    return 0;
#endif
}

void world_attract_mark(const char *what)
{
    if (marks_written)
        return;
#ifdef _WIN32
    const long i = InterlockedIncrement(&mark_count) - 1;
#else
    const long i = mark_count++;
#endif
    if ((i < 0) || (i >= ATTRACT_MARKS))
        return;
    marks[i].ms = ms_since_process_began();
    marks[i].what = what;
}

static void write_marks(void)
{
    if (marks_written)
        return;
    world_attract_mark("first scene shown");
    marks_written = true;
    char line[1024];
    int at = snprintf(line, sizeof(line), "Attract: start timing (ms since the process began):");
    const long n = min((long)ATTRACT_MARKS, (long)mark_count);
    for (long i = 0; (i < n) && (at > 0) && (at < (int)sizeof(line)); i++)
        if (marks[i].what != NULL)
            at += snprintf(line + at, sizeof(line) - at, "%s %s %u", (i > 0) ? "," : "", marks[i].what, (unsigned)marks[i].ms);
    SYNCLOG("%s", line);
}

void world_attract_configure(const char *shared_name)
{
#ifdef _WIN32
    HANDLE map = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, shared_name);
    if (map == NULL)
    {
        WARNLOG("Attract: no shared memory named %s", shared_name);
        return;
    }
    shared = (struct AttractShared *)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    if ((shared == NULL) || (shared->magic != ATTRACT_MAGIC) || (shared->capacity < 64 * 64 * 4))
    {
        WARNLOG("Attract: the shared memory %s isn't the launcher's", shared_name);
        shared = NULL;
        return;
    }
    pictures = (unsigned char *)(shared + 1);
    if (shared->launcher_pid != 0)
        launcher_process = OpenProcess(SYNCHRONIZE, FALSE, shared->launcher_pid);
#elif !defined(__ANDROID__)
    /* (2026-12-07) Linux: the game's own main menu makes the memory with shm_open("/" + name), the same layout */
    char path[256];
    snprintf(path, sizeof(path), "/%s", shared_name);
    const int fd = shm_open(path, O_RDWR, 0);
    if (fd < 0)
    {
        WARNLOG("Attract: no shared memory named %s", path);
        return;
    }
    struct stat st;
    memset(&st, 0, sizeof(st));
    void *mem = MAP_FAILED;
    if ((fstat(fd, &st) == 0) && (st.st_size >= (off_t)sizeof(struct AttractShared)))
        mem = mmap(NULL, (size_t)st.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (mem == MAP_FAILED)
    {
        WARNLOG("Attract: the shared memory %s can't be read", path);
        return;
    }
    shared = (struct AttractShared *)mem;
    if ((shared->magic != ATTRACT_MAGIC) || (shared->capacity < 64 * 64 * 4) ||
        ((uint64_t)st.st_size < (uint64_t)sizeof(struct AttractShared) + 2ull * shared->capacity))
    {
        WARNLOG("Attract: the shared memory %s isn't the launcher's", path);
        munmap(mem, (size_t)st.st_size);
        shared = NULL;
        return;
    }
    pictures = (unsigned char *)(shared + 1);
    launcher_pid = (pid_t)shared->launcher_pid;
#else
    /* (2026-12-10) Android: the game's main menu made the memory with memfd_create and left it open for this copy
       (android/kfxhost.c); its number is the name: "fd:<n>" (front_scenery.c) */
    const int fd = (strncmp(shared_name, "fd:", 3) == 0) ? atoi(shared_name + 3) : -1;
    struct stat st;
    memset(&st, 0, sizeof(st));
    void *mem = MAP_FAILED;
    if ((fd > 2) && (fstat(fd, &st) == 0) && (st.st_size >= (off_t)sizeof(struct AttractShared)))
        mem = mmap(NULL, (size_t)st.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (fd > 2)
        close(fd);
    if (mem == MAP_FAILED)
    {
        WARNLOG("Attract: no shared memory %s", shared_name);
        return;
    }
    shared = (struct AttractShared *)mem;
    if ((shared->magic != ATTRACT_MAGIC) || (shared->capacity < 64 * 64 * 4) ||
        ((uint64_t)st.st_size < (uint64_t)sizeof(struct AttractShared) + 2ull * shared->capacity))
    {
        WARNLOG("Attract: the shared memory %s isn't the game's", shared_name);
        munmap(mem, (size_t)st.st_size);
        shared = NULL;
        return;
    }
    pictures = (unsigned char *)(shared + 1);
    launcher_pid = (pid_t)shared->launcher_pid;
#endif
    scenery_on = (shared->mode == ATTRACT_MODE_SCENERY);
    attract_on = true;
    SYNCLOG("Attract: this run is the %s (%u bytes a picture)", scenery_on ? "main menu's scenery" : "launcher's background",
        (unsigned)shared->capacity);
}

void world_attract_frame(const unsigned char *rgba, int width, int height, int bottom_up)
{
    if (!attract_on || (shared == NULL) || (rgba == NULL) || (width <= 0) || (height <= 0))
        return;
    const size_t row = (size_t)width * 4;
    if (row * (size_t)height > shared->capacity)
        return;
    const uint32_t slot = shared->frame & 1;
    unsigned char *dst = pictures + (size_t)slot * shared->capacity;
    if (scenery_on)
    {
        /* The menu needs opaque RGBA. Do it during the existing readback copy,
           before publishing the slot. Leave the launcher's alpha untouched. */
        const uint32_t alpha = SDL_BYTEORDER == SDL_LIL_ENDIAN ? 0xff000000u : 0xffu;
        for (int y = 0; y < height; y++) {
            const unsigned char *from = rgba + (size_t)(bottom_up ? height - 1 - y : y) * row;
            unsigned char *to = dst + (size_t)y * row;
            for (size_t x = 0; x < row; x += 4) {
                uint32_t pixel;
                memcpy(&pixel, from+x, sizeof(pixel));
                pixel |= alpha;
                memcpy(to+x, &pixel, sizeof(pixel));
            }
        }
    } else if (bottom_up) {
        for (int y = 0; y < height; y++)
            memcpy(dst + (size_t)y * row, rgba + (size_t)(height - 1 - y) * row, row);
    } else
        memcpy(dst, rgba, row * (size_t)height);
    shared->width[slot] = (uint32_t)width;
    shared->height[slot] = (uint32_t)height;
    if (shared->frame == 0)
        world_attract_mark("first picture");
    shared->frame++;
    static int counting = -1; /* (KFX_ATTRACT_TEST: the pictures handed over, every 5 s) */
    if (counting < 0)
        counting = (getenv("KFX_ATTRACT_TEST") != NULL);
    if (counting)
    {
        static TbClockMSec from = 0;
        static unsigned long count = 0;
        const TbClockMSec now = LbTimerClock();
        if (from == 0)
            from = now;
        count++;
        if (now - from >= 5000)
        {
            SYNCLOG("Attract: %lu pictures in %ld ms", count, (long)(now - from));
            from = now;
            count = 0;
        }
    }
}

/******************************************************************************/
/* the director */

#define ARENA_WEST 5      /* slabs from the heart to the cave's west edge (the start dungeon is 9 x 9 with its walls) */
#define ARENA_W 22
#define ARENA_H 15
#define ATTRACT_MAX 64    /* creatures of a battle */
#define RIVAL_A 1
#define RIVAL_B 2

enum { SIDE_KEEPER, SIDE_RIVAL_A, SIDE_RIVAL_B, SIDE_HEROES, SIDE_WILD, SIDES };

struct AttractGroup {
    int side;
    PlayerNumber owner;
    int level, left;          /* its creatures' level (each a little off it), and how many are still to come */
    MapSlabCoord x, y;        /* where they are dropped */
};

static struct {
    TbBool ready;             /* the cave is dug, the rivals exist */
    MapSlabCoord hx, hy;      /* the heart */
    int scene;
    GameTurn scene_from, quiet_from, next_drop;
    int phase;                /* 0 fading in / playing, 1 fading out */
    int scenes;               /* scenes started so far */
    struct AttractGroup groups[3];
    int group_count;
    ThingIndex things[ATTRACT_MAX];
    GameTurn born[ATTRACT_MAX];
    int sides[ATTRACT_MAX];
    int count;
    uint32_t rng;
    float cam_angle;
    int32_t zoom_base;
} A;

static uint32_t arand(uint32_t n)
{
    A.rng = A.rng * 1664525u + 1013904223u;
    return (n > 0) ? ((A.rng >> 8) % n) : 0;
}

static TbBool slab_ok(MapSlabCoord x, MapSlabCoord y)
{
    return (x > 1) && (y > 1) && (x < game.map_tiles_x - 2) && (y < game.map_tiles_y - 2);
}

static void put_slab(MapSlabCoord x, MapSlabCoord y, SlabKind kind, PlayerNumber owner)
{
    if (slab_ok(x, y))
        place_slab_type_on_map(kind, slab_subtile_center(x), slab_subtile_center(y), owner, 0);
}

/** The cave beside the dungeon: an oval of paths with a lake and a lava pool, the keeper's ground at its west end,
 *  reached from the dungeon by a gap in its east wall. */
static void dig_arena(void)
{
    const MapSlabCoord x0 = A.hx + ARENA_WEST, y0 = A.hy - ARENA_H / 2;
    for (int dy = 0; dy < ARENA_H; dy++)
    {
        for (int dx = 0; dx < ARENA_W; dx++)
        {
            const float nx = ((float)dx - (ARENA_W - 1) * 0.5f) / (ARENA_W * 0.5f), ny = ((float)dy - (ARENA_H - 1) * 0.5f) / (ARENA_H * 0.5f);
            if (nx * nx + ny * ny > 1.0f + ((float)arand(100) - 50.0f) / 400.0f)
                continue;
            put_slab(x0 + dx, y0 + dy, (dx < 5) ? SlbT_CLAIMED : SlbT_PATH, (dx < 5) ? PLAYER0 : game.neutral_player_num);
        }
    }
    for (int dy = -1; dy <= 1; dy++)
        put_slab(A.hx + 4, A.hy + dy, SlbT_CLAIMED, PLAYER0);
    /* (off the middle, where the fighting is) */
    for (int k = 0; k < 2; k++)
    {
        const MapSlabCoord px = x0 + 6 + (MapSlabCoord)arand(ARENA_W - 12), py = (k == 0) ? y0 + 2 : y0 + ARENA_H - 4;
        for (int dy = 0; dy < 2; dy++)
            for (int dx = 0; dx < 3; dx++)
                put_slab(px + dx, py + dy, (k == 0) ? SlbT_WATER : SlbT_LAVA, game.neutral_player_num);
    }
}

/** A rival keeper for the battles: a computer player without a dungeon (its creatures are dropped in). */
static void make_rival(PlayerNumber p)
{
    struct PlayerInfo *player = get_player(p);
    if (player_invalid(player) || player_exists(player))
        return;
    player->id_number = p;
    player->allocflags |= PlaF_Allocated | PlaF_CompCtrl;
    game.conf.rules[p].gameplay.heart_required = 0;
    /* a computer that does nothing: no process, check or event (its creatures fight by themselves) */
    if (setup_a_computer_player(p, 0))
    {
        struct Computer2 *comp = get_computer_player(p);
        if (computer_player_invalid(comp))
            return;
        memset(&comp->processes[0], 0, sizeof(comp->processes[0]));
        comp->processes[0].flags = ComProc_ListEnd;
        memset(&comp->checks[0], 0, sizeof(comp->checks[0]));
        comp->checks[0].flags = ComChk_Unkn0002;
        memset(&comp->events[0], 0, sizeof(comp->events[0]));
    }
}

static TbBool model_fits(ThingModel m, int side)
{
    const struct CreatureModelConfig *conf = &game.conf.crtr_conf.model[m];
    const uint32_t f = conf->model_flags;
    if ((conf->name[0] == '\0') || ((f & (CMF_IsSpecDigger | CMF_IsSpectator)) != 0))
        return false;
    if (side == SIDE_WILD)
        return ((f & (CMF_IsArachnid | CMF_IsDiptera)) != 0) || (strcasecmp(conf->name, "SKELETON") == 0) || (strcasecmp(conf->name, "BUG") == 0);
    if (side == SIDE_HEROES)
        return (f & CMF_IsEvil) == 0;
    return (f & CMF_IsEvil) != 0;
}

static void drop_creature(struct AttractGroup *g)
{
    if ((A.count >= ATTRACT_MAX) || !creature_count_below_map_limit(0))
        return;
    ThingModel fits[64];
    int n = 0;
    for (ThingModel m = 1; (m < game.conf.crtr_conf.model_count) && (n < 64); m++)
        if (model_fits(m, g->side))
            fits[n++] = m;
    if (n == 0)
        return;
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(slab_subtile_center(g->x + (MapSlabCoord)arand(3) - 1)) + (MapCoord)arand(257) - 128;
    pos.y.val = subtile_coord_center(slab_subtile_center(g->y + (MapSlabCoord)arand(5) - 2)) + (MapCoord)arand(257) - 128;
    pos.z.val = 0;
    struct Thing *thing = create_thing_at_position_then_move_to_valid_and_add_light(&pos, TCls_Creature, fits[arand((uint32_t)n)], g->owner);
    if (thing_is_invalid(thing))
        return;
    int level = g->level + (int)arand(21) - 10; /* (not inside max/min: they would roll it again) */
    level = max(1, min(100, level));
    init_creature_level(thing, (CrtrExpLevel)(level - 1));
    if (g->owner == PLAYER_GOOD)
    {
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        cctrl->party.objective = CHeroTsk_AttackEnemies;
        cctrl->party.original_objective = CHeroTsk_AttackEnemies;
        cctrl->party.target_plyr_idx = -1;
    }
    A.things[A.count] = thing->index;
    A.born[A.count] = thing->creation_turn;
    A.sides[A.count] = g->side;
    A.count++;
    g->left--;
}

static struct Thing *attract_thing(int i)
{
    struct Thing *thing = thing_get(A.things[i]);
    if (!thing_exists(thing) || (thing->class_id != TCls_Creature) || (thing->creation_turn != A.born[i]))
        return INVALID_THING;
    return thing;
}

static void clear_battle(void)
{
    for (int i = 0; i < A.count; i++)
    {
        struct Thing *thing = attract_thing(i);
        if (!thing_is_invalid(thing))
            kill_creature(thing, INVALID_THING, -1, CrDed_NoEffects | CrDed_NotReallyDying | CrDed_NoRebirth);
    }
    A.count = 0;
    set_ally_with_player(PLAYER0, RIVAL_A, false);
    set_ally_with_player(RIVAL_A, PLAYER0, false);
}

static void add_group(int side, MapSlabCoord x, MapSlabCoord y, int level, int count)
{
    struct AttractGroup *g = &A.groups[A.group_count++];
    g->side = side;
    g->owner = (side == SIDE_KEEPER) ? PLAYER0 : (side == SIDE_RIVAL_A) ? RIVAL_A : (side == SIDE_RIVAL_B) ? RIVAL_B : PLAYER_GOOD;
    g->x = x;
    g->y = y;
    g->level = level;
    g->left = count;
}

/* test hook KFX_ATTRACT_TEST="level=<n>,zoom=<n>": every battle at about that level, the camera that close and still;
   (2026-12-07) "scene=<a|b|c|d>": the scenery plays only that kind of scene (a the keeper's dungeon, b an enemy keeper's,
   c the heroes', d natural formations), and any KFX_ATTRACT_TEST logs a count of fights every 200 turns, the creatures
   that fight, and how the places for natural formations were judged */
static int test_level = -1, test_zoom = 0, test_scene = -1;
static TbBool test_on = false;
static void read_test(void)
{
    if (test_level >= 0)
        return;
    test_level = 0;
    const char *env = getenv("KFX_ATTRACT_TEST");
    test_on = (env != NULL);
    const char *at = (env != NULL) ? strstr(env, "level=") : NULL;
    if (at != NULL)
        test_level = atoi(at + 6);
    at = (env != NULL) ? strstr(env, "zoom=") : NULL;
    if (at != NULL)
        test_zoom = atoi(at + 5);
    at = (env != NULL) ? strstr(env, "scene=") : NULL;
    if ((at != NULL) && (at[6] >= 'a') && (at[6] <= 'd'))
        test_scene = at[6] - 'a';
}

static int near_level(int base)
{
    const int level = base + (int)arand(31) - 15;
    return max(1, min(100, level));
}

static void start_scene(void)
{
    /* the fight is in the cave's middle: the sides are dropped a few slabs apart, in sight of each other */
    const MapSlabCoord cx = A.hx + ARENA_WEST + ARENA_W / 2, cy = A.hy;
    read_test();
    const int base = (test_level > 0) ? test_level : 1 + (int)arand(100);
    #define NEAR_LEVEL near_level(base)
    A.group_count = 0;
    A.scene = (int)arand(6);
    const char *caption = "";
    switch (A.scene)
    {
    case 0:
        add_group(SIDE_KEEPER, cx - 3, cy, NEAR_LEVEL, 12);
        add_group(SIDE_RIVAL_A, cx + 3, cy, NEAR_LEVEL, 12);
        caption = "Two keepers at war";
        break;
    case 1:
        add_group(SIDE_KEEPER, cx - 3, cy, NEAR_LEVEL, 12);
        add_group(SIDE_HEROES, cx + 3, cy, NEAR_LEVEL, 12);
        caption = "Heroes raid the keeper's dungeon";
        break;
    case 2:
        add_group(SIDE_KEEPER, cx - 4, cy + 1, NEAR_LEVEL, 10);
        add_group(SIDE_RIVAL_A, cx + 4, cy + 1, NEAR_LEVEL, 10);
        add_group(SIDE_RIVAL_B, cx, cy - 3, NEAR_LEVEL, 10);
        caption = "Three keepers, one cave";
        break;
    case 3:
        add_group(SIDE_KEEPER, cx - 3, cy - 2, NEAR_LEVEL, 9);
        add_group(SIDE_RIVAL_A, cx - 3, cy + 2, NEAR_LEVEL, 9);
        add_group(SIDE_HEROES, cx + 3, cy, NEAR_LEVEL, 16);
        set_ally_with_player(PLAYER0, RIVAL_A, true);
        set_ally_with_player(RIVAL_A, PLAYER0, true);
        caption = "Allied keepers hold off the heroes";
        break;
    case 4:
        add_group(SIDE_KEEPER, cx - 4, cy + 1, NEAR_LEVEL, 10);
        add_group(SIDE_RIVAL_A, cx + 4, cy + 1, NEAR_LEVEL, 10);
        add_group(SIDE_HEROES, cx, cy - 3, NEAR_LEVEL, 10);
        caption = "Heroes storm two rival keepers";
        break;
    default:
        add_group(SIDE_KEEPER, cx - 3, cy, NEAR_LEVEL, 10);
        add_group(SIDE_WILD, cx + 3, cy, NEAR_LEVEL, 14);
        caption = "Wild creatures come for the keeper";
        break;
    }
    #undef NEAR_LEVEL
    A.scene_from = game.play_gameturn;
    A.scenes++;
    A.quiet_from = 0;
    A.next_drop = game.play_gameturn;
    A.phase = 0;
    if (shared != NULL)
        snprintf(shared->caption, sizeof(shared->caption), "%s", caption);
    SYNCLOG("Attract: scene %d (%s), levels about %d", A.scene, caption, base);
}

static void move_camera(void)
{
    struct UserState *ustate = get_user_state(get_my_user());
    if (ustate == NULL)
        return;
    /* round the cave's middle, slowly; in and out */
    const float t = (float)game.play_gameturn;
    const float cx = (float)(A.hx + ARENA_WEST + ARENA_W / 2) + sinf(t * 0.0021f) * 4.0f, cy = (float)A.hy + cosf(t * 0.0033f) * 2.0f;
    struct DungeonCamera pose = ustate->dungeon_camera;
    pose.x = (MapCoord)((cx * STL_PER_SLB + 1.5f) * COORD_PER_STL);
    pose.y = (MapCoord)((cy * STL_PER_SLB + 1.5f) * COORD_PER_STL);
    A.zoom_base = 2300; /* a good part of the cave in view (the game's range is 520, far, to 12000) */
    pose.zoom[0] = (int32_t)((float)A.zoom_base * (1.0f + 0.22f * sinf(t * 0.0045f)));
    if (test_zoom > 0)
        pose.zoom[0] = test_zoom;
    else
        A.cam_angle += 0.35f;
    pose.yaw[0] = ((int32_t)A.cam_angle) & ANGLE_MASK;
    ustate->dungeon_camera = pose;
    sync_local_camera_pose(get_my_user(), &pose);
}

/******************************************************************************/
/* the scenery director (ATTRACT_MODE_SCENERY, 2026-12-07) */

/* The game's own main menu shows the world behind its buttons, as Minecraft's does (the user: random in-game sceneries,
   no battles, never empty, the camera moving slowly one way and never turning). One scene after another, each about 15
   to 22 seconds, cut through black as the battles are:
   - the keeper's own dungeon, built out round its heart at the start: rooms on both sides of a hall, gold in the
     Treasury, creatures of mixed levels and imps at work, sealed by rock so that nothing comes in or goes out;
   - an enemy keeper's dungeon or a heroes' fortress as the world's generator made them: their ground is wanted by the
     chunk manager while they are prepared and shown (world_attract_want_chunks); a keeper is set up when its heart
     loads and stays asleep (passive), as no human creature ever comes near it: only keepers whose threat radius is
     far from the start are chosen, and no rival pair;
   - natural formations: a stretch of the land rich in liquids, gold, gems or ice, found in the generator's terrain
     away from keepers and fortresses.
   No battles: the places lie apart; raids and wild packs keep away (world_safe_day is true while this plays); heroes
   are kept on guard; a scene in which a fight starts in view anyway is cut. Never empty: the next scene is prepared
   while one is shown and comes on only once its ground is loaded and revealed and holds enough along the camera's
   whole way. The camera's angle, tilt and zoom are the same in every scene: it only glides in one straight line. */

enum SceneKind { SK_Dungeon = 0, SK_Keeper, SK_Heroes, SK_Nature, SK_KINDS };
static const char *const sc_kind_name[SK_KINDS] = {"the keeper's dungeon", "an enemy keeper's dungeon", "a heroes' fortress",
    "natural formations"};

#define SC_SPEED 1.8           /* the camera's glide, slabs a second (a keeper's or the heroes' smaller places: 1.5) */
#define SC_VIEW 24             /* slabs round the camera's way that are loaded and revealed (the view is ~39 x 22) */
#define SC_LOOK 10             /* slabs round the way whose content is measured (the middle of the view) */
#define SC_FIGHT_LOOK 18       /* slabs round the camera in which a fight cuts the scene */
#define SC_LOAD_TURNS 600      /* a place whose ground hasn't come in this long is given up */
#define SC_U 32                /* the built dungeon: slabs from the heart to its rock along its long way ... */
#define SC_V 12                /* ... and across (with the zoom: the height of the view) */
#define SCN_ZOOM 2600          /* (a little closer than the battles' 2300: about 39 slabs across the view) */
#define SC_PLACES 48
#define SC_USED 12

struct ScPlace { int64_t x, y; };

struct Scene {
    int kind;
    double x0, y0, x1, y1;     /* the camera's way, world slabs (the middle of the view, from and to) */
    GameTurn length;           /* turns the camera takes */
    GameTurn wanted;           /* when its ground was first wanted */
    TbBool checked;            /* its ground came and holds enough */
    char caption[128];
};

static struct {
    TbBool ready, inited, built;
    MapSlabCoord hx, hy;       /* the start's heart (engine slabs) */
    int64_t ox, oy;            /* engine slab = world slab + (ox, oy) */
    int axis;                  /* the built dungeon's long way: 0 east-west, 1 north-south */
    struct Scene cur, next;
    uint32_t pending_sets;
    TbBool pending_forest;
    TbBool have_next;
    int phase;                 /* 0 waiting for a scene (black), 1 shown, 2 fading out */
    GameTurn shown_from, out_from, next_try;
    int scenes, nature_fails;
    /* Score the same 40 locations over successive turns of the current shot. */
    struct Scene nature_best;
    int nature_tries, nature_score, nature_near, nature_thin, nature_plain, nature_one;
    int dungeon_at;            /* the scene that last showed the keeper's own dungeon (it is always there: not too often) */
    int nature_at;             /* the scene that last showed natural formations (flatter than the dungeons: seldom) */
    int forced;                /* the test's kind, -1 any */
    TbBool cam_set;
    int32_t yaw, pitch, zoom;
    GameTurn kind_off_until[SK_KINDS]; /* a kind with no place for now */
    int64_t used_x[SC_USED], used_y[SC_USED];
    int used_at;
    struct ScPlace keepers[SC_PLACES], forts[SC_PLACES];
    int keeper_n, fort_n;
    TbBool searched;
    GameTurn zoom_seen;        /* the last turn of the level's heart zoom (either half) */
} S;

static void sc_place_use(int64_t x, int64_t y)
{
    S.used_x[S.used_at] = x;
    S.used_y[S.used_at] = y;
    S.used_at = (S.used_at + 1) % SC_USED;
}

static TbBool sc_place_used(int64_t x, int64_t y)
{
    for (int i = 0; i < SC_USED; i++)
        if ((S.used_x[i] == x) && (S.used_y[i] == y))
            return true;
    return false;
}

/** A place shown lately within r slabs (natural formations: 2026-12-07, two scenes running over the same lake). */
static TbBool sc_place_near_used(int64_t x, int64_t y, int64_t r)
{
    for (int i = 0; i < SC_USED; i++)
        if ((S.used_x[i] != INT64_MIN) && (llabs(S.used_x[i] - x) <= r) && (llabs(S.used_y[i] - y) <= r))
            return true;
    return false;
}

/** The camera's way: through (cx, cy), len slabs long, in one of eight directions, at speed slabs a second. */
static void sc_way(struct Scene *sc, double cx, double cy, double len, int dir, double speed)
{
    static const double dirs[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1},
        {0.70710678, 0.70710678}, {-0.70710678, 0.70710678}, {0.70710678, -0.70710678}, {-0.70710678, -0.70710678}};
    const int d = dir & 7;
    sc->x0 = cx - dirs[d][0] * len * 0.5;
    sc->y0 = cy - dirs[d][1] * len * 0.5;
    sc->x1 = cx + dirs[d][0] * len * 0.5;
    sc->y1 = cy + dirs[d][1] * len * 0.5;
    sc->length = (GameTurn)(len / speed * (double)max(1, (int)turns_per_second));
}

/** 28 to 38 slabs: 15.5 to 21.4 seconds at SC_SPEED */
static double sc_way_len(void)
{
    return SC_SPEED * (15.5 + (double)arand(60) / 10.0);
}

/** The box of world slabs round the way and its middle (at t from 0 to 1, from a to b). */
static void sc_box(const struct Scene *sc, double a, double b, int margin, int64_t *x1, int64_t *y1, int64_t *x2, int64_t *y2)
{
    const double ax = sc->x0 + (sc->x1 - sc->x0) * a, ay = sc->y0 + (sc->y1 - sc->y0) * a;
    const double bx = sc->x0 + (sc->x1 - sc->x0) * b, by = sc->y0 + (sc->y1 - sc->y0) * b;
    *x1 = (int64_t)floor(fmin(ax, bx)) - margin;
    *y1 = (int64_t)floor(fmin(ay, by)) - margin;
    *x2 = (int64_t)floor(fmax(ax, bx)) + margin;
    *y2 = (int64_t)floor(fmax(ay, by)) + margin;
}

void world_attract_want_chunks(void (*want)(int64_t wx, int64_t wy, int r))
{
    if (!world_attract_scenery() || !S.ready)
        return;
    for (int k = 0; k < 2; k++)
    {
        const struct Scene *sc = (k == 0) ? &S.cur : &S.next;
        if (((k == 0) && (S.phase == 0)) || ((k == 1) && !S.have_next) || (sc->kind == SK_Dungeon))
            continue; /* (the home is always loaded) */
        int64_t x1, y1, x2, y2;
        sc_box(sc, 0.0, 1.0, SC_VIEW, &x1, &y1, &x2, &y2);
        for (int64_t y = y1; y <= y2 + 15; y += 16)
            for (int64_t x = x1; x <= x2 + 15; x += 16)
                want(min(x, x2), min(y, y2), 0);
    }
}

static TbBool sc_ground_loaded(const struct Scene *sc)
{
    if (sc->kind == SK_Dungeon)
        return true;
    int64_t x1, y1, x2, y2;
    sc_box(sc, 0.0, 1.0, SC_VIEW, &x1, &y1, &x2, &y2);
    MapSlabCoord ex = 0, ey = 0;
    for (int64_t y = y1; y <= y2 + 15; y += 16)
        for (int64_t x = x1; x <= x2 + 15; x += 16)
            if (!world_engine_slab(min(x, x2), min(y, y2), &ex, &ey))
                return false;
    return true;
}

/** The ground round the way is known to the keeper whose view it is: no black of the unexplored. */
static void sc_reveal(const struct Scene *sc)
{
    int64_t x1, y1, x2, y2;
    sc_box(sc, 0.0, 1.0, SC_VIEW, &x1, &y1, &x2, &y2);
    const MapSlabCoord ex1 = (MapSlabCoord)(x1 + S.ox), ey1 = (MapSlabCoord)(y1 + S.oy);
    const MapSlabCoord ex2 = (MapSlabCoord)(x2 + S.ox), ey2 = (MapSlabCoord)(y2 + S.oy);
    reveal_map_rect(PLAYER0, slab_subtile(ex1, 0), slab_subtile(ex2, 2) + 1, slab_subtile(ey1, 0), slab_subtile(ey2, 2) + 1);
}

/** Two kinds that never fight each other (in a lair, or anywhere). */
static TbBool sc_kinds_get_on(ThingModel a, ThingModel b)
{
    const struct CreatureModelConfig *ca = &game.conf.crtr_conf.model[a], *cb = &game.conf.crtr_conf.model[b];
    for (int i = 0; i < CREATURE_TYPES_MAX; i++)
    {
        if ((ca->hostile_towards[i] == b) || (ca->hostile_towards[i] == CREATURE_ANY) || ((ca->lair_enemy[i] == b) && (b != 0)))
            return false;
        if ((cb->hostile_towards[i] == a) || (cb->hostile_towards[i] == CREATURE_ANY) || ((cb->lair_enemy[i] == a) && (a != 0)))
            return false;
    }
    return true;
}

/** A keeper's creatures that would fight each other in its lair (a Hell Hound and a Demon Spawn): one of each such pair
 *  in the box is taken away, quietly (this world is never saved). */
static void sc_part_enemies(MapSlabCoord x1, MapSlabCoord y1, MapSlabCoord x2, MapSlabCoord y2)
{
    struct Thing *in[96];
    int n = 0, gone = 0;
    const struct StructureList *creatures = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex ci = creatures->index; (ci > 0) && (guard++ <= (long)THINGS_COUNT) && (n < 96);)
    {
        struct Thing *thing = thing_get(ci);
        if (thing_is_invalid(thing))
            break;
        ci = thing->next_of_class;
        if (!thing_exists(thing) || (thing->class_id != TCls_Creature) || thing_is_picked_up(thing))
            continue;
        const MapSlabCoord sx = subtile_slab(thing->mappos.x.stl.num), sy = subtile_slab(thing->mappos.y.stl.num);
        if ((sx >= x1) && (sx <= x2) && (sy >= y1) && (sy <= y2))
            in[n++] = thing;
    }
    for (int i = 0; i < n; i++)
        for (int j = i + 1; (j < n) && (in[i] != NULL); j++)
        {
            if ((in[j] == NULL) || (in[j]->owner != in[i]->owner) || sc_kinds_get_on(in[i]->model, in[j]->model))
                continue;
            kill_creature(in[j], INVALID_THING, -1, CrDed_NoEffects | CrDed_NotReallyDying | CrDed_NoRebirth);
            in[j] = NULL;
            gone++;
        }
    if (gone > 0)
        SYNCLOG("Attract: %d creatures that would fight their own side's taken away", gone);
}

struct ScCount {
    int slabs, unloaded, open, feature, dull, rooms, keeper_slabs, hero_slabs, walls;
    int lava, water, ice, gold, gems;
    int creatures, keeper_creatures, heroes, fighting;
};

static TbBool sc_keeper_owner(PlayerNumber p)
{
    return (p >= 0) && (p < PLAYERS_COUNT) && (p != PLAYER0) && (p != PLAYER_GOOD) && (p != game.neutral_player_num);
}

/** What a box of engine slabs holds: its ground, and the creatures in it (those fighting too). */
static void sc_count(MapSlabCoord x1, MapSlabCoord y1, MapSlabCoord x2, MapSlabCoord y2, TbBool ground, struct ScCount *c)
{
    memset(c, 0, sizeof(*c));
    for (MapSlabCoord y = y1; ground && (y <= y2); y++)
    {
        for (MapSlabCoord x = x1; x <= x2; x++)
        {
            c->slabs++;
            if (!world_slab_loaded(x, y))
            {
                c->unloaded++;
                continue;
            }
            const struct SlabMap *slb = get_slabmap_block(x, y);
            if (slabmap_block_invalid(slb))
            {
                c->unloaded++;
                continue;
            }
            const PlayerNumber owner = slabmap_owner(slb);
            if (slb->room_index > 0)
            {
                c->rooms++;
                c->open++;
            }
            else switch (slb->kind)
            {
            case SlbT_ROCK: case SlbT_EARTH: case SlbT_TORCHDIRT: c->dull++; break;
            case SlbT_GOLD: case SlbT_DENSEGOLD: c->gold++; c->feature++; break;
            case SlbT_GEMS: c->gems++; c->feature++; break;
            case SlbT_LAVA: c->lava++; c->feature++; break;
            case SlbT_WATER: c->water++; c->feature++; break;
            case SlbT_ICE:
            case SlbT_CRACKED_ICE: c->ice++; c->feature++; break;
            case SlbT_PATH: case SlbT_CLAIMED: case SlbT_BRIDGE: c->open++; break;
            default: c->walls += (owner != game.neutral_player_num) ? 1 : 0; break; /* (a dungeon's walls and doors) */
            }
            if (owner == PLAYER_GOOD)
                c->hero_slabs++;
            else if (sc_keeper_owner(owner))
                c->keeper_slabs++;
        }
    }
    const struct StructureList *creatures = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex ci = creatures->index; (ci > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *thing = thing_get(ci);
        if (thing_is_invalid(thing))
            break;
        ci = thing->next_of_class;
        if (!thing_exists(thing) || (thing->class_id != TCls_Creature) || thing_is_picked_up(thing))
            continue;
        const MapSlabCoord sx = subtile_slab(thing->mappos.x.stl.num), sy = subtile_slab(thing->mappos.y.stl.num);
        if ((sx < x1) || (sx > x2) || (sy < y1) || (sy > y2))
            continue;
        c->creatures++;
        if (thing->owner == PLAYER_GOOD)
            c->heroes++;
        else if (sc_keeper_owner(thing->owner))
            c->keeper_creatures++;
        const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (!creature_control_invalid(cctrl) && (cctrl->combat_flags != 0))
            c->fighting++;
    }
}

/** Does the scene hold enough along the camera's whole way? (each third of it, and the whole by its kind) */
static TbBool sc_content_ok(const struct Scene *sc, char *why, size_t why_len)
{
    if (sc->kind == SK_Dungeon)
        return true;
    struct ScCount all;
    memset(&all, 0, sizeof(all));
    for (int s = 0; s < 3; s++)
    {
        int64_t x1, y1, x2, y2;
        sc_box(sc, s / 3.0, (s + 1) / 3.0, SC_LOOK, &x1, &y1, &x2, &y2);
        struct ScCount c;
        sc_count((MapSlabCoord)(x1 + S.ox), (MapSlabCoord)(y1 + S.oy), (MapSlabCoord)(x2 + S.ox), (MapSlabCoord)(y2 + S.oy), true, &c);
        if (c.unloaded > 0)
        {
            snprintf(why, why_len, "%d slabs of its way's %s third not loaded", c.unloaded, (s == 0) ? "first" : (s == 1) ? "second" : "last");
            return false;
        }
        if (c.fighting > 0)
        {
            snprintf(why, why_len, "%d creatures fighting", c.fighting);
            return false;
        }
        /* plain rock and earth along a third of the way: a dull picture */
        if ((c.open + c.feature + c.walls) * 100 < c.slabs * 25)
        {
            snprintf(why, why_len, "its way's %s third is bare (%d of %d slabs open, rich or built)", (s == 0) ? "first" : (s == 1) ? "second" : "last",
                c.open + c.feature + c.walls, c.slabs);
            return false;
        }
        /* nor one lake from edge to edge */
        if (max(c.lava, max(c.water, c.ice)) * 100 > c.slabs * 60)
        {
            snprintf(why, why_len, "its way's %s third is one liquid", (s == 0) ? "first" : (s == 1) ? "second" : "last");
            return false;
        }
        all.slabs += c.slabs;
        all.feature += c.feature;
        all.rooms += c.rooms;
        all.keeper_slabs += c.keeper_slabs;
        all.hero_slabs += c.hero_slabs;
        all.keeper_creatures += c.keeper_creatures;
        all.heroes += c.heroes;
    }
    if ((sc->kind == SK_Keeper) && ((all.keeper_slabs < 40) || (all.rooms < 12) || (all.keeper_creatures < 3)))
    {
        snprintf(why, why_len, "the keeper's dungeon isn't there (%d slabs, %d room slabs, %d creatures)", all.keeper_slabs, all.rooms,
            all.keeper_creatures);
        return false;
    }
    if ((sc->kind == SK_Heroes) && ((all.hero_slabs < 25) || (all.heroes < 3)))
    {
        snprintf(why, why_len, "the fortress isn't there (%d slabs, %d heroes)", all.hero_slabs, all.heroes);
        return false;
    }
    if ((sc->kind == SK_Nature) && (all.feature * 100 < all.slabs * 12))
    {
        snprintf(why, why_len, "too little of the land's riches (%d of %d slabs)", all.feature, all.slabs);
        return false;
    }
    return true;
}

/** A fight in view? */
static TbBool sc_fight_in_view(MapSlabCoord cx, MapSlabCoord cy)
{
    struct ScCount c;
    sc_count(cx - SC_FIGHT_LOOK, cy - SC_FIGHT_LOOK, cx + SC_FIGHT_LOOK, cy + SC_FIGHT_LOOK, false, &c);
    return (c.fighting > 0);
}

/** The world's keepers and fortresses round the start, once: the places scenes (b) and (c) can show. */
static void sc_search(void)
{
    if (S.searched)
        return;
    S.searched = true;
    struct WgWorld *gen = world_generator();
    if ((gen == NULL) || !world_is_chunked())
        return;
    static struct WgStructRef refs[128];
    struct WgStructRef start;
    wg_start_ref(gen, &start);
    const clock_t c0 = clock();
    int found = 0;
    for (int r = 250; (r <= 750) && ((S.keeper_n < 6) || (S.fort_n < 6)); r += 250)
    {
        found = wg_structures_in(gen, start.heart_x - r, start.heart_y - r, start.heart_x + r, start.heart_y + r,
            (1u << WgT_Keeper) | (1u << WgT_Fortress), refs, 128);
        S.keeper_n = 0;
        S.fort_n = 0;
        for (int i = 0; i < min(found, 128); i++)
        {
            const struct WgStructRef *ref = &refs[i];
            if ((ref->id.type == WgT_Keeper) && (ref->rival == 0) && (S.keeper_n < SC_PLACES))
            {
                /* asleep for good: nothing of the keeper's start dungeon (SC_U slabs out at most) within its threat radius */
                const double dx = (double)(ref->heart_x - start.heart_x), dy = (double)(ref->heart_y - start.heart_y);
                if (sqrt(dx * dx + dy * dy) < (double)ref->threat_radius + SC_U + 20)
                    continue;
                S.keepers[S.keeper_n].x = ref->heart_x;
                S.keepers[S.keeper_n].y = ref->heart_y;
                S.keeper_n++;
            }
            else if ((ref->id.type == WgT_Fortress) && (S.fort_n < SC_PLACES))
            {
                const int64_t fx = (ref->bbox_x1 + ref->bbox_x2) / 2, fy = (ref->bbox_y1 + ref->bbox_y2) / 2;
                const double dx = (double)(fx - start.heart_x), dy = (double)(fy - start.heart_y);
                if (sqrt(dx * dx + dy * dy) < SC_U + 40)
                    continue;
                S.forts[S.fort_n].x = fx;
                S.forts[S.fort_n].y = fy;
                S.fort_n++;
            }
        }
    }
    SYNCLOG("Attract: %d keepers (no rival pairs, away from the start) and %d fortresses to show, of %d structures (%ld ms)",
        S.keeper_n, S.fort_n, found, (long)((clock() - c0) * 1000 / CLOCKS_PER_SEC));
}

static TbBool sc_pick_place(struct Scene *sc, const struct ScPlace *places, int n)
{
    if (n <= 0)
        return false;
    int pick = (int)arand((uint32_t)n);
    for (int k = 0; k < n; k++)
    {
        const int i = (pick + k) % n;
        if (!sc_place_used(places[i].x, places[i].y))
        {
            pick = i;
            break;
        }
    }
    /* (a keeper's dungeon or a fortress is some 25 slabs across: a shorter, slower way, 16 seconds) */
    sc_way(sc, (double)places[pick].x + 0.5, (double)places[pick].y + 0.5, 24.0, (int)arand(8), 1.5);
    return true;
}

/** Natural formations: a stretch of land away from the start, keepers and fortresses, rich along the whole way (by the
 *  generator's terrain; what the loaded ground holds is checked again before it is shown). */
static TbBool sc_pick_nature(struct Scene *sc)
{
    struct WgWorld *gen = world_generator();
    if ((gen == NULL) || !world_is_chunked())
        return false;
    struct WgStructRef start;
    wg_start_ref(gen, &start);
    /* (2026-12-07: the first place that passed was often block tops with a little water in a cleft: now the best of the
     * tries, by its sorts of rich slab and its cave floor; rich places are few, so neither is a must) */
    if (S.nature_tries == 0)
    {
        S.nature_score = -1;
        S.nature_near = S.nature_thin = S.nature_plain = S.nature_one = 0;
    }
    /* One candidate per turn during a glide. The forced test's first scene
       has no previous picture to animate and can finish in one pass. */
    const int end = S.phase == 1 ? S.nature_tries + 1 : 40;
    for (; S.nature_tries < end; ++S.nature_tries)
    {
        const double ang = (double)arand(3600) * 3.14159265358979 / 1800.0, rad = 80.0 + (double)arand(620);
        const double cx = (double)start.heart_x + cos(ang) * rad + 0.5, cy = (double)start.heart_y + sin(ang) * rad + 0.5;
        if (sc_place_near_used((int64_t)floor(cx), (int64_t)floor(cy), 48))
            continue;
        sc_way(sc, cx, cy, sc_way_len(), (int)arand(8), SC_SPEED);
        int64_t x1, y1, x2, y2;
        /* (2026-12-07: no dungeon or fortress in the middle of the view; one at its edge is no harm, its keeper sleeps) */
        sc_box(sc, 0.0, 1.0, SC_LOOK, &x1, &y1, &x2, &y2);
        if (wg_has_structure(gen, x1 - 4, y1 - 4, x2 + 4, y2 + 4, (1u << WgT_Keeper) | (1u << WgT_Fortress)))
        {
            S.nature_near++;
            continue;
        }
        int total = 0, rich = 0, floor_n = 0, kinds[WgS_COUNT];
        memset(kinds, 0, sizeof(kinds));
        TbBool ok = true;
        for (int s = 0; (s < 3) && ok; s++)
        {
            sc_box(sc, s / 3.0, (s + 1) / 3.0, SC_LOOK, &x1, &y1, &x2, &y2);
            int n = 0, feat = 0, open = 0, liquid = 0, third[WgS_COUNT];
            memset(third, 0, sizeof(third));
            for (int64_t y = y1; y <= y2; y += 2)
                for (int64_t x = x1; x <= x2; x += 2)
                {
                    const int slab = wg_terrain_at(gen, x, y);
                    n++;
                    if ((slab >= 0) && (slab < WgS_COUNT))
                    {
                        kinds[slab]++;
                        third[slab]++;
                    }
                    if ((slab == WgS_Gold) || (slab == WgS_DenseGold) || (slab == WgS_Gems) || (slab == WgS_Lava) || (slab == WgS_Water) || (slab == WgS_Ice))
                        feat++;
                    if ((slab == WgS_Lava) || (slab == WgS_Water) || (slab == WgS_Ice))
                        liquid++;
                    else if ((slab == WgS_Path) || (slab == WgS_Claimed))
                        open++;
                }
            /* rich and open, and not one liquid from edge to edge; and something lower than the rock in every third
             * (2026-12-07: a vein of gold is block tops like the earth round it: a field of them looked empty) */
            ok = ((feat + open) * 100 >= n * 35) && (feat * 100 >= n * 10) && ((liquid + open) * 100 >= n * 15) &&
                (max(third[WgS_Lava], max(third[WgS_Water], third[WgS_Ice])) * 100 <= n * 55);
            total += n;
            rich += feat;
            floor_n += open;
        }
        if (!ok || (rich * 100 < total * 18))
        {
            S.nature_thin += ok ? 0 : 1;
            S.nature_plain += ok ? 1 : 0;
            continue;
        }
        /* more than one kind of rich slab: lava by gold, water by gems */
        const int sorts[] = {kinds[WgS_Lava], kinds[WgS_Water], kinds[WgS_Ice], kinds[WgS_Gold] + kinds[WgS_DenseGold], kinds[WgS_Gems]};
        int nsorts = 0;
        for (int i = 0; i < (int)(sizeof(sorts) / sizeof(sorts[0])); i++)
            nsorts += (sorts[i] * 100 >= total * 3) ? 1 : 0;
        S.nature_one += (nsorts < 2) ? 1 : 0;
        /* (lava lights itself: the rest is dim away from a dungeon's torches) */
        const int score = nsorts * 100 + floor_n * 200 / max(1, total) + rich * 100 / max(1, total) + ((kinds[WgS_Lava] * 100 >= total * 3) ? 60 : 0);
        if (score <= S.nature_score)
            continue;
        /* named by what is most of it */
        static const struct { int slab; const char *name; } names[] = {{WgS_Lava, "Lava flows"}, {WgS_Water, "Underground lakes"},
            {WgS_Ice, "Frozen lakes"}, {WgS_Gold, "Veins of gold"}, {WgS_DenseGold, "Veins of gold"}, {WgS_Gems, "A cavern of gems"}};
        const char *name = "Caverns";
        int most = 0;
        for (int i = 0; i < (int)(sizeof(names) / sizeof(names[0])); i++)
            if (kinds[names[i].slab] > most)
            {
                most = kinds[names[i].slab];
                name = names[i].name;
            }
        snprintf(sc->caption, sizeof(sc->caption), "%s", name);
        S.nature_best = *sc;
        S.nature_score = score;
    }
    if (S.nature_tries < 40)
        return false; /* pending, not a failed search */
    S.nature_tries = 0;
    if (S.nature_score < 0)
    {
        if (test_on)
            SYNCLOG("Attract: natural formations: of 40 places %d by a dungeon or fortress, %d with a third bare or flooded, %d too plain",
                S.nature_near, S.nature_thin, S.nature_plain);
        return false;
    }
    if (test_on)
        SYNCLOG("Attract: natural formations: the best of the places scored %d (%d had one sort of rich slab)", S.nature_score, S.nature_one);
    *sc = S.nature_best;
    return true;
}

static TbBool sc_dungeon_way(struct Scene *sc);

/** A fortress whose heroes wait to be called (the bigger ones send theirs only when broken into) gets some on guard
 *  inside: on its floor and in its rooms. */
static void sc_add_guards(MapSlabCoord x1, MapSlabCoord y1, MapSlabCoord x2, MapSlabCoord y2)
{
    struct ScCount c;
    sc_count(x1, y1, x2, y2, false, &c);
    if (c.heroes >= 4)
        return;
    ThingModel fits[64];
    int nf = 0;
    for (ThingModel m = 1; (m < game.conf.crtr_conf.model_count) && (nf < 64); m++)
        if (model_fits(m, SIDE_HEROES))
            fits[nf++] = m;
    int made = 0;
    for (int t = 0; (t < 400) && (made < 8 - c.heroes) && (nf > 0); t++)
    {
        const MapSlabCoord x = x1 + (MapSlabCoord)arand((uint32_t)(x2 - x1 + 1)), y = y1 + (MapSlabCoord)arand((uint32_t)(y2 - y1 + 1));
        const struct SlabMap *slb = get_slabmap_block(x, y);
        if (slabmap_block_invalid(slb) || (slabmap_owner(slb) != PLAYER_GOOD) || ((slb->kind != SlbT_CLAIMED) && (slb->room_index <= 0)))
            continue;
        if (!creature_count_below_map_limit(0))
            break;
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(x));
        pos.y.val = subtile_coord_center(slab_subtile_center(y));
        pos.z.val = 0;
        struct Thing *thing = create_thing_at_position_then_move_to_valid_and_add_light(&pos, TCls_Creature, fits[arand((uint32_t)nf)], PLAYER_GOOD);
        if (thing_is_invalid(thing))
            continue;
        init_creature_level(thing, (CrtrExpLevel)arand(10));
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        cctrl->party.objective = CHeroTsk_DefendRooms;
        cctrl->party.original_objective = CHeroTsk_DefendRooms;
        cctrl->party.target_plyr_idx = -1;
        made++;
    }
    if (made > 0)
        SYNCLOG("Attract: %d heroes on guard in the fortress", made);
}

/** A place for a scene of the kind; false when there is none now. */
static TbBool sc_pick(struct Scene *sc, int kind)
{
    memset(sc, 0, sizeof(*sc));
    sc->kind = kind;
    switch (kind)
    {
    case SK_Dungeon:
        if (!sc_dungeon_way(sc))
            return false;
        snprintf(sc->caption, sizeof(sc->caption), "The keeper's dungeon");
        return true;
    case SK_Keeper:
        sc_search();
        if (!sc_pick_place(sc, S.keepers, S.keeper_n))
            return false;
        snprintf(sc->caption, sizeof(sc->caption), "An enemy keeper's dungeon");
        return true;
    case SK_Heroes:
        sc_search();
        if (!sc_pick_place(sc, S.forts, S.fort_n))
            return false;
        snprintf(sc->caption, sizeof(sc->caption), "A heroes' fortress");
        return true;
    default:
        return sc_pick_nature(sc);
    }
}

static int sc_choose_kind(void)
{
    if (S.forced >= 0)
        return S.forced;
    int options[SK_KINDS], n = 0;
    for (int k = 0; k < SK_KINDS; k++)
        if (((S.scenes == 0) || (k != S.cur.kind)) && (game.play_gameturn >= S.kind_off_until[k]))
        {
            /* (2026-12-07: it never fails where the others may, so it came every other scene: two others between) */
            if ((k == SK_Dungeon) && (S.dungeon_at > 0) && (S.scenes + 1 - S.dungeon_at < 3))
                continue;
            /* (natural formations at most every fourth scene: the dungeons are the richer sights) */
            if ((k == SK_Nature) && (S.nature_at > 0) && (S.scenes + 1 - S.nature_at < 4))
                continue;
            options[n++] = k;
        }
    return (n > 0) ? options[arand((uint32_t)n)] : SK_Dungeon;
}

/* Only a confirmed shot can request assets. The loaded corridor is small,
 * and a discarded candidate must never delay this scene or the next one. */
static void sc_plan_assets(const struct Scene *sc)
{
    _Static_assert(TEXTURE_VARIATIONS_COUNT == 32, "Update the scenery texture bit set");
    int64_t x1, y1, x2, y2;
    sc_box(sc, 0.0, 1.0, SC_VIEW, &x1, &y1, &x2, &y2);
    for (int64_t y = y1; y <= y2; ++y) {
        for (int64_t x = x1; x <= x2; ++x) {
            const MapSlabCoord sx = (MapSlabCoord)(x + S.ox), sy = (MapSlabCoord)(y + S.oy);
            if (slab_coords_invalid(sx, sy)) continue;
            const SlabCodedCoords slab = get_slab_number(sx, sy);
            const int set = *slab_ext_ptr(slab) & 31;
            S.pending_sets |= 1u << set;
            if (set == 15 && world_gen_version() >= WG_FOREST_VERSION) {
                /* Dirt caps keep their original biome. Only open paths grow foliage. */
                S.pending_sets |= 1u << (*slab_ext_initial_ptr(slab) & 31);
                if (!S.pending_forest && get_slabmap_block(sx, sy)->kind == SlbT_PATH && forest_cover(sx, sy))
                    S.pending_forest = true;
            }
        }
    }
    S.pending_sets &= ~1u; /* the current level's own set is always present */
}

static void sc_stage_assets(void)
{
    if (S.pending_sets) {
        int set = 1;
        while (!(S.pending_sets & (1u << set))) ++set;
        S.pending_sets &= ~(1u << set);
        /* Loading the pixels alone leaves the first draw to build every atlas layer. */
        if (texture_set_ensure(set))
            RendererPrepareTileSet(set);
    } else if (S.pending_forest) {
        S.pending_forest = engine_prepare_forest_model();
    }
}

/** Each turn: the next scene is picked, its ground waited for, revealed and looked at. */
static void sc_prepare(void)
{
    const GameTurn now = game.play_gameturn;
    if (!S.have_next)
    {
        if (now < S.next_try)
            return;
        const int kind = S.nature_tries ? SK_Nature : sc_choose_kind();
        if (!sc_pick(&S.next, kind))
        {
            if (S.nature_tries)
                return;
            S.next_try = now + 10;
            if ((kind != SK_Nature) || (++S.nature_fails >= 5))
            {
                /* (rich natural places are few but scattered: another look soon) */
                S.kind_off_until[kind] = now + ((kind == SK_Nature) ? 600 : 3000);
                S.nature_fails = 0;
                SYNCLOG("Attract: no place for %s now", sc_kind_name[kind]);
            }
            return;
        }
        S.pending_sets = 0;
        S.pending_forest = false;
        S.next.wanted = now;
        S.next.checked = (kind == SK_Dungeon);
        S.have_next = true;
        SYNCLOG("Attract: next, %s round world slab (%ld,%ld)", sc_kind_name[kind], (long)floor((S.next.x0 + S.next.x1) * 0.5),
            (long)floor((S.next.y0 + S.next.y1) * 0.5));
        return;
    }
    if (S.next.checked) {
        sc_stage_assets();
        return;
    }
    if ((now % 8) != 0)
        return;
    if (!sc_ground_loaded(&S.next))
    {
        if (now - S.next.wanted > SC_LOAD_TURNS)
        {
            SYNCLOG("Attract: %s: its ground didn't come in %d turns", sc_kind_name[S.next.kind], SC_LOAD_TURNS);
            S.have_next = false;
            S.next_try = now + 1;
        }
        return;
    }
    sc_reveal(&S.next);
    {
        int64_t x1, y1, x2, y2;
        sc_box(&S.next, 0.0, 1.0, SC_VIEW, &x1, &y1, &x2, &y2);
        const MapSlabCoord ex1 = (MapSlabCoord)(x1 + S.ox), ey1 = (MapSlabCoord)(y1 + S.oy);
        const MapSlabCoord ex2 = (MapSlabCoord)(x2 + S.ox), ey2 = (MapSlabCoord)(y2 + S.oy);
        if (S.next.kind == SK_Heroes)
            sc_add_guards(ex1 + SC_VIEW - SC_LOOK, ey1 + SC_VIEW - SC_LOOK, ex2 - SC_VIEW + SC_LOOK, ey2 - SC_VIEW + SC_LOOK);
        sc_part_enemies(ex1, ey1, ex2, ey2);
    }
    char why[128];
    if (!sc_content_ok(&S.next, why, sizeof(why)))
    {
        SYNCLOG("Attract: %s isn't shown: %s", sc_kind_name[S.next.kind], why);
        sc_place_use((int64_t)floor((S.next.x0 + S.next.x1) * 0.5), (int64_t)floor((S.next.y0 + S.next.y1) * 0.5));
        S.have_next = false;
        S.next_try = now + 2;
        return;
    }
    S.next.checked = true;
    if (S.phase != 0)
        sc_plan_assets(&S.next);
    SYNCLOG("Attract: %s ready, %ld turns after its ground was wanted", sc_kind_name[S.next.kind], (long)(now - S.next.wanted));
}

static void sc_show_next(void)
{
    S.cur = S.next;
    S.have_next = false;
    S.next_try = game.play_gameturn + 4; /* let the first picture through before location scouting */
    if (S.cur.kind != SK_Dungeon)
    {
        /* (the keeper's and the fortress's middles are the places noted) */
        int64_t x = (int64_t)floor((S.cur.x0 + S.cur.x1) * 0.5), y = (int64_t)floor((S.cur.y0 + S.cur.y1) * 0.5);
        sc_place_use(x, y);
        sc_place_use(x + 1, y); /* (a way's middle is the place +0.5: either may be what is looked up) */
    }
    S.phase = 1;
    S.shown_from = game.play_gameturn;
    S.scenes++;
    if (S.cur.kind == SK_Dungeon)
        S.dungeon_at = S.scenes;
    if (S.cur.kind == SK_Nature)
        S.nature_at = S.scenes;
    if (shared != NULL)
        snprintf(shared->caption, sizeof(shared->caption), "%s", S.cur.caption);
    SYNCLOG("Attract: scene %d, %s (%s), %ld turns from world slab (%ld,%ld) to (%ld,%ld)", S.scenes, sc_kind_name[S.cur.kind],
        S.cur.caption, (long)S.cur.length, (long)floor(S.cur.x0), (long)floor(S.cur.y0), (long)floor(S.cur.x1), (long)floor(S.cur.y1));
}

/** The camera glides along the way; its angle, tilt and zoom never change. */
static void sc_camera(MapSlabCoord *cx, MapSlabCoord *cy)
{
    const double t = (S.cur.length > 0) ? fmin(1.2, (double)(game.play_gameturn - S.shown_from) / (double)S.cur.length) : 0.0;
    const double wx = S.cur.x0 + (S.cur.x1 - S.cur.x0) * t, wy = S.cur.y0 + (S.cur.y1 - S.cur.y0) * t;
    *cx = (MapSlabCoord)(floor(wx) + (double)S.ox);
    *cy = (MapSlabCoord)(floor(wy) + (double)S.oy);
    struct UserState *ustate = get_user_state(get_my_user());
    if (ustate == NULL)
        return;
    struct DungeonCamera pose = ustate->dungeon_camera;
    if (!S.cam_set)
    {
        /* the game's own view of a dungeon, the same in every scene: its starting yaw (engine_camera.c), not what the
         * heart's zoom-out has left in the pose (2026-12-07: that was 0 at turn 1, 45 degrees later) */
        S.cam_set = true;
        S.yaw = DEGREES_45;
        S.pitch = pose.pitch;
        S.zoom = (test_zoom > 0) ? test_zoom : SCN_ZOOM;
    }
    pose.x = (MapCoord)((wx + (double)S.ox) * (double)(STL_PER_SLB * COORD_PER_STL));
    pose.y = (MapCoord)((wy + (double)S.oy) * (double)(STL_PER_SLB * COORD_PER_STL));
    pose.zoom[0] = S.zoom;
    pose.yaw[0] = S.yaw & ANGLE_MASK;
    pose.pitch = S.pitch;
    ustate->dungeon_camera = pose;
    sync_local_camera_pose(get_my_user(), &pose);
}

extern float interpolate_time; /* game_loop.c: how far the frame is between two turns (delta time) */

/* (2026-12-07) The glide was placed once a turn, 20 times a second, and drawn 30 times: "it feels like it plays at 30 FPS
   which is jittery" (the user). sc_camera still sets the pose every turn (the ground it wants, the game's own camera);
   this places the drawn camera on the glide for the very moment of each frame. */
void world_attract_frame_camera(void)
{
    if (!world_attract_scenery() || !S.ready || !S.cam_set || (S.cur.length <= 0))
        return;
    double turns = (double)(game.play_gameturn - S.shown_from);
    if (is_feature_on(Ft_DeltaTime))
        turns += (double)interpolate_time;
    const double t = fmin(1.2, fmax(0.0, turns / (double)S.cur.length));
    const double wx = S.cur.x0 + (S.cur.x1 - S.cur.x0) * t, wy = S.cur.y0 + (S.cur.y1 - S.cur.y0) * t;
    const MapCoord x = (MapCoord)((wx + (double)S.ox) * (double)(STL_PER_SLB * COORD_PER_STL));
    const MapCoord y = (MapCoord)((wy + (double)S.oy) * (double)(STL_PER_SLB * COORD_PER_STL));
    local_camera_place_frame(x, y);
    if (test_on)
    {
        /* (the test: 90 frames' places in a row, from the 600th, in scenery.log: even steps, no frame standing still) */
        static unsigned long calls = 0;
        calls++;
        if ((calls >= 600) && (calls < 690))
            SYNCLOG("Attract: frame camera at %ld,%ld (turn %lu + %.3f, %lu ms)", (long)x, (long)y,
                (unsigned long)game.play_gameturn, is_feature_on(Ft_DeltaTime) ? (double)interpolate_time : 0.0,
                (unsigned long)LbTimerClock());
    }
}

/** No battles: heroes stay on guard (none sets off to attack anyone); the keeper's creatures stay content. */
static void sc_keep_peace(void)
{
    const struct StructureList *creatures = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    int fighting = 0, total = 0;
    for (ThingIndex ci = creatures->index; (ci > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *thing = thing_get(ci);
        if (thing_is_invalid(thing))
            break;
        ci = thing->next_of_class;
        if (!thing_exists(thing) || (thing->class_id != TCls_Creature))
            continue;
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (creature_control_invalid(cctrl))
            continue;
        total++;
        if (cctrl->combat_flags != 0)
        {
            fighting++;
            const struct Thing *enemy = thing_get(cctrl->combat.battle_enemy_idx);
            if (test_on && (fighting <= 4))
                SYNCLOG("Attract: fighting at turn %lu: %s of player %d at world slab (%ld,%ld), flags %d, state %d, against %s of player %d",
                    (unsigned long)game.play_gameturn, game.conf.crtr_conf.model[thing->model].name, (int)thing->owner,
                    (long)(subtile_slab(thing->mappos.x.stl.num) - S.ox), (long)(subtile_slab(thing->mappos.y.stl.num) - S.oy),
                    (int)cctrl->combat_flags, (int)thing->active_state,
                    thing_exists(enemy) ? ((enemy->class_id == TCls_Creature) ? game.conf.crtr_conf.model[enemy->model].name : "a thing") : "nothing",
                    thing_exists(enemy) ? (int)enemy->owner : -1);
        }
        if ((thing->owner == PLAYER_GOOD) && (cctrl->party.objective < CHeroTsk_DefendParty))
        {
            cctrl->party.objective = CHeroTsk_DefendRooms;
            cctrl->party.original_objective = CHeroTsk_DefendRooms;
            cctrl->party.target_plyr_idx = -1;
        }
        if ((thing->owner == PLAYER0) && ((game.play_gameturn % 400) == 0))
            anger_set_creature_anger_all_types(thing, 0); /* (unpaid, hungry or bored, it might pick a fight) */
    }
    if (test_on && ((game.play_gameturn % 200) == 0))
        SYNCLOG("Attract: fight count at turn %lu: %d of %d creatures fighting", (unsigned long)game.play_gameturn, fighting, total);
}

/* the keeper's dungeon, built out round its heart: a plan by (u along the long way, v across) */
enum { SP_Rock = 0, SP_Wall, SP_Earth, SP_Floor, SP_Keep, SP_Room, SP_Gold, SP_Gems, SP_Lava, SP_Water };
static uint8_t sc_plan[2 * SC_U + 1][2 * SC_V + 1];
static RoomKind sc_room[2 * SC_U + 1][2 * SC_V + 1];

static void sc_uv(int u, int v, MapSlabCoord *x, MapSlabCoord *y)
{
    *x = S.hx + ((S.axis == 0) ? u : v);
    *y = S.hy + ((S.axis == 0) ? v : u);
}

#define SC_PLAN(u, v) sc_plan[(u) + SC_U][(v) + SC_V]

static TbBool sc_plan_open(int u, int v)
{
    if ((u < -SC_U) || (u > SC_U) || (v < -SC_V) || (v > SC_V))
        return false;
    const uint8_t p = SC_PLAN(u, v);
    return (p == SP_Floor) || (p == SP_Keep) || (p == SP_Room);
}

static TbBool sc_near_keep(int u, int v, int r)
{
    for (int dv = -r; dv <= r; dv++)
        for (int du = -r; du <= r; du++)
            if ((u + du >= -SC_U) && (u + du <= SC_U) && (v + dv >= -SC_V) && (v + dv <= SC_V) && (SC_PLAN(u + du, v + dv) == SP_Keep))
                return true;
    return false;
}

static TbBool sc_dungeon_way(struct Scene *sc)
{
    if (!S.built)
        return false;
    /* along the hall or along the rooms of one side, one way or the other (with the fixed yaw: corner to corner) */
    const int sign = (arand(2) == 0) ? 1 : -1, v = ((int)arand(3) - 1) * 3;
    MapSlabCoord ax, ay, bx, by;
    sc_uv(-16 * sign, v, &ax, &ay);
    sc_uv(16 * sign, v, &bx, &by);
    sc->x0 = (double)(ax - S.ox) + 0.5;
    sc->y0 = (double)(ay - S.oy) + 0.5;
    sc->x1 = (double)(bx - S.ox) + 0.5;
    sc->y1 = (double)(by - S.oy) + 0.5;
    sc->length = (GameTurn)(32.0 / SC_SPEED * (double)max(1, (int)turns_per_second));
    return true;
}

static struct Thing *sc_spawn(ThingModel model, MapSlabCoord x, MapSlabCoord y, int level)
{
    if (!creature_count_below_map_limit(0))
        return INVALID_THING;
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(slab_subtile_center(x)) + (MapCoord)arand(257) - 128;
    pos.y.val = subtile_coord_center(slab_subtile_center(y)) + (MapCoord)arand(257) - 128;
    pos.z.val = 0;
    struct Thing *thing = create_thing_at_position_then_move_to_valid_and_add_light(&pos, TCls_Creature, model, PLAYER0);
    if (thing_is_invalid(thing))
        return thing;
    level = max(1, min(100, level));
    init_creature_level(thing, (CrtrExpLevel)(level - 1));
    return thing;
}


/** The keeper's creatures: kinds that get on with each other, of mixed levels, in its rooms; imps in the hall. */
static void sc_populate(void)
{
    static const char *const names[] = {"TROLL", "ORC", "BILE_DEMON", "DARK_MISTRESS", "SORCEROR", "DEMONSPAWN", "SKELETON",
        "VAMPIRE", "SPIDER", "FLY", "BUG", "HELL_HOUND", "DRAGON", "TENTACLE", "GHOST", "HORNY"};
    const int nn = (int)(sizeof(names) / sizeof(names[0]));
    ThingModel pool[8];
    int np = 0;
    const int first = (int)arand((uint32_t)nn);
    for (int k = 0; (k < nn) && (np < 7); k++)
    {
        const long m = get_id(creature_desc, names[(first + k * 7) % nn]); /* (7 and 16 share nothing: every name once) */
        if ((m <= 0) || (m >= game.conf.crtr_conf.model_count))
            continue;
        TbBool fits = true;
        for (int i = 0; (i < np) && fits; i++)
            fits = sc_kinds_get_on((ThingModel)m, pool[i]);
        if (fits && sc_kinds_get_on((ThingModel)m, (ThingModel)m))
            pool[np++] = (ThingModel)m;
    }
    int made = 0;
    for (int n = 0; (n < 16) && (np > 0); n++)
    {
        /* in a room, or on the hall's floor */
        int u = 0, v = 0;
        for (int t = 0; t < 40; t++)
        {
            u = (int)arand(2 * SC_U - 3) - (SC_U - 2);
            v = (int)arand(2 * SC_V - 3) - (SC_V - 2);
            if ((SC_PLAN(u, v) == SP_Room) || ((t > 30) && (SC_PLAN(u, v) == SP_Floor)))
                break;
        }
        if (!sc_plan_open(u, v))
            continue;
        MapSlabCoord x, y;
        sc_uv(u, v, &x, &y);
        const int level = (arand(4) == 0) ? 10 + (int)arand(25) : 1 + (int)arand(9);
        made += thing_is_invalid(sc_spawn(pool[arand((uint32_t)np)], x, y, level)) ? 0 : 1;
    }
    const long imp = get_id(creature_desc, "IMP");
    for (int n = 0; (n < 7) && (imp > 0); n++)
    {
        MapSlabCoord x, y;
        sc_uv((int)arand(17) - 8, (int)arand(3) - 1, &x, &y);
        made += thing_is_invalid(sc_spawn((ThingModel)imp, x, y, 1 + (int)arand(8))) ? 0 : 1;
    }
    SYNCLOG("Attract: the keeper's dungeon has %d new creatures of %d kinds", made, np);
}

/** The keeper's own dungeon for scene (a), once: a hall along the way to its portal, rooms of every common kind on both
 *  sides of it (gold in the Treasury), walls round them (some for the imps to reinforce), a gold seam marked for digging
 *  and a pool or two in the earth beyond, and rock all round, so that nothing comes in or goes out. The heart and the
 *  portal stay as they are. */
static TbBool sc_build_dungeon(void)
{
    struct WgWorld *gen = world_generator();
    S.axis = 0;
    if (gen != NULL)
    {
        struct WgStructRef start;
        wg_start_ref(gen, &start);
        S.axis = (llabs(start.portal_y - start.heart_y) > llabs(start.portal_x - start.heart_x)) ? 1 : 0;
    }
    /* all its ground loaded (the home's 5 x 5 chunks come with the level) */
    for (int u = -SC_U; u <= SC_U; u++)
        for (int v = -SC_V; v <= SC_V; v++)
        {
            MapSlabCoord x, y;
            sc_uv(u, v, &x, &y);
            if (!slab_ok(x, y) || !world_slab_loaded(x, y))
                return false;
        }
    for (int u = -SC_U; u <= SC_U; u++)
        for (int v = -SC_V; v <= SC_V; v++)
        {
            MapSlabCoord x, y;
            sc_uv(u, v, &x, &y);
            const SlabKind k = get_slabmap_block(x, y)->kind;
            if ((k == SlbT_DUNGHEART) || (k == SlbT_ENTRANCE))
                SC_PLAN(u, v) = SP_Keep;
            else if ((abs(u) == SC_U) || (abs(v) == SC_V))
                SC_PLAN(u, v) = SP_Rock;
            else if ((abs(u) == SC_U - 1) || (abs(v) == SC_V - 1))
                SC_PLAN(u, v) = SP_Wall;
            else
                SC_PLAN(u, v) = SP_Earth;
        }
    /* the hall, and floor round the heart and the portal */
    for (int u = -SC_U + 2; u <= SC_U - 2; u++)
        for (int v = -SC_V + 2; v <= SC_V - 2; v++)
            if ((SC_PLAN(u, v) != SP_Keep) && ((abs(v) <= 1) || sc_near_keep(u, v, 1)))
                SC_PLAN(u, v) = SP_Floor;
    /* rooms on both sides of the hall: the essential ones nearest the heart */
    static const char *const essentials[] = {"TREASURE", "LAIR", "GARDEN", "RESEARCH", "TRAINING", "WORKSHOP"};
    static const char *const extras[] = {"TEMPLE", "SCAVENGER", "LAIR", "TRAINING", "GRAVEYARD", "BARRACKS", "TREASURE",
        "GARDEN", "RESEARCH", "WORKSHOP"};
    struct { int side, u1, u2; } win[24];
    int nw = 0;
    for (int side = -1; side <= 1; side += 2)
    {
        for (int u = -SC_U + 2; (u <= SC_U - 6) && (nw < 24);)
        {
            const int u2 = min(u + 4 + (int)arand(2), SC_U - 2);
            win[nw].side = side;
            win[nw].u1 = u;
            win[nw].u2 = u2;
            nw++;
            u = u2 + 2;
        }
    }
    for (int i = 1; i < nw; i++) /* (nearest the heart first) */
        for (int j = i; (j > 0) && (abs(win[j].u1 + win[j].u2) < abs(win[j - 1].u1 + win[j - 1].u2)); j--)
        {
            const int s = win[j].side, a = win[j].u1, b = win[j].u2;
            win[j] = win[j - 1];
            win[j - 1].side = s;
            win[j - 1].u1 = a;
            win[j - 1].u2 = b;
        }
    int ne = 0;
    const int e0 = (int)arand(6);
    for (int i = 0; i < nw; i++)
    {
        /* (a room's slabs beside the heart or the portal are floor round them) */
        const char *name = (ne < 6) ? essentials[(ne + e0) % 6] : extras[arand(10)];
        const RoomKind rkind = (RoomKind)get_id(room_desc, name);
        ne++;
        for (int u = win[i].u1; u <= win[i].u2; u++)
            for (int a = 2; a <= 6; a++)
            {
                const int v = a * win[i].side;
                if (SC_PLAN(u, v) == SP_Keep)
                    continue;
                SC_PLAN(u, v) = ((rkind > 0) && !sc_near_keep(u, v, 1)) ? SP_Room : SP_Floor;
                sc_room[u + SC_U][v + SC_V] = rkind;
            }
    }
    /* the earth beyond the rooms: a gold seam beside them, a gem or two, a pool */
    for (int side = -1; side <= 1; side += 2)
    {
        const int gu = (int)arand(2 * SC_U - 14) - (SC_U - 7);
        for (int u = gu; u < gu + 4; u++)
            for (int a = 7; a <= 8; a++)
                if (SC_PLAN(u, a * side) == SP_Earth)
                    SC_PLAN(u, a * side) = SP_Gold;
        const int mu = (int)arand(2 * SC_U - 14) - (SC_U - 7);
        if (SC_PLAN(mu, 7 * side) == SP_Earth)
            SC_PLAN(mu, 7 * side) = SP_Gems;
        const int pu = (int)arand(2 * SC_U - 14) - (SC_U - 7);
        const uint8_t pool = (arand(2) == 0) ? SP_Lava : SP_Water;
        for (int u = pu; u < pu + 3; u++)
            for (int a = 8; a <= 9; a++)
                if (SC_PLAN(u, a * side) == SP_Earth)
                    SC_PLAN(u, a * side) = pool;
    }
    /* walls round the open ground: most reinforced, the rest left to the imps */
    for (int u = -SC_U + 1; u <= SC_U - 1; u++)
        for (int v = -SC_V + 1; v <= SC_V - 1; v++)
        {
            if ((SC_PLAN(u, v) != SP_Earth) || (arand(10) >= 7))
                continue;
            TbBool by_open = false;
            for (int dv = -1; (dv <= 1) && !by_open; dv++)
                for (int du = -1; (du <= 1) && !by_open; du++)
                    by_open = sc_plan_open(u + du, v + dv);
            if (by_open)
                SC_PLAN(u, v) = SP_Wall;
        }
    /* on the map */
    const PlayerNumber neutral = game.neutral_player_num;
    for (int u = -SC_U; u <= SC_U; u++)
        for (int v = -SC_V; v <= SC_V; v++)
        {
            const uint8_t p = SC_PLAN(u, v);
            if (p == SP_Keep)
                continue;
            MapSlabCoord x, y;
            sc_uv(u, v, &x, &y);
            if (get_slabmap_block(x, y)->room_index > 0)
                delete_room_slab(x, y, 0);
            const MapSubtlCoord sx = slab_subtile_center(x), sy = slab_subtile_center(y);
            switch (p)
            {
            case SP_Rock: place_slab_type_on_map(SlbT_ROCK, sx, sy, neutral, 0); break;
            case SP_Wall: place_slab_type_on_map(SlbT_WALLDRAPE, sx, sy, PLAYER0, 0); break;
            case SP_Earth: place_slab_type_on_map(SlbT_EARTH, sx, sy, neutral, 0); break;
            case SP_Gold: place_slab_type_on_map(SlbT_GOLD, sx, sy, neutral, 0); break;
            case SP_Gems: place_slab_type_on_map(SlbT_GEMS, sx, sy, neutral, 0); break;
            case SP_Lava: place_slab_type_on_map(SlbT_LAVA, sx, sy, neutral, 0); break;
            case SP_Water: place_slab_type_on_map(SlbT_WATER, sx, sy, neutral, 0); break;
            default:
                place_slab_type_on_map(SlbT_CLAIMED, sx, sy, PLAYER0, 0);
                if (p == SP_Room)
                    place_room(PLAYER0, sc_room[u + SC_U][v + SC_V], sx, sy);
                break;
            }
        }
    /* gold in the treasuries, and to pay wages with; the seam marked for the imps */
    const RoomKind treasure = (RoomKind)get_id(room_desc, "TREASURE");
    for (int u = -SC_U; u <= SC_U; u++)
        for (int v = -SC_V; v <= SC_V; v++)
        {
            MapSlabCoord x, y;
            sc_uv(u, v, &x, &y);
            if (SC_PLAN(u, v) == SP_Gold)
                tag_blocks_for_digging_in_area(slab_subtile_center(x), slab_subtile_center(y), PLAYER0);
            if ((SC_PLAN(u, v) != SP_Room) || (sc_room[u + SC_U][v + SC_V] != treasure))
                continue;
            struct Room *room = slab_room_get(x, y);
            if (room_is_invalid(room))
                continue;
            struct Coord3d pos;
            pos.x.val = subtile_coord_center(slab_subtile_center(x));
            pos.y.val = subtile_coord_center(slab_subtile_center(y));
            pos.z.val = get_floor_height_at(&pos);
            create_gold_hoarde(room, &pos, 1000 + (GoldAmount)arand(3000));
        }
    player_add_offmap_gold(PLAYER0, 60000);
    /* the land round it known too (the view reaches past its ends): what is loaded of it */
    for (int u = -SC_U - SC_VIEW; u <= SC_U + SC_VIEW; u++)
        for (int v = -SC_V - SC_VIEW; v <= SC_V + SC_VIEW; v++)
        {
            MapSlabCoord x, y;
            sc_uv(u, v, &x, &y);
            if (slab_ok(x, y) && world_slab_loaded(x, y))
                reveal_map_rect(PLAYER0, slab_subtile(x, 0), slab_subtile(x, 3), slab_subtile(y, 0), slab_subtile(y, 3));
        }
    /* the start's own creatures (its imps) out of what is rock or earth now */
    const struct StructureList *creatures = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    MapSlabCoord hall_x, hall_y;
    sc_uv((SC_PLAN(3, 0) == SP_Floor) ? 3 : -3, 0, &hall_x, &hall_y);
    for (ThingIndex ci = creatures->index; (ci > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *thing = thing_get(ci);
        if (thing_is_invalid(thing))
            break;
        ci = thing->next_of_class;
        if (!thing_exists(thing) || (thing->owner != PLAYER0))
            continue;
        const MapSlabCoord tx = subtile_slab(thing->mappos.x.stl.num), ty = subtile_slab(thing->mappos.y.stl.num);
        const int du = (S.axis == 0) ? tx - S.hx : ty - S.hy, dv = (S.axis == 0) ? ty - S.hy : tx - S.hx;
        if (sc_plan_open(du, dv) || (abs(du) > SC_U) || (abs(dv) > SC_V))
            continue;
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(hall_x));
        pos.y.val = subtile_coord_center(slab_subtile_center(hall_y));
        pos.z.val = subtile_coord(1, 0);
        move_thing_in_map(thing, &pos);
    }
    sc_populate();
    S.built = true;
    return true;
}

static void scenery_turn(const struct Thing *heartng)
{
    const GameTurn now = game.play_gameturn;
    if (!S.ready)
    {
        if (shared != NULL)
            shared->fade = 255;
        if (now < 1)
            return;
        if (!S.inited)
        {
            S.inited = true;
            read_test();
            S.forced = test_scene;
            const char *v = getenv("KFX_ATTRACT_TEST");
            const char *fixed = v ? strstr(v,"time=") : NULL;
            const uint32_t stamp = fixed ? (uint32_t)strtoul(fixed+5,NULL,10) : (uint32_t)time(NULL);
            A.rng = stamp ^ (uint32_t)(heartng->mappos.x.val * 2654435761u);
            if (test_on)
                SYNCLOG("Attract: scenery time=%u", (unsigned)stamp);
            S.hx = subtile_slab(heartng->mappos.x.stl.num);
            S.hy = subtile_slab(heartng->mappos.y.stl.num);
            int64_t hwx = 0, hwy = 0;
            world_slab_to_world(S.hx, S.hy, &hwx, &hwy);
            S.ox = (int64_t)S.hx - hwx;
            S.oy = (int64_t)S.hy - hwy;
            for (int i = 0; i < SC_USED; i++)
                S.used_x[i] = S.used_y[i] = INT64_MIN;
            /* (the world's own light, as in the game: the user, 2026-12-08, "the background game is too light. Set
               the gamma/lighting to the default". It was 38, lighter than full light, as the battles' cave.) */
        }
        /* the first scene is the keeper's dungeon, built at turn 1 (the menu shows black until it is there) */
        if (!sc_build_dungeon() && (now < 300))
            return;
        if (!S.built)
        {
            S.kind_off_until[SK_Dungeon] = (GameTurn)-1;
            WARNLOG("Attract: the keeper's dungeon could not be built (its ground isn't loaded)");
        }
        /* Discover destinations once, before the first moving picture. */
        if (S.forced < 0 || S.forced == SK_Keeper || S.forced == SK_Heroes)
            sc_search();
        S.ready = true;
        world_attract_mark("scene");
        if (((S.forced < 0) || (S.forced == SK_Dungeon)) && sc_pick(&S.next, SK_Dungeon))
        {
            S.next.wanted = now;
            S.next.checked = true;
            S.have_next = true;
        }
    }
    const int64_t prepare_at = test_on ? get_time_tick_ns() : 0;
    sc_prepare();
    if (prepare_at) {
        const int64_t elapsed = get_time_tick_ns() - prepare_at;
        if (elapsed >= 2000000)
            SYNCLOG("Attract: preparing the next scene took %.2f ms (candidate %d)", (double)elapsed / 1e6, S.nature_tries);
    }
    if ((now % 40) == 0)
        sc_keep_peace();
    if (((now % 40) == 20) && (S.phase == 1))
    {
        int64_t x1, y1, x2, y2;
        sc_box(&S.cur, 0.0, 1.0, SC_VIEW, &x1, &y1, &x2, &y2);
        sc_part_enemies((MapSlabCoord)(x1 + S.ox), (MapSlabCoord)(y1 + S.oy), (MapSlabCoord)(x2 + S.ox), (MapSlabCoord)(y2 + S.oy));
    }
    set_gui_visible(false); /* (the battles hide it every 50 turns: the menu's first picture would show it) */
    MapSlabCoord cx = 0, cy = 0;
    char why[128];
    if (S.phase == 0)
    {
        if (shared != NULL)
            shared->fade = 255;
        /* a heart zoom (into the heart, the screen going white, and out again): the menu sees none of it, nor the turns
           just after (2026-12-07: only the zoom out was waited for, and the first scene came in white, "the blinding
           white flash" on entering the main menu, the user; the copy skips the zoom now, user_has_heart_zoom) */
        const struct UserState *ustate = get_user_state(get_my_user());
        if ((ustate != NULL) && ((ustate->instance_num == PI_HeartZoom) || (ustate->instance_num == PI_HeartZoomOut)))
            S.zoom_seen = now;
        if (!S.have_next || !S.next.checked)
            return;
        if ((S.zoom_seen != 0) && (now < S.zoom_seen + 3))
            return;
        if (!sc_content_ok(&S.next, why, sizeof(why)))
        {
            SYNCLOG("Attract: %s isn't shown after all: %s", sc_kind_name[S.next.kind], why);
            S.have_next = false;
            return;
        }
        sc_show_next();
    }
    sc_camera(&cx, &cy);
    const GameTurn age = now - S.shown_from;
    if (S.phase == 2)
    {
        /* fading out: 24 turns to black, then the next scene when it is ready (black until then) */
        const GameTurn out = now - S.out_from;
        if (shared != NULL)
            shared->fade = (uint32_t)min(255, (int)out * 11);
        if (out >= 28)
        {
            S.phase = 0;
            if (shared != NULL)
                snprintf(shared->caption, sizeof(shared->caption), "%s", "");
        }
        return;
    }
    /* the first scene is there at once (the menu waits for it); the others fade in */
    if (shared != NULL)
        shared->fade = (uint32_t)max(0, 255 - (int)age * ((S.scenes <= 1) ? 200 : 20));
    if ((shared != NULL) && (shared->fade < 80))
        write_marks();
    if (((now % 10) == 0) && sc_fight_in_view(cx, cy))
    {
        SYNCLOG("Attract: a fight in view of %s, cut", sc_kind_name[S.cur.kind]);
        S.phase = 2;
        S.out_from = now;
        return;
    }
    if (age >= S.cur.length)
    {
        S.phase = 2;
        S.out_from = now;
    }
}

void world_attract_turn(void)
{
    if (!attract_on)
        return;
    if (game.play_gameturn == 1)
        world_attract_mark("turn 1");
#ifdef _WIN32
    /* the launcher has gone (or started the real game and closed this one's memory): so does this */
    if ((launcher_process != NULL) && ((game.play_gameturn % 20) == 0) && (WaitForSingleObject(launcher_process, 0) == WAIT_OBJECT_0))
        TerminateProcess(GetCurrentProcess(), 0);
#else
    /* (the host's process is gone. _exit, as TerminateProcess: no exit handlers while the renderer's threads run) */
    if ((launcher_pid > 0) && ((game.play_gameturn % 20) == 0) && (kill(launcher_pid, 0) == -1) && (errno == ESRCH))
        _exit(0);
#endif
    /* the panel hidden every turn, from the first (2026-12-08: every 50 turns left the side panel in the first second's
       pictures, the level start shows it when the heart zoom is skipped) */
    set_gui_visible(false);
    const struct Thing *heartng = find_players_dungeon_heart(PLAYER0);
    if (!thing_exists(heartng))
    {
        /* the keeper fell (or its world never came): the launcher starts another */
#ifdef _WIN32
        if (game.play_gameturn > 200)
            TerminateProcess(GetCurrentProcess(), 0);
#else
        if (game.play_gameturn > 200)
            _exit(0);
#endif
        return;
    }
    if (scenery_on)
    {
        scenery_turn(heartng);
        return;
    }
    if (!A.ready)
    {
        /* the world's first turn (turns 0 and 1, world_process_turn before this) has put the heart: the first battle
           starts at turn 1 (the launcher's window waits for it) */
        if (game.play_gameturn < 1)
        {
            if (shared != NULL)
                shared->fade = 255;
            return;
        }
        A.rng = (uint32_t)time(NULL) ^ (uint32_t)(heartng->mappos.x.val * 2654435761u);
        A.hx = subtile_slab(heartng->mappos.x.stl.num);
        A.hy = subtile_slab(heartng->mappos.y.stl.num);
        dig_arena();
        /* a cave has no torches: the whole scene a little lighter, so the fight can be seen */
        for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
            game.conf.rules[p].gameplay.global_ambient_light = 38;
        /* and the ground round the cave and the dungeon is known: earth and rock, not the black of the unexplored */
        {
            const MapSlabCoord rx0 = max(2, A.hx - 16), ry0 = max(2, A.hy - 18);
            const MapSlabCoord rx1 = min(game.map_tiles_x - 3, A.hx + ARENA_WEST + ARENA_W + 14), ry1 = min(game.map_tiles_y - 3, A.hy + 18);
            reveal_map_rect(PLAYER0, slab_subtile(rx0, 0), slab_subtile(rx1, 2), slab_subtile(ry0, 0), slab_subtile(ry1, 2));
        }
        make_rival(RIVAL_A);
        make_rival(RIVAL_B);
        A.ready = true;
        world_attract_mark("scene");
        start_scene();
    }
    move_camera();
    const GameTurn now = game.play_gameturn, age = now - A.scene_from;
    if (A.phase == 1)
    {
        /* fading out: 24 turns to black, then the next battle */
        const GameTurn out = now - A.quiet_from;
        if (shared != NULL)
            shared->fade = (uint32_t)min(255, (int)out * 11);
        if (out >= 28)
        {
            clear_battle();
            start_scene();
        }
        return;
    }
    /* the first scene is there after a turn (the launcher's window waits for it, and fades the picture in itself) */
    if (shared != NULL)
        shared->fade = (uint32_t)max(0, 255 - (int)age * ((A.scenes <= 1) ? 200 : 20));
    if ((shared != NULL) && (shared->fade < 80)) /* what the launcher waits for to show its window */
        write_marks();
    /* the hands drop their creatures in, a few at first and then one by one */
    if (now >= A.next_drop)
    {
        for (int g = 0; g < A.group_count; g++)
        {
            const int burst = (age < 5) ? 5 : 1;
            for (int k = 0; (k < burst) && (A.groups[g].left > 0); k++)
                drop_creature(&A.groups[g]);
        }
        A.next_drop = now + 70 + (GameTurn)arand(60);
    }
    if ((now % 20) != 0)
        return;
    /* over when one side (allies as one) is left with nobody still to come, or after a good while */
    int alive[SIDES] = {0};
    for (int i = 0; i < A.count; i++)
        if (!thing_is_invalid(attract_thing(i)))
            alive[A.sides[i]]++;
    for (int g = 0; g < A.group_count; g++)
        alive[A.groups[g].side] += A.groups[g].left;
    if (A.scene == 3)
    {
        alive[SIDE_KEEPER] += alive[SIDE_RIVAL_A];
        alive[SIDE_RIVAL_A] = 0;
    }
    int standing = 0;
    for (int s = 0; s < SIDES; s++)
        standing += (alive[s] > 0) ? 1 : 0;
    if ((standing <= 1) && (A.quiet_from == 0))
        A.quiet_from = now;
    if (((A.quiet_from != 0) && (now - A.quiet_from >= 100)) || (age > 1600))
    {
        A.phase = 1;
        A.quiet_from = now;
    }
}
