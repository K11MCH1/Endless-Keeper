/* Walk around the perimeter in seat order. The entire base fits within its page.
 * Adjacent starts are 32 to 36 slabs apart, with equal resources at each start. */
const struct DmArena *dm_arena(int realms)
{
    static const struct DmArena arenas[DmSeatLimit + 1] = {
        [2] = { 64, -32,-48, {{0,0},{0,-2}}},
        [3] = { 64, -32,-48, {{0,0},{1,-2},{-1,-2}}},
        [4] = { 64, -16,-48, {{0,0},{2,0},{2,-2},{0,-2}}},
        [5] = { 96, -48,-72, {{0,0},{2,-1},{1,-3},{-1,-3},{-2,-1}}},
        [6] = { 96, -32,-80, {{0,0},{2,0},{3,-2},{2,-4},{0,-4},{-1,-2}}},
        [7] = {112, -56,-96, {{0,0},{2,-1},{2,-3},{1,-5},{-1,-5},{-2,-3},{-2,-1}}},
        [8] = {128, -64,-112,{{0,0},{2,-1},{3,-3},{2,-5},{0,-6},{-2,-5},{-3,-3},{-2,-1}}},
        /* Legacy profiles have no lobby board. Keep the largest layout inside ten pages. */
#define DM_RING {0,0},{8,-8},{8,0},{0,-8},{4,0},{4,-8},{0,-4},{8,-4},{2,0},{6,-8},{8,-2},{0,-6},{2,-8},{6,0},{0,-2},{8,-6}
        [9] = {160,-8,-136,{DM_RING}}, [10] = {160,-8,-136,{DM_RING}},
        [11] = {160,-8,-136,{DM_RING}}, [12] = {160,-8,-136,{DM_RING}},
        [13] = {160,-8,-136,{DM_RING}}, [14] = {160,-8,-136,{DM_RING}},
        [15] = {160,-8,-136,{DM_RING}}, [16] = {160,-8,-136,{DM_RING}},
#undef DM_RING
    };
    return realms >= 2 && realms <= DmSeatLimit ? &arenas[realms] : NULL;
}

void wg_enable_dm(struct WgWorld *world, int realms)
{
    if (dm_arena(realms))
    {
        world->dm_realms = realms;
        world->dm_arena = dm_arena(realms);
    }
}

/* Walk the perimeter in opposite pairs. A complete team can claim
 * either half of the board, with matching positions on the other side. */
static void wg_dm_starts(struct DmBoard *board)
{
    board->count = DmSeatLimit;
    _Static_assert(DmSeatLimit % 4 == 0 && ((DmMinSide-8)/WG_CHUNK-1)*4 >= 2*DmSeatLimit,
        "Allow two chunks between neighbouring Hearts");
    const int chunks = (board->side - 8) / WG_CHUNK;
    board->inset = (board->side - chunks * WG_CHUNK) / 2;
    const int last = chunks - 1;
    const int half = DmSeatLimit / 2;
    for (int i = 0; i < board->count; ++i) {
        int t = (i % half) * 2 * last / half + (i / half) * 2 * last;
        int d = t % last;
        board->x[i] = t < last ? d : t < 2*last ? last : t < 3*last ? last-d : 0;
        board->y[i] = t < last ? 0 : t < 2*last ? d : t < 3*last ? last : last-d;
    }
}

void wg_dm_board(struct WgWorld *world, const struct DmBoard *board, const struct DmArena *arena, unsigned humans)
{
    world->dm_board = board;
    world->dm_arena = arena;
    world->dm_humans = humans;
    world->dm_marker_count = 0;
    if (!board || !arena || board->inset) return;
    for (int i = 0; i < board->side*board->side; ++i) {
        if (!dm_marker(board->ground[i])) continue;
        if (world->dm_marker_count == DmMarkerLimit) break;
        const int j = world->dm_marker_count++;
        world->dm_markers[j].x = START_X + arena->left + i%board->side;
        world->dm_markers[j].y = START_Y + arena->top + i/board->side;
        world->dm_markers[j].kind = board->ground[i];
    }
}

