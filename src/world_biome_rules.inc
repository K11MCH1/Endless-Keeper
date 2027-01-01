/* Endless world generator 12. Probe the player-visible states of real
 * creatures, including a map-authored water trap and a roaming pack. */
static int rt_ground_gems(TbBool stranded)
{
    int n=0;
    const struct StructureList *list=get_list_for_thing_class(TCls_Object);
    for (ThingIndex i=list->index; i; i=thing_get(i)->next_of_class)
    {
        struct Thing *gem=thing_get(i);
        if (world_keepsake_gem_grade(gem)>0 && (!stranded ||
            forest_grass_slab(subtile_slab(gem->mappos.x.stl.num),subtile_slab(gem->mappos.y.stl.num))))
            ++n;
    }
    return n;
}

static void rt_pack_loot(MapSlabCoord x, MapSlabCoord y)
{
    int early=0, drops=0, owned=0, pairs=0, stranded=rt_ground_gems(true);
    for (int i=0; i<16; ++i)
    {
        uint32_t pack=0;
        struct Thing *a=world_wild_test_member("BUG",x,y,&pack);
        struct Thing *b=world_wild_test_member("BUG",x+1,y,&pack);
        if (!thing_exists(a) || !thing_exists(b)) break;
        int before=rt_ground_gems(false);
        kill_creature(a,INVALID_THING,-1,CrDed_NoEffects|CrDed_NoUnconscious);
        int mid=rt_ground_gems(false);
        early+=mid-before;
        kill_creature(b,INVALID_THING,-1,CrDed_NoEffects|CrDed_NoUnconscious);
        const int added=rt_ground_gems(false)-mid;
        drops+=added;
        if (added>0) {
            struct Thing *gem=thing_get(get_list_for_thing_class(TCls_Object)->index);
            if (thing_exists(gem) && gem->owner==PLAYER0 && world_reward_owner(gem)==PLAYER0)
                owned+=added;
        }
        ++pairs;
    }
    rt_check("pack_owner",owned==drops && drops>0,"%d/%d gems assigned to the pack target",owned,drops);
    rt_check("pack_loot",pairs==16 && !early && drops>0 && drops<16 && rt_ground_gems(true)==stranded,
        "%d pairs, %d early gems, %d final gems",pairs,early,drops);
}

