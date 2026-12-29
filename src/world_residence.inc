/* Persistent personal dungeons. Included in world_stream.c so a wake can use the
 * normal chunk queue, including islands far from a migrated Heart. No user tokens
 * or invitation credentials are sent to clients. */
struct ResidenceKey { int32_t x, y; };
struct Residence {
    uint64_t left, moved;
    int32_t hx, hy; /* actual Heart, in world slabs */
    uint32_t count;
    struct ResidenceKey *keys;
    TbBool asleep, waking, reclaim, released, check_portal;
    uint64_t retry, spill;
};
static struct Residence homes[PLAYERS_MAX];
static GameTurn invitation_at[PLAYERS_MAX], pointed_at[PLAYERS_MAX];

static uint32_t residence_seconds(const char *key, uint32_t fallback)
{
    const char *v = getenv(key);
    if (!v || !*v || *v == '-') return fallback;
    char *end;
    unsigned long n = strtoul(v, &end, 10);
    return (*end || n > 315360000UL) ? fallback : (uint32_t)n;
}

static void residence_clear(PlayerNumber p)
{
    free(homes[p].keys);
    memset(&homes[p], 0, sizeof(homes[p]));
    game.world_social.dormant[p] = 0;
    game.world_social.invite[p] = game.world_social.placement[p].host = 0;
    for (int i = 0; i < PLAYERS_MAX; i++)
        if (game.world_social.invite[i] == p+1)
            game.world_social.invite[i] = game.world_social.placement[i].host = 0;
}

static void residence_reset(void)
{
    for (int i = 0; i < PLAYERS_MAX; i++)
        residence_clear(i);
}

static size_t residence_size(void)
{
    size_t n = 0;
    for (int i = 0; i < PLAYERS_MAX; i++)
        if (homes[i].left || homes[i].moved || homes[i].count)
            n += 30 + 8 * (size_t)homes[i].count;
    return n;
}

static void residence_save(uint8_t *buf)
{
    for (int i = 0; i < PLAYERS_MAX; i++)
    {
        const struct Residence *h = &homes[i];
        if (!h->left && !h->moved && !h->count) continue;
        *buf++ = (uint8_t)i;
        *buf++ = h->released ? 3 : h->asleep ? 1 : h->waking ? 2 : 0;
        memcpy(buf, &h->left, 8); buf += 8;
        memcpy(buf, &h->moved, 8); buf += 8;
        memcpy(buf, &h->hx, 4); buf += 4;
        memcpy(buf, &h->hy, 4); buf += 4;
        memcpy(buf, &h->count, 4); buf += 4;
        if (h->count) { memcpy(buf, h->keys, 8*h->count); buf += 8*h->count; }
    }
}

static TbBool residence_load(const uint8_t *buf, size_t n)
{
    while (n)
    {
        if (n < 30 || buf[0] >= PLAYERS_MAX || buf[1] > 3) return false;
        const int p = *buf++;
        struct Residence *h = &homes[p];
        if (h->keys || h->left || h->moved) return false;
        h->released = *buf == 3;
        h->asleep = *buf == 1 || h->released;
        h->waking = *buf++ == 2;
        memcpy(&h->left, buf, 8); buf += 8;
        memcpy(&h->moved, buf, 8); buf += 8;
        h->check_portal = h->moved && !h->released;
        memcpy(&h->hx, buf, 4); buf += 4;
        memcpy(&h->hy, buf, 4); buf += 4;
        memcpy(&h->count, buf, 4); buf += 4;
        n -= 30;
        if (h->count > n/8 || (h->asleep && !h->left)) return false;
        if (h->count)
        {
            h->keys = malloc(8*(size_t)h->count);
            if (!h->keys) return false;
            memcpy(h->keys, buf, 8*h->count);
            for (uint32_t i = 0; i < h->count; i++)
                if ((uint32_t)engine_chunk_of(h->keys[i].x) >= WP_CHUNKS_PER_AXIS ||
                    (uint32_t)engine_chunk_of(h->keys[i].y) >= WP_CHUNKS_PER_AXIS)
                    return false;
            buf += 8*h->count; n -= 8*h->count;
        }
        game.world_social.dormant[p] = h->asleep;
    }
    return true;
}

static TbBool residence_busy(PlayerNumber p)
{
    const struct Dungeon *d = get_players_num_dungeon(p);
    if (dungeon_invalid(d) || d->heart_destroy_state || d->num_things_in_hand ||
        world_migrate_state(p) != WMig_None || world_boss_player_away(p) ||
        world_raid_on(p) || world_raid_present(p) || world_siege_dial(p) == 2)
        return true;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; i && guard++ < THINGS_COUNT; )
    {
        const struct Thing *t = thing_get(i);
        if (!thing_exists(t)) return true;
        i = t->next_of_class;
        const struct CreatureControl *cc = creature_control_get_from_thing(t);
        if (creature_control_invalid(cc)) return true;
        if (flag_is_set(cc->creature_state_flags, TF2_Spectator)) continue;
        if (t->owner != p)
        {
            if (slabmap_owner(get_slabmap_for_subtile(t->mappos.x.stl.num,t->mappos.y.stl.num)) == p &&
                (!players_are_mutual_allies(t->owner,p) || creature_is_kept_in_custody(t)))
                return true;
            continue;
        }
        if (cc->combat_flags || cc->dragtng_idx || world_expedition_imp(t) || creature_is_dying(t) || creature_is_fleeing_combat(t) ||
            thing_is_picked_up(t) || thing_is_dragged_or_pulled(t) || creature_is_kept_in_custody(t) ||
            creature_is_being_unconscious(t) || flag_is_set(t->alloc_flags,TAlF_IsControlled))
            return true;
    }
    return false;
}