/* A match has no Endless start layout, keeper candidates, seams or expanding regions. */
struct WgWorld *wg_dm_world(uint64_t seed, int version, const struct WgOptions *options, int realms)
{
    if (!dm_arena(realms)) return NULL;
    struct WgWorld *w = calloc(1, sizeof(*w));
    if (!w) return NULL;
    w->seed = seed;
    w->version = version;
    if (options) w->options = *options;
    wg_enable_dm(w, realms);
    return w;
}

static int dm_biome(const struct DmBoard *board, uint64_t seed)
{
    if (!board || !board->inset) return WgB_Earthen;
    return board->biome ? board->biome - 1 : (int)(hash2(seed, 17) % WgB_COUNT);
}

/* Four independent ridgelines. Always seal the outside slab, but only
 * intrude a few slabs into authored terrain. Starts are stamped last. */
void wg_dm_border(struct DmBoard *board, unsigned seed)
{
    const int n = board->side;
    const int depth = board->inset ? DmRimDepth : 3;
    for (int edge = 0; edge < 4; ++edge) {
        const uint64_t ridge = hash2(seed, edge);
        for (int i = 0; i < n; ++i) {
            const double wave = fbm(ridge, i/19.0, 0.37, 4);
            const int width = 1 + (int)(depth * (0.48 + 1.35 * wave));
            for (int j = 0; j < max64(1, min64(depth, width)); ++j) {
                int k = (edge & 1) ? n-1-j : j;
                int pos = edge < 2 ? i*n+k : k*n+i;
                board->ground[pos] = WgS_Rock;
            }
        }
    }
}

/* Build the entire playfield once on the host. Veins, outcrops and basins
 * are independent fields. The biome controls what fills the low ground. */
static int dm_ground(int biome, double rock, double basin, double ore)
{
    if (rock > (biome == WgB_Rocky ? 0.15 : biome == WgB_Sandstone ? 0.39 : 0.28)) return WgS_Rock;
    if (ore > 0.31) return WgS_DenseGold;
    if (ore > (biome == WgB_Sandstone ? 0.18 : 0.23)) return WgS_Gold;
    switch (biome) {
    case WgB_LavaOcean: return basin < 0.09 ? WgS_Lava : WgS_Earth;
    case WgB_FloodedOcean: return basin < 0.09 ? WgS_Water : WgS_Earth;
    case WgB_LavaRivers: return fabs(basin) < 0.045 ? WgS_Lava : WgS_Earth;
    case WgB_FloodedRivers: return fabs(basin) < 0.045 ? WgS_Water : WgS_Earth;
    case WgB_Volcanic: return basin < -0.13 ? WgS_Lava : WgS_Earth;
    case WgB_Flooded: return basin < -0.13 ? WgS_Water : WgS_Earth;
    case WgB_Frozen: return basin < -0.06 ? WgS_Ice : WgS_Earth;
    case WgB_Ruins: return rock < -0.12 ? WgS_Path : WgS_Earth;
    case WgB_DeadMans: return rock < -0.24 ? WgS_Path : WgS_Earth;
    case WgB_DarkForest: return basin < -0.21 ? WgS_Water : WgS_Earth;
    default: return basin < -0.29 ? WgS_Water : basin > 0.32 ? WgS_Lava : WgS_Earth;
    }
}

/* These two generation options already travel with lobby rules and preferences. */
enum DmResources dm_resources(const struct WgOptions *options)
{
    if (!wg_value(options,WoGold)) return DmGemsOnly;
    return wg_value(options,WoGems) ? DmMixed : DmGoldOnly;
}