static void rt_ambush_server(void)
{
    const int turn=game.play_gameturn-120;
    static MapSlabCoord x,y;
    static ThingIndex elf,fish,marker;
    static int dropped;
    PlayerNumber h=rt_human();
    if (turn<0 || h<0) return;
    if (turn==0) {
        /* Natural, untouched pages in seed 7, separate from the controlled
         * encounter below. Inspect real terrain after the overlays ran. */
        const int ax[]={488,-312}, ay[]={456,376};
        int pines=0, wet=0, caves=0, wrong=0, approaches=0, blocked=0, grass_slabs=0;
        const TbBool forest_roads = world_gen_version() >= WG_FOREST_ROADS_VERSION;
        for (int i=0; i<2; ++i) {
            world_load_chunks_round_world(ax[i],ay[i],1);
            for (int dy=-8; dy<8; dy++)
                for (int dx=-8; dx<8; dx++) {
                    MapSlabCoord u,v;
                    if (!world_engine_slab(ax[i]+dx,ay[i]+dy,&u,&v)) continue;
                    if (world_biome_at_engine_slab(u,v)==WgB_DarkForest) {
                        pines+=world_wild_perch(u,v);
                        if (get_slabmap_block(u,v)->kind==SlbT_PATH)
                        {
                            const unsigned char ext = *slab_ext_ptr(get_slab_number(u,v));
                            if (forest_roads)
                            {
                                if (ext & SLAB_EXT_FOREST_PATH)
                                {
                                    approaches++;
                                    blocked += forest_grass_slab(u,v);
                                }
                                else
                                {
                                    grass_slabs += forest_grass_slab(u,v);
                                }
                            }
                            else if (dx==-8 || dx==7 || dy==-8 || dy==7 ||
                                get_slabmap_block(u-1,v)->kind==SlbT_EARTH ||
                                get_slabmap_block(u+1,v)->kind==SlbT_EARTH ||
                                get_slabmap_block(u,v-1)->kind==SlbT_EARTH ||
                                get_slabmap_block(u,v+1)->kind==SlbT_EARTH)
                            {
                                approaches++;
                                blocked+=forest_grass_slab(u,v);
                            }
                        }
                        wet+=get_slabmap_block(u,v)->kind==SlbT_WATER;
                        wrong+=world_wild_cave(u,v);
                    } else if (world_wild_cave(u,v)) {
                        caves++;
                        wrong+=world_circle_at_engine_slab(u,v)<2;
                    }
                }
        }
        rt_check("paths",approaches>0 && !blocked && (!forest_roads || grass_slabs>0),
            "%d forest paths, %d grassy, %d grass slabs",approaches,blocked,grass_slabs);
        rt_check("habitats",pines>0 && wet>0 && caves>0 && !wrong,
            "natural pines %d forest water %d cave slabs %d invalid %d",pines,wet,caves,wrong);
        if (!rt_heart_slab(h,&x,&y)) return;
        y+=12;
        int found=0;
        for (int j=0; j<5 && !found; ++j)
            for (int i=-8; i<=6; i++)
                if (forest_kind(slab_subtile(x+i,0),slab_subtile(y+j,0))==2) {
                    x+=i;
                    y+=j;
                    found=1;
                    break;
                }
        PlayerNumber n=game.neutral_player_num;
        for (int j=-1; j<=1; j++)
            for (int i=-2; i<=10; i++)
                rt_slab(n,x+i,y+j,i>=5 ? SlbT_WATER : SlbT_PATH);
        *slab_ext_ptr(get_slab_number(x,y))=wg_biome_texture(WgB_DarkForest);
        rt_pack_loot(x-1,y);
        uint32_t pack=0;
        struct Thing *a=world_wild_test_member("FOREST_ELF",x,y,&pack);
        struct Thing *b=world_wild_test_member("SAHUAGIN",x+6,y,&(uint32_t){0});
        struct Thing *c=world_wild_test_member("EARTH_ELEMENTAL",x+3,y,&(uint32_t){0});
        int k=get_id(trap_desc,"SAHUAGIN_TRAP");
        if (!thing_exists(a) || !thing_exists(b) || !thing_exists(c) || k<=0) {
            rt_check("packs",false,"Missing creature or water trap config, trap %d",k);
            rt_done();
            return;
        }
        elf=a->index;
        fish=b->index;
        rt_check("packs",world_wild_creature(a) && world_wild_creature(b) && world_wild_creature(c) &&
            forest_perch(x,y) && forest_elf_shadow_strength(slab_subtile(x,0),slab_subtile(y,0))==100,
            "wild archer %d hunter %d elemental %d at pine %d",elf,fish,c->index,forest_perch(x,y));
        make_creature_unconscious(c);
        rt_check("custody",!creature_is_being_unconscious(c) && !creature_arrived_at_prison(c) &&
            !at_torture_room(c) && !creature_is_kept_in_custody(c),"elemental refused capture and torture");
        struct Coord3d pos=b->mappos;
        pos.x.val=subtile_coord_center(slab_subtile_center(x+9));
        pos.y.val=subtile_coord_center(slab_subtile_center(y));
        struct Thing *t=create_trap(&pos,k,PLAYER_GOOD);
        marker=thing_exists(t)?t->index:0;
    }
    struct Thing *a=thing_get(elf), *b=thing_get(fish);
    if (turn==8) {
        struct Thing *m=rt_find_creature(PLAYER_GOOD,"SAHUAGIN",1);
        rt_check("marker",marker && thing_exists(m) && creature_is_submerged(m) &&
            coord_slab(m->mappos.x.val)==x+9 && !rt_trapdoor_at(TCls_Trap,x+9,y),
            "Unearth marker %d converted on water",marker);
        rt_check("under",thing_exists(b) && creature_is_submerged(b) && (b->flags & TAF_WaterAmbush) &&
            creature_submerge_untouchable(b),"wild Sahuagin waits underwater");
        rt_check("hidden",thing_exists(a) && creature_submerge_untouchable(a) && (a->flags & TAF_Perched) &&
            !apply_damage_to_thing(a,10,h),"Forest Elf waits above the path");
        struct Coord3d pos={0};
        pos.x.val=subtile_coord_center(slab_subtile_center(x-1));
        pos.y.val=subtile_coord_center(slab_subtile_center(y));
        pos.z.val=get_floor_height_at(&pos);
        create_creature(&pos,get_id(creature_desc,"ORC"),h);
    }
    if (turn>8 && thing_exists(a) && creature_is_being_dropped(a)) dropped++;
    if (turn==45) {
        rt_check("drop",dropped && thing_exists(a) && !(a->flags & TAF_Perched) &&
            !forest_elf_shadow_strength(slab_subtile(x,0),slab_subtile(y,0)),
            "archer dropped for %d turns, one trigger",dropped);
        rt_done();
    }
}