static TbBool residence_shared(void)
{
    return world_rule_seats() || (world_ruletest_on() && getenv("KFX_RULETEST") &&
        !strcmp(getenv("KFX_RULETEST"),"residence"));
}

void world_residence_left(PlayerNumber p)
{
    if (!W.active || !world_paged || !residence_shared() || p < 0 || p >= PLAYERS_COUNT ||
        world_seat_is_coop(p) || !thing_exists(find_players_dungeon_heart(p))) return;
    struct Residence *h = &homes[p];
    h->left = (uint64_t)time(NULL);
    game.world_social.invite[p] = game.world_social.placement[p].host = 0;
    for (int i = 0; i < PLAYERS_MAX; i++)
        if (game.world_social.invite[i] == p+1) game.world_social.invite[i] = game.world_social.placement[i].host = 0;
}

void world_residence_return(PlayerNumber p)
{
    if (!W.active || p < 0 || p >= PLAYERS_COUNT) return;
    struct Residence *h = &homes[p];
    h->left = 0;
    if (!h->asleep) return;
    h->asleep = h->released = h->reclaim = false;
    h->waking = true;
    h->retry = h->spill = 0;
    game.world_social.dormant[p] = 0;
    SYNCLOG("Co-op: keeper %d returns to %u chunks", (int)p, h->count);
}

/* Snapshot all islands before the keeper stops pinning them. A neighbour
 * can still keep some pages resident. Never wake at the original spawn. */
static void residence_sleep(PlayerNumber p, struct Thing *heart, struct ResidenceKey *keys)
{
    struct Residence *h = &homes[p];
    if (!keys) keys = calloc((size_t)wp_count()+1,sizeof(*keys));
    if (!keys) return;
    uint32_t count = 0;
    for (struct WorldPage *pg = wp_first(); pg; pg = pg->next)
    {
        TbBool owned = false;
        for (int j = 0; j < WP_CHUNK_SLAB_CELLS && !owned; j++)
            owned = slabmap_owner(&pg->slab[j]) == p;
        if (owned) keys[count++] = (struct ResidenceKey){page_world_cx(pg),page_world_cy(pg)};
    }
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; i && guard++ < THINGS_COUNT; )
    {
        const struct Thing *t = thing_get(i);
        if (!thing_exists(t)) break;
        i = t->next_of_class;
        if (t->owner != p) continue;
        struct WorldPage *pg = wp_page_of_subtile(t->mappos.x.stl.num,t->mappos.y.stl.num);
        if (!pg) continue;
        const struct ResidenceKey key = {page_world_cx(pg),page_world_cy(pg)};
        uint32_t k = 0;
        while (k < count && (keys[k].x != key.x || keys[k].y != key.y)) k++;
        if (k == count) keys[count++] = key;
    }
    h->hx = world_slab_x_of(subtile_slab(heart->mappos.x.stl.num));
    h->hy = world_slab_y_of(subtile_slab(heart->mappos.y.stl.num));
    free(h->keys);
    h->keys = keys;
    h->count = count;
    h->asleep = true;
    game.world_social.dormant[p] = 1;
    struct PlayerInfo *player = get_player(p);
    if (get_players_num_dungeon(p)->computer_enabled & 1) toggle_computer_player(p);
    player->allocflags &= ~PlaF_CompCtrl;
    player->allocflags |= PlaF_Placeholder;
    world_caretaker_end(p);
    SYNCLOG("Co-op: keeper %d hibernates (%u chunks)", (int)p, count);
}