static void dm_deposits(struct DmBoard *b, enum DmResources resources)
{
    const int n = b->side;
    /* Give every potential start the same diggable approach and deposit,
     * independent of seat assignment, portal direction and biome. */
    for (int i = 0; i < b->count; ++i) {
        const int x = b->inset + WG_CHUNK*b->x[i] + DmHome;
        const int y = b->inset + WG_CHUNK*b->y[i] + DmHome;
        const int dy = y < n/2 ? 1 : -1;
        for (int v = 3; v <= 7; ++v)
            for (int u = -3; u <= 3; ++u) {
                int tile = WgS_Earth;
                if (v == 6 && u >= -1 && u <= 2)
                    tile = resources == DmGemsOnly ? WgS_Gems : WgS_Gold;
                b->ground[(y+dy*v)*n+x+u] = tile;
            }
    }
    /* Mixed games put permanent mines in contested ground, away from bases. */
    if (resources == DmMixed) {
        for (int y = -6; y <= 6; ++y)
            for (int x = -6; x <= 6; ++x)
                b->ground[(n/2+y)*n+n/2+x] =
                    abs(x) == 4 && abs(y) == 4 ? WgS_Gems : WgS_Earth;
    }
}

void wg_dm_generate(struct DmBoard *board, unsigned seed, enum DmResources resources)
{
    wg_dm_starts(board);
    const int n = board->side, biome = dm_biome(board, seed);
    const int first = board->inset + WG_CHUNK/2;
    const int last = first + ((n - 8)/WG_CHUNK - 1) * WG_CHUNK;
    const uint64_t stone = hash2(seed, 4), water = hash2(seed, 5), gold = hash2(seed, 6);
    /* Meandering diggable lanes link all 16 starts and cross the centre
     * even when a river or an ocean would otherwise cut the board in two. */
    int bend[2][DmMaxSide];
    for (int d = 0; d < 2; ++d)
        for (int i = 0; i < n; ++i)
            bend[d][i] = (int)(5.0 * fbm(hash2(seed, 7+d), i/24.0, 0.62, 3));
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            int tile = dm_ground(biome, fbm(stone,x/16.0,y/16.0,4),
                fbm(water,x/34.0,y/34.0,3), resources == DmGemsOnly ? 0 : fbm(gold,x/9.0,y/9.0,3));
            const int u = x + bend[0][y], v = y + bend[1][x];
            if (tile != WgS_Gold && tile != WgS_DenseGold &&
                (abs(u-first)<=2 || abs(u-last)<=2 || abs(u-n/2)<=2 ||
                 abs(v-first)<=2 || abs(v-last)<=2 || abs(v-n/2)<=2))
                tile = WgS_Earth;
            board->ground[y*n+x] = tile;
        }
    }
    dm_deposits(board, resources);
    wg_dm_border(board, seed);
}

/* Keep the whole 3x3 portal inside the rock rim on custom edge starts. */
_Static_assert(START_X == DmHome && START_Y == DmHome, "Deathmatch origin must match the host Heart");
static struct DmSpot dm_portal_offset(const struct WgWorld *w, int seat)
{
    const struct DmArena *a = w->dm_arena;
    const struct DmBoard *b = w->dm_board;
    const int x = a->seats[seat].cx * WG_CHUNK - a->left;
    const int y = a->seats[seat].cy * WG_CHUNK - a->top;
    /* Respect an authored 3x3 starting portal exactly six slabs from the Heart. */
    if (b && !b->inset && x >= 7 && y >= 7 && x+7 < b->side && y+7 < b->side) {
        static const struct DmSpot dirs[] = {{1,0},{0,1},{-1,0},{0,-1}};
        for (int i = 0; i < 4; ++i) {
            const int at = (y+6*dirs[i].cy)*b->side+x+6*dirs[i].cx;
            if (b->ground[at] != WgS_Portal) continue;
            int tiles = 0;
            for (int v = -1; v <= 1; ++v)
                for (int u = -1; u <= 1; ++u)
                    tiles += b->ground[at+v*b->side+u] == WgS_Portal;
            if (tiles == 9) return dirs[i];
        }
    }
    return (struct DmSpot){seat && (!b || x+8 < a->side) ? 1 : -1,0};
}

