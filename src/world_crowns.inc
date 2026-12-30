/* War of the Five Crowns. Included by world_setpiece.c. The ONCE site's
 * unscripted SPS1 flags store roles, never transient world player slots. */
enum CrownFlag { CrF_Fallen, CrF_Pair, CrF_Used, CrF_Day };
enum { CrownRadius = 30 };
static const int crown_order[5] = {1, 2, 3, 8, 6};

static int crown_role(int colour)
{
    for (int i = 0; i < 5; ++i)
        if (crown_order[i] == colour) return i;
    return -1;
}

int world_crown_colour(PlayerNumber p)
{
    return (p >= 0) && (p < PLAYERS_MAX) && world_endless_active() ? crown_colour[p] : 0;
}

static void crown_end_alliances(PlayerNumber p)
{
    if (!world_crown_colour(p)) return;
    for (PlayerNumber q = 0; q < PLAYERS_COUNT; ++q)
        if (q != p && world_crown_colour(q))
        {
            set_ally_with_player(p, q, false);
            set_ally_with_player(q, p, false);
        }
}

void world_crown_release(PlayerNumber p)
{
    if (!world_crown_colour(p)) return;
    crown_end_alliances(p);
    crown_colour[p] = 0;
}

void world_crown_bind(PlayerNumber p, int64_t hx, int64_t hy)
{
    if (crown_index < 0 || p < 0 || p >= PLAYERS_MAX) return;
    const struct SpState *st = &sp_states[crown_index];
    for (int i = 0; i < 5; ++i)
    {
        const struct SpKeeper *k = &crown_map->keepers[i];
        if (st->x0 + k->hx == hx && st->y0 + k->hy == hy)
            crown_colour[p] = k->player;
    }
}

void world_crown_fallen(PlayerNumber p)
{
    const int r = crown_role(world_crown_colour(p));
    if (r < 0 || crown_index < 0) return;
    struct SpState *st = &sp_states[crown_index];
    if (!st->run) st->run = calloc(1, sizeof(*st->run));
    if (st->run) st->run->flags[0][CrF_Fallen] |= 1 << r;
    /* Preserve the authored colour through the death animation. */
    crown_end_alliances(p);
}

TbBool world_crown_awake(PlayerNumber p)
{
    return world_crown_colour(p) && crown_ready;
}

static int crown_keep(PlayerNumber p)
{
    const int colour = world_crown_colour(p);
    if (colour && crown_map)
        for (int i = 0; i < 5; ++i)
            if (crown_map->keepers[i].player == colour) return i;
    return -1;
}

TbBool world_crown_ground(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, TbBool mining)
{
    const int i = crown_keep(p);
    if (i < 0) return false;
    const struct SpState *st = &sp_states[crown_index];
    int64_t wx, wy;
    world_slab_to_world(x, y, &wx, &wy);
    wx -= st->x0;
    wy -= st->y0;
    if (wx < 0 || wy < 0 || wx >= 300 || wy >= 300) return false;
    if (mining)
    {
        const struct SpKeeper *k = &crown_map->keepers[i];
        return wx >= k->hx-1 && wx <= k->hx+1 && wy == k->hy + (k->hy < 150 ? -12 : 12)
            && get_slabmap_block(x,y)->kind == SlbT_GEMS;
    }
    if (crown_map->owner[wy*300+wx] == SPO_Keeper0+i) return true;
    const int dx = (int)wx-150, dy = (int)wy-150;
    return dx*dx+dy*dy <= CrownRadius*CrownRadius && (abs(dx) > 1 || abs(dy) > 1);
}

static struct Coord3d crown_pos(MapSlabCoord x, MapSlabCoord y)
{
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(slab_subtile_center(x));
    pos.y.val = subtile_coord_center(slab_subtile_center(y));
    pos.z.val = get_floor_height_at(&pos);
    return pos;
}

/* Use the actual temple and sacrifice states, including the ordinary recipe,
 * reward level, creature cost and animations. Never take captives or fighters. */
static void crown_temple(PlayerNumber p, MapSlabCoord x, MapSlabCoord y)
{
    const struct SlabMap *slb = get_slabmap_block(x,y);
    if (slb->kind != SlbT_TEMPLE || slabmap_owner(slb) != p ||
        !subtile_has_sacrificial_on_top(slab_subtile_center(x), slab_subtile_center(y))) return;
    static const char *const kinds[] = {"TROLL", "BILE_DEMON", "DARK_MISTRESS"};
    struct Thing *offer[3] = {NULL};
    const struct Dungeon *d = get_players_num_dungeon(p);
    int limit = CREATURES_COUNT;
    for (ThingIndex n = d->creatr_list_start; n && --limit > 0;)
    {
        struct Thing *t = thing_get(n);
        struct CreatureControl *cc = creature_control_get_from_thing(t);
        if (creature_control_invalid(cc)) return;
        n = cc->players_next_creature_idx;
        if (creature_is_being_sacrificed(t) || t->active_state == CrSt_CreatureSacrifice) return;
        if (t->owner != p || t->health <= 0 || cc->combat_flags || thing_is_picked_up(t) ||
            creature_is_kept_in_custody(t) || creature_is_being_unconscious(t) || creature_is_dying(t)) continue;
        for (int j = 0; j < 3; ++j)
            if (!offer[j] && t->model == get_id(creature_desc, kinds[j])) offer[j] = t;
    }
    if (!offer[0] || !offer[1] || !offer[2]) return;
    struct Coord3d pos = crown_pos(x,y);
    for (int j = 0; j < 3; ++j)
    {
        struct Thing *t = offer[j];
        pos.z.val = get_thing_height_at(t, &pos);
        move_thing_in_map(t, &pos);
        initialise_thing_state(t, CrSt_CreatureSacrifice);
    }
}

