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
#define DM_RING {0,0},{8,-8},{8,0},{0,-8},{4,0},{4,-8},{0,-4},{8,-4},{2,0},{6,-8},{8,-2},{0,-6},{2,-8},{6,0}
        [9] = {160,-8,-136,{DM_RING}}, [10] = {160,-8,-136,{DM_RING}},
        [11] = {160,-8,-136,{DM_RING}}, [12] = {160,-8,-136,{DM_RING}},
        [13] = {160,-8,-136,{DM_RING}}, [14] = {160,-8,-136,{DM_RING}},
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

void wg_dm_board(struct WgWorld *world, const struct DmBoard *board, const struct DmArena *arena, unsigned humans)
{
    world->dm_board = board;
    world->dm_arena = arena;
    world->dm_humans = humans;
}

static int dm_biome(const struct WgWorld *w, int64_t x, int64_t y)
{
    if (!w->dm_board) return WgB_Earthen;
    if (w->dm_board->biome) return w->dm_board->biome - 1;
    return biome_at_v(w, x - START_X - w->dm_arena->left + 1024, y - START_Y - w->dm_arena->top + 1024);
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
    ref.portal_x = ref.heart_x + (enemy ? 6 : -6);
    ref.portal_y = ref.heart_y;
    ref.gold_x = ref.heart_x + (enemy ? -5 : 5);
    ref.gold_y = ref.heart_y;
    ref.money = dm_start_resource(&w->options, WoMoney, enemy && !(w->dm_humans & (1u << seat)));
    ref.threat_radius = 48;
    ref.distance = enemy ? 2 * WG_CHUNK : 0; /* equal progression for every AI */
    ref.biome = dm_biome(w, ref.heart_x, ref.heart_y);
    return ref;
}

static int dm_tile(const struct WgWorld *w, int64_t x, int64_t y)
{
    const struct DmArena *arena = w->dm_arena;
    if (x < START_X + arena->left || x >= START_X + arena->left + arena->side ||
        y < START_Y + arena->top || y >= START_Y + arena->top + arena->side)
        return WgS_Rock;
    const int cx = (int)fdiv(x, WG_CHUNK);
    const int cy = (int)fdiv(y, WG_CHUNK);
    const int seat = dm_chunk_seat(w, cx, cy);
    const int ground = w->dm_board ? w->dm_board->ground[(y - START_Y - arena->top) * arena->side +
        (x - START_X - arena->left)] : WgS_Earth;
    if (seat < 0) return ground;
    const int u = ((int)x - START_X - cx * WG_CHUNK) * (seat ? -1 : 1);
    const int v = ((int)y - START_Y - cy * WG_CHUNK) * (seat ? -1 : 1);
    if (abs(u) <= 1 && abs(v) <= 1) return WgS_Heart;
    if (abs(u + 6) <= 1 && abs(v) <= 1) return WgS_Portal;
    if (u == 5 && v >= -1 && v <= 2) return WgS_Gems;
    if (abs(u) <= 2 && abs(v) <= 2) return WgS_Claimed;
    return abs(u) <= 7 && abs(v) <= 4 ? WgS_Earth : ground;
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
        const int slab = dm_tile(w, (int64_t)cx * WG_CHUNK + i % WG_CHUNK, (int64_t)cy * WG_CHUNK + i / WG_CHUNK);
        out->slabs[i] = slab;
        out->owners[i] = (slab != WgS_Portal && keeps_owner(slab)) ? owner : WgO_Neutral;
        out->biomes[i] = dm_biome(w, (int64_t)cx * WG_CHUNK + i % WG_CHUNK, (int64_t)cy * WG_CHUNK + i / WG_CHUNK);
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
    if (count > WG_MAX_CHUNK_THINGS || count > 3 * ring) return -1;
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