/* The highest DM presets exceed the Endless sliders. Their unused INT16_MAX
 * delta is a DM-only extension, retained by the existing rules snapshot. */
int dm_start_choice(int setting, int index)
{
    static const int gold[DmStartChoices] = {0, 2000, 4000, 10000, 25000, 50000};
    static const int imps[DmStartChoices] = {2, 4, 8, 12, 13, 20};
    if (index < 0 || index >= DmStartChoices) return -1;
    return setting == WoMoney ? gold[index] : setting == WoImps ? imps[index] : -1;
}

void dm_set_start_choice(struct WgOptions *options, int setting, int index)
{
    const int value = dm_start_choice(setting, index);
    if (value < 0) return;
    if (value > wg_range(setting).high)
        options->delta[setting] = INT16_MAX;
    else
        wg_set(options, setting, value);
}

int dm_start_resource(const struct WgOptions *options, int setting, int computer)
{
    if (setting != WoMoney && setting != WoImps) return 0;
    const int value = options->delta[setting] == INT16_MAX ?
        dm_start_choice(setting, DmStartChoices - 1) : wg_value(options, setting);
    return computer ? 2 * value : value;
}

static int dm_chunk_seat(const struct WgWorld *w, int32_t cx, int32_t cy)
{
    const struct DmArena *arena = w->dm_arena;
    for (int i = 0; i < w->dm_realms; ++i)
        if (arena->seats[i].cx == cx && arena->seats[i].cy == cy)
            return i;
    return -1;
}

static struct WgStructRef dm_base_ref(const struct WgWorld *w, int seat)
{
    const struct DmSpot spot = w->dm_arena->seats[seat];
    const int enemy = seat != 0;
    struct WgStructRef ref = {0};
    ref.id.type = enemy ? WgT_Keeper : WgT_Start;
    ref.id.start_cx = spot.cx;
    ref.id.start_cy = spot.cy;
    ref.heart_x = ref.origin_x = START_X + spot.cx * WG_CHUNK;
    ref.heart_y = ref.origin_y = START_Y + spot.cy * WG_CHUNK;
    ref.bbox_x1 = ref.heart_x - 6;
    ref.bbox_x2 = ref.heart_x + 6;
    ref.bbox_y1 = ref.heart_y - 6;
    ref.bbox_y2 = ref.heart_y + 6;
    const struct DmSpot dir = dm_portal_offset(w,seat);
    ref.portal_x = ref.heart_x + 6 * dir.cx;
    ref.portal_y = ref.heart_y + 6 * dir.cy;
    ref.gold_x = ref.heart_x - 5 * dir.cx;
    ref.gold_y = ref.heart_y - 5 * dir.cy;
    ref.money = dm_start_resource(&w->options, WoMoney, enemy && !(w->dm_humans & (1u << seat)));
    ref.threat_radius = 48;
    ref.distance = enemy ? 2 * WG_CHUNK : 0; /* equal progression for every AI */
    ref.biome = dm_biome(w->dm_board, w->seed);
    return ref;
}

