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
    };
    return realms >= 2 && realms <= DmSeatLimit ? &arenas[realms] : NULL;
}

void wg_enable_dm(struct WgWorld *world, int realms)
{
    if (dm_arena(realms))
        world->dm_realms = realms;
}

static int dm_chunk_seat(const struct WgWorld *w, int32_t cx, int32_t cy)
{
    const struct DmArena *arena = dm_arena(w->dm_realms);
    for (int i = 0; i < w->dm_realms; ++i)
        if (arena->seats[i].cx == cx && arena->seats[i].cy == cy)
            return i;
    return -1;
}

static struct WgStructRef dm_base_ref(const struct WgWorld *w, int seat)
{
    const struct DmSpot spot = dm_arena(w->dm_realms)->seats[seat];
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
    ref.portal_x = ref.heart_x + (enemy ? 5 : -5);
    ref.portal_y = ref.heart_y;
    ref.gold_x = ref.heart_x + (enemy ? -5 : 5);
    ref.gold_y = ref.heart_y;
    ref.money = 40000;
    ref.threat_radius = 48;
    ref.distance = enemy ? 2 * WG_CHUNK : 0; /* equal progression for every AI */
    ref.biome = WgB_Earthen;
    return ref;
}

static int dm_tile(const struct WgWorld *w, int64_t x, int64_t y)
{
    const struct DmArena *arena = dm_arena(w->dm_realms);
    if (x < START_X + arena->left || x >= START_X + arena->left + arena->side ||
        y < START_Y + arena->top || y >= START_Y + arena->top + arena->side)
        return WgS_Rock;
    const int cx = (int)fdiv(x, WG_CHUNK);
    const int cy = (int)fdiv(y, WG_CHUNK);
    const int seat = dm_chunk_seat(w, cx, cy);
    if (seat < 0)
        return WgS_Earth;
    const int u = ((int)x - START_X - cx * WG_CHUNK) * (seat ? -1 : 1);
    const int v = ((int)y - START_Y - cy * WG_CHUNK) * (seat ? -1 : 1);
    if (abs(u) <= 1 && abs(v) <= 1) return WgS_Heart;
    if (abs(u + 5) <= 1 && abs(v) <= 1) return WgS_Portal;
    if (u == 5 && v >= -1 && v <= 2) return WgS_Gems;
    if (abs(u) <= 1 && abs(v - 5) <= 1) return WgS_Lair;
    if (abs(u) <= 1 && abs(v + 5) <= 1) return WgS_Hatchery;
    if (abs(u) <= 3 && abs(v) <= 3) return WgS_Claimed;
    return WgS_Earth;
}

static int dm_chunk(struct WgWorld *w, int32_t cx, int32_t cy, struct WgChunk *out)
{
    static const int8_t spots[][2] = {{-2,-2},{2,-2},{-2,2},{2,2},{0,-3},{3,0},{0,3},
        {-3,0},{0,-2},{-2,0},{2,0},{0,2},{1,2}};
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
        out->owners[i] = keeps_owner(slab) ? owner : WgO_Neutral;
        out->biomes[i] = WgB_Earthen;
    }
    if (seat < 0) return 0;
    const struct WgStructRef ref = dm_base_ref(w, seat);
    out->structs[out->struct_count++] = ref;
    if (enemy) {
        out->has_keeper = 1;
        out->keeper = ref.id;
    }
    for (unsigned i = 0; i < sizeof(spots)/sizeof(spots[0]); ++i) {
        struct WgThing *imp = &out->things[out->thing_count++];
        imp->is_creature = 1;
        imp->level = 1;
        imp->owner = owner;
        if (enemy) imp->keeper = ref.id;
        memcpy(imp->name, "IMP", 4);
        imp->x = (ref.heart_x + spots[i][0]) * 3 + 1.5;
        imp->y = (ref.heart_y + spots[i][1]) * 3 + 1.5;
    }
    return 0;
}