static void residence_want(void)
{
    for (int p = 0; p < PLAYERS_COUNT; p++)
    {
        /* One chunk in each direction includes the farthest Portal rim
         * (14 + 2 slabs). Stream through the regular budget, without reveal. */
        const struct WorldCoopPlacement *place = &game.world_social.placement[p];
        if (place->host && place->status != WCoop_Blocked && game.play_gameturn-pointed_at[p] >= 4)
        {
            const int64_t wx = world_slab_x_of(place->x), wy = world_slab_y_of(place->y);
            cm_want_world(wx,wy,1);
        }
        struct Residence *h = &homes[p];
        if (!h->waking && !h->reclaim) continue;
        cm_want_world(h->hx,h->hy,CM_HEART_RADIUS);
        TbBool ready = thing_exists(find_players_dungeon_heart(p));
        for (uint32_t i = 0; i < h->count; i++)
        {
            int x = h->keys[i].x, y = h->keys[i].y;
            cm_want(x,y,0);
            if (!wp_page(engine_chunk_of(x),engine_chunk_of(y))) ready = false;
        }
        if (ready && h->waking)
        {
            h->waking = false;
            const NetUserId u = seat_online_user(p);
            if (u != INVALID_USER_ID)
            {
                if (!world_camera_restore_user(u,p)) cameras_to_hearts(p);
                if (netstate_is_server()) netstate_server_request_keyframe(u);
            }
            free(h->keys); h->keys = NULL; h->count = 0;
        }
    }
}

static TbBool residence_waking(PlayerNumber p) { return homes[p].waking; }

/* The room, its walkable rim and the connection all have to pass the same
 * terrain and structure checks as the Heart. Never uncover fog on preview. */
static TbBool residence_dirt(int x0, int y0, int x1, int y1, TbBool *missing)
{
    if (!W.gen || x0 < 0 || y0 < 0 || x1 >= WP_PAGED_TILES || y1 >= WP_PAGED_TILES)
        return false;
    for (int sy = y0; sy <= y1; sy++)
        for (int sx = x0; sx <= x1; sx++)
        {
            if (!world_slab_loaded(sx,sy))
            {
                if (missing) *missing = true;
                return false;
            }
            const int64_t tx = world_slab_x_of(sx), ty = world_slab_y_of(sy);
            if (world_crown_reserved(tx,ty,0) || world_eclipse_reserved(tx,ty,0))
                return false;
            const struct SlabMap *s = get_slabmap_block(sx,sy);
            if (slabmap_block_invalid(s) || slabmap_owner(s) != game.neutral_player_num ||
                s->room_index || s->kind != SlbT_EARTH) return false;
            for (int i = 0; i < 9; i++)
            {
                struct Map *b = get_map_block_at(slab_subtile(sx,i%3),slab_subtile(sy,i/3));
                if (get_mapwho_thing_index(b)) return false;
            }
        }
    const int64_t wx = world_slab_x_of(x0), wy = world_slab_y_of(y0);
    const int64_t ex = world_slab_x_of(x1), ey = world_slab_y_of(y1);
    const unsigned mask = (1u<<WgT_Keeper)|(1u<<WgT_Fortress)|(1u<<WgT_Portal)|(1u<<WgT_Reward);
    return !world_outpost_in_box(wx,wy,ex,ey) && !world_fortress_in_box(wx,wy,ex,ey) &&
        !world_setpiece_in_box(wx,wy,ex,ey) && wg_structures_in(W.gen,wx,wy,ex,ey,mask,NULL,0) == 0;
}

static TbBool residence_site(MapSlabCoord x, MapSlabCoord y)
{
    return residence_dirt(x-2,y-2,x+2,y+2,NULL);
}

/* Zero keeps the automatic initial suggestion and legacy save repair.
 * A manual preview or click must pass the same checks at that exact site. */
static int residence_portal_site(PlayerNumber p, int x, int y, int requested, TbBool repair, TbBool *missing)
{
    const int circle = world_circles_breached(p);
    const int last = requested ? requested : WORLD_COOP_PORTAL_OPTIONS;
    for (int site = requested ? requested : 1; site <= last; site++)
    {
        int dx,dy;
        world_coop_portal_offset(site,&dx,&dy);
        const int px = x+dx, py = y+dy;
        const int sx = (dx>0)-(dx<0), sy = (dy>0)-(dy<0);
        if (px < 2 || py < 2 || px >= WP_PAGED_TILES-2 || py >= WP_PAGED_TILES-2 ||
            world_circle_at_engine_slab(px,py) > circle) continue;
        if (repair)
        {
            const struct SlabMap *edge = get_slabmap_block(x+2*sx,y+2*sy);
            if (slabmap_block_invalid(edge) || edge->kind != SlbT_CLAIMED || slabmap_owner(edge) != p) continue;
        }
        if (!residence_dirt(min(x,px)+3*abs(sx),min(y,py)+3*abs(sy),
                max(x,px)-3*abs(sx),max(y,py)-3*abs(sy),missing)) continue;
        if (residence_dirt(px-2,py-2,px+2,py+2,missing)) return site;
    }
    return 0;
}

/* Preflight both room slots before touching the old dungeon. A contiguous
 * 3x3 needs one room structure, the new pedestal needs the other. */
static TbBool residence_portal_ready(int rooms)
{
    const int kind = get_id(room_desc,"ENTRANCE");
    if (kind <= 0 || !room_role_matches(kind,RoRoF_CrPoolSpawn) || W.portal_count >= WORLD_MAX_PORTALS ||
        game.synced_free_things_count < 64) return false;
    for (int i = 1; i < ROOMS_COUNT; i++)
        if (!(game.rooms[i].alloc_flags & RoF_Allocated) && --rooms == 0) return true;
    return false;
}