static int dm_layout_tile(const struct WgWorld *w, int64_t x, int64_t y)
{
    const struct DmArena *arena = w->dm_arena;
    if (x < START_X + arena->left || x >= START_X + arena->left + arena->side ||
        y < START_Y + arena->top || y >= START_Y + arena->top + arena->side)
        return WgS_Rock;
    if (w->dm_board && (x == START_X + arena->left || x == START_X + arena->left + arena->side - 1 ||
        y == START_Y + arena->top || y == START_Y + arena->top + arena->side - 1)) return WgS_Rock;
    const int cx = (int)fdiv(x, WG_CHUNK);
    const int cy = (int)fdiv(y, WG_CHUNK);
    const int seat = dm_chunk_seat(w, cx, cy);
    int ground = w->dm_board ? w->dm_board->ground[(y - START_Y - arena->top) * arena->side +
        (x - START_X - arena->left)] : WgS_Earth;
    if (dm_marker(ground)) ground = ground >= DmBanner ? DmHall : WgS_Path;
    if (seat < 0) return ground;
    const struct DmSpot dir = dm_portal_offset(w,seat);
    const int dx = (int)x - START_X - cx * WG_CHUNK;
    const int dy = (int)y - START_Y - cy * WG_CHUNK;
    const int u = -dx*dir.cx - dy*dir.cy;
    const int v = dx*dir.cy - dy*dir.cx;
    if (abs(u) <= 1 && abs(v) <= 1) return WgS_Heart;
    if (abs(u + 6) <= 1 && abs(v) <= 1) return WgS_Portal;
    /* Legacy duels lack a board. Authored maps never receive extra ore. */
    if (!w->dm_board && u == 5 && v >= -1 && v <= 2) return WgS_Gold;
    if (abs(u) <= 2 && abs(v) <= 2) return WgS_Claimed;
    if (w->dm_board && !w->dm_board->inset &&
        (ground == WgS_Gold || ground == WgS_DenseGold || ground == WgS_Gems))
        return ground;
    return abs(u) <= 7 && abs(v) <= 4 ? WgS_Earth : ground;
}

static int dm_tile(const struct WgWorld *w, int64_t x, int64_t y)
{
    const int tile = dm_layout_tile(w,x,y);
    return tile == DmHall ? WgS_Claimed : tile;
}

/* Use the launch sampler, including the rock rim and mirrored host base,
 * without opening a world or spawning anything. */
void wg_dm_preview(const struct DmBoard *board, const struct DmArena *arena, int realms, unsigned char *tiles)
{
    const struct WgWorld w = { .dm_board = board, .dm_arena = arena, .dm_realms = realms };
    for (int y = 0; y < board->side; ++y)
        for (int x = 0; x < board->side; ++x) {
            const int tile = dm_layout_tile(&w,START_X+arena->left+x,START_Y+arena->top+y);
            tiles[y*board->side+x] = tile == DmHall ? WgS_Path : tile;
        }
}

static const struct { char model[WG_NAME_LEN]; int level; } dm_post_types[] = {
    [DmArcher-DmArcher] = {"ARCHER",2}, [DmBarbarian-DmArcher] = {"BARBARIAN",3},
    [DmWizard-DmArcher] = {"WIZARD",4}, [DmKnight-DmArcher] = {"KNIGHT",4},
    [DmChampion-DmArcher] = {"KNIGHT",7}, [DmChest-DmArcher] = {"GOLD_CHEST",0},
    [DmTorch-DmArcher] = {"TORCH",0}, [DmStatue-DmArcher] = {"TEMPLE_STATUE",0},
    [DmPillar-DmArcher] = {"ROCK_PILLAR",0},
    [DmDwarfRecruit-DmArcher] = {"DWARFA",1},
    [DmBanner-DmArcher] = {"BANNER",0}, [DmLantern-DmArcher] = {"LANTERN_PST",0},
    [DmFlag-DmArcher] = {"GUARDFLAG_WHITE",0}, [DmBarrel-DmArcher] = {"BARREL",0},
    [DmGuardian-DmArcher] = {"STATUE5",0}, [DmCandle-DmArcher] = {"CANDLESTCK",0}
};

/* After combat return to the nearest post of the same kind, independent
 * of the current page window. No hero gates or respawn timers. */
int wg_dm_guard_post(const struct WgWorld *w, const char *model, int x, int y, int *tx, int *ty)
{
    int best = 0;
    if (!w || !model) return 0;
    for (int i = 0; i < w->dm_marker_count; ++i) {
        const int kind = w->dm_markers[i].kind;
        if (kind > DmChampion || strcmp(model,dm_post_types[kind-DmArcher].model)) continue;
        const int dx = w->dm_markers[i].x-x, dy = w->dm_markers[i].y-y;
        const int d = dx*dx+dy*dy+1;
        if (!best || d < best) {
            best = d;
            *tx = w->dm_markers[i].x;
            *ty = w->dm_markers[i].y;
        }
    }
    return best != 0;
}

