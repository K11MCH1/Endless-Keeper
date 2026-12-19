/* Seed 11. Use the engine's loaded slabs and Things, including the real
 * spell, damage and hand functions, rather than changing encounter state. */
static struct Thing *rt_vault_prop(int x,int y)
{
    return get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(x),slab_subtile_center(y),
        get_id(object_desc,"STATUE2"),-1);
}
/* Check the swept shot path in both possession states at a fresh site per attack. */
static void rt_vault_flames(int tick)
{
    static const int loc[][2]={{-183,58},{69,309},{218,-217}};
    static const int shots[]={ShM_Fireball,ShM_Firebomb,ShM_FlameBreathe};
    static const char *const checks[]={"fireball","meteor","breath"};
    static TbBool stayed_cold;
    int i=tick/45,t=tick%45;
    if (i>=3) return;
    int x=loc[i][0],y=loc[i][1];
    if (!(t%5)) world_load_chunks_round_world(x,y,1);
    if (t!=10 && t!=15 && t!=20) return;
    struct WgStructRef r;
    MapSlabCoord a,b;
    if (wg_structures_in(world_generator(),x,y,x,y,1u<<WgT_Reward,&r,1)!=1 ||
        !r.vault || !world_engine_slab(x,y,&a,&b)) {
        rt_check(checks[i],false,"missing brazier site");
        return;
    }
    struct VaultPlan p=vault_plan(r.vault);
    struct Thing *o=rt_vault_prop(a+vault_dx(p.turn,-1,p.side),b+vault_dy(p.turn,-1,p.side));
    if (t==20) {
        rt_check(checks[i],stayed_cold && vault_object(o,VoLit),"AI stayed cold %d, possessed lit %d",
            stayed_cold,vault_object(o,VoLit));
        return;
    }
    if (t==10) stayed_cold=false;
    if (!vault_object(o,VoCold)) return;
    struct Coord3d pos;
    set_coords_to_slab_center(&pos,a,b);
    pos.z.val=get_floor_height_at(&pos);
    struct Thing *caster=create_creature(&pos,get_id(creature_desc,"ORC"),PLAYER0);
    if (!thing_exists(caster)) return;
    if (t==15) {
        stayed_cold=true;
        caster->alloc_flags|=TAlF_IsControlled;
    }
    vault_fire(caster,shots[i],&pos,&o->mappos);
    caster->alloc_flags&=~TAlF_IsControlled;
    delete_thing_structure(caster,0);
}
static TbBool rt_ward_reload(void)
{
    size_t n=ward_remains_size();
    uint8_t *buf=n ? malloc(n) : NULL;
    if (!buf) return false;
    ward_remains_save(buf);
    ward_remains_reset();
    TbBool ok=ward_remains_load(buf,n) && ward_remains_size()==n;
    free(buf);
    return ok;
}