/* No special ownership rules. This is a normal, capturable entrance. */
static void residence_build_portal(PlayerNumber p, int x, int y, int site, struct WorldPortal *record)
{
    int dx,dy;
    world_coop_portal_offset(site,&dx,&dy);
    const int px = x+dx, py = y+dy;
    /* Same walkable rim as a new start. Leave the validated dirt between
     * the two rooms for the Keeper to dig through. */
    const RoomKind kind = (RoomKind)get_id(room_desc,"ENTRANCE");
    for (int j = -2; j <= 2; j++)
        for (int i = -2; i <= 2; i++)
        {
            const int tx = slab_subtile_center(px+i), ty = slab_subtile_center(py+j);
            if (abs(i)==2 || abs(j)==2)
                place_slab_type_on_map(SlbT_PATH,tx,ty,game.neutral_player_num,0);
            else
            {
                place_slab_type_on_map(SlbT_CLAIMED,tx,ty,p,0);
                increase_dungeon_area(p,1);
                place_room(p,kind,tx,ty);
            }
        }
    reveal_map_area(p,slab_subtile_center(px)-7,slab_subtile_center(px)+7,
        slab_subtile_center(py)-7,slab_subtile_center(py)+7);
    struct Room *room = slab_room_get(px,py);
    record->owner = record->last_owner = p;
    world_spawn_portal_set_main(p,room);
    get_players_num_dungeon(p)->max_creatures_attracted = world_rules_creature_cap_with(1);
}

static TbBool residence_find_site(MapSlabCoord *x, MapSlabCoord *y)
{
    for (int r = 12; r <= 30; r++)
        for (int a = -r; a < r; a++)
            for (int side = 0; side < 4; side++)
            {
                int dx = side == 0 ? r : side == 1 ? -a : side == 2 ? -r : a;
                int dy = side == 0 ? a : side == 1 ? r : side == 2 ? -a : -r;
                if (residence_site(*x+dx,*y+dy))
                {
                    *x += dx; *y += dy;
                    return true;
                }
            }
    return false;
}

static void residence_ruins(PlayerNumber p, MapSlabCoord x, MapSlabCoord y)
{
    const struct StructureList *list = get_list_for_thing_class(TCls_Trap);
    long guard = 0;
    for (ThingIndex i = list->index; i && guard++ < THINGS_COUNT; )
    {
        struct Thing *t = thing_get(i);
        if (!thing_exists(t)) break;
        i = t->next_of_class;
        if (t->owner == p) destroy_trap(t);
    }
    for (struct WorldPage *pg = wp_first(); pg; pg = pg->next)
    {
        for (int j = 0; j < WP_CHUNK_SLAB_CELLS; j++)
        {
            if (slabmap_owner(&pg->slab[j]) != p) continue;
            MapSlabCoord sx = pg->cx * WP_CHUNK_SLABS + j%WP_CHUNK_SLABS;
            MapSlabCoord sy = pg->cy * WP_CHUNK_SLABS + j/WP_CHUNK_SLABS;
            if (abs(sx-x) <= 2 && abs(sy-y) <= 2) continue;
            change_slab_owner_from_script(sx,sy,game.neutral_player_num);
        }
        wp_forget_player(pg,p);
    }
    list = get_list_for_thing_class(TCls_Object);
    guard = 0;
    for (ThingIndex i = list->index; i && guard++ < THINGS_COUNT; )
    {
        struct Thing *t = thing_get(i);
        if (!thing_exists(t)) break;
        i = t->next_of_class;
        if (t->owner == p && (abs(subtile_slab(t->mappos.x.stl.num)-x)>2 ||
            abs(subtile_slab(t->mappos.y.stl.num)-y)>2) && !thing_is_dragged_or_pulled(t))
            t->owner = game.neutral_player_num;
    }
    for (int i = 0; i < W.portal_count; i++)
        if (W.portals[i].owner == p) W.portals[i].owner = -1;
    for (int i = 0; i < W.stamp_count; i++)
        if (W.stamps[i].plyr == p) W.stamps[i].plyr = WORLD_STAMP_RETIRED;
    world_spawn_portal_reset(p);
    homes[p].check_portal = false;
    residence_clear_orders(p);
}

static PlayerNumber residence_moving = PLAYER_NONE;
TbBool world_relocating(PlayerNumber p)
{
    return residence_moving != PLAYER_NONE && residence_moving == p;
}

static struct WorldPortal *residence_register_portal(int x, int y, int site)
{
    int dx,dy;
    world_coop_portal_offset(site,&dx,&dy);
    return portal_add(world_slab_x_of(x+dx),world_slab_y_of(y+dy));
}