TbBool world_crown_work(PlayerNumber p, struct Coord3d *rally)
{
    const int i = crown_keep(p);
    if (i < 0 || !crown_ready) return false;
    const struct SpKeeper *k = &crown_map->keepers[i];
    const struct SpState *st = &sp_states[crown_index];
    MapSlabCoord x, y;
    for (int j = -1; j <= 1; ++j)
        if (world_engine_slab(st->x0+k->hx+j, st->y0+k->hy+(k->hy < 150 ? -12 : 12), &x, &y) &&
            find_from_task_list_by_slab(p,x,y) < 0)
            tag_blocks_for_digging_in_area(slab_subtile_center(x), slab_subtile_center(y), p);
    if (world_engine_slab(st->x0+k->hx+(k->hx > 150 ? -4 : 4), st->y0+k->hy+(k->hy < 150 ? 9 : -9), &x, &y))
        crown_temple(p,x,y);
    if (world_day_number()%3 == 0 || !world_engine_slab(st->x0+150, st->y0+144, &x, &y)) return false;
    *rally = crown_pos(x,y);
    return true;
}

/* Persist the intended heart by colour in the same byte used by siege camps.
 * Conversion transfers the creature to its new keeper's normal AI. */
PlayerNumber world_crown_target(const struct Thing *t, PlayerNumber fallback)
{
    if (thing_is_invalid(t) || t->owner != PLAYER_GOOD || t->class_id != TCls_Creature) return fallback;
    const struct CreatureControl *cc = creature_control_get_from_thing(t);
    if (creature_control_invalid(cc)) return fallback;
    const int r = (int)cc->party.original_objective - CROWN_RAIDER;
    if (r < 0 || r >= 5) return fallback;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; ++p)
        if (world_crown_colour(p) == crown_order[r] && get_player(p)->victory_state != VicS_LostLevel) return p;
    return -1;
}

static void crown_party(MapSlabCoord x, MapSlabCoord y, PlayerNumber target)
{
    static const char *const party[] = {"GIANT", "KNIGHT", "WITCH", "ARCHER", "DROW"};
    static const int dx[] = {0,1,0,-1,0}, dy[] = {0,0,1,0,-1};
    for (int i = 0; i < 5; ++i)
    {
        struct Coord3d pos = crown_pos(x+dx[i],y+dy[i]);
        struct Thing *cr = create_creature(&pos, get_id(creature_desc, party[i]), PLAYER_GOOD);
        if (!thing_exists(cr)) continue;
        init_creature_level(cr, world_circles_level_at_slab(x,y,10,NULL)-1);
        struct CreatureControl *cc = creature_control_get_from_thing(cr);
        cc->party.objective = CHeroTsk_SnipeDnHeart;
        cc->party.original_objective = CROWN_RAIDER + crown_role(world_crown_colour(target));
        cc->party.target_plyr_idx = target;
    }
}

static void crown_shield(const struct SpState *st, TbBool locked)
{
    MapSlabCoord x, y;
    if (!world_engine_slab(st->x0+150, st->y0+150, &x, &y)) return;
    const ThingModel m = get_id(object_desc,"STATUE2");
    struct Thing *t = get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(x),slab_subtile_center(y),m,game.neutral_player_num);
    if (!locked)
    {
        if (thing_exists(t)) delete_thing_structure(t,0);
        return;
    }
    if (!thing_exists(t))
    {
        struct Coord3d pos = crown_pos(x,y);
        t = create_object(&pos, m, game.neutral_player_num, -1);
        if (!thing_exists(t)) return;
    }
    t->sprite_size = 1;
    t->movement_flags |= TMvF_Immobile;
    t->flags |= TAF_HeartShield;
}

static void crown_truces(int32_t *f, const PlayerNumber seats[5], TbBool inside)
{
    if (!inside) f[CrF_Pair] = f[CrF_Used] = 0;
    if (f[CrF_Pair] & f[CrF_Fallen]) f[CrF_Pair] = 0;
    if (inside && !f[CrF_Pair] && f[CrF_Used] < 2)
    {
        int first = 0;
        for (int i = 0; i < 5; ++i)
        {
            if (f[CrF_Fallen] & (1 << i)) continue;
            if (first)
            {
                f[CrF_Pair] = first | (1 << i);
                ++f[CrF_Used];
                break;
            }
            first = 1 << i;
        }
    }
    const TbBool rest = world_day_number()%3 == 0;
    for (int i = 0; i < 5; ++i)
        for (int j = i+1; j < 5; ++j)
        {
            if (seats[i] < 0 || seats[j] < 0) continue;
            const TbBool ally = rest || f[CrF_Pair] == ((1 << i) | (1 << j));
            set_ally_with_player(seats[i], seats[j], ally);
            set_ally_with_player(seats[j], seats[i], ally);
        }
}

