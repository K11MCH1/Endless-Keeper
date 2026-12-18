/* Endless world generator 12. Probe the player-visible states of real
 * creatures, including a map-authored water trap and a roaming pack. */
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
        int pines=0, wet=0, caves=0, wrong=0;
        for (int i=0; i<2; ++i) {
            world_load_chunks_round_world(ax[i],ay[i],1);
            for (int dy=-8; dy<8; dy++)
                for (int dx=-8; dx<8; dx++) {
                    MapSlabCoord u,v;
                    if (!world_engine_slab(ax[i]+dx,ay[i]+dy,&u,&v)) continue;
                    if (world_biome_at_engine_slab(u,v)==WgB_DarkForest) {
                        pines+=world_wild_perch(u,v);
                        wet+=get_slabmap_block(u,v)->kind==SlbT_WATER;
                        wrong+=world_wild_cave(u,v);
                    } else if (world_wild_cave(u,v)) {
                        caves++;
                        wrong+=world_circle_at_engine_slab(u,v)<2;
                    }
                }
        }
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
        struct Thing *a=world_wild_test_member("FOREST_ELF",x,y);
        struct Thing *b=world_wild_test_member("SAHUAGIN",x+6,y);
        struct Thing *c=world_wild_test_member("EARTH_ELEMENTAL",x+3,y);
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

static void rt_castle_server(void)
{
    const int t=game.play_gameturn-205;
    if (t<0) return;
    const int delay=3*turns_per_second+5;
    if (t!=0 && t!=delay && t!=2*delay && t!=3*delay) return;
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
    for (int i=0; i<8; i++)
        if (!eyes[i]) {
            rt_check("loaded",false,"missing eye %d of %d",i,count);
            rt_done();
            return;
        }
    if (!t) {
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
        rt_done();
    }
}