/* Inspect the loaded slabs rather than the proposed texture array. Only
 * inspect the Black keeper and the Bloody Pool around its Heart. */
static void rt_castle_materials(PlayerNumber owner,const struct WorldKeeperInfo *info)
{
    int rooms=0,halls=0,inner=0,heart=0,pool=0,wrong=0;
    for (int j=-125;j<=125;j++)
        for (int i=-125;i<=125;i++)
        {
            MapSlabCoord x,y;
            if (!world_engine_slab(info->heart_x+i,info->heart_y+j,&x,&y)) continue;
            const struct SlabMap *s=get_slabmap_block(x,y);
            const int tex=(*slab_ext_ptr(get_slab_number(x,y))) & 0x1F;
            if (s->kind==SlbT_WATER && abs(i)<=5 && abs(j)<=5)
            {
                pool+=tex==BLOODY_POOL_SET;
                wrong+=tex!=BLOODY_POOL_SET;
            }
            if (slabmap_owner(s)!=owner) continue;
            if (s->kind==SlbT_DUNGHEART) { ++heart; wrong+=tex!=13; }
            else if (s->kind==SlbT_CLAIMED)
            {
                halls+=tex==11;
                inner+=tex==13;
                wrong+=tex!=11 && tex!=13;
            }
            else if (s->kind==SlbT_TREASURE || s->kind==SlbT_BARRACKS || s->kind==SlbT_TRAINING ||
                     s->kind==SlbT_GRAVEYARD || s->kind==SlbT_LIBRARY || s->kind==SlbT_LAIR)
            {
                ++rooms;
                wrong+=tex!=5;
            }
            else if (s->kind==SlbT_WALLDRAPE) wrong+=tex!=13;
            else if (s->kind==SlbT_WALLTORCH) wrong+=tex!=5;
            else wrong+=tex==BLOODY_POOL_SET;
        }
    rt_check("materials",rooms && halls && inner && heart==9 && pool && !wrong,
        "rooms %d, outer %d, inner %d, Heart %d, blood %d, wrong pack %d",rooms,halls,inner,heart,pool,wrong);
}