static void crown_turn(struct SpState *st, const struct SpPiece *map)
{
    int32_t *f = st->run->flags[0];
    TbBool inside = false;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    int limit = (int)list->count+1;
    for (ThingIndex id = list->index; id && --limit >= 0;)
    {
        struct Thing *t = thing_get(id);
        if (thing_is_invalid(t)) break;
        id = t->next_of_class;
        if (t->health <= 0 || thing_is_picked_up(t) || creature_is_kept_in_custody(t) || creature_is_dying(t)) continue;
        const MapSlabCoord x = subtile_slab(t->mappos.x.stl.num), y = subtile_slab(t->mappos.y.stl.num);
        /* Pursuit and wandering must not carry a garrison down a foreign spoke.
         * The shared island and the whole of its own approach stay contestable. */
        if (world_crown_colour(t->owner) && !creature_is_being_unconscious(t) &&
            !creature_is_being_dropped(t) && !world_crown_ground(t->owner,x,y,false))
        {
            int64_t wx, wy;
            world_slab_to_world(x,y,&wx,&wy);
            const int64_t dx = wx-st->x0-150, dy = wy-st->y0-150;
            if (dx*dx+dy*dy > (CrownRadius+1)*(CrownRadius+1))
            {
                struct Thing *home = find_players_dungeon_heart(t->owner);
                if (thing_exists(home))
                {
                    set_start_state(t);
                    move_thing_in_map(t,&home->mappos);
                }
            }
        }
        if (world_player_is_human(t->owner) && get_player(t->owner)->victory_state != VicS_LostLevel)
        {
            int64_t wx, wy;
            world_slab_to_world(x,y,&wx,&wy);
            if (world_crown_reserved(wx,wy,24)) crown_near = true;
            if (wx >= st->x0 && wy >= st->y0 && wx < st->x0+300 && wy < st->y0+300) inside = true;
        }
    }
    PlayerNumber seats[5] = {-1,-1,-1,-1,-1};
    /* Arriving at an entrance can load one wing well before the others.
     * Wait for all five rosters before replacing Imps or comparing strength. */
    crown_ready = crown_near && sp_hero_box_loaded(st,30,30,282,282);
    TbBool ready = crown_ready;
    for (int i = 0; i < 5; ++i)
    {
        const struct SpKeeper *k = &map->keepers[i];
        const int r = crown_role(k->player);
        if (r < 0 || (f[CrF_Fallen] & (1 << r))) continue;
        const PlayerNumber p = sp_keeper_player(st, map, i);
        struct WorldKeeperInfo info;
        if (p < 0 || !world_keeper_of_player(p, &info) || !info.set_up ||
            info.heart_x != st->x0+k->hx || info.heart_y != st->y0+k->hy)
        {
            ready = false;
            continue;
        }
        if (!world_crown_colour(p))
        {
            world_crown_bind(p, info.heart_x, info.heart_y);
            world_progress_keeper_set_up(p);
        }
        seats[r] = p;
    }
    crown_truces(f,seats,inside);
    crown_shield(st, f[CrF_Fallen] != 31);
    if (f[CrF_Fallen] == 31) world_seek_conquer(8);
    const int day = world_day_number();
    PlayerNumber target = -1;
    if (ready && f[CrF_Day] != day)
    {
        double best = -1;
        for (int i = 0; i < 5; ++i)
        {
            if (seats[i] < 0) continue;
            struct WorldArmy army;
            world_threat_equipped_army(seats[i], &army);
            if (army.power > best)
            {
                best = army.power;
                target = seats[i];
            }
        }
    }
    MapSlabCoord gx[5], gy[5];
    for (int i = 0; i < 5; ++i)
    {
        const struct SpScriptPoint *g = &map->gates[i];
        const int unit = COORD_PER_STL*STL_PER_SLB;
        if (!world_engine_slab(st->x0+g->x/unit, st->y0+g->y/unit, &gx[i], &gy[i]))
        {
            ready = false;
            continue;
        }
        if (f[CrF_Fallen] & (1 << (g->num-1)))
        {
            struct Thing *gate = get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(gx[i]),
                slab_subtile_center(gy[i]),get_id(object_desc,"HERO_GATE"),-1);
            if (thing_exists(gate)) delete_thing_structure(gate,0);
        }
    }
    if (ready && target >= 0)
    {
        for (int i = 0; i < 5; ++i)
            if (!(f[CrF_Fallen] & (1 << (map->gates[i].num-1)))) crown_party(gx[i],gy[i],target);
        f[CrF_Day] = day;
    }
}