static int dm_chunk(struct WgWorld *w, int32_t cx, int32_t cy, struct WgChunk *out)
{
    static const int8_t spots[][2] = {
        {-2,-2},{-1,-2},{0,-2},{1,-2},{2,-2},{-2,-1},{2,-1},
        {-2,0},{2,0},{-2,1},{2,1},{-2,2},{2,2},{-1,2},{0,2},{1,2}
    };
    const int seat = dm_chunk_seat(w, cx, cy);
    const int enemy = seat > 0;
    const int owner = enemy ? WgO_Keeper : WgO_Player;
    memset(out, 0, sizeof(*out));
    out->cx = cx;
    out->cy = cy;
    out->seed = w->seed;
    for (int i = 0; i < WG_CHUNK_CELLS; ++i) {
        const int slab = dm_layout_tile(w, (int64_t)cx * WG_CHUNK + i % WG_CHUNK, (int64_t)cy * WG_CHUNK + i / WG_CHUNK);
        out->slabs[i] = slab == DmHall ? WgS_Claimed : slab;
        /* Outposts belong to the heroes even in a chunk containing a Keeper start. */
        if (slab == DmHall || slab == WgS_Wall || slab == WgS_DoorWood || slab == WgS_DoorBrace ||
            slab == WgS_Training || slab == WgS_Library)
            out->owners[i] = WgO_Heroes;
        else
            out->owners[i] = (slab != WgS_Portal && keeps_owner(slab)) ? owner : WgO_Neutral;
        out->biomes[i] = dm_biome(w->dm_board, w->seed);
    }
    _Static_assert(DmChunkMarkerLimit + 48 <= WG_MAX_CHUNK_THINGS, "Reserve space for starting imps");
    for (int i = 0; i < w->dm_marker_count; ++i) {
        const int x = w->dm_markers[i].x, y = w->dm_markers[i].y;
        if (fdiv(x,WG_CHUNK) != cx || fdiv(y,WG_CHUNK) != cy) continue;
        const int floor_tile = w->dm_markers[i].kind >= DmBanner ? DmHall : WgS_Path;
        if (dm_layout_tile(w,x,y) != floor_tile) continue;
        if (out->thing_count >= DmChunkMarkerLimit) return -1;
        const int k = w->dm_markers[i].kind-DmArcher;
        struct WgThing *t = &out->things[out->thing_count++];
        t->is_creature = dm_post_types[k].level != 0;
        t->owner = w->dm_markers[i].kind <= DmChampion ? WgO_Heroes : WgO_Neutral;
        t->level = dm_post_types[k].level;
        memcpy(t->name,dm_post_types[k].model,sizeof(t->name));
        t->x = x*3+1.5;
        t->y = y*3+1.5;
    }
    if (seat < 0) return 0;
    const struct WgStructRef ref = dm_base_ref(w, seat);
    out->structs[out->struct_count++] = ref;
    if (enemy) {
        out->has_keeper = 1;
        out->keeper = ref.id;
    }
    const int count = dm_start_resource(&w->options, WoImps, enemy && !(w->dm_humans & (1u << seat)));
    const int ring = sizeof(spots) / sizeof(spots[0]);
    /* Spread additional workers over distinct subtiles of the same claimed ring. */
    if (out->thing_count + count > WG_MAX_CHUNK_THINGS || count > 3 * ring) return -1;
    for (int i = 0; i < count; ++i) {
        const int tile = i % ring;
        const int offset = i < ring ? 0 : i < 2 * ring ? -1 : 1;
        struct WgThing *imp = &out->things[out->thing_count++];
        imp->is_creature = 1;
        imp->level = 1;
        imp->owner = owner;
        if (enemy) imp->keeper = ref.id;
        memcpy(imp->name, "IMP", 4);
        imp->x = (ref.heart_x + spots[tile][0]) * 3 + 1.5 + offset;
        imp->y = (ref.heart_y + spots[tile][1]) * 3 + 1.5;
    }
    return 0;
}