static TbBool residence_move(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, int site)
{
    struct Dungeon *d = get_players_num_dungeon(p);
    if (dungeon_invalid(d) || !thing_exists(get_player_soul_container(p)))
    {
        seat_notice(p,"Your Dungeon Heart is unavailable.");
        return false;
    }
    if (game.synced_free_things_count < 64)
    {
        seat_notice(p,"The world cannot create another Heart site yet.");
        return false;
    }
    if (!residence_site(x,y) || world_circle_at_engine_slab(x,y) > world_circles_breached(p))
    {
        seat_notice(p,"No safe site nearby.");
        return false;
    }
    struct FreeSeatJob job;
    if (!free_seat_prepare(p,true,&job))
    {
        seat_notice(p,"Your old territory could not be released.");
        return false;
    }
    struct WorldPortal *portal = site ? residence_register_portal(x,y,site) : NULL;
    if (site && !portal)
    {
        free_seat_finish(&job,false);
        seat_notice(p,"The world cannot create another Heart site yet.");
        return false;
    }
    uint16_t magic_had[POWER_TYPES_MAX];
    for (int k = 0; k < POWER_TYPES_MAX; k++) magic_had[k] = d->magic_level[k];
    const GoldAmount gold = d->total_money_owned;
    /* Take real hoards out before making the treasury neutral. Never
     * manufacture a second copy of gold under an abandoned room. */
    if (gold > 0 && take_money_from_dungeon(p,gold,true) != gold)
    {
        const GoldAmount taken = gold - d->total_money_owned;
        d->offmap_money_owned += taken;
        d->total_money_owned += taken;
        if (portal) W.portal_count--;
        free_seat_finish(&job,false);
        seat_notice(p,"Your gold could not be transferred.");
        return false;
    }
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++)
            place_slab_type_on_map(SlbT_CLAIMED,slab_subtile_center(x+dx),slab_subtile_center(y+dy),p,0);
    world_migrate_relocate(p,x,y);
    residence_moving = p;
    residence_ruins(p,x,y);
    residence_moving = PLAYER_NONE;
    free_seat_finish(&job,true);
    for (int k = 1; k < POWER_TYPES_MAX && k < game.conf.magic_conf.power_types_count; k++)
        for (int guard = 0; d->magic_level[k] < magic_had[k] && guard < 16; guard++)
            if (!add_power_to_player(k,p)) break;
    d->offmap_money_owned = d->total_money_owned = gold;
    memset(d->task_list,0,sizeof(d->task_list));
    d->highest_task_number = d->task_count = d->digger_stack_length = 0;
    d->digger_stack_update_turn = 0;
    d->total_area = 25;
    d->room_manage_area = 9;
    d->max_creatures_attracted = world_rules_creature_cap_with(0);
    if (portal) residence_build_portal(p,x,y,site,portal);
    reveal_map_area(p,slab_subtile_center(x)-10,slab_subtile_center(x)+10,
        slab_subtile_center(y)-10,slab_subtile_center(y)+10);
    game.world_social.heart_x[p] = d->essential_pos.x.val;
    game.world_social.heart_y[p] = d->essential_pos.y.val;
    residence_clear_camera(p);
    cameras_to_hearts(p);
    const NetUserId u = seat_online_user(p);
    if (u != INVALID_USER_ID && netstate_is_server()) netstate_server_request_keyframe(u);
    SYNCLOG("Co-op: keeper %d relocated to %d,%d", (int)p,(int)x,(int)y);
    return true;
}

static TbBool residence_online(PlayerNumber p)
{
    const NetUserId user = seat_online_user(p);
    return user != INVALID_USER_ID && !game.hh_members[user].leader && !game.hh_dungeon[p] &&
        world_player_is_human(p) && !world_seat_is_coop(p) && !world_dormant(p) && !homes[p].waking &&
        get_player(p)->victory_state == VicS_Undecided && thing_exists(get_player_soul_container(p));
}

#define INVITE_TURNS (20*120)
static TbBool residence_pair(PlayerNumber p, PlayerNumber q)
{
    return W.active && world_paged && netstate_is_server() && residence_shared() &&
        p != q && residence_online(p) && residence_online(q) &&
        world_social_friends(p,q) && players_are_mutual_allies(p,q);
}

/* Hibernation still uses residence_busy. A voluntary move abandons the old
 * land, so a raid, siege day or distant skirmish is not a reason to refuse.
 * Only a fight at the departing Heart or a transfer we cannot complete
 * safely can stop the mover. The inviting keeper stays where they are. */
static TbBool residence_near_heart(const struct Thing *t, const struct Thing *heart)
{
    const int dx = coord_slab(t->mappos.x.val) - coord_slab(heart->mappos.x.val);
    const int dy = coord_slab(t->mappos.y.val) - coord_slab(heart->mappos.y.val);
    return abs(dx) <= 6 && abs(dy) <= 6;
}