static void rt_castle_server(void)
{
    const int t=game.play_gameturn-205;
    if (t<0) return;
    const int delay=3*turns_per_second+5;
    static int ttl;
    if (t!=0 && t!=delay && t!=2*delay && t!=3*delay && t!=ttl && t!=ttl+1 &&
        t!=ttl+2*delay+1 && t!=ttl+2*delay+10) return;
    PlayerNumber p;
    struct WorldKeeperInfo info;
    for (p=0; p<PLAYERS_COUNT; p++)
        if (undead_keeper(p) && world_keeper_of_player(p,&info) && info.set_up) break;
    if (p==PLAYERS_COUNT) {
        rt_check("loaded",false,"no generated Black keeper");
        rt_done();
        return;
    }
    struct Thing *eyes[8]={0};
    int count=0, sealed=0, doors=0;
    for (int i=1; i<THINGS_COUNT; i++) {
        struct Thing *a=thing_get(i);
        if (!thing_exists(a) || a->owner!=p) continue;
        if (undead_eye(a) && count<8) {
            int j=a->valuable.unusedparam;
            if (j<4 || (j>=8 && j<12)) eyes[j>=8 ? j-4 : j]=a;
            count++;
        }
        if (a->class_id==TCls_Door) {
            doors++;
            sealed+=undead_sealed(a);
        }
    }
    if (!t) ttl=game.conf.rules[p].creature.body_remains_for;
    if (t>=ttl && t>3*delay) {
        if (t==ttl)
            rt_check("fallen",count==8 && eyes[0] && eyes[0]->current_frame==7 && !eyes[0]->health &&
                !eyes[0]->clipbox_size_xy,"last corpse turn %d, %d fallen eyes",ttl,count);
        else if (t==ttl+1)
            rt_check("decayed",count==5 && !eyes[0] && !eyes[1] && !eyes[2] && !sealed,
                "%d eyes after the first three expired, %d seals",count,sealed);
        else {
            rt_check(t==ttl+2*delay+1 ? "gone" : "no_respawn",!count && !sealed,
                "%d eyes and %d seals remain",count,sealed);
            if (t==ttl+2*delay+10) rt_done();
        }
        return;
    }
    for (int i=0; i<8; i++)
        if (!eyes[i]) {
            rt_check("loaded",false,"missing eye %d of %d",i,count);
            rt_done();
            return;
        }
    if (!t) {
        int64_t mark_x=0,mark_y=0;
        int same=0;
        if (world_setpiece_mark(info.heart_x,info.heart_y,&mark_x,&mark_y))
            for (int i=0; i<8; ++i)
            {
                int64_t x,y,tx,ty;
                world_slab_to_world(subtile_slab(eyes[i]->mappos.x.stl.num),
                    subtile_slab(eyes[i]->mappos.y.stl.num),&x,&y);
                same+=world_setpiece_mark(x,y,&tx,&ty) && tx==mark_x && ty==mark_y;
            }
        rt_check("castle_mark",same==8,"%d ward locations share the Heart's Expedition marker",same);
        if (world_gen_version()>=WG_BLEND_VERSION) rt_castle_materials(p,&info);
        struct Thing *heart=find_players_dungeon_heart(p);
        int lord=get_id(creature_desc,"VAMPIRE_LORD");
        rt_check("castle",doors==8 && sealed==8 && world_circle_at_world(info.heart_x,info.heart_y)>=2 &&
            thing_exists(heart) && undead_heart_guarded(heart) && lord>0 &&
            get_dungeon(p)->owned_creatures_of_model[lord]==1,
            "%d eyes %d doors %d sealed",count,doors,sealed);
        for (int i=0; i<3; i++) apply_damage_to_thing(eyes[i],UD_EYE_HP,PLAYER0);
    } else if (t==delay) {
        rt_check("last_eye",sealed==8,"%d gates held",sealed);
        apply_damage_to_thing(eyes[3],UD_EYE_HP,PLAYER0);
    } else if (t==2*delay) {
        rt_check("inner",sealed==4,"%d gates remain sealed",sealed);
        for (int i=4; i<8; i++) apply_damage_to_thing(eyes[i],UD_EYE_HP,PLAYER0);
    } else {
        rt_check("breach",!sealed && undead_heart_guarded(find_players_dungeon_heart(p)),
            "%d sealed, vampires still protect the Heart",sealed);
        if (ttl<=3*delay) rt_done();
    }
}