static void rt_vault_server(void)
{
    static const int origin[][2]={{-74,52},{-25,-90},{74,75},{117,5},{54,-70},{52,202}};
    int tick=(int)game.play_gameturn-50;
    if (tick<0) return;
    if (tick>=680) rt_vault_flames(tick-680);
    int j=min(VkCount-1,tick/120),t=tick-120*j;
    int ttl=game.conf.rules[PLAYER_GOOD].creature.body_remains_for;
    if (tick>845) {
        j=VkWards;
        t=tick-120*j;
        /* Let the site freeze while the party is away. Revisit it shortly
         * before expiry so the normal 200-turn eviction cannot split the
         * two observations on consecutive turns. */
        if (t<ttl-30) return;
    }
    int x=origin[j][0],y=origin[j][1];
    if (!(t%10)) world_load_chunks_round_world(x,y,1);
    if (j==VkLibrary && t==94) {
        MapSlabCoord ex,ey;
        if (world_engine_slab(x,y,&ex,&ey))
            reveal_map_area(PLAYER0,slab_subtile_center(ex)-24,slab_subtile_center(ex)+24,
                slab_subtile_center(ey)-24,slab_subtile_center(ey)+24);
    }
    if (j==VkWards && t>65 && t!=100 && t!=80 && t!=ttl+50 && t!=ttl+51 && t!=ttl+65 && t!=ttl+66 && t!=ttl+75) return;
    if (j!=VkWards && t!=5 && t!=50 && t!=65 && t!=100 && t!=245) return;
    if (j==VkWards && t<65 && t!=5 && t!=50 && t!=55 && t!=60) return;
    struct WgStructRef r;
    MapSlabCoord a,b;
    if (wg_structures_in(world_generator(),x,y,x,y,1u<<WgT_Reward,&r,1)!=1 ||
        !r.vault || vault_plan(r.vault).kind!=j || !world_engine_slab(x,y,&a,&b)) {
        rt_check("site",false,"missing dungeon %d at %d,%d",j,x,y);
        rt_done();
        return;
    }
    const struct VaultPlan p=vault_plan(r.vault);
    const int gx=a+vault_dx(p.turn,2,p.shift),gy=b+vault_dy(p.turn,2,p.shift);
    const int u=j==VkLibrary ? p.shelf_u : -1,v=j==VkLibrary ? p.shelf_v : p.side;
    const int sx=a+vault_dx(p.turn,u,v),sy=b+vault_dy(p.turn,u,v);
    const int tx=slab_subtile_center(gx),ty=slab_subtile_center(gy);
    if (t==5 && (j==VkDirt || j==VkDecoy))
    {
        /* Compare the visible stone with the return beside it, then
         * check that only the false wall accepts a dig order. */
        int rx=tx+vault_dx(p.turn,0,3),ry=ty+vault_dy(p.turn,0,3);
        int matches=0;
        for (int h=-1;h<=1;h++) for (int w=-1;w<=1;w++) {
            const struct Column *face=get_column_at(tx+w,ty+h);
            const struct Column *rock=get_column_at(rx+w,ry+h);
            matches+=!memcmp(face->cubes,rock->cubes,sizeof(face->cubes));
        }
        TbBool dig=(get_map_block_at(tx,ty)->flags&SlbAtFlg_Digable)!=0;
        rt_check(j==VkDirt ? "concealed" : "decoy_cover",
            matches==9 && dig && get_slabmap_for_subtile(rx,ry)->kind==SlbT_ROCK &&
            !(get_map_block_at(rx,ry)->flags&SlbAtFlg_Digable),
            "matching stone columns %d of 9, diggable %d",matches,dig);
    }
    if (t==5)
    {
        /* Only show the approach before opening the library. */
        int r0=j==VkLibrary ? -4 : -8,r1=j==VkLibrary ? 2 : 8;
        int x0=a+vault_dx(p.turn,r0,-8),x1=a+vault_dx(p.turn,r1,8);
        int y0=b+vault_dy(p.turn,r0,-8),y1=b+vault_dy(p.turn,r1,8);
        reveal_map_area(PLAYER0,slab_subtile_center(min(x0,x1))-1,slab_subtile_center(max(x0,x1))+1,
            slab_subtile_center(min(y0,y1))-1,slab_subtile_center(max(y0,y1))+1);
        if (j==VkDirt)
        {
            TbResult cast=magic_use_power_on_subtile(PLAYER0,PwrK_SIGHT,3,tx,ty,PwCast_None,PwMod_CastForFree);
            rt_check("earth",vault_dirt(get_slabmap_block(gx,gy)->kind) && cast!=Lb_FAIL,
                "ordinary dirt %d, Sight %d",get_slabmap_block(gx,gy)->kind,cast);
        }
    }
    if (j==VkDirt && t==50)
    {
        rt_check("sight",power_sight_explored(tx,ty,PLAYER0) && vault_dirt(get_slabmap_block(gx,gy)->kind),
            "Sight covers the closed passage at %d,%d",gx,gy);
        turn_off_power_sight_of_evil(PLAYER0);
    }
    if (t==65 && (j==VkLibrary || j==VkWards))
        rt_check(j==VkLibrary ? "midway" : "partial",vault_test_reload(),"reloaded the mechanism record");
    if (j>=VkStatue && j<=VkLibrary)
    {
        struct Thing *o=rt_vault_prop(sx,sy);
        if (t==50)
        {
            TbBool ok=false;
            if (j==VkStatue)
                ok=thing_exists(o) && o->anim_sprite==953 /* stock STATUE2 overhead view */
                    && object_is_slappable_by_player(o,PLAYER0) && slap_object(o);
            else if (j==VkBrazier && thing_exists(o))
            {
                rt_check("target",!can_cast_power_at_xy(PLAYER0,PwrK_LIGHTNING,slab_subtile_center(a),
                    slab_subtile_center(b),0),"adjacent unclaimed ground still refuses Lightning");
                ok=vault_object(o,VoCold) && o->anim_sprite==get_anim_id_("VAULT_BRAZIER")
                    && magic_use_power_on_subtile(PLAYER0,PwrK_LIGHTNING,2,
                    slab_subtile_center(sx),slab_subtile_center(sy),PwCast_None,PwMod_CastForFree)!=Lb_FAIL;
            }
            else if (j==VkLibrary)
            {
                int bx=a+vault_dx(p.turn,u,v==1 ? 0 : 1),by=b+vault_dy(p.turn,u,v==1 ? 0 : 1);
                ok=!thing_exists(o) && !vault_shelf(PLAYER0,slab_subtile_center(bx),slab_subtile_center(by))
                    && vault_shelf(PLAYER0,slab_subtile_center(sx),slab_subtile_center(sy));
            }
            rt_check(j==VkStatue?"slap":j==VkBrazier?"lightning":"shelf",ok,
                "mechanism %d interacted %d at %d,%d gate %d",j,ok,sx,sy,get_slabmap_block(gx,gy)->kind);
        }
        if (t==65 || t==100)
        {
            int walls=0,paths=0;
            for (int k=-p.wide;k<=p.wide;k++) {
                int xx=gx+vault_dx(p.turn,0,k),yy=gy+vault_dy(p.turn,0,k);
                walls+=slab_is_wall(xx,yy);
                paths+=get_slabmap_block(xx,yy)->kind==SlbT_PATH;
            }
            int n=1+2*p.wide;
            TbBool ok=(t==65 ? walls==n : paths==n) && (j!=VkBrazier ||
                (vault_object(o,VoLit) && o->anim_sprite==get_anim_id_("VAULT_LIT") && o->max_frames==8));
            static const char *const checks[]={"statue_lift","statue_open","fire_lift","fire_open","library_lift","library_open"};
            rt_check(checks[(j-1)*2+(t==100)],ok,"%d walls %d paths of %d",walls,paths,n);
            if (j==VkLibrary && t==100)
            {
                int count=0;
                for (int k=1;k<THINGS_COUNT;k++) {
                    struct Thing *book=thing_get(k);
                    if (!thing_exists(book) || !thing_is_spellbook(book)) continue;
                    if (abs(subtile_slab(book->mappos.x.stl.num)-a)<=8 &&
                        abs(subtile_slab(book->mappos.y.stl.num)-b)<=8) count++;
                }
                rt_check("spells",count==p.books,"found %d spellbooks of %d",count,p.books);
            }
        }
    }
    if (j==VkWards && t>=50)
    {
        struct Thing *door=get_door_for_position(tx,ty);
        TbBool sealed=thing_exists(door) && undead_sealed(door);
        int k=t==50 ? 0 : 1;
        struct Thing *crystal=rt_vault_prop(a+vault_dx(p.turn,p.arm[k],k?5:-5),b+vault_dy(p.turn,p.arm[k],k?5:-5));
        struct Thing *first=rt_vault_prop(a+vault_dx(p.turn,p.arm[0],-5),b+vault_dy(p.turn,p.arm[0],-5));
        if (t==55 || t==60) {
            TbBool playing=vault_object(first,VoBroken) && !first->light_id && !first->health &&
                first->max_frames==20 && first->current_frame==t-50 && !first->anim_speed &&
                sealed && vault_object(crystal,VoWard);
            if (t==55) {
                rt_check("shatter",playing && rt_ward_reload(),"breaking frame %d, door sealed %d",first->current_frame,sealed);
                if (playing) delete_thing_structure(first,0);
            } else {
                rt_check("resume",playing,"restored frame %d, door sealed %d",first->current_frame,sealed);
            }
        } else if (t==80 || t==100) {
            TbBool broken=vault_object(first,VoBroken) && !first->light_id && !first->health &&
                first->sprite_size==300 && !first->clipbox_size_xy && !object_can_be_damaged(first) && !vault_hint(first) &&
                first->anim_sprite==get_anim_id_("VAULT_BROKEN") && first->current_frame==19 &&
                vault_object(crystal,VoBroken) && crystal->current_frame==(t==80 ? 15 : 19);
            if (t==80) {
                rt_check("broken",broken && rt_ward_reload(),"dark debris %d, corpse lifetime %d",broken,ttl);
                if (broken) delete_thing_structure(first,0); /* page eviction */
            } else {
                rt_check("release",broken && thing_exists(door) && !sealed,"debris restored %d door present %d sealed %d",
                    broken,thing_exists(door),sealed);
            }
        } else if (t>100) {
            TbBool one=vault_object(first,VoBroken), two=vault_object(crystal,VoBroken);
            TbBool ok=one==(t<=ttl+50) && two==(t<=ttl+65) && !sealed;
            const char *name=t==ttl+50 ? "last_turn" : t==ttl+51 ? "expired" : t==ttl+65 ?
                "second_last" : t==ttl+66 ? "cleared" : "stays_clear";
            rt_check(name,ok,"ages %d and %d of %d, remains %d and %d",t-50,t-65,ttl,one,two);
            if (t==ttl+75) rt_done();
        } else {
            rt_check(k?"one":"both",sealed && vault_object(crystal,VoWard) &&
                crystal->anim_sprite==get_anim_id_("VAULT_WARD") && crystal->max_frames==8 &&
                crystal->light_id && light_is_light_allocated(crystal->light_id) &&
                !apply_damage_to_thing(door,50,PLAYER0),
                "door sealed %d, crystal %d",sealed,vault_object(crystal,VoWard));
            if (thing_exists(crystal)) apply_damage_to_thing(crystal,500,PLAYER0);
        }
    }
    if (j==VkDecoy)
    {
        if (t==50) {
            place_slab_type_on_map(SlbT_PATH,tx,ty,game.neutral_player_num,0);
            struct Coord3d pos;
            set_coords_to_slab_center(&pos,gx+vault_dx(p.turn,2,0),gy+vault_dy(p.turn,2,0));
            create_creature(&pos,get_id(creature_desc,"ORC"),PLAYER0);
        }
        if (t==65 || t==245)
        {
            struct Thing *door=get_door_for_position(tx,ty);
            rt_check(t==65?"ambush":"escape",t==65 ? thing_exists(door) && undead_sealed(door) : !thing_exists(door),
                "temporary door %d at %d",thing_exists(door),t);
            if (t==245 && ttl+75<=365) rt_done();
        }
    }
}