static const char *residence_move_blocker(PlayerNumber p)
{
    const uint32_t cooldown = residence_seconds("EK_RELOCATION_SECONDS",3600);
    if (homes[p].moved && (uint64_t)time(NULL) < homes[p].moved + cooldown)
        return "Relocation is cooling down.";
    const struct UserState *u = get_player_primary_user_state(get_player(p));
    const struct Dungeon *d = get_players_num_dungeon(p);
    const struct Thing *heart = get_player_soul_container(p);
    if (user_state_invalid(u) || dungeon_invalid(d) || !thing_exists(heart) || d->heart_destroy_state)
        return "Your Dungeon Heart is unavailable.";
    if (world_migrate_state(p) != WMig_None)
        return "Your Heart is already moving.";
    if (world_boss_player_away(p))
        return "Return from the World Boss fight first.";
    if (u->controlled_thing_idx)
        return "Leave possession before relocating.";
    if (d->num_things_in_hand)
        return "Empty your Hand before relocating.";

    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; i; )
    {
        const struct Thing *t = thing_get(i);
        if (!thing_exists(t) || ++guard > THINGS_COUNT)
            return "Cannot read the creature list.";
        i = t->next_of_class;
        const struct CreatureControl *cc = creature_control_get_from_thing(t);
        if (creature_control_invalid(cc))
            return "Cannot read the creature list.";
        if (flag_is_set(cc->creature_state_flags, TF2_Spectator)) continue;
        if (cc->combat_flags & (CmbtF_Melee | CmbtF_Ranged | CmbtF_ObjctFight | CmbtF_DoorFight))
        {
            const struct Thing *enemy = thing_get(cc->combat.battle_enemy_idx);
            if (thing_exists(enemy) && (t->owner == p || enemy->owner == p) &&
                (residence_near_heart(t,heart) || residence_near_heart(enemy,heart)))
                return "Combat near your Dungeon Heart prevents relocation.";
        }
        if (t->owner != p) continue;
        /* Never pull an Imp out of an expedition, duplicate a held unit
         * or revive a dying creature by resetting its state at the new site. */
        if (world_expedition_imp(t))
            return "Wait for your expedition to return.";
        if (creature_is_kept_in_custody(t))
            return "One of your creatures is captive.";
        if (thing_is_picked_up(t) || thing_is_dragged_or_pulled(t))
            return "One of your creatures is being carried.";
        if (creature_is_dying(t) || creature_is_being_unconscious(t))
            return "One of your creatures is unconscious or dying.";
        if (flag_is_set(t->alloc_flags,TAlF_IsControlled))
            return "Leave possession before relocating.";
    }
    return NULL;
}

static TbBool residence_can_move(PlayerNumber p)
{
    const char *reason = residence_move_blocker(p);
    if (!reason) return true;
    SYNCLOG("Co-op: keeper %d cannot relocate: %s",(int)p,reason);
    seat_notice(p,reason);
    return false;
}

void world_residence_request(PlayerNumber p, PlayerNumber q, int what)
{
    if (!residence_pair(p,q)) return;
    struct WorldSocial *s = &game.world_social;
    if (what == WSoA_Withdraw)
    {
        if (s->invite[q] == p+1) s->invite[q] = s->placement[q].host = 0;
        return;
    }
    if (what == WSoA_Decline)
    {
        if (s->invite[p] == q+1) s->invite[p] = s->placement[p].host = 0;
        return;
    }
    if (what == WSoA_Invite)
    {
        if (s->invite[q] || s->invite[p]) return;
        s->invite[q] = p+1;
        invitation_at[q] = game.play_gameturn;
        return;
    }
    if (what != WSoA_Relocate || s->invite[p] != q+1 || s->placement[p].host ||
        game.play_gameturn - invitation_at[p] >= INVITE_TURNS) return;
    if (!residence_can_move(p)) { s->invite[p] = 0; return; }
    /* Accept grants placement only. The old dungeon stays live until a
     * separate left click passes all validation again. */
    s->placement[p] = (struct WorldCoopPlacement){.host=(uint8_t)(q+1)};
    invitation_at[p] = game.play_gameturn;
}

/* 20-bit engine slab coordinates. The high byte above X binds a click
 * to its host. Bit 27 of Y requests a preview. Bits 20-24 select one of
 * the bounded Portal offsets, or zero for the initial suggestion. */