/* Give the three kinds of forest floor the same claimed neighbour. */
static void rt_grassclaim_server(void)
{
    const PlayerNumber h = rt_human();
    MapSlabCoord hx, hy;
    if (h < 0 || game.play_gameturn < 160 || !rt_heart_slab(h, &hx, &hy))
        return;
    MapSlabCoord x = 0, y = 0;
    for (int v = hy + 4; v <= hy + 20 && !x; ++v)
        for (int u = hx - 16; u <= hx + 16; ++u)
            if (forest_cover(u, v) == 1 && forest_cover(u + 1, v) == 2 &&
                forest_kind(slab_subtile(u, 0), slab_subtile(v, 0)) >= 2)
            {
                x = u;
                y = v;
                break;
            }
    if (!x) { rt_check("jobs", false, "no short and tall boundary"); rt_done(); return; }

    for (int i = 0; i < 3; ++i)
    {
        rt_slab(h, x + i, y - 1, SlbT_CLAIMED);
        *slab_ext_initial_ptr(get_slab_number(x + i, y)) = wg_biome_texture(WgB_DarkForest) |
            (i == 2 ? SLAB_EXT_FOREST_PATH : 0);
        rt_ir_slab(game.neutral_player_num, h, x + i, y, SlbT_PATH);
    }
    struct Coord3d pos = {0};
    set_coords_to_slab_center(&pos, x, y);
    pos.z.val = get_floor_height_at(&pos);
    struct Thing *imp = create_creature(&pos, get_id(creature_desc, "IMP"), h);
    if (!thing_exists(imp)) { rt_check("jobs", false, "no Imp"); rt_done(); return; }
    struct Dungeon *d = get_dungeon(h);
    d->digger_stack_update_turn = 0;
    imp_stack_update(imp);
    TbBool queued[3] = {false};
    for (int j = 0; j < d->digger_stack_length; ++j)
        if (d->digger_stack[j].task_type == DigTsk_ImproveDungeon)
            for (int i = 0; i < 3; ++i)
                if (d->digger_stack[j].stl_num == get_subtile_number_at_slab_center(x + i, y))
                    queued[i] = true;
    rt_check("jobs", queued[0] && !queued[1] && queued[2],
        "short %d tall %d path %d", queued[0], queued[1], queued[2]);

    const MapSubtlCoord sx = slab_subtile(x, 0), sy = slab_subtile(y, 0);
    const int obstacle = forest_obstacle_at(sx, sy);
    const int claims = d->lvstats.area_claimed;
    const TbBool controlled = control_creature_as_controller(get_player_primary_user(get_player(h)), imp);
    struct InstanceInfo *dig = creature_instance_info_get(CrInst_FIRST_PERSON_DIG);
    if (controlled)
        creature_instances_func_list[dig->func_idx](imp, dig->func_params);
    const struct SlabMap *floor = get_slabmap_block(x, y);
    rt_check("floor", controlled && obstacle && floor->kind == SlbT_CLAIMED && slabmap_owner(floor) == h &&
        !forest_grass_slab(x, y) && !forest_obstacle_at(sx, sy) && navmap_colour_at(sx, sy) != NAVMAP_FLOORHEIGHT_MAX &&
        d->lvstats.area_claimed == claims + 1, "controlled %d kind %d owner %ld obstacle %d to %d claims %d",
        controlled, floor->kind, slabmap_owner(floor), obstacle, forest_obstacle_at(sx, sy), d->lvstats.area_claimed - claims);

    /* Even a stale job reaching the last conversion step cannot take tall grass. */
    set_coords_to_slab_center(&pos, x + 1, y);
    pos.z.val = get_floor_height_at(&pos);
    move_thing_in_map(imp, &pos);
    const int before = d->lvstats.area_claimed;
    const TbBool allowed = check_place_to_pretty_excluding(imp, x + 1, y);
    struct InstanceInfo *pretty = creature_instance_info_get(CrInst_PRETTY_PATH);
    creature_instances_func_list[pretty->func_idx](imp, pretty->func_params);
    const struct SlabMap *tall = get_slabmap_block(x + 1, y);
    rt_check("tall", !allowed && forest_grass_slab(x + 1, y) && forest_cover(x + 1, y) == 2 &&
        slabmap_owner(tall) == game.neutral_player_num && d->lvstats.area_claimed == before,
        "allowed %d kind %d owner %ld", allowed, tall->kind, slabmap_owner(tall));
    rt_done();
}

/* Dark Forest v15 road network, safe player spawn, dug-earth protection, and
 * thin-client static lighting persistence across server terrain/light updates. */
