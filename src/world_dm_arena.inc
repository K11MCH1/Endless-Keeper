/* A rotationally symmetric duel. Both starts fit completely inside one chunk each. */
void wg_enable_duel(struct WgWorld *world)
{
    world->duel = 1;
}

static struct WgStructRef duel_ref(int enemy)
{
    struct WgStructRef ref = {0};
    ref.id.type = enemy ? WgT_Keeper : WgT_Start;
    ref.id.start_cy = enemy ? DmEnemyChunk : 0;
    ref.heart_x = ref.origin_x = START_X;
    ref.heart_y = ref.origin_y = START_Y + ref.id.start_cy * WG_CHUNK;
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
    ref.distance = enemy ? -DmEnemyChunk * WG_CHUNK : 0;
    ref.biome = WgB_Earthen;
    return ref;
}

static int duel_tile(int64_t x, int64_t y)
{
    const int64_t dx = x - START_X, dy = y - (START_Y + DmEnemyChunk * WG_CHUNK / 2);
    if (dx < -DmArenaSide/2 || dx >= DmArenaSide/2 || dy < -DmArenaSide/2 || dy >= DmArenaSide/2)
        return WgS_Rock;
    const int enemy = dy < 0;
    const int u = (int)dx * (enemy ? -1 : 1);
    const int v = (int)(y - START_Y - (enemy ? DmEnemyChunk * WG_CHUNK : 0)) * (enemy ? -1 : 1);
    if (abs(u) <= 1 && abs(v) <= 1) return WgS_Heart;
    if (abs(u + 5) <= 1 && abs(v) <= 1) return WgS_Portal;
    if (u == 5 && v >= -1 && v <= 2) return WgS_Gems;
    if (abs(u) <= 1 && abs(v - 5) <= 1) return WgS_Lair;
    if (abs(u) <= 1 && abs(v + 5) <= 1) return WgS_Hatchery;
    if (abs(u) <= 3 && abs(v) <= 3) return WgS_Claimed;
    return WgS_Earth;
}

static int duel_chunk(struct WgWorld *w, int32_t cx, int32_t cy, struct WgChunk *out)
{
    static const int8_t spots[][2] = {{-2,-2},{2,-2},{-2,2},{2,2},{0,-3},{3,0},{0,3},
        {-3,0},{0,-2},{-2,0},{2,0},{0,2},{1,2}};
    const int enemy = cy == DmEnemyChunk;
    const int owner = enemy ? WgO_Keeper : WgO_Player;
    memset(out, 0, sizeof(*out));
    out->cx = cx;
    out->cy = cy;
    out->seed = w->seed;
    for (int i = 0; i < WG_CHUNK_CELLS; ++i) {
        const int slab = duel_tile((int64_t)cx * WG_CHUNK + i % WG_CHUNK, (int64_t)cy * WG_CHUNK + i / WG_CHUNK);
        out->slabs[i] = slab;
        out->owners[i] = keeps_owner(slab) ? owner : WgO_Neutral;
        out->biomes[i] = WgB_Earthen;
    }
    if (cx != 0 || (!enemy && cy != 0)) return 0;
    const struct WgStructRef ref = duel_ref(enemy);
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