void world_residence_place(PlayerNumber p, uint32_t packed_x, uint32_t packed_y)
{
    if (p < 0 || p >= PLAYERS_COUNT || (packed_y & ~0x09FFFFFFu)) return;
    struct WorldSocial *s = &game.world_social;
    struct WorldCoopPlacement *place = &s->placement[p];
    const int host = (int)(packed_x >> 20);
    if (!host || host != place->host || host != s->invite[p] ||
        game.play_gameturn - invitation_at[p] >= INVITE_TURNS || !residence_pair(p,host-1)) return;
    const MapSlabCoord x = packed_x & 0xFFFFFu, y = packed_y & 0xFFFFFu;
    if (place->x != (uint32_t)x || place->y != (uint32_t)y)
        pointed_at[p] = game.play_gameturn;
    const int requested = (packed_y >> 20) & 31;
    place->x = x;
    place->y = y;
    /* Echo the choice even when checking or blocked. The picker can then
     * distinguish a delayed reply at the same Heart from its current choice. */
    place->portal = requested <= WORLD_COOP_PORTAL_OPTIONS ? requested : 0;
    place->status = WCoop_Blocked;
    if (requested > WORLD_COOP_PORTAL_OPTIONS) return;
    if (x < 2 || y < 2 || x >= WP_PAGED_TILES-2 || y >= WP_PAGED_TILES-2 ||
        world_circle_at_engine_slab(x,y) > world_circles_breached(p)) return;
    for (int dy = -2; dy <= 2; dy += 4)
        for (int dx = -2; dx <= 2; dx += 4)
            if (!world_slab_loaded(x+dx,y+dy))
            {
                place->status = WCoop_Checking;
                return; /* a click is never queued for a later automatic move */
            }
    if (!residence_site(x,y) || !residence_portal_ready(2)) return;
    TbBool missing = false;
    const int site = residence_portal_site(p,x,y,requested,false,&missing);
    if (!site)
    {
        if (missing) place->status = WCoop_Checking;
        return;
    }
    place->portal = site;
    place->status = WCoop_Valid;
    if ((packed_y & 0x08000000u) || requested != site) return;
    if (!residence_can_move(p)) return;
    if (!residence_move(p,x,y,site))
    {
        place->status = WCoop_Blocked;
        return;
    }
    /* The old raiding party must not pursue the Heart across the world. */
    world_raids_player_retreat(p);
    homes[p].moved = (uint64_t)time(NULL);
    s->invite[p] = place->host = 0;
    for (int i = 0; i < PLAYERS_MAX; i++)
        if (s->invite[i] == p+1) s->invite[i] = s->placement[i].host = 0;
    seat_notice(p,"The Soul Container is in its new home.");
}

/* Keep allocations bounded even for a keeper with many remote claims.
 * Only frozen pages are eligible. Live pages and their old snapshots are
 * left alone. Failed writes leave the original allocation in place. */
static void residence_archive(PlayerNumber p, uint64_t now)
{
    struct Residence *h = &homes[p];
    if (h->spill > now) return;
    h->spill = now+60;
    struct ChunkSlot *batch[128];
    uint32_t count = 0, size = 0;
    for (uint32_t i = 0; i < h->count; i++)
    {
        const int x = h->keys[i].x, y = h->keys[i].y;
        if (wp_page(engine_chunk_of(x),engine_chunk_of(y))) continue;
        struct ChunkSlot *s = table_find(&W.store,x,y);
        if (!s || !s->data || !s->len || s->archive) continue;
        if (count == 128 || s->len > 8*1024*1024u-size) { h->spill = now+1; break; }
        batch[count++] = s;
        size += s->len;
    }
    if (!count) { h->spill = now+2; return; }
    uint8_t *bytes = malloc(size);
    if (!bytes) return;
    uint32_t cursor = 0;
    for (uint32_t k = 0; k < count; k++)
    {
        memcpy(bytes+cursor,batch[k]->data,batch[k]->len);
        cursor += batch[k]->len;
    }
    struct WorldArchive *a = world_archive_create(bytes,size);
    free(bytes);
    if (!a) { WARNLOG("Co-op: keeping %u cold chunks in memory",count); return; }
    cursor = 0;
    for (uint32_t k = 0; k < count; k++)
    {
        struct ChunkSlot *s = batch[k];
        free(s->data);
        s->data = world_archive_retain(a,cursor);
        s->archive = a;
        cursor += s->len;
    }
    world_archive_release(a);
    SYNCLOG("Co-op: keeper %d archived %u frozen chunks (%u bytes)",(int)p,count,size);
}

/* An expired keeper gets a small dormant start in unused country. Keep
 * every old page reserved until the complete roster can move together.
 * Reclaim at most one dungeon at once, never competing for every seat. */
static void residence_reclaim(PlayerNumber p, uint64_t now)
{
    struct Residence *h = &homes[p];
    if (h->released || (!h->reclaim && now < h->retry)) return;
    if (!h->reclaim)
    {
        for (int i = 0; i < PLAYERS_COUNT; i++) if (homes[i].reclaim) return;
        h->reclaim = true;
        h->retry = now+120;
    }
    TbBool ready = thing_exists(find_players_dungeon_heart(p));
    for (uint32_t i = 0; ready && i < h->count; i++)
        ready = wp_page(engine_chunk_of(h->keys[i].x),engine_chunk_of(h->keys[i].y)) != NULL;
    if (!ready && now < h->retry) return;
    h->reclaim = false;
    h->retry = now+3600;
    if (!ready || residence_busy(p)) return;
    int64_t dx, dy;
    if (W.stamp_count >= WORLD_MAX_STAMPS || !choose_seat_offset(p,&dx,&dy)) return;
    struct WgStructRef start;
    wg_start_ref(W.gen,&start);
    const int64_t x = start.heart_x+dx, y = start.heart_y+dy;
    /* Count the new home for spacing and difficulty without stamping
     * a duplicate starter dungeon (or a free Portal) on this land. */
    W.stamps[W.stamp_count++] = (struct WorldStamp){WORLD_STAMP_WIPED,dx,dy};
    world_load_chunks_round_world(x,y,1);
    struct ResidenceKey *keys = calloc((size_t)wp_count()+1,sizeof(*keys));
    MapSlabCoord sx = engine_slab_x(x), sy = engine_slab_y(y);
    if (!keys || !residence_find_site(&sx,&sy) || !residence_move(p,sx,sy,0))
    {
        free(keys);
        W.stamp_count--;
        return;
    }
    struct Thing *heart = find_players_dungeon_heart(p);
    if (!thing_exists(heart)) { free(keys); return; }
    residence_sleep(p,heart,keys);
    h->released = true;
    h->spill = now+15;
    SYNCLOG("Co-op: keeper %d released old territory and retained a dormant start",(int)p);
}