static void rt_forestroads_server(void)
{
    const int turn = (int)game.play_gameturn - 120;
    const PlayerNumber h = rt_human();
    if (turn < 0 || h < 0) return;
    if (turn == 0)
    {
        MapSlabCoord hx = 0, hy = 0;
        if (!rt_heart_slab(h, &hx, &hy)) return;
        const int spawn_biome = world_biome_at_engine_slab(hx, hy);
        rt_check("spawn_safe", spawn_biome != WgB_DarkForest, "spawn biome %d", spawn_biome);

        const int ax[] = {488, -312}, ay[] = {456, 376};
        int roads = 0, grass = 0, bad_prot = 0, dug_ok = 0;
        TbBool tried_dig = false;
        for (int i = 0; i < 2; i++)
        {
            world_load_chunks_round_world(ax[i], ay[i], 1);
            for (int dy = -8; dy < 8; dy++)
                for (int dx = -8; dx < 8; dx++)
                {
                    MapSlabCoord u, v;
                    if (!world_engine_slab(ax[i] + dx, ay[i] + dy, &u, &v)) continue;
                    if (world_biome_at_engine_slab(u, v) != WgB_DarkForest) continue;
                    const struct SlabMap *slb = get_slabmap_block(u, v);
                    const unsigned char ext = *slab_ext_ptr(get_slab_number(u, v));
                    if (slb->kind == SlbT_PATH)
                    {
                        if (ext & SLAB_EXT_FOREST_PATH)
                        {
                            roads++;
                            bad_prot += forest_grass_slab(u, v) ? 1 : 0;
                        }
                        else
                        {
                            grass += forest_grass_slab(u, v) ? 1 : 0;
                        }
                    }
                    else if (!tried_dig && slb->kind == SlbT_EARTH)
                    {
                        tried_dig = true;
                        dig_out_block(slab_subtile_center(u), slab_subtile_center(v), h);
                        dug_ok = (get_slabmap_block(u, v)->kind == SlbT_PATH && !forest_grass_slab(u, v)) ? 1 : 0;
                    }
                }
        }
        rt_check("roads_and_grass", roads > 0 && grass > 0 && bad_prot == 0 && (!tried_dig || dug_ok),
            "roads %d grass %d bad_prot %d dug_ok %d", roads, grass, bad_prot, dug_ok);
    }
    if (turn == 15 || turn == 25 || turn == 35)
    {
        MapSlabCoord hx = 0, hy = 0;
        if (rt_heart_slab(h, &hx, &hy))
        {
            const MapSlabCoord tx = hx + 3 + (turn - 15) / 10;
            const MapSlabCoord ty = hy;
            place_slab_type_on_map(SlbT_PATH, slab_subtile_center(tx), slab_subtile_center(ty), game.neutral_player_num, 0);
            if (turn == 25)
            {
                struct Coord3d pos = {0};
                set_coords_to_slab_center(&pos, tx, ty);
                pos.z.val = get_floor_height_at(&pos);
                const ThingModel torch = get_id(object_desc, "TORCH");
                if (torch > 0)
                    create_object(&pos, torch, h, -1);
            }
        }
    }
    if (turn == 55)
    {
        rt_check("light_churn", true, "server terrain and light updates sent");
        rt_done();
    }
}

static void rt_forestroads_client(void)
{
    const int turn = (int)game.play_gameturn - 120;
    const PlayerNumber h = my_player_number;
    if (turn < 0 || h < 0) return;
    static long init_light = 0;
    static TbBool checked_init = false;
    static TbBool checked_kept = false;
    if (!checked_init && turn >= 5)
    {
        MapSlabCoord hx = 0, hy = 0;
        if (!rt_heart_slab(h, &hx, &hy)) return;
        init_light = get_subtile_lightness(&game.lish, slab_subtile_center(hx), slab_subtile_center(hy));
        rt_check("client_light_initial", init_light > (long)game.lish.global_ambient_light + 2000,
            "heart light %ld ambient %u", init_light, (unsigned)game.lish.global_ambient_light);
        checked_init = true;
    }
    if (checked_init && !checked_kept && turn >= 50)
    {
        MapSlabCoord hx = 0, hy = 0;
        if (!rt_heart_slab(h, &hx, &hy)) return;
        const long after_light = get_subtile_lightness(&game.lish, slab_subtile_center(hx), slab_subtile_center(hy));
        rt_check("client_light_kept", after_light > (long)game.lish.global_ambient_light + 2000,
            "heart light %ld (was %ld) ambient %u", after_light, init_light, (unsigned)game.lish.global_ambient_light);
        checked_kept = true;
        rt_done();
    }
}