/* Test the same SLP1 bytes that world_extras_write/read handle. */
TbBool world_test_sleep_save(PlayerNumber p)
{
    if (!world_ruletest_on() || !world_dormant(p)) return false;
    const size_t size = residence_size();
    uint8_t *data = malloc(size);
    if (!data) return false;
    residence_save(data);
    residence_reset();
    const TbBool ok = residence_load(data,size) && world_dormant(p) && residence_size() == size;
    free(data);
    return ok;
}

TbBool world_test_release(PlayerNumber p)
{
    if (!world_ruletest_on() || p < 0 || p >= PLAYERS_COUNT || !homes[p].asleep) return false;
    if (!homes[p].released) homes[p].left = 1;
    return homes[p].released;
}

TbBool world_test_archived(PlayerNumber p)
{
    if (!world_ruletest_on() || p < 0 || p >= PLAYERS_COUNT || !homes[p].asleep) return false;
    const struct Residence *h = &homes[p];
    const struct ChunkSlot *s = table_find(&W.store,floor_div(h->hx,WG_CHUNK),floor_div(h->hy,WG_CHUNK));
    return s && s->archive;
}

/* Saves from before co-op granted an entrance have a move timestamp but
 * no main Portal record. Losing a real Portal retains its FPO1 record, so
 * loading a save after a capture must never grant a replacement. */
static void residence_check_legacy_portal(PlayerNumber p)
{
    if (!residence_online(p) || world_migrate_state(p) != WMig_None) return;
    homes[p].check_portal = false;
    if (spawn_portal[p].state || player_has_room_of_role(p,RoRoF_CrPoolSpawn)) return;
    for (int i = 0; i < W.portal_count; i++)
        if (W.portals[i].owner == p) return; /* includes frozen rooms */
    const struct Thing *heart = get_player_soul_container(p);
    const int x = subtile_slab(heart->mappos.x.stl.num), y = subtile_slab(heart->mappos.y.stl.num);
    TbBool missing = false;
    const int site = residence_portal_site(p,x,y,0,true,&missing);
    if (!site)
    {
        homes[p].check_portal = missing; /* wait for normal Heart streaming */
        return;
    }
    if (!residence_portal_ready(1)) return;
    struct WorldPortal *portal = residence_register_portal(x,y,site);
    if (portal) residence_build_portal(p,x,y,site,portal);
}

static void residence_turn(void)
{
    if (!netstate_is_server() || !world_paged || !residence_shared() || game.play_gameturn % 20) return;
    const uint64_t now = (uint64_t)time(NULL);
    const uint32_t grace = residence_seconds("EK_HIBERNATE_SECONDS",600);
    for (int p = 0; p < PLAYERS_COUNT; p++)
    {
        struct Residence *h = &homes[p];
        if (game.world_social.invite[p] && (game.play_gameturn - invitation_at[p] >= INVITE_TURNS ||
            !residence_pair(p,game.world_social.invite[p]-1)))
            game.world_social.invite[p] = game.world_social.placement[p].host = 0;
        if (!world_player_is_human(p) || world_seat_is_coop(p) || world_seat_deleted(p)) continue;
        if (!player_is_placeholder(get_player(p)))
        {
            if (h->left) world_residence_return(p);
            if (h->check_portal) residence_check_legacy_portal(p);
            continue;
        }
        if (h->waking || get_player(p)->victory_state != VicS_Undecided || !world_seat_token(p)) continue;
        if (!h->left) h->left = now; /* pre-SLP1 save, never start a caretaker on load */
        if (h->asleep)
        {
            const uint32_t archive = residence_seconds("EK_ARCHIVE_SECONDS",7*86400);
            const uint32_t release = residence_seconds("EK_RELEASE_SECONDS",30*86400);
            if (release && now >= h->left+release && !h->released)
                residence_reclaim(p,now);
            if (archive && !h->reclaim && now >= h->left+archive)
                residence_archive(p,now);
            continue;
        }
        if (now < h->left+grace) continue;
        struct Thing *heart = find_players_dungeon_heart(p);
        if (thing_exists(heart) && !residence_busy(p)) residence_sleep(p,heart,NULL);
    }
}
