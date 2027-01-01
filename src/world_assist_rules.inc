/* Field scenarios. The gate, dungeon plan, traps, defenders and final
 * objective are generated. Only the attacking army, staging ground and
 * initial scouting are provided by the fixture. */
static void rt_assault_server(void)
{
    static int64_t x,y,ex,ey;
    static int n,first,high,deep,freed,foes,guards,seen;
    static GameTurn won;
    static ThingIndex sword;
    static ThingIndex deployed[18];
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    const int fort=!strcmp(rt_scen()->name,"assistfort");
    const TbBool rescue=!strcmp(rt_scen()->name,"assistrescue");
    const TbBool flank=!strcmp(rt_scen()->name,"assistflank");
    if (p<0 || t<60) return;
    if (t==60)
    {
        int tier;
        int64_t gx,gy;
        if (!world_stronghold_test_target(fort,flank ? -43 : 8,flank ? 63 : 8,&x,&y,&n,&gx,&gy,&ex,&ey,&tier))
        {
            rt_check("site",false,"no generated site");
            rt_done();
            return;
        }
        rt_value("location","(%ld,%ld) side %d gate (%ld,%ld)",(long)x,(long)y,n,(long)ex,(long)ey);
    }
    /* Keep the entire fixture loaded while observing damage, so an
     * absent object cannot stand in for a destroyed one. */
    if (n && (t%16==2 || t%20==0))
        world_load_chunks_round_world(x+n/2,y+n/2,1+n/32);
    if (sword && !seen)
    {
        const struct Thing *u=thing_get(sword);
        if (thing_exists(u) && (u->flags&TAF_ShObjective) && u->class_id==TCls_Object &&
            subtile_revealed(u->mappos.x.stl.num,u->mappos.y.stl.num,p)) seen=1;
    }
    if (t<100 || t%20!=0) return;
    MapSlabCoord sx,sy;
    if (!n || !world_engine_slab(ex,ey,&sx,&sy)) return;
    const int dx=ex-x-n/2,dy=ey-y-n/2;
    const int ox=abs(dx)>abs(dy) ? (dx>0?1:-1) : 0,oy=ox ? 0 : (dy>0?1:-1);
    if (t==100)
    {
        player_add_offmap_gold(p,80000);
        for (int i=0; i<18; ++i)
        {
            const struct Thing *u=rt_make_one(p,i%3==0?"DARK_MISTRESS":"ORC",10,i%5-2,i/5+2);
            if (thing_exists(u)) deployed[i]=u->index;
        }
        for (int a=-1; a<=1; ++a)
            for (int b=2; b<=3; ++b)
            {
                const int rx=sx+a*oy+b*ox, ry=sy+a*ox+b*oy;
                const struct SlabMap *s=get_slabmap_block(rx,ry);
                if (!s->room_index && !slab_kind_is_door(s->kind) && !slab_kind_is_fortified_wall(s->kind))
                    rt_slab(p,rx,ry,SlbT_CLAIMED);
            }
        reveal_map_area(p,slab_subtile(sx-4,0),slab_subtile(sx+4,2),slab_subtile(sy-4,0),slab_subtile(sy+4,2));
        set_autopilot_type(p,1);
        if (!(get_players_num_dungeon(p)->computer_enabled&1)) toggle_computer_player(p);
    }
    int swords=0,doors=0,here=0,army=0,cages=0,visible=0;
    for (int i=1; i<THINGS_COUNT; ++i)
    {
        const struct Thing *u=thing_get(i);
        if (!thing_exists(u) || u->health<=0 || thing_is_picked_up(u)) continue;
        int64_t wx,wy;
        world_slab_to_world(subtile_slab(u->mappos.x.stl.num),subtile_slab(u->mappos.y.stl.num),&wx,&wy);
        if (wx<x || wx>=x+n || wy<y || wy>=y+n) continue;
        if (u->class_id==TCls_Creature && world_sh_freed(u)) freed=1;
        if (u->owner==p && u->class_id==TCls_Creature && !thing_is_creature_digger(u))
        {
            here++;
            int depth=(int)((ex-wx)*ox+(ey-wy)*oy);
            if (depth>deep) deep=depth;
        }
        if (u->owner!=PLAYER_GOOD) continue;
        if (u->class_id==TCls_Creature) army++;
        if (u->class_id==TCls_Door) doors++;
        if (u->class_id==TCls_Object && (u->flags&TAF_ShObjective))
        {
            if (u->valuable.unusedparam==ShO_Sword)
            {
                swords++;
                if (t==100) sword=i;
            }
            if (u->valuable.unusedparam==ShO_Cage) cages++;
            if (subtile_revealed(u->mappos.x.stl.num,u->mappos.y.stl.num,p)) visible++;
        }
    }
    if (t==100)
    {
        first=swords;
        guards=army;
        rt_check("site",first>0 && guards>0 && doors>1 &&
            thing_exists(get_door_for_position(slab_subtile_center(sx),slab_subtile_center(sy))),
            "%d guards, %d doors, %d swords, %d cages, %d visible objectives",army,doors,first,cages,visible);
    }
    high=max(high,here);
    foes=max(foes,army);
    seen=max(seen,visible);
    const TbBool cleared=world_stronghold_test_cleared(x+n/2,y+n/2);
    if (t%400==0)
        rt_value("progress","%d doors, %d swords, %d guards, %d fighters, depth %d, %d visible",doors,swords,army,here,deep,visible);
    if (!strcmp(rt_scen()->name,"assistbreach"))
    {
        /* Keep a single gate in place beyond the ordinary two-minute
         * timeout. Only normal attacks reduce its health. Watch the
         * party on the ground, including when the hard limit expires. */
        static HitPoints previous;
        static int peak,hits,late;
        static GameTurn back;
        struct Thing *gate=get_door_for_position(slab_subtile_center(sx),slab_subtile_center(sy));
        if (!thing_exists(gate)) { rt_check("gate",false,"gate missing at %lu",(unsigned long)t); rt_done(); return; }
        if (t==100) previous=gate->health=2000000;
        if (gate->health<previous)
        {
            ++hits;
            if (t>=2700) ++late;
        }
        previous=gate->health;
        int near_gate=0;
        const struct Thing *heart=find_players_dungeon_heart(p);
        int home=0;
        for (int k=0;k<18;++k)
        {
            const struct Thing *u=thing_get(deployed[k]);
            if (!thing_exists(u) || u->owner!=p || u->creation_turn!=100 || thing_is_picked_up(u)) continue;
            if (get_2d_distance(&u->mappos,&gate->mappos)<6*COORD_PER_SLB) ++near_gate;
            if (get_2d_distance(&u->mappos,&heart->mappos)<12*COORD_PER_SLB) ++home;
        }
        peak=max(peak,near_gate);
        if (peak>=4 && !near_gate && home>=14 && !back) back=t;
        if (t==2200) rt_check("gate",hits>10 && peak>=4 && peak<=12 && !back,
            "%d fighters, %d separate damage samples, %ld hp left",peak,hits,(long)previous);
        if (t==3100) rt_check("damage",!back && near_gate>=2 && late>=3,
            "%d near the gate, %d damage samples after turn 2700, first return %lu",near_gate,late,(unsigned long)back);
        if (t>=3100 && (back || t>=7000))
        {
            rt_check("limit",back>=3100 && back<=7000 && !cleared,
                "party back at %lu, %d damage samples, %ld hp left",(unsigned long)back,hits,(long)previous);
            rt_done();
        }
        return;
    }
    if (!strcmp(rt_scen()->name,"assistpay"))
    {
        /* A brief dip below the savings target, then a real shortage.
         * No stronger deployment or completed objective is provided. */
        if (t<400) return;
        struct Dungeon *d=get_players_num_dungeon(p);
        const long savings=world_assist_reserve(p,0);
        const long balance=t<500 ? savings-200 : 0;
        if (t==400)
            rt_check("deployed",here>=4 && !cleared && balance>d->creatures_total_pay,
                "%d at the Outpost, target %ld, wages %ld",here,savings,(long)d->creatures_total_pay);
        if (t==500)
        {
            char panel[288]={0};
            world_assist_panel(p,NULL,panel,sizeof(panel));
            rt_check("continue",strstr(panel,"Campaigning") && !cleared && here>=4 && d->total_money_owned<savings &&
                d->total_money_owned>=d->creatures_total_pay,"%d still attacking, %ld gold, target %ld, wages %ld",
                here,(long)d->total_money_owned,savings,(long)d->creatures_total_pay);
        }
        if (d->total_money_owned>balance)
            take_money_from_dungeon(p,d->total_money_owned-balance,true);
        else if (d->total_money_owned<balance)
            player_add_offmap_gold(p,balance-d->total_money_owned);
        if (t>=960)
        {
            int home=0;
            const struct Thing *heart=find_players_dungeon_heart(p);
            for (int k=0;k<18;++k)
            {
                const struct Thing *u=thing_get(deployed[k]);
                if (thing_exists(u) && u->owner==p && u->creation_turn==100 && !thing_is_picked_up(u) &&
                    get_2d_distance(&u->mappos,&heart->mappos)<12*COORD_PER_SLB) home++;
            }
            rt_check("recall",!cleared && !here && home>=14,"%d of 18 back at home, %d at site, %ld gold",
                home,here,(long)d->total_money_owned);
            rt_done();
        }
        return;
    }
    if (!won && (cleared || t>=((rescue || flank) ? 10800 : 7200)))
    {
        rt_check("assault",high>0 && deep>=2,"peak %d entered, %d slabs inside, %d active guards",high,deep,foes);
        rt_check("reserve",high<=12 && high>0,"peak %d at site from 18 fighters",high);
        rt_check("wings",first && !swords && seen,"swords %d to %d, objectives spotted %d, prisoners freed %d",first,swords,seen,freed);
        rt_check("victory",cleared,"site cleared %d at turn %lu",cleared,(unsigned long)t);
        if (rescue) rt_check("freed",freed,"released captives seen %d",freed);
        won=t;
    }
    if (won && (t>=won+600 || !cleared))
    {
        if (!strcmp(rt_scen()->name,"assistboulder"))
        {
            int alive=0;
            for (int i=0;i<18;++i)
            {
                const struct Thing *u=thing_get(deployed[i]);
                alive+=thing_exists(u) && u->owner==p && u->creation_turn==100 && u->health>0 && !creature_is_dying(u);
            }
            rt_check("survival",alive>=12,"%d original attackers alive after the rolling traps",alive);
        }
        rt_check("home",cleared && high>0 && here==0,"%d still on site from peak %d",here,high);
        rt_done();
    }
}

/* The pool variant recreates a stuck melee after both seals have
 * opened. Keep the contact in place while higher-priority enemies are
 * dealt with. The computer must issue the order and land the fighter. */
static ThingIndex rt_pool_fighter,rt_pool_lord;
static GameTurn rt_pool_fighter_born,rt_pool_lord_born,rt_pool_started;
static int rt_pool_picked,rt_pool_dry;

static void rt_assistpool_contact(PlayerNumber p,PlayerNumber black)
{
    struct Thing *heart=find_players_dungeon_heart(black);
    if (!thing_exists(heart)) return;
    struct Thing *lord=NULL,*friend_tng=NULL;
    for (int i=1;i<THINGS_COUNT;++i)
    {
        struct Thing *u=thing_get(i);
        if (!thing_exists(u) || u->class_id!=TCls_Creature || u->health<=0 || thing_is_picked_up(u)) continue;
        if (u->owner==black && u->model==get_id(creature_desc,"VAMPIRE_LORD")) lord=u;
        if (u->owner==p && world_assist_on_duty(u) && can_thing_be_picked_up_by_player(u,p) &&
            slabmap_owner(get_slabmap_block(subtile_slab(u->mappos.x.stl.num),subtile_slab(u->mappos.y.stl.num)))==black)
            friend_tng=u;
    }
    if (!lord || !friend_tng) return;
    const int hx=subtile_slab(heart->mappos.x.stl.num),hy=subtile_slab(heart->mappos.y.stl.num);
    struct Coord3d spot={0};
    int best=100;
    for (int j=-15;j<=15;++j)
        for (int i=-15;i<=15;++i)
        {
            if (abs(i)+abs(j)>=best || !world_slab_loaded(hx+i,hy+j)) continue;
            const int sx=slab_subtile_center(hx+i),sy=slab_subtile_center(hy+j);
            if (!bloody_pool_at(sx,sy)) continue;
            best=abs(i)+abs(j);
            spot.x.val=subtile_coord_center(sx);
            spot.y.val=subtile_coord_center(sy);
        }
    if (best==100) return;
    spot.z.val=get_floor_height_at(&spot);
    move_thing_in_map(lord,&spot);
    reset_interpolation_of_thing(lord);
    rt_pool_lord=lord->index;
    rt_pool_lord_born=lord->creation_turn;
    creature_control_get_from_thing(lord)->stopped_for_hand_turns=24;
    spot.x.val+=COORD_PER_STL;
    spot.z.val=get_floor_height_at(&spot);
    initialise_thing_state(friend_tng,CrSt_CreatureDoingNothing);
    move_thing_in_map(friend_tng,&spot);
    reset_interpolation_of_thing(friend_tng);
    creature_control_get_from_thing(friend_tng)->stopped_for_hand_turns=24;
    rt_pool_fighter=friend_tng->index;
    rt_pool_fighter_born=friend_tng->creation_turn;
    rt_pool_started=game.play_gameturn;
    rt_check("contact",bloody_pool_protects(lord) && bloody_pool_at(spot.x.stl.num,spot.y.stl.num),
        "fighter %d beside protected Lord %d in a pool %d slabs from the Heart",rt_pool_fighter,lord->index,best);
}

/* This preset fixture starts with a scouted castle (the standard
 * setpiece switch). Claim only the outside of the exposed entrance.
 * The unmodified siege and pool variant share this start. */
static void rt_assistcastle_server(void)
{
    const GameTurn t=game.play_gameturn;
    const PlayerNumber p=rt_human();
    static PlayerNumber black=PLAYER_NONE;
    static int high,first,first_gate,breach;
    if (p<0 || t<220) return;
    const TbBool pool=!strcmp(rt_scen()->name,"assistpool");
    if (pool && rt_pool_fighter)
    {
        struct Thing *u=thing_get(rt_pool_fighter);
        if (thing_exists(u) && u->class_id==TCls_Creature && u->owner==p && u->creation_turn==rt_pool_fighter_born)
        {
            if (!rt_pool_picked && thing_is_in_computer_power_hand_list(u,p) && thing_is_picked_up(u))
            {
                rt_pool_picked=1;
                rt_value("pickup","fighter %d after %lu turns",u->index,(unsigned long)(t-rt_pool_started));
            }
            /* An exposed Vampire outranks the lure. A fixed 180-turn stop
             * could expire hundreds of turns before the party tried it.
             * Never move either actor again or interfere with a pickup. */
            if (!rt_pool_picked && t%20==0 && t-rt_pool_started<1800 && !thing_is_picked_up(u) && u->health>0)
            {
                struct Thing *lord=thing_get(rt_pool_lord);
                if (thing_exists(lord) && lord->class_id==TCls_Creature && lord->owner==black &&
                    lord->creation_turn==rt_pool_lord_born && !thing_is_picked_up(lord) && bloody_pool_protects(lord))
                {
                    struct CreatureControl *cc=creature_control_get_from_thing(u);
                    struct CreatureControl *lc=creature_control_get_from_thing(lord);
                    cc->stopped_for_hand_turns=max(cc->stopped_for_hand_turns,24);
                    lc->stopped_for_hand_turns=max(lc->stopped_for_hand_turns,24);
                }
            }
            if (rt_pool_picked && !rt_pool_dry && !thing_is_picked_up(u) && u->health>0 &&
                slabmap_owner(get_slabmap_block(subtile_slab(u->mappos.x.stl.num),subtile_slab(u->mappos.y.stl.num)))==p &&
                !bloody_pool_at(u->mappos.x.stl.num,u->mappos.y.stl.num))
            {
                rt_pool_dry=1;
                rt_value("landing","fighter %d on dry owned ground after %lu turns",u->index,(unsigned long)(t-rt_pool_started));
            }
        }
    }
    if (t%20) return;
    if (t==220)
    {
        struct WorldKeeperInfo info;
        for (PlayerNumber k=0; k<PLAYERS_COUNT; ++k)
            if (undead_keeper(k) && world_keeper_of_player(k,&info) && info.set_up) { black=k; break; }
        MapSlabCoord hx,hy;
        if (black==PLAYER_NONE || !world_engine_slab(info.heart_x,info.heart_y,&hx,&hy))
        {
            rt_check("castle",false,"no scouted castle");
            rt_done();
            return;
        }
        int bx=0,by=0,dist=0;
        for (int y=hy-110;y<=hy+110;++y)
            for (int x=hx-110;x<=hx+110;++x)
            {
                if (!world_slab_loaded(x,y)) continue;
                const struct SlabMap *s=get_slabmap_block(x,y);
                if (slabmap_owner(s)!=black || s->kind!=SlbT_CLAIMED) continue;
                for (int i=0;i<4;++i)
                {
                    const int nx=x+(i==0)-(i==1),ny=y+(i==2)-(i==3);
                    const struct SlabMap *edge=get_slabmap_block(nx,ny);
                    const int d=abs(nx-hx)+abs(ny-hy);
                    if (d<=dist || !world_slab_loaded(nx,ny) || slabmap_owner(edge)!=game.neutral_player_num ||
                        (edge->kind!=SlbT_EARTH && edge->kind!=SlbT_TORCHDIRT && !slab_kind_is_unowned_floor(edge->kind)))
                        continue;
                    dist=d;
                    bx=nx;
                    by=ny;
                }
            }
        rt_check("entry",dist>0,"scouted entrance %d slabs from the castle Heart",dist);
        if (!dist) {rt_done(); return;}
        rt_slab(p,bx,by,SlbT_CLAIMED);
        int64_t bxw,byw;
        world_slab_to_world(bx,by,&bxw,&byw);
        rt_value("approach","world %ld,%ld, ownership %ld visible %d, drop %d",(long)bxw,(long)byw,
            slabmap_owner(get_slabmap_block(bx,by)),subtile_revealed(slab_subtile_center(bx),slab_subtile_center(by),p),
            can_drop_thing_here_as(slab_subtile_center(bx),slab_subtile_center(by),p,0,true));
        player_add_offmap_gold(p,120000);
        for (int i=0;i<30;++i)
            rt_make_one(p,i%3 ? "KNIGHT" : "DARK_MISTRESS",10,i%5-2,i/5+1);
        set_autopilot_type(p,1);
        if (!(get_players_num_dungeon(p)->computer_enabled&1)) toggle_computer_player(p);
    }
    int eyes=0,gates=0,hp=0,guards=0,party=0,vampires=0;
    for (int i=1;i<THINGS_COUNT;++i)
    {
        const struct Thing *u=thing_get(i);
        if (!thing_exists(u) || u->health<=0) continue;
        if (u->owner==black)
        {
            if (undead_eye(u)) { ++eyes; hp+=u->health; }
            if (undead_sealed(u)) ++gates;
            if (u->class_id==TCls_Creature)
            {
                guards++;
                if (undead_castle_vampire(u)) vampires++;
            }
        }
        if (u->owner!=p || u->class_id!=TCls_Creature || thing_is_creature_digger(u) || thing_is_picked_up(u)) continue;
        if (slabmap_owner(get_slabmap_block(subtile_slab(u->mappos.x.stl.num),subtile_slab(u->mappos.y.stl.num)))==black)
            ++party;
    }
    if (t==220)
    {
        first=eyes;
        first_gate=gates;
        rt_check("castle",eyes==8 && gates==8 && guards>0 && vampires>0,"%d eyes %d gates %d guards %d Vampires",eyes,gates,guards,vampires);
    }
    if (pool && !eyes && !gates && first_gate && !rt_pool_fighter) rt_assistpool_contact(p,black);
    high=max(high,party);
    if (gates<first_gate && eyes<=4) breach=1;
    if (t%400==0)
        rt_value("progress","%d eyes (%d hp), %d sealed doors, %d guards, %d Vampires, %d invaders",
            eyes,hp,gates,guards,vampires,party);
    if (t>=12000 || !thing_exists(find_players_dungeon_heart(black)))
    {
        if (pool) rt_check("withdraw",rt_pool_dry,"fighter %d, picked %d, landed on owned ground %d",
            rt_pool_fighter,rt_pool_picked,rt_pool_dry);
        rt_check("deployment",high>0 && high<=20,"peak %d in the castle",high);
        rt_check("outer",first==8 && breach,"remaining %d eyes, %d gates",eyes,gates);
        rt_check("inner",first==8 && !gates && !eyes,"%d eyes, %d seals",eyes,gates);
        rt_check("victory",!thing_exists(find_players_dungeon_heart(black)),"guards %d Vampires %d",guards,vampires);
        rt_done();
    }
}

/* Inspect physical doors and walls at the same generated sites as
 * rt_vault_server. Never activate a prop or give the assistant an answer. */
static void rt_assistvault_server(void)
{
    const PlayerNumber h=rt_human();
    const GameTurn t=game.play_gameturn;
    static const int origin[][2]={{-74,52},{-25,-90},{74,75},{117,5},{54,-70}};
    if (h<0 || t<100 || t%10) return;
    if (t==100)
    {
        player_add_offmap_gold(h,90000);
        for (int i=0;i<12;i++) rt_make_one(h,i%3 ? "ORC" : "DARK_MISTRESS",10,i%5-2,i/5+2);
        set_power_available(h,PwrK_LIGHTNING,0,0);
        world_assist_command(-1,h,"puzzles manual");
        world_assist_command(-1,h,"books manual");
        set_autopilot_type(h,1);
        if (!(get_players_num_dungeon(h)->computer_enabled&1)) toggle_computer_player(h);
    }
    int openings=0;
    for (int j=VkStatue; j<=VkWards; j++)
    {
        if (j==VkWards && t<1800) continue;
        int x=origin[j][0],y=origin[j][1];
        world_load_chunks_round_world(x,y,1);
        if (t<180 || (j==VkWards && t<1850)) continue;
        struct WgStructRef ref;
        MapSlabCoord a,b;
        if (wg_structures_in(world_generator(),x,y,x,y,1u<<WgT_Reward,&ref,1)!=1 || !ref.vault ||
            vault_plan(ref.vault).kind!=j || !world_engine_slab(x,y,&a,&b))
        {
            rt_check("site",false,"missing vault %d at %d,%d",j,x,y);
            rt_done();
            return;
        }
        const struct VaultPlan plan=vault_plan(ref.vault);
        const int gx=a+vault_dx(plan.turn,2,plan.shift),gy=b+vault_dy(plan.turn,2,plan.shift);
        const int sx=a+vault_dx(plan.turn,-1,plan.side),sy=b+vault_dy(plan.turn,-1,plan.side);
        const struct Thing *obj=rt_vault_prop(sx,sy);
        if (t==300 && j==VkStatue)
            rt_check("fog",vault_object(obj,VoStatue) && !subtile_revealed(obj->mappos.x.stl.num,obj->mappos.y.stl.num,h)
                && slab_is_wall(gx,gy),"unscouted statue and closed wall");
        if (t==(j==VkWards ? 1850 : 350))
        {
            const int x0=a+vault_dx(plan.turn,-8,-8),x1=a+vault_dx(plan.turn,2,8);
            const int y0=b+vault_dy(plan.turn,-8,-8),y1=b+vault_dy(plan.turn,2,8);
            reveal_map_area(h,slab_subtile(min(x0,x1),0),slab_subtile(max(x0,x1),2),
                slab_subtile(min(y0,y1),0),slab_subtile(max(y0,y1),2));
            if (j==VkLibrary)
            {
                const struct SlabMap *s=get_slabmap_block(sx,sy);
                rt_value("shelves","Library has owner %ld room %d at %d,%d",slabmap_owner(s),s->room_index,sx,sy);
            }
            if (j==VkWards)
            {
                rt_slab(h,a+vault_dx(plan.turn,-3,0),b+vault_dy(plan.turn,-3,0),SlbT_CLAIMED);
                const struct Thing *gate=get_door_for_position(slab_subtile_center(gx),slab_subtile_center(gy));
                rt_check("sealed",thing_exists(gate) && undead_sealed(gate),"shielded door before the sortie");
            }
        }
        if (t==500 && j==VkStatue)
            rt_check("puzzles",vault_object(obj,VoStatue) && thing_revealed(obj,h) && slab_is_wall(gx,gy),
                "scouted statue untouched while puzzles are manual");
        if (t==700 && j==VkBrazier)
            rt_check("unavailable",vault_object(obj,VoCold) && slab_is_wall(gx,gy),"no Lightning available");
        if (t==700 && j==VkLibrary)
            rt_check("manual",slab_is_wall(gx,gy),"passage stays closed while books are manual");
        if (t==1700 && j<VkWards)
        {
            int passages=0;
            for (int k=-plan.wide;k<=plan.wide;k++)
                passages+=get_slabmap_block(gx+vault_dx(plan.turn,0,k),gy+vault_dy(plan.turn,0,k))->kind==SlbT_PATH;
            const char *check=j==VkLibrary ? "shelf" : j==VkStatue ? "statue" : "brazier";
            rt_check(check,passages==2*plan.wide+1 && (j!=VkBrazier || vault_object(obj,VoLit)),
                "open passages %d of %d",passages,2*plan.wide+1);
        }
        if (j==VkWards && t>=2000)
        {
            int wards=0;
            for (int k=0;k<2;k++)
            {
                const int u=plan.arm[k],v=k ? 5 : -5;
                wards+=vault_object(rt_vault_prop(a+vault_dx(plan.turn,u,v),b+vault_dy(plan.turn,u,v)),VoWard);
            }
            const struct Thing *door=get_door_for_position(slab_subtile_center(gx),slab_subtile_center(gy));
            if (!wards && !thing_exists(door)) openings=1;
            if (openings || t>=5400)
                rt_check("wards",openings,"remaining garnets %d, door %d",wards,thing_exists(door));
        }
    }
    if (t==500) world_assist_command(-1,h,"puzzles auto");
    if (t==700)
    {
        set_power_available(h,PwrK_LIGHTNING,1,1);
        world_assist_command(-1,h,"books auto");
    }
    if (openings || t>=5400) rt_done();
}

/* Freeze between observation and execution, in the same simulation
 * turn. This also makes automatic camera/page loading irrelevant. */
static void rt_assiststream_server(void)
{
    const PlayerNumber p=rt_human();
    MapSlabCoord hx,hy,x,y;
    if (p<0 || game.play_gameturn!=220 || !rt_heart_slab(p,&hx,&hy)) return;
    struct Dungeon *d=get_players_num_dungeon(p);
    player_add_offmap_gold(p,60000);
    for (int i=0;i<7;++i) rt_make_one(p,"ORC",5,i%3-1,i/3+2);
    int64_t wx,wy;
    world_slab_to_world(hx,hy,&wx,&wy);
    wx=(wx+79)/16*16;
    if (wx<48) wx=64;
    for (int64_t k=wx; k>=wx-80; k-=16)
        world_load_chunks_round_world(k,wy,1);
    if (!world_engine_slab(wx,wy,&x,&y)) { rt_check("known",false,"no fixture page"); rt_done(); return; }
    for (int i=hx+1;i<x;++i)
    {
        if (!world_slab_loaded(i,y)) { rt_check("known",false,"fixture gap"); rt_done(); return; }
        if (!get_slabmap_block(i,y)->room_index) rt_slab(p,i,y,SlbT_CLAIMED);
    }
    for (int i=0;i<9;++i)
        rt_slab(game.neutral_player_num,x+i,y,i==6 ? SlbT_PATH : SlbT_EARTH);
    reveal_map_area(p,slab_subtile(x-2,0),slab_subtile(x+7,2),slab_subtile(y-1,0),slab_subtile(y+1,2));
    world_progress_drop_books(slab_subtile_center(x+6),slab_subtile_center(y),1,0,1);
    world_assist_command(-1,p,"books manual");
    set_autopilot_type(p,1);
    if (!(d->computer_enabled&1)) toggle_computer_player(p);
    struct Computer2 *comp=get_computer_player(p);
    const struct Coord3d heart=find_players_dungeon_heart(p)->mappos;
    struct AssistOrders o=world_assist_plan(p,KaiA_Aggressive,comp,&heart,NULL);
    rt_check("known",o.dig && o.x==wx+6 && o.y==wy && o.edge_x==wx-1,
        "goal %ld,%ld, edge %ld, page %ld",(long)o.x,(long)o.y,(long)o.edge_x,(long)wx);
    world_test_stray_freeze(x,y);
    o=world_assist_plan(p,KaiA_Aggressive,comp,&heart,NULL);
    rt_check("frozen",!world_slab_loaded(x,y) && o.x==wx+6 && o.y==wy && o.dig && !o.party,
        "page loaded %d goal %ld,%ld party %d",world_slab_loaded(x,y),(long)o.x,(long)o.y,o.party);
    const int sx=slab_subtile_center(x+2),sy=slab_subtile_center(y);
    tag_blocks_for_digging_in_area(sx,sy,p); /* the player's mark */
    world_assist_route(comp,p,&o);
    int n=0;
    for (int i=0;i<10;++i) n+=world_dig_mark_held(x+i,y,p);
    rt_check("queued",!world_slab_loaded(x,y) && n>=6 && n<=12 && world_assist_mark_space(p)==13-n,
        "%d held, %d assistant slots free",n,world_assist_mark_space(p));
    /* Replace an assistant mark by hand, then simulate a breach. */
    untag_blocks_for_digging_in_area(sx+3,sy,p);
    tag_blocks_for_digging_in_area(sx+3,sy,p);
    const size_t bytes=world_assist_size();
    uint8_t *copy=malloc(bytes);
    TbBool restored=false;
    if (copy && bytes)
    {
        world_assist_save(copy);
        restored=world_assist_load(copy,bytes);
    }
    free(copy);
    ++d->times_broken_into;
    struct AssistOrders home=world_assist_plan(p,KaiA_Aggressive,comp,&heart,NULL);
    n=0;
    for (int i=0;i<10;++i) n+=world_dig_mark_held(x+i,y,p);
    rt_check("pause",restored && !home.dig && n==2 && world_dig_mark_held(x+2,y,p) && world_dig_mark_held(x+3,y,p),
        "after save and breach %d held, %d slots free",n,world_assist_mark_space(p));
    world_load_chunks_round_world(wx,wy,0);
    rt_check("thaw",world_slab_loaded(x,y) && find_from_task_list_by_slab(p,x+2,y)>=0 &&
        find_from_task_list_by_slab(p,x+3,y)>=0 && find_from_task_list_by_slab(p,x+1,y)<0,
        "two player marks restored on real earth");
    set_room_available(p,RoK_BRIDGE,1,1);
    rt_slab(game.neutral_player_num,x,y,SlbT_WATER);
    reveal_map_area(p,slab_subtile(x-1,0),slab_subtile(x+2,2),slab_subtile(y-1,0),slab_subtile(y+1,2));
    const long gold=d->total_money_owned;
    o.reserve=gold;
    world_assist_route(comp,p,&o);
    rt_check("payroll",get_slabmap_block(x,y)->kind==SlbT_WATER && d->total_money_owned==gold,
        "bridge waits when all funds are reserved");
    o.reserve=2000;
    world_assist_route(comp,p,&o);
    rt_check("bridge",get_slabmap_block(x,y)->kind==SlbT_BRIDGE && d->total_money_owned<gold,
        "slab %d, price paid %ld",get_slabmap_block(x,y)->kind,gold-d->total_money_owned);
    rt_done();
}

/* A distant Imp on an empty hero floor and a battle notice from the
 * same road. The actual attacker only appears after the quiet interval. */
static void rt_assistedge_server(void)
{
    const PlayerNumber p=rt_human();
    MapSlabCoord hx,hy;
    const GameTurn t=game.play_gameturn;
    if (p<0 || t<100 || !rt_heart_slab(p,&hx,&hy)) return;
    static ThingIndex imp;
    static int first,second,returned;
    static GameTurn queued;
    static int diverted,prepared;
    if (t==100)
    {
        player_add_offmap_gold(p,30000);
        rt_give(p,"ORC",4,5);
        for (int i=3;i<=26;++i) rt_slab(p,hx+i,hy,SlbT_CLAIMED);
        rt_slab(PLAYER_GOOD,hx+25,hy,SlbT_CLAIMED);
        reveal_map_area(p,slab_subtile(hx,0),slab_subtile(hx+26,2),slab_subtile(hy-1,0),slab_subtile(hy+1,2));
        game.map_changed_for_navigation=1;
    }
    if (t<220) return;
    const struct Coord3d home=find_players_dungeon_heart(p)->mappos;
    struct Coord3d far=home;
    far.x.val=subtile_coord_center(slab_subtile_center(hx+25));
    far.z.val=get_floor_height_at(&far);
    if (t==220)
    {
        struct Thing *u=rt_make_one(p,"IMP",2,75,0);
        if (!thing_exists(u)) { rt_check("quiet",false,"missing Imp"); rt_done(); return; }
        imp=u->index;
        creature_control_get_from_thing(u)->stopped_for_hand_turns=220;
        set_autopilot_type(p,KaiA_Aggressive+1);
        if (!(get_players_num_dungeon(p)->computer_enabled&1)) toggle_computer_player(p);
    }
    struct Thing *u=thing_get(imp);
    if (thing_exists(u) && u->owner==p && u->creation_turn==220)
    {
        if (thing_is_in_computer_power_hand_list(u,p))
        {
            if (t<320) first=1;
            else second=1;
        }
        if (second && !thing_is_picked_up(u) && get_2d_distance(&u->mappos,&home)<8*COORD_PER_SLB) returned=1;
    }
    if (t==320)
    {
        rt_check("quiet",!first && slabmap_owner(get_slabmap_block(hx+25,hy))==PLAYER_GOOD &&
            thing_exists(u) && get_2d_distance(&u->mappos,&far)<COORD_PER_SLB,
            "Imp on empty hero ground, pickups %d",first);
        struct Thing *foe=create_creature(&far,get_id(creature_desc,"DWARFA"),PLAYER_GOOD);
        if (thing_exists(foe)) creature_control_get_from_thing(foe)->stopped_for_hand_turns=200;
    }
    if (t==510) rt_check("danger",second && returned,"picked up %d, back at home %d",second,returned);
    if (queued)
    {
        struct Computer2 *comp=get_computer_player(p);
        const struct Dungeon *d=comp->dungeon;
        int guard=0;
        for (ThingIndex i=d->creatr_list_start;i && guard++<CREATURES_COUNT;)
        {
            const struct Thing *unit=thing_get(i);
            const struct CreatureControl *c=creature_control_get_from_thing(unit);
            if (thing_is_invalid(unit) || creature_control_invalid(c)) break;
            i=c->players_next_creature_idx;
            if (!thing_is_creature_digger(unit) && !thing_is_picked_up(unit) &&
                get_2d_distance(&unit->mappos,&far)<5*COORD_PER_SLB) diverted=1;
        }
        if (t>=queued+96)
        {
            const TbBool pending=is_task_in_progress(comp,CTT_MoveCreaturesToDefend) ||
                is_task_in_progress(comp,CTT_MagicCallToArms);
            /* The parchment shows a landing in darkness. It must be
             * sufficient to keep a work order away from the raider. */
            int dots=0,exposed=0;
            for (ThingIndex j=get_list_for_thing_class(TCls_Creature)->index;j;)
            {
                const struct Thing *raider=thing_get(j);
                if (!thing_exists(raider)) break;
                j=raider->next_of_class;
                if (world_raid_hero_target(raider)!=p || world_raid_hero_retreating(raider)) continue;
                const MapSubtlCoord sx=raider->mappos.x.stl.num,sy=raider->mappos.y.stl.num;
                if (subtile_revealed(sx,sy,p)) continue;
                ++dots;
                if (world_keeper_ai_imp_job_ok(p,sx,sy,DigTsk_DigOrMine)) ++exposed;
            }
            const TbBool safe=world_keeper_ai_imp_job_ok(p,home.x.stl.num,home.y.stl.num,DigTsk_DigOrMine);
            rt_check("marker",dots && !exposed && safe,"%d raid markers in fog, %d accepted jobs there, safe job %d",
                dots,exposed,safe);
            rt_check("queued",prepared && !diverted && !pending,"both queued %d, diverted %d, pending %d",
                prepared,diverted,pending);
            /* The new ability point can arrive while a second raid
             * window is still open. Reproduce the full queue at a breach. */
            struct Dungeon *owner=comp->dungeon;
            const unsigned int old_length=owner->digger_stack_length;
            for (int j=world_imp_count(p);j<13;++j) rt_make_one(p,"IMP",1,j%4-2,j/4+1);
            world_pentagram_seat_reset(p,false);
            world_set_player_xp(p,world_pentagram_level_xp(1));
            world_assist_command(-1,p,"points auto");
            owner->times_broken_into++;
            owner->digger_stack_length=32;
            world_assist_plan(p,KaiA_Aggressive,comp,&home,NULL);
            owner->digger_stack_length=old_length;
            const int cap=world_pentagram_imp_cap(p,world_imp_cap_base(p));
            rt_check("pressure",world_raid_on(p) && world_pentagram_spent(p)==1 && cap==15,
                "raid active %d, %d spent, Imp cap %d",world_raid_on(p),world_pentagram_spent(p),cap);
            rt_done();
        }
        return;
    }
    if (t>=864 && world_raid_on(p) && !world_raid_at_dungeon(p,28))
    {
        struct Computer2 *comp=get_computer_player(p);
        far.x.val=subtile_coord_center(slab_subtile_center(hx+23));
        const TbBool moved=create_task_move_creatures_to_defend(comp,&far,4,0);
        const TbBool called=create_task_magic_battle_call_to_arms(comp,&far,100,4);
        rt_check("reserve",!moved && !called,"distant alert during raid, group drop %d, Call to Arms %d",moved,called);
        /* Give the task processor orders that predate Assist taking
         * over, without changing the schedule or the live raiders. */
        const int enabled=comp->dungeon->computer_enabled;
        comp->dungeon->computer_enabled&=~1;
        prepared=create_task_move_creatures_to_defend(comp,&far,4,0) &&
            create_task_magic_battle_call_to_arms(comp,&far,100,4);
        comp->dungeon->computer_enabled=enabled;
        queued=t;
    }
    else if (t>3600) { rt_check("reserve",false,"no live raid"); rt_done(); }
}

/* Ring a real Fortress bell without waiting two days for it. The
 * banner marks the seam, not the hidden Tunneller's whereabouts. */
static void rt_assistbell_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    MapSlabCoord hx,hy;
    if (p<0 || t<100 || !rt_heart_slab(p,&hx,&hy)) return;
    static GameTurn alarm;
    static GameTurn sighted;
    static int guards;
    if (t==100)
    {
        player_add_offmap_gold(p,45000);
        rt_give(p,"ORC",10,5);
        for (int i=3;i<=24;++i)
        {
            rt_slab(p,hx+i,hy,SlbT_CLAIMED);
            rt_slab(p,hx+i,hy-1,SlbT_WALLDRAPE);
            rt_slab(p,hx+i,hy+1,SlbT_WALLDRAPE);
        }
        reveal_map_area(p,slab_subtile(hx,0),slab_subtile(hx+24,2),slab_subtile(hy-1,0),slab_subtile(hy+1,2));
        game.map_changed_for_navigation=1;
        const struct Thing *u=rt_make_one(p,"IMP",1,39,0);
        world_alarm_gold_mined(u,slab_subtile_center(hx+14),slab_subtile_center(hy),5000);
    }
    if (!alarm)
    {
        MapCoord x,y;
        if (!world_alarm_flags(&x,&y,1))
        {
            if (t>3000) { rt_check("flag",false,"no public warning"); rt_done(); }
            return;
        }
        alarm=t;
        rt_check("flag",!world_raid_on(p) && subtile_slab(coord_subtile(x))==hx+14,
            "warning %lu, regular raid %d",(unsigned long)t,world_raid_on(p));
        set_autopilot_type(p,KaiA_Aggressive+1);
        if (!(get_players_num_dungeon(p)->computer_enabled&1)) toggle_computer_player(p);
    }
    const GameTurn dt=t-alarm;
    if (dt==128)
    {
        char panel[288]={0};
        world_assist_panel(p,NULL,panel,sizeof(panel));
        int count=0,hidden=0,guard=0;
        for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index;i && guard++<CREATURES_COUNT;)
        {
            struct Thing *u=thing_get(i);
            if (thing_is_invalid(u)) break;
            i=u->next_of_class;
            if (!world_alarm_hero(u)) continue;
            if (!subtile_revealed(u->mappos.x.stl.num,u->mappos.y.stl.num,p)) ++hidden;
            struct Coord3d pos=find_players_dungeon_heart(p)->mappos;
            pos.x.val=subtile_coord_center(slab_subtile_center(hx+19+count%2));
            pos.z.val=get_floor_height_at(&pos);
            move_thing_in_map(u,&pos);
            reset_interpolation_of_thing(u);
            creature_control_get_from_thing(u)->stopped_for_hand_turns=230;
            ++count;
        }
        rt_check("warning",hidden==3 && count==3 && strstr(panel,"Preparing") &&
            strstr(panel,"Alarm Bell") && !strstr(panel,"Nearest raiders"),
            "%d of %d in fog, preparing %d, alarm advice %d",hidden,count,!!strstr(panel,"Preparing"),!!strstr(panel,"Alarm Bell"));
    }
    if (dt>128 && dt<=330)
    {
        /* Observe the live warning while there are still heroes to
         * identify. The guards can kill the last one before turn 330. */
        if (!sighted && dt%8==0)
        {
            char panel[288]={0};
            world_assist_panel(p,NULL,panel,sizeof(panel));
            if (strstr(panel,"Defending") && strstr(panel,"Alarm party") && !world_raid_on(p))
                sighted=t;
        }
        int n=0;
        for (ThingIndex i=get_players_num_dungeon(p)->creatr_list_start;i && n++<CREATURES_COUNT;)
        {
            const struct Thing *u=thing_get(i);
            if (thing_is_invalid(u)) break;
            i=creature_control_get_from_thing(u)->players_next_creature_idx;
            if (!thing_is_picked_up(u) && !thing_is_creature_digger(u) &&
                subtile_slab(u->mappos.x.stl.num)>=hx+8) guards=1;
        }
    }
    if (dt==330)
        rt_check("sight",sighted && guards,"defending against the alarm party at %lu, guard on the road %d",
            (unsigned long)sighted,guards);
    if (dt>=1100)
    {
        char panel[288]={0};
        world_assist_panel(p,NULL,panel,sizeof(panel));
        rt_check("clear",sighted && !strstr(panel,"Alarm Bell") && !strstr(panel,"Alarm party") &&
            !strstr(panel,"Defending"),"banner %d, party %d, defending %d",
            !!strstr(panel,"Alarm Bell"),!!strstr(panel,"Alarm party"),!!strstr(panel,"Defending"));
        rt_done();
    }
}

/* An Imp is already travelling when another dies on its road. Later
 * put one actual raider at the Heart and another beside the far Imp.
 * Observe the locations after the Hand releases both workers. */
static void rt_assistevac_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    MapSlabCoord hx,hy;
    if (p<0 || t<100 || !rt_heart_slab(p,&hx,&hy)) return;
    static ThingIndex runner,imps[2];
    static int crossed,lifted,landed,unsafe;
    static GameTurn alarm;
    if (t==100)
    {
        player_add_offmap_gold(p,30000);
        rt_give(p,"ORC",4,5);
        for (int i=-18;i<=26;++i)
        {
            if (abs(i)<=2) continue;
            rt_slab(i==24 ? PLAYER_GOOD : p,hx+i,hy,SlbT_CLAIMED);
            rt_slab(p,hx+i,hy-1,SlbT_WALLDRAPE);
            rt_slab(p,hx+i,hy+1,SlbT_WALLDRAPE);
        }
        reveal_map_area(p,slab_subtile(hx-18,0),slab_subtile(hx+26,2),slab_subtile(hy-1,0),slab_subtile(hy+1,2));
        game.map_changed_for_navigation=1;
    }
    if (t==220)
    {
        set_autopilot_type(p,KaiA_Aggressive+1);
        if (!(get_players_num_dungeon(p)->computer_enabled&1)) toggle_computer_player(p);
        struct Thing *u=rt_make_one(p,"IMP",2,24,0);
        struct Thing *worker=rt_make_one(p,"IMP",1,42,0);
        const int ok=thing_exists(u) && thing_exists(worker) && setup_person_move_to_position(u,
            slab_subtile_center(hx+24),slab_subtile_center(hy),NavRtF_Default);
        rt_check("start",ok,"runner assigned to the far end of a 16-slab road %d",ok);
        if (!ok) { rt_done(); return; }
        u->continue_state=CrSt_ImpArrivesAtConvertDungeon;
        runner=u->index;
        kill_creature(worker,INVALID_THING,-1,CrDed_NoEffects|CrDed_NoUnconscious);
    }
    if (t>=220 && t<=620)
    {
        const struct Thing *u=thing_get(runner);
        if (thing_is_in_computer_power_hand_list(u,p)) lifted|=4;
        if (!thing_is_picked_up(u) && subtile_slab(u->mappos.x.stl.num)>=hx+14) crossed=1;
        if (t==620) rt_check("road",!crossed && (lifted&4),"crossed after loss %d, rescued %d",crossed,!!(lifted&4));
    }
    if (t<=620) return;
    struct Coord3d posts[2];
    for (int k=0;k<2;++k)
    {
        posts[k]=find_players_dungeon_heart(p)->mappos;
        posts[k].x.val=subtile_coord_center(slab_subtile_center(hx+(k ? 23 : 1)));
        posts[k].z.val=get_floor_height_at(&posts[k]);
    }
    if (!alarm && world_raid_on(p) && (t+p*7)%64==62)
    {
        int n=0,guard=0;
        for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index;i && guard++<CREATURES_COUNT;)
        {
            struct Thing *u=thing_get(i);
            if (thing_is_invalid(u)) break;
            i=u->next_of_class;
            if (world_raid_hero_target(u)!=p) continue;
            move_thing_in_map(u,&posts[n++%2]);
            reset_interpolation_of_thing(u);
            creature_control_get_from_thing(u)->stopped_for_hand_turns=220;
        }
        rt_check("raid",n>=2,"%d raiders at the Heart and the far road",n);
        if (n<2) { rt_done(); return; }
        for (int k=0;k<2;++k)
        {
            struct Thing *u=rt_make_one(p,"IMP",2,k ? 66 : 6,0);
            if (!thing_exists(u)) { rt_check("landing",false,"missing Imp"); rt_done(); return; }
            creature_control_get_from_thing(u)->stopped_for_hand_turns=220;
            imps[k]=u->index;
        }
        alarm=t;
    }
    if (!alarm)
    {
        if (t>4000) { rt_check("raid",false,"no raid"); rt_done(); }
        return;
    }
    for (int k=0;k<2;++k)
    {
        const struct Thing *u=thing_get(imps[k]);
        if (!thing_exists(u) || u->creation_turn!=(int32_t)alarm) continue;
        if (thing_is_in_computer_power_hand_list(u,p))
        {
            const struct ComputerTask *carry=get_task_in_progress(get_computer_player(p),CTT_MoveCreatureToPos);
            if (carry && !(lifted&(1<<k)))
                rt_value("hand","Imp %d index %d, task index %d, to (%d,%d) from Heart",k,(int)u->index,
                    (int)carry->move_to_pos.target_thing_idx,
                    (int)subtile_slab(carry->move_to_pos.target_pos.x.stl.num)-hx,
                    (int)subtile_slab(carry->move_to_pos.target_pos.y.stl.num)-hy);
            lifted|=1<<k;
        }
        if (!(lifted&(1<<k)) || (landed&(1<<k)) || thing_is_picked_up(u)) continue;
        landed|=1<<k;
        rt_value("drop","Imp %d now (%d,%d) from Heart, %d and %d subtiles from raid landings",
            k,(int)subtile_slab(u->mappos.x.stl.num)-hx,(int)subtile_slab(u->mappos.y.stl.num)-hy,
            (int)(get_2d_distance(&u->mappos,&posts[0])/COORD_PER_STL),(int)(get_2d_distance(&u->mappos,&posts[1])/COORD_PER_STL));
        for (int j=0;j<2;++j)
            if (get_2d_distance(&u->mappos,&posts[j])<=6*COORD_PER_SLB) unsafe|=1<<k;
    }
    if (landed==3 || t>=alarm+200)
    {
        rt_check("landing",landed==3 && !unsafe,"landed near worker %d, far worker %d, unsafe drops %d",
            landed&1,!!(landed&2),(unsafe&1)+!!(unsafe&2));
        rt_done();
    }
}

/* Use the first real raid, with its public map dots on opposite sides of
 * the Heart. Check actual pickups and landings between economic ticks. */
static void rt_assistrelief_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    MapSlabCoord hx,hy;
    if (p<0 || t<100 || !rt_heart_slab(p,&hx,&hy)) return;
    static GameTurn alarm;
    static ThingIndex ids[12],wounded;
    static unsigned int lifted;
    static int west,east,evacuated,safe;
    if (t==100)
    {
        player_add_offmap_gold(p,50000);
        for (int i=0;i<12;++i) ids[i]=rt_make_one(p,"ORC",6,i%4-2,i/4+1)->index;
        for (int i=-26;i<=26;++i)
        {
            if (abs(i)<=2) continue;
            rt_slab(p,hx+i,hy,SlbT_CLAIMED);
            rt_slab(p,hx+i,hy-1,SlbT_WALLDRAPE);
            rt_slab(p,hx+i,hy+1,SlbT_WALLDRAPE);
        }
        reveal_map_area(p,slab_subtile(hx-26,0),slab_subtile(hx+26,2),slab_subtile(hy-1,0),slab_subtile(hy+1,2));
        game.map_changed_for_navigation=1;
    }
    const struct Coord3d heart=find_players_dungeon_heart(p)->mappos;
    if (!alarm && world_raid_on(p) && (t+p*7)%64==62)
    {
        int n=0,guard=0;
        for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index;i && guard++<CREATURES_COUNT;)
        {
            struct Thing *u=thing_get(i);
            if (thing_is_invalid(u)) break;
            i=u->next_of_class;
            if (world_raid_hero_target(u)!=p) continue;
            struct Coord3d pos=heart;
            pos.x.val=subtile_coord_center(slab_subtile_center(hx+(n%2 ? -25 : 25)));
            pos.z.val=get_floor_height_at(&pos);
            move_thing_in_map(u,&pos);
            reset_interpolation_of_thing(u);
            creature_control_get_from_thing(u)->stopped_for_hand_turns=150;
            n++;
        }
        rt_check("raid",n>=2,"%d raiders on the two roads at %lu",n,(unsigned long)t);
        if (n<2) { rt_done(); return; }
        for (int k=0;k<12;k++)
        {
            struct Thing *u=thing_get(ids[k]);
            if (!thing_exists(u) || u->owner!=p || u->creation_turn!=100) continue;
            initialise_thing_state(u,CrSt_CreatureDoingNothing);
            move_thing_in_map(u,&heart);
            reset_interpolation_of_thing(u);
        }
        set_autopilot_type(p,KaiA_Move+1);
        if (!(get_players_num_dungeon(p)->computer_enabled&1)) toggle_computer_player(p);
        alarm=t+2;
    }
    if (!alarm || t<alarm)
    {
        if (t>4000) { rt_check("raid",false,"no raid"); rt_done(); }
        return;
    }
    const GameTurn dt=t-alarm;
    int reserve=0;
    for (int k=0;k<12;++k)
    {
        struct Thing *u=thing_get(ids[k]);
        if (!thing_exists(u) || u->owner!=p || u->creation_turn!=100) continue;
        if (thing_is_picked_up(u))
        {
            if (thing_is_in_computer_power_hand_list(u,p))
            {
                lifted|=1u<<k;
                if (wounded==u->index) evacuated=1;
            }
            continue;
        }
        const int dx=subtile_slab(u->mappos.x.stl.num)-hx;
        if (abs(dx)<6) ++reserve;
        if (!(lifted&(1u<<k))) continue;
        if (dx<-8) west=1;
        if (dx>8) east=1;
        if (dt==69 && !wounded && abs(dx)>9 && !creature_is_being_dropped(u))
        {
            wounded=u->index;
            initialise_thing_state(u,CrSt_CreatureCombatFlee);
            u->health=creature_control_get_from_thing(u)->max_health/5;
        }
        if (evacuated && u->index==wounded && get_2d_distance(&u->mappos,&heart)<3*COORD_PER_SLB) safe=1;
    }
    if (dt==61)
    {
        rt_check("reinforce",west && east,"within 61 turns west %d, east %d",west,east);
        rt_check("reserve",reserve>=4,"%d of 12 still near the Heart",reserve);
    }
    if (dt==123)
    {
        rt_check("evacuate",wounded && evacuated && safe,"wounded %d, lifted %d, safe %d before next planning turn",
            wounded,evacuated,safe);
        rt_done();
    }
}

/* A real third-day Siege with the public dial, the normal assault
 * controller and a mixed garrison. No simulated 'under attack' flag. */
static void rt_assistwatch_server(void)
{
    const PlayerNumber h=rt_human();
    const GameTurn t=game.play_gameturn;
    static GameTurn expand,prepare,fortify,landed,defend,recover,resume;
    static int marks,pause,approaches,multiple;
    if (h<0 || t<100) return;
    if (t==100)
    {
        player_add_offmap_gold(h,100000);
        for (int i=0;i<18;++i) rt_make_one(h,i%3 ? "ORC" : "DARK_MISTRESS",8,i%5-2,i/5+2);
        set_autopilot_type(h,1);
        if (!(get_players_num_dungeon(h)->computer_enabled&1)) toggle_computer_player(h);
    }
    if (t%16) return;
    char plan[288];
    if (!world_assist_panel(h,"",plan,sizeof(plan))) return;
    if (world_raid_on(h))
    {
        if (!landed) landed=t;
        if (world_raid_at_dungeon(h,28)) approaches++;
        if (strstr(plan," approaches.")) ++multiple;
    }
    if (strstr(plan,"Expanding"))
    {
        if (!expand) expand=t;
        if (!resume && recover) resume=t;
        if (!prepare) marks=max(marks,12-world_assist_mark_space(h));
    }
    if (strstr(plan,"Preparing") && strstr(plan,"Siege") && !prepare) prepare=t;
    if (strstr(plan,"Fortifying") && strstr(plan,"Siege"))
    {
        if (!fortify) fortify=t;
        if (world_assist_mark_space(h)==12) pause++;
    }
    if (!defend && landed && strstr(plan,"Defending") && strstr(plan,"Siege")) defend=t;
    if (defend && !world_raid_on(h) && !recover && strstr(plan,"Recovering")) recover=t;
    if (t%800==0) rt_value("watch","%s",plan+3+ASSIST_PANEL_FIELDS+1);
    if (resume || t>=12480)
    {
        const struct Thing *heart=find_players_dungeon_heart(h);
        rt_check("explore",expand && marks && expand<prepare,"expansion %lu, peak %d marks",(unsigned long)expand,marks);
        rt_check("prepare",prepare && prepare<fortify,"prepare %lu, fortify %lu",(unsigned long)prepare,(unsigned long)fortify);
        rt_check("pause",fortify && fortify<landed && pause,"clear roadmap on %d samples, landing %lu",pause,(unsigned long)landed);
        rt_check("defend",landed && defend>=landed && defend<=landed+64,"defended at %lu, %d close samples",
            (unsigned long)defend,approaches);
        rt_check("fronts",multiple>0,"several approaches on %d samples",multiple);
        rt_check("recover",recover>defend && resume>recover,"recovered %lu, expanded again %lu",
            (unsigned long)recover,(unsigned long)resume);
        rt_check("heart",thing_exists(heart) && heart->health>0,"heart hp %ld",thing_exists(heart)?(long)heart->health:0L);
        rt_done();
    }
}

/* Stop, select and run both upgrade tracks with real staff. Only skip
 * the middle of each bar. Paid work must start and finish each level. */
static struct WorldLevelEntry rt_current_level(PlayerNumber p,int where)
{
    struct WorldLevelEntry list[16];
    for (int k=2*where;k<2*where+2;++k)
    {
        int n=world_level_entries(p,k,list,16);
        for (int i=0;i<n;++i)
            if (list[i].focus) return list[i];
    }
    return (struct WorldLevelEntry){.entry=-1};
}

static void rt_assiststudy_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    static int worked[2], advanced[2], first[2], before[2], chosen[2], workers[2];
    if (p<0 || t<200) return;
    struct Dungeon *d=get_players_num_dungeon(p);
    if (t==200)
    {
        player_add_offmap_gold(p,80000);
        set_room_available(p,RoK_LIBRARY,1,1);
        set_room_available(p,RoK_WORKSHOP,1,1);
        set_trap_buildable_and_add_to_amount(p,get_id(trap_desc,"LIGHTNING"),1,0);
        set_door_buildable_and_add_to_amount(p,get_id(door_desc,"WOOD"),1,0);
        rt_room_beside_heart(p,"LIBRARY",1);
        rt_room_beside_heart(p,"WORKSHOP",-1);
        rt_give(p,"SORCEROR",3,5);
        rt_give(p,"TROLL",3,5);
        world_level_focus_packet(p,WRL_LEVEL_SWITCH);
        world_level_focus_packet(p,WRL_LEVEL_SWITCH+2);
        set_autopilot_type(p,1);
        if (!(d->computer_enabled&1)) toggle_computer_player(p);
    }
    if (t==440)
    {
        rt_check("off",world_level_focus(p)<0 && world_workshop_focus(p)<0 &&
            !game.world_room_researching[p] && !game.world_workshop_researching[p],
            "Library %d Workshop %d while switched off",world_level_focus(p),world_workshop_focus(p));
        world_level_focus_packet(p,WRL_LEVEL_SWITCH+1);
        world_level_focus_packet(p,WRL_LEVEL_SWITCH+3);
    }
    if (t<512 || t%16) return;
    for (int w=0;w<=1;++w)
    {
        struct WorldLevelEntry e=rt_current_level(p,w);
        int n=0;
        world_level_speed(p,w,&n);
        workers[w]=max(workers[w],n);
        if (e.chosen && e.owned) chosen[w]=1;
        if (!worked[w] && chosen[w] && n && e.bar>0 && e.need>e.bar)
        {
            worked[w]=e.bar;
            first[w]=e.entry;
            before[w]=e.level;
            const long skip=max(0L,(e.need-e.bar)/200-5);
            rt_value(w ? "smith":"scribe","%s level %d bar %ld of %ld, %d workers, skip %ld seconds",
                e.label,e.level,e.bar,e.need,n,skip);
            if (w) world_workshop_test_time(p,skip);
            else world_level_test_time(p,skip);
        }
        if (!worked[w] || advanced[w]) continue;
        for (int k=w*2;k<w*2+2;++k)
        {
            struct WorldLevelEntry list[16];
            const int entries=world_level_entries(p,k,list,16);
            for (int j=0;j<entries;++j)
                if (list[j].entry==first[w] && list[j].level>before[w]) advanced[w]=list[j].level;
        }
    }
    if ((advanced[0] && advanced[1]) || t>=4000)
    {
        rt_check("focus",chosen[0] && chosen[1],"chosen Library %d, Workshop %d",chosen[0],chosen[1]);
        rt_check("staff",worked[0] && worked[1],"paid bars %d/%d, staff peaks %d/%d",
            worked[0],worked[1],workers[0],workers[1]);
        rt_check("library",advanced[0],"entry %d level %d to %d",first[0],before[0],advanced[0]);
        rt_check("workshop",advanced[1],"entry %d level %d to %d",first[1],before[1],advanced[1]);
        rt_done();
    }
}

/* The expedition's question mark is in the outer room, two slabs from
 * the hidden seam. Verify visibility and payment separately from routing.
 * The planner receives neither the wall nor the rotation. */
static void rt_assistsight_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    if (p<0 || (t!=120 && t!=220 && t!=370 && t!=620)) return;
    const int x=-74,y=52;
    /* Do not keep the test area loaded. Only the eye can retain it
     * when the normal 200-turn freeze timer expires at turn 320. */
    if (t==120 || t==620) world_load_chunks_round_world(x,y,1);
    if (t<220) return;
    struct WgStructRef ref;
    MapSlabCoord a,b;
    if (wg_structures_in(world_generator(),x,y,x,y,1u<<WgT_Reward,&ref,1)!=1 ||
        !ref.vault || vault_plan(ref.vault).kind!=VkDirt || !world_engine_slab(x,y,&a,&b))
    {
        rt_check(t==370 ? "identify" : t==620 ? "remember" : "concealed",false,
            "passage missing or page frozen at %ld",(long)t);
        rt_done();
        return;
    }
    struct Dungeon *d=get_players_num_dungeon(p);
    const struct VaultPlan q=vault_plan(ref.vault);
    const int gx=a+vault_dx(q.turn,2,q.shift),gy=b+vault_dy(q.turn,2,q.shift);
    const int mark_x=a+vault_dx(q.turn,0,q.shift),mark_y=b+vault_dy(q.turn,0,q.shift);
    const struct Coord3d heart=find_players_dungeon_heart(p)->mappos;
    if (t==220)
    {
        player_add_offmap_gold(p,50000);
        rt_give(p,"ORC",7,4);
        set_autopilot_type(p,1);
        if (!(d->computer_enabled&1)) toggle_computer_player(p);
        set_power_available(p,PwrK_SIGHT,1,1);
        struct WorldExpeditionMark *m=&game.world_expedition_mark[p][0];
        int64_t wx,wy;
        world_slab_to_world(mark_x,mark_y,&wx,&wy);
        m->x=wx; m->y=wy; m->kind=5; m->used=1;
        struct Computer2 *comp=get_computer_player(p);
        const long cash=d->total_money_owned;
        const struct AssistOrders o=world_assist_plan(p,KaiA_Aggressive,comp,&heart,NULL);
        rt_check("concealed",!o.passage && vault_false_wall(gx,gy) &&
            !power_sight_explored(slab_subtile_center(gx),slab_subtile_center(gy),p),
            "wall hidden at first decision, goal %ld,%ld",(long)o.x,(long)o.y);
        const struct Thing *eye=thing_get(d->sight_casted_thing_idx);
        const long cost=compute_power_price(p,PwrK_SIGHT,d->sight_casted_power_level);
        rt_check("paid",thing_exists(eye) && subtile_slab(eye->mappos.x.stl.num)==mark_x &&
            subtile_slab(eye->mappos.y.stl.num)==mark_y && cost>0 && cash-d->total_money_owned==cost,
            "price %ld paid %ld eye %d",cost,cash-d->total_money_owned,d->sight_casted_thing_idx);
    }
    if (t==370)
    {
        struct AssistOrders o=world_assist_plan(p,KaiA_Aggressive,get_computer_player(p),&heart,NULL);
        int64_t wx,wy;
        world_slab_to_world(gx,gy,&wx,&wy);
        rt_check("identify",power_sight_explored(slab_subtile_center(gx),slab_subtile_center(gy),p) &&
            o.passage && o.x==wx && o.y==wy,"covered %d goal %ld,%ld wall %ld,%ld",
            power_sight_explored(slab_subtile_center(gx),slab_subtile_center(gy),p),
            (long)o.x,(long)o.y,(long)wx,(long)wy);
        turn_off_power_sight_of_evil(p);
    }
    if (t!=620) return;
    /* The player brings a road to the outside of the passage. */
    const int ex=a+vault_dx(q.turn,1,q.shift),ey=b+vault_dy(q.turn,1,q.shift);
    rt_slab(p,ex,ey,SlbT_CLAIMED);
    reveal_map_area(p,slab_subtile(gx-1,0),slab_subtile(gx+1,2),slab_subtile(gy-1,0),slab_subtile(gy+1,2));
    struct Computer2 *comp=get_computer_player(p);
    struct AssistOrders o=world_assist_plan(p,KaiA_Aggressive,comp,&heart,NULL);
    world_slab_to_world(ex,ey,&o.edge_x,&o.edge_y);
    o.dig=true;
    world_assist_route(comp,p,&o);
    rt_check("remember",!power_sight_explored(slab_subtile_center(gx),slab_subtile_center(gy),p) &&
        o.passage && find_from_task_list_by_slab(p,gx,gy)>=0,
        "passage %d, dig task %ld, active eye %d",o.passage,(long)find_from_task_list_by_slab(p,gx,gy),d->sight_casted_thing_idx);
    toggle_computer_player(p);
    rt_check("off",world_assist_mode(p)<0 && find_from_task_list_by_slab(p,gx,gy)<0 && world_assist_mark_space(p)==12,
        "assistant mode %d, remaining tags %d",world_assist_mode(p),12-world_assist_mark_space(p));
    rt_done();
}

/* A fork with a shorter straight path over a pressure plate. Both
 * runs use exactly the same terrain. Only the trap's visibility differs. */
static void rt_assistfork_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    const TbBool shown=!strcmp(rt_scen()->name,"assistfork");
    static int side,straight,passed,charges;
    static ThingIndex id;
    MapSlabCoord hx,hy;
    if (p<0 || t<200 || !rt_heart_slab(p,&hx,&hy)) return;
    const int x=hx+28,y=hy;
    struct Dungeon *d=get_players_num_dungeon(p);
    if (t==200)
    {
        player_add_offmap_gold(p,50000);
        rt_give(p,"ORC",12,7);
        for (int j=-2;j<=3;++j)
            for (int i=-5;i<=5;++i)
            {
                if ((j==0 && i>-5) || (j==1 && i>=-2 && i<=2))
                    rt_slab(i==-4 ? p : PLAYER_GOOD,x+i,y+j,SlbT_CLAIMED);
                else rt_slab(game.neutral_player_num,x+i,y+j,SlbT_ROCK);
            }
        place_room(PLAYER_GOOD,RoK_LAIR,slab_subtile_center(x-3),slab_subtile_center(y));
        rt_slab(PLAYER_GOOD,x+4,y-1,SlbT_WALLDRAPE);
        rt_slab(PLAYER_GOOD,x+4,y+1,SlbT_WALLDRAPE);
        script_place_door(PLAYER_GOOD,1,x+4,y,true,true);
        const struct Thing *door=get_door_for_position(slab_subtile_center(x+4),slab_subtile_center(y));
        struct Coord3d pos;
        pos.x.val=subtile_coord_center(slab_subtile_center(x));
        pos.y.val=subtile_coord_center(slab_subtile_center(y));
        pos.z.val=0;
        pos.z.val=get_floor_height_at(&pos);
        struct Thing *trap=create_trap(&pos,get_id(trap_desc,"ALARM"),PLAYER_GOOD);
        if (thing_exists(trap))
        {
            rearm_trap(trap);
            trap->trap.revealed=shown;
            id=trap->index;
            charges=trap->trap.num_shots;
        }
        reveal_map_area(p,slab_subtile(x-5,0),slab_subtile(x+5,2),slab_subtile(y-2,0),slab_subtile(y+3,2));
        rt_check("fork",thing_exists(door) && id && charges,"door %d, Alarm %d, revealed %d, shots %d",
            thing_exists(door),id,shown,charges);
        set_autopilot_type(p,1);
        if (!(d->computer_enabled&1)) toggle_computer_player(p);
    }
    for (ThingIndex i=d->creatr_list_start,guard=0; i && ++guard<CREATURES_COUNT;)
    {
        const struct Thing *u=thing_get(i);
        const struct CreatureControl *c=creature_control_get_from_thing(u);
        if (thing_is_invalid(u) || creature_control_invalid(c)) break;
        i=c->players_next_creature_idx;
        if (thing_is_picked_up(u) || thing_is_creature_digger(u)) continue;
        const int dx=subtile_slab(u->mappos.x.stl.num)-x,dy=subtile_slab(u->mappos.y.stl.num)-y;
        if (!dx && dy==1) side++;
        if (!dx && !dy) straight++;
        if (dx>=2 && dx<=4 && !dy) passed++;
    }
    if (passed || t>=2400)
    {
        const struct Thing *trap=thing_get(id);
        const int left=thing_exists(trap) && trap->class_id==TCls_Trap ? trap->trap.num_shots : -1;
        rt_check("advance",passed,"reached the far side at %lu",(unsigned long)t);
        rt_check("route",shown ? side && !straight && left==charges : straight && left<charges,
            "straight %d, bypass %d, shots %d of %d",straight,side,left,charges);
        rt_done();
    }
}

/* Measure research flags and actual book objects, independently of
 * chat. The player deliberately leaves a draft open across thoughts. */
static int rt_assist_known(const struct Dungeon *d)
{
    int n=0;
    for (int i=1;i<TERRAIN_ITEMS_MAX;++i) n+=d->room_resrchable[i]!=0;
    for (int i=1;i<POWER_TYPES_MAX;++i) n+=d->magic_resrchable[i]!=0;
    return n;
}

static struct Thing *rt_assist_book(int sx,int sy)
{
    int guard=0;
    for (ThingIndex i=get_list_for_thing_class(TCls_Object)->index;i && guard++<THINGS_COUNT;)
    {
        struct Thing *book=thing_get(i);
        if (!thing_exists(book)) break;
        i=book->next_of_class;
        if (world_progress_is_book(book) && book->mappos.x.stl.num==sx && book->mappos.y.stl.num==sy &&
            book->model==world_progress_book_model()) return book;
    }
    return INVALID_THING;
}

static void rt_assistbooks_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    MapSlabCoord hx,hy;
    if (p<0 || t<200 || t%10 || !rt_heart_slab(p,&hx,&hy)) return;
    const int sx=slab_subtile_center(hx+1),sy=slab_subtile_center(hy);
    static int n,manual,known;
    static ThingIndex pending;
    struct Dungeon *d=get_players_num_dungeon(p);
    struct AssistBook offer[3];
    if (t==200)
    {
        world_progress_drop_outpost_book(sx,sy);
        world_assist_command(-1,p,"books recommend");
        set_autopilot_type(p,1);
        if (!(d->computer_enabled&1)) toggle_computer_player(p);
    }
    if (t==400)
    {
        rt_check("recommend",!is_room_available(p,RoK_LIBRARY) && thing_exists(rt_assist_book(sx,sy)),
            "Library %d, unread %d",is_room_available(p,RoK_LIBRARY),thing_exists(rt_assist_book(sx,sy)));
        world_assist_command(-1,p,"books auto");
    }
    if (t==620)
    {
        rt_check("hero",is_room_available(p,RoK_LIBRARY) && !thing_exists(rt_assist_book(sx,sy)),
            "Library unlocked %d",is_room_available(p,RoK_LIBRARY));
        world_progress_drop_books(sx,sy,3,0,1);
    }
    if (t==800)
    {
        rt_check("training",is_room_available(p,RoK_TRAINING),"Training unlocked %d",is_room_available(p,RoK_TRAINING));
        world_progress_drop_books(sx,sy,5,0,1);
        struct Thing *book=rt_assist_book(sx,sy);
        if (thing_exists(book)) activate_dungeon_special(book,get_player(p));
        n=world_assist_offers(p,offer);
        if (n>0) pending=offer[0].thing->index;
        manual=rt_assist_known(d);
    }
    if (t==1080)
    {
        const int still=world_assist_offers(p,offer);
        rt_check("manual",still==n && n>1 && offer[0].thing->index==pending && rt_assist_known(d)==manual,
            "choices %d of %d, research %d of %d",still,n,rt_assist_known(d),manual);
        if (still) activate_dungeon_special(offer[0].thing,get_player(p));
        known=rt_assist_known(d);
        world_progress_drop_books(sx,sy,5,0,1);
    }
    if (t==1380)
    {
        const int open=world_assist_offers(p,offer);
        rt_check("choice",open==0 && !thing_exists(rt_assist_book(sx,sy)) && rt_assist_known(d)>known,
            "open %d, research from %d to %d",open,known,rt_assist_known(d));
        rt_done();
    }
}

/* Fill a real roster up to each cap. The queue length is the load
 * recorded in a busy growing dungeon. Only the normal spell may
 * make the additional workers after the initial fixture. */
static void rt_assistswarm_server(void)
{
    const PlayerNumber p=rt_human();
    MapSlabCoord hx,hy;
    if (p<0 || game.play_gameturn!=220 || !rt_heart_slab(p,&hx,&hy)) return;
    struct Dungeon *d=get_players_num_dungeon(p);
    const struct Coord3d heart=find_players_dungeon_heart(p)->mappos;
    player_add_offmap_gold(p,150000);
    set_power_available(p,PwrK_MKDIGGER,1,1);
    for (int j=world_imp_count(p);j<13;++j) rt_make_one(p,"IMP",1,j%4-2,j/4+1);
    world_pentagram_seat_reset(p,false);
    world_set_player_xp(p,world_pentagram_level_xp(3));
    set_autopilot_type(p,1);
    if (!(d->computer_enabled&1)) toggle_computer_player(p);
    const unsigned int queue=d->digger_stack_length;
    d->digger_stack_length=32;
    world_assist_plan(p,KaiA_Aggressive,get_computer_player(p),&heart,NULL);
    char panel[288]={0};
    world_assist_panel(p,NULL,panel,sizeof(panel));
    rt_check("advice",world_imp_count(p)==13 && !world_pentagram_spent(p) && strstr(panel,"Swarm"),
        "Imps %d, points spent %d, recommends Swarm %d",world_imp_count(p),world_pentagram_spent(p),strstr(panel,"Swarm")!=NULL);
    /* Force demand beyond every cap, as when several Gem faces are marked. */
    struct ComputerCheck demand={.primary_parameter=60,.secondary_parameter=60};
    set_autopilot_type(p,KaiA_Move+1);
    if (!(d->computer_enabled&1)) toggle_computer_player(p);
    world_assist_command(-1,p,"points recommend");
    d->digger_stack_length=32;
    world_assist_plan(p,KaiA_Move,get_computer_player(p),&heart,NULL);
    world_assist_panel(p,NULL,panel,sizeof(panel));
    rt_check("move_swarm",!world_pentagram_spent(p) && strstr(panel,"Swarm"),
        "Move Only recommends Swarm %d",strstr(panel,"Swarm")!=NULL);
    int skipped=computer_check_func_list[4](get_computer_player(p),&demand)==CTaskRet_Unk4;
    world_assist_command(-1,p,"points auto");
    const int limit[]={15,19,25};
    const char *const check[]={"first","second","third"};
    for (int rank=0;rank<3;++rank)
    {
        set_autopilot_type(p,rank+1);
        if (!(d->computer_enabled&1)) toggle_computer_player(p);
        d->digger_stack_length=32;
        world_assist_plan(p,rank,get_computer_player(p),&heart,NULL);
        const int cap=world_pentagram_imp_cap(p,world_imp_cap_base(p));
        const int before=world_imp_count(p);
        for (int j=before;j<limit[rank] && j<cap;++j)
            if (game_action(p,GA_UseMkDigger,0,heart.x.stl.num,heart.y.stl.num,1,1)!=Lb_SUCCESS) break;
        rt_check(check[rank],cap==limit[rank] && world_imp_count(p)==cap && world_pentagram_spent(p)==rank+1,
            "%d spent, cap %d, Imps %d to %d",world_pentagram_spent(p),cap,before,world_imp_count(p));
        skipped+=computer_check_func_list[4](get_computer_player(p),&demand)==CTaskRet_Unk4;
    }
    rt_check("cap",skipped==4,"skipped Create Imp at %d of 4 caps",skipped);
    d->digger_stack_length=queue;
    rt_done();
}

/* Check actual claim eligibility on two independent roads. A death
 * on one road must not block routine work on the opposite side. */
static void rt_assistclaims_server(void)
{
    const PlayerNumber p=rt_human();
    MapSlabCoord x,y;
    if (p<0 || game.play_gameturn!=220 || !rt_heart_slab(p,&x,&y)) return;
    for (int i=-13;i<=13;++i)
        if (abs(i)>=3) rt_slab(abs(i)==12 ? PLAYER_GOOD : p,x+i,y,SlbT_CLAIMED);
    reveal_map_area(p,slab_subtile(x-13,0),slab_subtile(x+13,2),slab_subtile(y-1,0),slab_subtile(y+1,2));
    set_autopilot_type(p,1);
    if (!(get_players_num_dungeon(p)->computer_enabled&1)) toggle_computer_player(p);
    struct Coord3d pos=find_players_dungeon_heart(p)->mappos;
    pos.x.val=subtile_coord_center(slab_subtile_center(x+12));
    pos.z.val=get_floor_height_at(&pos);
    struct Thing *trap=create_trap(&pos,get_id(trap_desc,"ALARM"),PLAYER_GOOD);
    if (!thing_exists(trap)) { rt_check("hidden",false,"no Alarm"); rt_done(); return; }
    rearm_trap(trap);
    trap->trap.revealed=0;
    const int blind=player_can_claim_slab(p,x+12,y);
    rt_check("hidden",blind && trap->trap.num_shots,"unseen trap, claim allowed %d",blind);
    trap->trap.revealed=1;
    const int exposed=player_can_claim_slab(p,x+12,y);
    rt_check("danger",!exposed,"revealed armed trap, claim allowed %d",exposed);
    trap->trap.num_shots=0;
    const int empty=player_can_claim_slab(p,x+12,y);
    rt_check("spent",empty,"empty trap, claim allowed %d",empty);
    struct Thing *worker=rt_make_one(p,"IMP",1,36,0);
    if (!thing_exists(worker)) { rt_check("loss",false,"no Imp"); rt_done(); return; }
    kill_creature(worker,INVALID_THING,-1,CrDed_NoEffects|CrDed_NoUnconscious);
    const int retry=player_can_claim_slab(p,x+12,y);
    const int job=world_keeper_ai_imp_job_ok(p,slab_subtile_center(x+12),slab_subtile_center(y),DigTsk_ConvertDungeon);
    const int other=player_can_claim_slab(p,x-12,y);
    rt_check("loss",!retry && !job && other,"claim %d and queued job %d at the loss, distant claim %d",retry,job,other);
    rt_slab(game.neutral_player_num,x+11,y-1,SlbT_EARTH);
    set_slab_explored(p,x+11,y-1);
    const int dx=slab_subtile_center(x+11),dy=slab_subtile_center(y-1);
    const int dig=world_keeper_ai_imp_job_ok(p,dx,dy,DigTsk_DigOrMine);
    const int wall=world_keeper_ai_imp_job_ok(p,dx,dy,DigTsk_ReinforceWall);
    const int carry=world_keeper_ai_imp_job_ok(p,dx,dy,DigTsk_PicksUpGoldPile);
    const int rescue=world_keeper_ai_imp_job_ok(p,dx,dy,DigTsk_SaveUnconscious);
    const int safer=world_keeper_ai_imp_job_ok(p,slab_subtile_center(x-11),dy,DigTsk_DigOrMine);
    struct Thing *digger=thing_get(get_players_num_dungeon(p)->digger_list_start);
    const int direct=thing_exists(digger) ? (int)check_place_to_reinforce(digger,x+11,y-1) : -1;
    rt_check("jobs",!dig && !wall && !carry && rescue && safer && direct==0,
        "dig %d, reinforce %d, carry %d, direct %d, rescue %d, other road %d",dig,wall,carry,direct,rescue,safer);
    toggle_computer_player(p);
    rt_check("manual",player_can_claim_slab(p,x+12,y),"claim returned after switching off Assist");
    rt_done();
}

/* Supply the level cap, never a free skill. A test decision a turn
 * replaces the normal interval so all four paths can be checked. */
static void rt_assistweb_server(void)
{
    const PlayerNumber p=rt_human();
    if (p<0 || game.play_gameturn<200) return;
    static int build,total,illegal;
    static const char *const name[]={"aggressive","defensive","construction","move"};
    static const int wing[]={5,6,0,5};
    static const int wanted[]={WFX_PILLAGER,WFX_FORTIFIER,WFX_ACADEMY,WFX_BLOOD_BANNER};
    if (!total)
    {
        world_pentagram_seat_reset(p,false);
        world_set_player_xp(p,world_pentagram_level_xp(WPG_FINAL_LEVEL));
    }
    const char *label=NULL;
    const int k=world_pentagram_assist(p,build,-1,&label);
    if (k>=0 && label && world_pentagram_can_learn(p,k))
    {
        const uint8_t node=k;
        world_pentagram_packet_learn(p,&node,1);
        ++total;
        if (total!=world_pentagram_spent(p)) ++illegal;
    }
    else ++illegal;
    if (!illegal && total<WPG_FINAL_LEVEL) return;
    int groups=0;
    for (int j=0;j<20;++j) groups+=world_pentagram_group_pick(p,j)>=0;
    rt_check(name[build],!illegal && total==WPG_FINAL_LEVEL && groups==20 && k==WPG_HEART_NODE &&
        world_pentagram_free(p)==0 && world_pentagram_fx(p,wanted[build]) &&
        world_pentagram_focus_points(p,wing[build])>=10,
        "%d points, %d pairs, last node %d, expected key %d, illegal %d",
        total,groups,k,world_pentagram_fx(p,wanted[build]),illegal);
    illegal=total=0;
    if (++build<KaiA_COUNT) return;
    /* A changing need can justify a different key on the same path,
     * but it must still be unlocked by real prerequisite points. */
    const int goal[2]={WFX_ACADEMY,WFX_FORTIFIER};
    for (int i=0;i<2;++i)
    {
        world_pentagram_seat_reset(p,false);
        world_set_player_xp(p,world_pentagram_level_xp(WPG_FINAL_LEVEL));
        for (int step=0;step<50 && !world_pentagram_fx(p,goal[i]);++step)
        {
            const int node=world_pentagram_assist(p,KaiA_Aggressive,goal[i],&label);
            if (node<0 || !world_pentagram_can_learn(p,node)) break;
            const uint8_t choice=node;
            world_pentagram_packet_learn(p,&choice,1);
        }
        rt_check(i ? "breaches" : "research",world_pentagram_fx(p,goal[i])!=0,
            "key earned %d after %d legal points",world_pentagram_fx(p,goal[i]),world_pentagram_spent(p));
    }
    rt_done();
}

/* Change only the army between stages. After surveying an isolated book,
 * freeze its page and ensure planning neither loads the intervening world
 * nor dispatches an army across the gap. */
static void rt_assistreach_server(void)
{
    const PlayerNumber p=rt_human();
    if (p<0 || (game.play_gameturn!=220 && game.play_gameturn!=221)) return;
    const int expected[][4]={{80,60,60,0},{160,100,120,0},{320,160,200,0},
        {640,240,320,0},{WP_PAGED_TILES,320,480,0}};
    const struct Coord3d heart=find_players_dungeon_heart(p)->mappos;
    int64_t hx,hy;
    world_slab_to_world(subtile_slab(heart.x.stl.num),subtile_slab(heart.y.stl.num),&hx,&hy);
    const int64_t wx=hx+1200;
    static MapSlabCoord x,y,gap_x,gap_y;
    if (game.play_gameturn==220)
    {
        player_add_offmap_gold(p,80000);
        world_assist_command(-1,p,"books manual");
        int good=0,idle=0;
        for (int stage=0;stage<5;++stage)
        {
            if (stage) rt_give(p,"ORC",stage==1 ? 6 : stage==2 ? 2 : stage==3 ? 4 : 6,9);
            for (int mode=0;mode<KaiA_COUNT;++mode)
            {
                set_autopilot_type(p,mode+1);
                if (!(get_players_num_dungeon(p)->computer_enabled&1)) toggle_computer_player(p);
                struct AssistOrders o=world_assist_plan(p,mode,get_computer_player(p),&heart,NULL);
                if (o.reach==expected[stage][mode]) good++;
                else rt_value("mismatch","stage %d mode %d reach %d",stage,mode,o.reach);
                if (mode==KaiA_Move && !o.dig && !o.party && !o.branches && !o.fortify) idle++;
            }
        }
        rt_check("stages",good==20,"%d matching ranges across five stages and four modes",good);
        rt_check("movement",idle==5,"no exploration or construction in %d stages",idle);
        set_autopilot_type(p,1);
        world_load_chunks_round_world(wx,hy,0);
        if (!world_engine_slab(wx,hy,&x,&y) || !world_engine_slab_unloaded(hx+600,hy,&gap_x,&gap_y))
        { rt_check("distant",false,"no fixture coordinates"); rt_done(); return; }
        rt_slab(game.neutral_player_num,x,y,SlbT_PATH);
        reveal_map_area(p,slab_subtile(x,0),slab_subtile(x,2),slab_subtile(y,0),slab_subtile(y,2));
        world_progress_drop_books(slab_subtile_center(x),slab_subtile_center(y),1,0,1);
        struct AssistOrders first=world_assist_plan(p,KaiA_Aggressive,get_computer_player(p),&heart,NULL);
        MapSlabCoord px,py;
        TbBool claimed=false;
        if (world_engine_slab(first.x,first.y,&px,&py))
        {
            struct Room *r=subtile_room_get(slab_subtile_center(px),slab_subtile_center(py));
            struct Thing *imp=thing_get(get_players_num_dungeon(p)->digger_list_start);
            if (room_exists(r) && r->kind==RoK_ENTRANCE && thing_exists(imp)) claimed=claim_room(r,imp);
        }
        rt_check("portal",claimed,"first target a neutral Portal, %ld,%ld",(long)(first.x-hx),(long)(first.y-hy));
        return;
    }
    struct Computer2 *comp=get_computer_player(p);
    struct AssistOrders o=world_assist_plan(p,KaiA_Aggressive,comp,&heart,NULL);
    rt_check("distant",o.x==wx && o.y==hy && o.dig,"book %ld slabs east, target %ld,%ld",
        (long)(wx-hx),(long)(o.x-hx),(long)(o.y-hy));
    world_test_stray_freeze(x,y);
    o=world_assist_plan(p,KaiA_Aggressive,comp,&heart,NULL);
    world_assist_route(comp,p,&o);
    rt_check("bounds",!world_slab_loaded(gap_x,gap_y) && !world_slab_loaded(x,y) && o.x==wx && o.y==hy && o.dig &&
        !o.party && world_assist_mark_space(p)<12,"gap loaded %d target loaded %d, %d marks, party %d",
        world_slab_loaded(gap_x,gap_y),world_slab_loaded(x,y),12-world_assist_mark_space(p),o.party);
    rt_done();
}

/* Use the real spell, then let the Imps return on the normal timer. */
static int rt_assist_links(MapSubtlCoord x,MapSubtlCoord y,ThingIndex idx)
{
    int count=0,guard=0;
    for (ThingIndex i=get_mapwho_thing_index(get_map_block_at(x,y));i;)
    {
        const struct Thing *u=thing_get(i);
        if (!thing_exists(u) || ++guard>=THINGS_COUNT || u->mappos.x.stl.num!=x ||
            u->mappos.y.stl.num!=y) return -1;
        count+=i==idx;
        i=u->next_on_mapblk;
    }
    return count;
}

static void rt_assistvoyage_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    if (p<0 || t<220) return;
    struct Dungeon *d=get_players_num_dungeon(p);
    static int when,peaks;
    static ThingIndex sent[3];
    static int32_t made[3];
    if (t==220)
    {
        rt_give(p,"IMP",8,1);
        rt_give(p,"ORC",8,5);
        player_add_offmap_gold(p,80000);
        set_autopilot_type(p,1);
        if (!(d->computer_enabled&1)) toggle_computer_player(p);
        const PowerKind spell=world_expedition_power_kind();
        set_power_available(p,spell,1,1);
        const long price=compute_power_price(p,spell,0);
        const struct Coord3d heart=find_players_dungeon_heart(p)->mappos;
        /* Start from a distant work site. The last drawn position must
         * not leak across the teleport to the Heart and back. */
        rt_slab(p,subtile_slab(heart.x.stl.num)-16,subtile_slab(heart.y.stl.num),SlbT_CLAIMED);
        struct Coord3d work=heart;
        work.x.val-=16*STL_PER_SLB*COORD_PER_STL;
        work.z.val=get_floor_height_at(&work);
        int limit=0;
        for (ThingIndex i=d->digger_list_start;i && ++limit<CREATURES_COUNT;)
        {
            struct Thing *u=thing_get(i);
            if (!thing_exists(u)) break;
            i=creature_control_get_from_thing(u)->players_next_creature_idx;
            if (thing_is_picked_up(u)) continue;
            move_thing_in_map(u,&work);
            reset_interpolation_of_thing(u);
        }
        const long rebate=d->total_money_owned-price-4500;
        if (rebate>0) take_money_from_dungeon(p,rebate,true);
        struct AssistOrders poor=world_assist_plan(p,KaiA_Aggressive,get_computer_player(p),&heart,NULL);
        rt_check("buffer",!game.world_expedition[p][0].used && d->total_money_owned>=price+2*poor.reserve,
            "%ld gold, price %ld, reserve %ld, crew away %d",(long)d->total_money_owned,price,poor.reserve,
            game.world_expedition[p][0].used);
        if (rebate>0) player_add_offmap_gold(p,rebate);
        const long cash=d->total_money_owned;
        int64_t hx,hy;
        world_slab_to_world(subtile_slab(heart.x.stl.num),subtile_slab(heart.y.stl.num),&hx,&hy);
        struct AssistOrders o=world_assist_plan(p,KaiA_Aggressive,get_computer_player(p),&heart,NULL);
        const struct WorldExpedition *e=&game.world_expedition[p][0];
        rt_check("paid",e->used && price>0 && cash-d->total_money_owned==price,"sent %d, paid %ld of %ld, reach %d, goal %ld,%ld",
            e->used,cash-d->total_money_owned,price,o.reach,(long)(o.x-hx),(long)(o.y-hy));
        if (!e->used) { rt_done(); return; }
        MapSlabCoord x,y;
        int away=0,aligned=0;
        for (int i=0;i<3;++i)
        {
            sent[i]=e->imp[i];
            made[i]=e->imp_made[i];
            const struct Thing *u=thing_get(sent[i]);
            away+=world_expedition_imp(u);
            aligned+=thing_exists(u) && u->mappos.x.val==heart.x.val && u->previous_mappos.x.val==u->mappos.x.val;
        }
        rt_check("depart",aligned==3,"previous and current positions match at the Heart for %d of 3 Imps",aligned);
        rt_check("distance",e->to_x-hx==250 && e->to_y==hy && e->imps==3 && away==3 &&
            world_engine_slab_unloaded(e->to_x,e->to_y,&x,&y) && !world_slab_loaded(x,y),
            "%d away, destination %ld slabs away, ETA %ld turns",away,(long)(e->to_x-hx),(long)e->walk_turns);
        when=e->start_turn+e->walk_turns+64;
    }
    /* Reproduce an incidental move at the Heart during an Expedition.
     * Check the actual tile list as well as the Imp's state flag. */
    static MapSubtlCoord old_x,old_y;
    if (t==236 && when)
    {
        struct Thing *u=thing_get(sent[0]);
        struct Coord3d pos=u->mappos;
        pos.x.val+=COORD_PER_STL;
        move_thing_in_map(u,&pos);
        old_x=u->mappos.x.stl.num;
        old_y=u->mappos.y.stl.num;
    }
    if (t==240 && when)
    {
        struct Thing *u=thing_get(sent[0]);
        const int links=rt_assist_links(old_x,old_y,sent[0]);
        rt_check("away",!links && world_expedition_imp(u) && !(u->alloc_flags&TAlF_IsInMapWho),
            "Imp %d has %d links to the old tile while away, linked flag %d",sent[0],links,!!(u->alloc_flags&TAlF_IsInMapWho));
    }
    int count=0;
    for (int k=0;k<WORLD_EXPEDITIONS_MAX;++k) count+=game.world_expedition[p][k].used;
    peaks=max(peaks,count);
    /* Inspect every turn from arrival to the next planner decision.
     * An Imp put back to work can be in the computer hand by then.
     * Each must actually reappear on exactly one tile first. */
    if (when && t>=when-64 && (!count || t>=when))
    {
        static int returned,held,invalid;
        int back=0;
        for (int i=0;i<3;++i)
        {
            const struct Thing *u=thing_get(sent[i]);
            const TbBool home=thing_exists(u) && u->creation_turn==made[i] && u->owner==p &&
                u->class_id==TCls_Creature && !world_expedition_imp(u);
            const int links=home ? rt_assist_links(u->mappos.x.stl.num,u->mappos.y.stl.num,u->index) : -1;
            const TbBool carried=home && thing_is_picked_up(u) && thing_is_in_computer_power_hand_list(u,p);
            if (!home || links!=(carried ? 0 : 1) || !!(u->alloc_flags&TAlF_IsInMapWho)==!!carried)
            {
                if (!invalid++)
                    rt_value("missing","Imp %d, home %d, links %d, in hand %d, turn %ld",
                        sent[i],home,links,carried,(long)t);
                continue;
            }
            if (carried) ++held;
            else returned|=1<<i;
            ++back;
        }
        if (t>=when)
        {
            rt_check("return",peaks==1 && back==3 && returned==7 && !invalid,
                "%d expeditions at once, %d original Imps back, returned mask %d, hand samples %d, bad links %d",
                peaks,back,returned,held,invalid);
            rt_done();
        }
    }
}

/* The closest road reaches a sealed cut. The opening next to a
 * different length of road is outside that end's local search. */
static void rt_assistbend_server(void)
{
    const PlayerNumber p=rt_human();
    MapSlabCoord hx,hy;
    if (p<0 || game.play_gameturn!=220 || !rt_heart_slab(p,&hx,&hy)) return;
    struct Dungeon *d=get_players_num_dungeon(p);
    const struct Coord3d heart=find_players_dungeon_heart(p)->mappos;
    int64_t wx,wy;
    world_slab_to_world(hx,hy,&wx,&wy);
    for (int i=0;i<=48;i+=16) world_load_chunks_round_world(wx+i,wy,1);
    for (int i=3;i<=36;++i)
    {
        rt_slab(p,hx+i,hy,SlbT_CLAIMED);
        if (i>12) for (int j=-2;j<=1;++j)
            if (j) rt_slab(game.neutral_player_num,hx+i,hy+j,SlbT_ROCK);
    }
    /* The first Portal outranks even a marked research book. */
    place_room(p,RoK_ENTRANCE,slab_subtile_center(hx+5),slab_subtile_center(hy));
    rt_give(p,"ORC",2,5);
    rt_slab(game.neutral_player_num,hx+37,hy,SlbT_ROCK);
    for (int j=-1;j>=-3;--j) rt_slab(p,hx+12,hy+j,SlbT_CLAIMED);
    for (int i=13;i<=31;++i) rt_slab(game.neutral_player_num,hx+i,hy-3,SlbT_EARTH);
    rt_slab(game.neutral_player_num,hx+48,hy,SlbT_PATH);
    reveal_map_area(p,slab_subtile(hx,0),slab_subtile(hx+48,2),slab_subtile(hy-3,0),slab_subtile(hy+1,2));
    world_progress_drop_books(slab_subtile_center(hx+48),slab_subtile_center(hy),1,0,1);
    game.map_changed_for_navigation=1;
    world_assist_command(-1,p,"books manual");
    player_add_offmap_gold(p,45000);
    set_autopilot_type(p,1);
    if (!(d->computer_enabled&1)) toggle_computer_player(p);
    struct Computer2 *comp=get_computer_player(p);
    struct AssistOrders line=world_assist_plan(p,KaiA_Aggressive,comp,&heart,NULL);
    world_assist_route(comp,p,&line);
    rt_check("pocket",line.dig && line.x==wx+48 && line.y==wy && line.edge_x==wx+36 &&
        world_assist_mark_space(p)==12,"book (%ld,%ld), road end %ld, %d free orders",
        (long)(line.x-wx),(long)(line.y-wy),(long)(line.edge_x-wx),world_assist_mark_space(p));
    struct AssistOrders side=world_assist_plan(p,KaiA_Aggressive,comp,&heart,NULL);
    world_assist_route(comp,p,&side);
    const int start=find_from_task_list_by_slab(p,hx+13,hy-3)>=0;
    rt_check("turn",start && side.x==line.x && side.y==line.y && side.edge_x==wx+12 && side.edge_y==wy-3 &&
        find_from_task_list_by_slab(p,hx+37,hy)<0,
        "same target %d, road end (%ld,%ld), first side order %d, %d free",
        side.x==line.x && side.y==line.y,(long)(side.edge_x-wx),(long)(side.edge_y-wy),start,world_assist_mark_space(p));
    rt_done();
}

/* The route must stop on a side of the Gem. The assistant pays for
 * a real Treasury there before giving an Imp its first mining order. */
static void rt_assistgems_server(void)
{
    const PlayerNumber p=rt_human();
    MapSlabCoord hx,hy;
    const GameTurn t=game.play_gameturn;
    if (p<0 || t<220 || !rt_heart_slab(p,&hx,&hy)) return;
    const int gx=hx+16,gy=hy;
    struct Dungeon *d=get_players_num_dungeon(p);
    static long start;
    static int turns;
    if (t==220)
    {
        const struct Coord3d heart=find_players_dungeon_heart(p)->mappos;
        int64_t wx,wy;
        world_slab_to_world(hx,hy,&wx,&wy);
        world_load_chunks_round_world(wx+16,wy,1);
        set_room_available(p,RoK_TREASURE,1,1);
        if (!d->room_list_start[RoK_TREASURE]) rt_room_beside_heart(p,"TREASURE",-1);
        for (int x=hx+1;x<gx;++x)
            if (!get_slabmap_block(x,hy)->room_index)
                rt_slab(x<gx-3 ? p : game.neutral_player_num,x,hy,x<gx-3 ? SlbT_CLAIMED : SlbT_EARTH);
        place_room(p,RoK_ENTRANCE,slab_subtile_center(hx+6),slab_subtile_center(hy));
        rt_slab(game.neutral_player_num,gx,gy,SlbT_GEMS);
        rt_slab(game.neutral_player_num,gx,gy-1,SlbT_ROCK);
        rt_slab(game.neutral_player_num,gx,gy+1,SlbT_ROCK);
        rt_slab(game.neutral_player_num,gx+1,gy,SlbT_ROCK);
        rt_slab(game.neutral_player_num,hx+9,hy-3,SlbT_PATH);
        reveal_map_area(p,slab_subtile(hx,0),slab_subtile(gx+1,2),slab_subtile(hy-3,0),slab_subtile(hy+1,2));
        world_progress_drop_books(slab_subtile_center(hx+9),slab_subtile_center(hy-3),1,0,1);
        world_assist_command(-1,p,"books manual");
        player_add_offmap_gold(p,50000);
        rt_give(p,"ORC",6,4);
        rt_give(p,"IMP",6,1);
        int picked=0,held=0,moved=0;
        for (int mode=0;mode<KaiA_COUNT;++mode)
        {
            set_autopilot_type(p,mode+1);
            if (!(d->computer_enabled&1)) toggle_computer_player(p);
            struct Computer2 *comp=get_computer_player(p);
            struct AssistOrders o=world_assist_plan(p,mode,comp,&heart,NULL);
            world_assist_route(comp,p,&o);
            if (mode==KaiA_Move) moved=!o.dig && world_assist_mark_space(p)==12;
            else
            {
                if (o.dig && o.mine && find_from_task_list_by_slab(p,gx-3,gy)>=0) ++picked;
                if (find_from_task_list_by_slab(p,gx,gy)<0) ++held;
            }
        }
        rt_check("priority",picked==3 && moved,"%d modes route to the Gem ahead of a book, Move Only idle %d",picked,moved);
        rt_check("wait",held==3,"%d modes wait for the store before mining",held);
        for (int x=gx-3;x<gx;++x) rt_slab(p,x,gy,SlbT_CLAIMED);
        game.map_changed_for_navigation=1;
        set_autopilot_type(p,KaiA_Aggressive+1);
        struct Computer2 *comp=get_computer_player(p);
        const long before=d->total_money_owned;
        const int price=world_pentagram_room_cost(p,RoK_TREASURE,get_room_kind_stats(RoK_TREASURE)->cost);
        struct AssistOrders o=world_assist_plan(p,KaiA_Aggressive,comp,&heart,NULL);
        world_assist_route(comp,p,&o);
        const struct Room *r=subtile_room_get(slab_subtile_center(gx-1),slab_subtile_center(gy));
        rt_check("adjacent",room_exists(r) && r->kind==RoK_TREASURE && r->owner==p &&
            before-d->total_money_owned==price && find_from_task_list_by_slab(p,gx,gy)<0,
            "room %d, spent %ld of %d, rich mine order %d",room_exists(r) ? r->kind : 0,
            before-d->total_money_owned,price,find_from_task_list_by_slab(p,gx,gy)>=0);
        if (d->total_money_owned>9500) take_money_from_dungeon(p,d->total_money_owned-9500,true);
        o=world_assist_plan(p,KaiA_Aggressive,comp,&heart,NULL);
        world_assist_route(comp,p,&o);
        start=d->lvstats.gold_mined;
        rt_check("restart",find_from_task_list_by_slab(p,gx,gy)>=0,"active when the balance falls to %ld",(long)d->total_money_owned);
        rt_slab(p,gx,gy-1,SlbT_CLAIMED);
        rt_slab(p,gx-1,gy-1,SlbT_CLAIMED);
        game.map_changed_for_navigation=1;
    }
    if (t==224)
    {
        struct Thing *digger=rt_make_one(p,"IMP",1,48,-3);
        MapSubtlCoord sx=0,sy=0;
        const int assigned=thing_exists(digger) && check_place_to_dig_and_get_position(digger,
            get_subtile_number_at_slab_center(gx,gy),&sx,&sy);
        rt_check("side",assigned && subtile_slab(sx)==gx-1 && subtile_slab(sy)==gy,
            "assigned %d on side (%ld,%ld) relative to the Gem",assigned,(long)(subtile_slab(sx)-gx),(long)(subtile_slab(sy)-gy));
    }
    if (find_from_task_list_by_slab(p,gx,gy)>=0) ++turns;
    if (t%16) return;
    const struct Room *room=subtile_room_get(slab_subtile_center(gx-1),slab_subtile_center(gy));
    const long stored=room_exists(room) && room->kind==RoK_TREASURE ? room->capacity_used_for_storage : 0;
    if ((stored && turns>=128 && d->lvstats.gold_mined>start) || t>=3200)
    {
        rt_check("income",turns>=128 && stored && d->lvstats.gold_mined>start && get_slabmap_block(gx,gy)->kind==SlbT_GEMS,
            "order %d turns, mined %ld, %ld in the neighbouring Treasury",turns,(long)d->lvstats.gold_mined-start,stored);
        rt_done();
    }
}

/* Change only the face, exposure and yield. A Treasury on the road
 * is closer than the Heart. The walk includes the last step to ore. */
static void rt_assisthaul_server(void)
{
    const PlayerNumber p=rt_human();
    MapSlabCoord hx,hy;
    if (p<0 || game.play_gameturn!=220 || !rt_heart_slab(p,&hx,&hy)) return;
    struct Dungeon *d=get_players_num_dungeon(p);
    const struct Coord3d heart=find_players_dungeon_heart(p)->mappos;
    int64_t wx,wy;
    world_slab_to_world(hx,hy,&wx,&wy);
    for (int i=0;i<=64;i+=16) world_load_chunks_round_world(wx+i,wy,1);
    set_room_available(p,RoK_TREASURE,1,1);
    for (int i=1;i<=58;++i)
        if (!get_slabmap_block(hx+i,hy)->room_index) rt_slab(p,hx+i,hy,SlbT_CLAIMED);
    place_room(p,RoK_TREASURE,slab_subtile_center(hx+6),slab_subtile_center(hy));
    place_room(p,RoK_ENTRANCE,slab_subtile_center(hx+9),slab_subtile_center(hy));
    const int gx=hx+25,gy=hy-1;
    /* Seed 7 also puts a rich seam on the south of this road.
     * Keep the north faces as the only possible sources of income. */
    for (int i=1;i<=59;++i) for (int j=-6;j<=6;++j)
    {
        const SlabKind kind=get_slabmap_block(hx+i,hy+j)->kind;
        if (j && (kind==SlbT_GOLD || kind==SlbT_DENSEGOLD || kind==SlbT_GEMS))
            rt_slab(game.neutral_player_num,hx+i,hy+j,SlbT_EARTH);
    }
    for (int j=-5;j<=0;++j) for (int i=-4;i<=4;++i)
        rt_slab(game.neutral_player_num,gx+i,gy+j,SlbT_ROCK);
    for (int j=-3;j<=-1;++j) for (int i=-1;i<=1;++i)
        rt_slab(game.neutral_player_num,gx+i,gy+j,SlbT_GOLD);
    rt_slab(game.neutral_player_num,gx-1,gy,SlbT_GOLD);
    reveal_map_area(p,slab_subtile(hx,0),slab_subtile(hx+58,2),slab_subtile(hy-6,0),slab_subtile(hy,2));
    rt_give(p,"IMP",5,1);
    if (d->total_money_owned>10000) take_money_from_dungeon(p,d->total_money_owned-10000,true);
    else player_add_offmap_gold(p,10000-d->total_money_owned);
    set_autopilot_type(p,KaiA_Build+1);
    if (!(d->computer_enabled&1)) toggle_computer_player(p);
    struct Computer2 *comp=get_computer_player(p);
    const long base=get_room_slabs_count(p,RoK_TREASURE);
    const long before=d->total_money_owned;
    world_assist_plan(p,KaiA_Build,comp,&heart,NULL);
    rt_check("short",base && get_room_slabs_count(p,RoK_TREASURE)==base,
        "19 steps, Treasury %ld slabs",base);
    untag_blocks_for_digging_in_area(slab_subtile_center(gx-1),slab_subtile_center(gy),p);
    rt_slab(game.neutral_player_num,gx-1,gy,SlbT_ROCK);
    rt_slab(game.neutral_player_num,gx,gy,SlbT_GOLD);
    rt_slab(game.neutral_player_num,gx,gy-1,SlbT_ROCK);
    world_assist_plan(p,KaiA_Build,comp,&heart,NULL);
    rt_check("small",get_room_slabs_count(p,RoK_TREASURE)==base,
        "one slab connected, eight behind rock, spent %ld",before-d->total_money_owned);
    rt_slab(game.neutral_player_num,gx,gy-1,SlbT_GOLD);
    conceal_map_area(p,slab_subtile(gx-1,0),slab_subtile(gx+1,2),slab_subtile(gy-3,0),slab_subtile(gy-1,2),true);
    world_assist_plan(p,KaiA_Build,comp,&heart,NULL);
    rt_check("fog",get_room_slabs_count(p,RoK_TREASURE)==base && d->total_money_owned==before,
        "hidden seam, spent %ld",before-d->total_money_owned);
    reveal_map_area(p,slab_subtile(gx-1,0),slab_subtile(gx+1,2),slab_subtile(gy-3,0),slab_subtile(gy-1,2));
    world_assist_plan(p,KaiA_Build,comp,&heart,NULL);
    const int price=world_pentagram_room_cost(p,RoK_TREASURE,get_room_kind_stats(RoK_TREASURE)->cost);
    const struct Room *r=subtile_room_get(slab_subtile_center(gx),slab_subtile_center(hy));
    rt_check("gold",room_exists(r) && r->kind==RoK_TREASURE && r->owner==p &&
        before-d->total_money_owned==price,"20 steps, ten exposed slabs, spent %ld of %d",before-d->total_money_owned,price);
    for (int i=1;i<=3;++i) rt_slab(game.neutral_player_num,hx+50,hy-i,SlbT_DENSEGOLD);
    reveal_map_area(p,slab_subtile(hx+50,0),slab_subtile(hx+50,2),slab_subtile(hy-3,0),slab_subtile(hy-1,2));
    world_assist_plan(p,KaiA_Build,comp,&heart,NULL);
    r=subtile_room_get(slab_subtile_center(hx+50),slab_subtile_center(hy));
    if (!room_exists(r) || r->kind!=RoK_TREASURE)
    {
        int gap=0;
        for (int i=1;i<=50;++i)
        {
            const struct SlabMap *s=get_slabmap_block(hx+i,hy);
            if (slabmap_owner(s)!=p || (!s->room_index && s->kind!=SlbT_CLAIMED && s->kind!=SlbT_BRIDGE) ||
                !subtile_revealed(slab_subtile_center(hx+i),slab_subtile_center(hy),p))
            { gap=i; break; }
        }
        const struct SlabMap *s=get_slabmap_block(hx+50,hy-1);
        rt_value("spur","gap %d slab %d owner %ld, ore %d health %d shown %d, safe %d, Imps %d",
            gap,get_slabmap_block(hx+gap,hy)->kind,slabmap_owner(get_slabmap_block(hx+gap,hy)),s->kind,s->health,
            subtile_revealed(slab_subtile_center(hx+50),slab_subtile_center(hy-1),p),
            world_assist_safe_route(p,hx+50,hy-1,INT64_MAX,INT64_MAX),d->num_active_diggers);
    }
    rt_check("dense",room_exists(r) && r->kind==RoK_TREASURE && r->owner==p &&
        before-d->total_money_owned==2*price,"three dense slabs, spent %ld total, working %d, %d orders free",before-d->total_money_owned,
        find_from_task_list_by_slab(p,hx+50,hy-1)>=0,world_assist_mark_space(p));
    for (int i=0;i<4;++i) world_assist_plan(p,KaiA_Build,comp,&heart,NULL);
    rt_check("once",get_room_slabs_count(p,RoK_TREASURE)==base+2 && before-d->total_money_owned==2*price,
        "after four more decisions, %ld new slabs",(long)get_room_slabs_count(p,RoK_TREASURE)-base);
    rt_done();
}

/* Both parties are west of the Heart on this seed. Offer an old
 * Treasury on either side, make the safer road fail, then restore it. */
static void rt_assistincome_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    MapSlabCoord hx,hy;
    if (p<0 || t<100 || !rt_heart_slab(p,&hx,&hy)) return;
    struct Dungeon *d=get_players_num_dungeon(p);
    if (t==100)
    {
        rt_give(p,"ORC",4,5);
        rt_give(p,"IMP",4,2);
    }
    if (t<912) return;
    if (!world_raid_on(p))
    {
        if (t>3900) { rt_check("front",false,"no raid"); rt_done(); }
        return;
    }
    int west=0,east=0;
    for (ThingIndex j=get_list_for_thing_class(TCls_Creature)->index;j;)
    {
        const struct Thing *r=thing_get(j);
        if (!thing_exists(r)) break;
        j=r->next_of_class;
        if (world_raid_hero_target(r)!=p || world_raid_hero_retreating(r)) continue;
        if (subtile_slab(r->mappos.x.stl.num)<hx) ++west;
        else ++east;
    }
    const struct Coord3d heart=find_players_dungeon_heart(p)->mappos;
    int64_t wx,wy;
    world_slab_to_world(hx,hy,&wx,&wy);
    world_load_chunks_round_world(wx+36,wy,1);
    set_room_available(p,RoK_TREASURE,1,1);
    for (int i=-11;i<=35;++i)
        if (!get_slabmap_block(hx+i,hy)->room_index) rt_slab(p,hx+i,hy,SlbT_CLAIMED);
    place_room(p,RoK_TREASURE,slab_subtile_center(hx-11),slab_subtile_center(hy));
    place_room(p,RoK_TREASURE,slab_subtile_center(hx+35),slab_subtile_center(hy));
    rt_slab(game.neutral_player_num,hx-12,hy,SlbT_GEMS);
    rt_slab(game.neutral_player_num,hx+36,hy,SlbT_GEMS);
    reveal_map_area(p,slab_subtile(hx-12,0),slab_subtile(hx+36,2),slab_subtile(hy,0),slab_subtile(hy,2));
    if (d->total_money_owned>4200) take_money_from_dungeon(p,d->total_money_owned-4200,true);
    else player_add_offmap_gold(p,4200-d->total_money_owned);
    const long balance=d->total_money_owned;
    const int rooms=get_room_slabs_count(p,RoK_TREASURE);
    set_autopilot_type(p,1);
    if (!(d->computer_enabled&1)) toggle_computer_player(p);
    struct Computer2 *comp=get_computer_player(p);
    const struct AssistOrders o=world_assist_plan(p,KaiA_Aggressive,comp,&heart,NULL);
    rt_check("front",o.urgent && west>0 && !east && rooms>=2,"markers west %d east %d, Treasury slabs %d",west,east,rooms);
    const int near=find_from_task_list_by_slab(p,hx-12,hy)>=0;
    const int far=find_from_task_list_by_slab(p,hx+36,hy)>=0;
    rt_check("safe",!near && far && d->total_money_owned==balance && get_room_slabs_count(p,RoK_TREASURE)==rooms,
        "threatened mine %d, distant safe mine %d, spent %ld",near,far,balance-d->total_money_owned);
    rt_slab(game.neutral_player_num,hx+21,hy,SlbT_ROCK);
    world_assist_plan(p,KaiA_Aggressive,comp,&heart,NULL);
    rt_check("cut",find_from_task_list_by_slab(p,hx+36,hy)<0 && find_from_task_list_by_slab(p,hx-12,hy)<0,
        "work suspended when the eastern road breaks");
    rt_slab(p,hx+21,hy,SlbT_CLAIMED);
    world_assist_plan(p,KaiA_Aggressive,comp,&heart,NULL);
    const int restored=find_from_task_list_by_slab(p,hx+36,hy)>=0;
    const struct AssistOrders closed=world_assist_plan(p,KaiA_Aggressive,comp,&heart,&heart);
    rt_check("close",restored && closed.phase==AsDefend && world_assist_mark_space(p)==12,
        "restored %d, after breach %d open jobs",restored,12-world_assist_mark_space(p));
    rt_done();
}

/* Leave the last stretch to real Imps. Use the same live third-day
 * Siege as assistwatch, but keep a low, stable balance so a pause in
 * mining cannot be caused by the Treasury filling up. */
/* An injured party stays home while its Hands mine an exposed seam.
 * No healing room, no raiders, no further payroll supplied. */
static void rt_assistrecover_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    MapSlabCoord x,y;
    if (p<0 || t<100 || !rt_heart_slab(p,&x,&y)) return;
    struct Dungeon *d=get_players_num_dungeon(p);
    static int recovering,marked,worked;
    const int gx=x+7;
    if (t==100)
    {
        rt_room_beside_heart(p,"TREASURE",-1);
        for (int i=x+1;i<gx;++i)
            if (!get_slabmap_block(i,y)->room_index) rt_slab(p,i,y,SlbT_CLAIMED);
        rt_slab(game.neutral_player_num,gx,y,SlbT_GOLD);
        reveal_map_area(p,slab_subtile(x,0),slab_subtile(gx,2),slab_subtile(y-1,0),slab_subtile(y+1,2));
        game.map_changed_for_navigation=1;
        rt_give(p,"SHADOW",6,1);
        set_autopilot_type(p,KaiA_Aggressive+1);
        if (!(d->computer_enabled&1)) toggle_computer_player(p);
        if (d->total_money_owned>1700) take_money_from_dungeon(p,d->total_money_owned-1700,true);
    }
    int hurt=0;
    for (ThingIndex i=d->creatr_list_start;i && hurt<6;)
    {
        struct Thing *fighter=thing_get(i);
        const struct CreatureControl *cc=creature_control_get_from_thing(fighter);
        if (creature_control_invalid(cc)) break;
        i=cc->players_next_creature_idx;
        if (fighter->model==get_id(creature_desc,"SHADOW")) { fighter->health=cc->max_health/3; ++hurt; }
    }
    char plan[288]={0};
    if (hurt>=4 && world_assist_panel(p,"",plan,sizeof(plan)) && strstr(plan,"Recovering"))
    {
        ++recovering;
        if (find_from_task_list_by_slab(p,gx,y)>=0) ++marked;
        if (get_slabmap_block(gx,y)->kind!=SlbT_GOLD) ++worked;
    }
    if (t>=1600)
    {
        rt_check("crisis",recovering>300,"%d recovery turns with wounded defenders",recovering);
        rt_check("income",marked && worked,"%d turns marked, %d after mining the seam",marked,worked);
        rt_done();
    }
}

static void rt_assistmine_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    MapSlabCoord x,y;
    if (p<0 || t<100 || !rt_heart_slab(p,&x,&y)) return;
    struct Dungeon *d=get_players_num_dungeon(p);
    const int gx=x+10;
    static int mined,stored,unsafe,earn,growing,held,stopped;
    static GameTurn opened;
    if (t==100)
    {
        set_room_available(p,RoK_TREASURE,1,1);
        if (!d->room_list_start[RoK_TREASURE]) rt_room_beside_heart(p,"TREASURE",-1);
        for (int i=x+1;i<=gx-3;++i)
            if (!get_slabmap_block(i,y)->room_index) rt_slab(p,i,y,SlbT_CLAIMED);
        place_room(p,RoK_ENTRANCE,slab_subtile_center(x+4),slab_subtile_center(y));
        for (int i=gx-2;i<gx;++i) rt_slab(game.neutral_player_num,i,y,SlbT_EARTH);
        rt_slab(game.neutral_player_num,gx,y,SlbT_GEMS);
        for (int i=-1;i<=1;++i) rt_slab(game.neutral_player_num,gx+1,y+i,SlbT_ROCK);
        rt_slab(game.neutral_player_num,gx,y-1,SlbT_ROCK);
        rt_slab(game.neutral_player_num,gx,y+1,SlbT_ROCK);
        reveal_map_area(p,slab_subtile(x,0),slab_subtile(gx+1,2),slab_subtile(y-1,0),slab_subtile(y+1,2));
        game.map_changed_for_navigation=1;
        rt_give(p,"IMP",6,3);
        rt_give(p,"ORC",8,6);
        set_autopilot_type(p,KaiA_Aggressive+1);
        if (!(d->computer_enabled&1)) toggle_computer_player(p);
    }
    if (t==100 || t%64==63)
    {
        if (d->total_money_owned>10500) take_money_from_dungeon(p,d->total_money_owned-10500,true);
        else if (d->total_money_owned<10500) player_add_offmap_gold(p,10500-d->total_money_owned);
    }
    if (t%16) return;
    const struct Room *r=subtile_room_get(slab_subtile_center(gx-1),slab_subtile_center(y));
    const TbBool room=room_exists(r) && r->kind==RoK_TREASURE && r->owner==p;
    const TbBool tag=find_from_task_list_by_slab(p,gx,y)>=0;
    if (room)
    {
        ++stored;
        if (r->capacity_used_for_storage) ++earn;
        if (r->slabs_count>1) ++growing;
    }
    if (tag && !room) ++unsafe;
    if (tag && room)
    {
        if (!opened) opened=t;
        ++mined;
    }
    char plan[288];
    if (!world_assist_panel(p,"",plan,sizeof(plan))) return;
    if (strstr(plan,"Fortifying") && strstr(plan,"Siege") && tag && world_assist_mark_space(p)==11) ++held;
    if (strstr(plan,"Defending") && world_raid_on(p) && !tag && world_assist_mark_space(p)==12) ++stopped;
    if (stopped>=3 || t>=6400)
    {
        rt_check("road",opened && stored && mined && !unsafe,"opened %lu, %d mining samples, %d without a store",
            (unsigned long)opened,mined,unsafe);
        rt_check("supply",earn && growing,"%d samples with gold, %d with extra storage",earn,growing);
        rt_check("warning",held>0,"%d samples with just the safe mine during fortification",held);
        rt_check("stop",stopped>=3,"%d defence samples with no mining or exploration",stopped);
        rt_done();
    }
}

/* A remote, owned Portal and a visible gem face. Test both sides of
 * the road connection and the hand-off of the mine to the player. */
static void rt_assiststore_server(void)
{
    const PlayerNumber p=rt_human();
    MapSlabCoord hx,hy;
    const GameTurn t=game.play_gameturn;
    if (p<0 || t<220 || !rt_heart_slab(p,&hx,&hy)) return;
    struct Dungeon *d=get_players_num_dungeon(p);
    static int paid,base,found;
    const MapSlabCoord px=hx+56,py=hy,gx=hx+7;
    if (t==220)
    {
        int64_t wx,wy;
        world_slab_to_world(hx,hy,&wx,&wy);
        for (int i=0;i<=64;i+=16) world_load_chunks_round_world(wx+i,wy,1);
        set_room_available(p,RoK_TREASURE,1,1);
        if (!d->room_list_start[RoK_TREASURE]) rt_room_beside_heart(p,"TREASURE",-1);
        for (int i=1;i<=56;++i)
            if (!get_slabmap_block(hx+i,hy)->room_index) rt_slab(p,hx+i,hy,SlbT_CLAIMED);
        for (int i=-4;i<=4;++i)
            for (int j=-3;j<=3;++j)
                if (!get_slabmap_block(px+i,py+j)->room_index) rt_slab(p,px+i,py+j,SlbT_CLAIMED);
        place_room(p,RoK_ENTRANCE,slab_subtile_center(px),slab_subtile_center(py));
        rt_slab(game.neutral_player_num,hx+33,hy,SlbT_ROCK);
        rt_slab(game.neutral_player_num,gx,hy-1,SlbT_GEMS);
        for (int i=6;i<=10;++i) rt_slab(game.neutral_player_num,hx+i,hy+1,SlbT_GOLD);
        rt_slab(game.neutral_player_num,hx+35,hy+1,SlbT_DENSEGOLD);
        reveal_map_area(p,slab_subtile(hx,0),slab_subtile(px+5,2),slab_subtile(hy-4,0),slab_subtile(hy+4,2));
        rt_give(p,"ORC",8,5);
        rt_give(p,"IMP",4,1);
        if (d->total_money_owned<12000) player_add_offmap_gold(p,12000-d->total_money_owned);
        set_autopilot_type(p,1);
        if (!(d->computer_enabled&1)) toggle_computer_player(p);
        const struct Coord3d heart=find_players_dungeon_heart(p)->mappos;
        const int money=d->total_money_owned;
        base=get_room_slabs_count(p,RoK_TREASURE);
        struct Computer2 *comp=get_computer_player(p);
        struct AssistOrders o=world_assist_plan(p,KaiA_Aggressive,comp,&heart,NULL);
        const int cost=world_pentagram_room_cost(p,RoK_TREASURE,get_room_kind_stats(RoK_TREASURE)->cost);
        const struct Room *nearby=subtile_room_get(slab_subtile_center(gx),slab_subtile_center(hy));
        rt_check("isolated",base>0 && d->room_list_start[RoK_ENTRANCE] &&
            room_exists(nearby) && nearby->owner==p && nearby->kind==RoK_TREASURE &&
            base+1==get_room_slabs_count(p,RoK_TREASURE) && money-d->total_money_owned==cost,
            "only the Gem received a Treasury, spent %ld of %d, order %d",
            (long)(money-d->total_money_owned),cost,o.mine);
        int ore=0;
        for (int i=6;i<=10;++i) ore+=find_from_task_list_by_slab(p,hx+i,hy+1)>=0;
        rt_check("vein",ore>=2 && ore<=5 && world_assist_mark_space(p)>=7 &&
            find_from_task_list_by_slab(p,hx+35,hy+1)<0,
            "%d working faces, %d free orders, unreachable seam marked %d",
            ore,world_assist_mark_space(p),find_from_task_list_by_slab(p,hx+35,hy+1)>=0);
        rt_slab(p,hx+33,hy,SlbT_CLAIMED);
        world_assist_route(comp,p,&o);
    }
    if (find_from_task_list_by_slab(p,gx,hy-1)>=0) found++;
    if (t%16) return;
    int remote=0;
    for (int i=-5;i<=5;++i) for (int j=-4;j<=4;++j)
    {
        const struct SlabMap *s=get_slabmap_block(px+i,py+j);
        remote+=s->room_index && slabmap_owner(s)==p && room_get(s->room_index)->kind==RoK_TREASURE;
    }
    if (remote) paid=1;
    if ((found>120 && paid) || t>1800)
    {
        rt_check("store",paid && remote==1,"remote Treasury %d, total %ld slabs",remote,(long)get_room_slabs_count(p,RoK_TREASURE));
        rt_check("mine",found>120,"%d turns with an active gem face",found);
        const int sx=slab_subtile_center(gx),sy=slab_subtile_center(hy-1);
        untag_blocks_for_digging_in_area(sx,sy,p);
        tag_blocks_for_digging_in_area(sx,sy,p);
        world_assist_stand_down(p);
        rt_check("handoff",find_from_task_list_by_slab(p,gx,hy-1)>=0 && world_assist_mark_space(p)==12,
            "player's manual mining order retained after stand-down");
        rt_done();
    }
}

/* A wounded creature is already safe beside its own bed. Observe the
 * computer hand there, then move the same casualty down a long hall. */
static void rt_assistrest_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    MapSlabCoord hx,hy;
    static ThingIndex id;
    static struct Coord3d bed;
    static int home,away,back,holding;
    if (p<0 || t<220 || !rt_heart_slab(p,&hx,&hy)) return;
    if (t==220)
    {
        for (int j=2;j<=13;++j) rt_slab(p,hx+j,hy,SlbT_CLAIMED);
        struct Room *r=rt_room_beside_heart(p,"LAIR",-1);
        if (!room_exists(r)) { rt_check("bed",false,"no room"); rt_done(); return; }
        bed.x.val=subtile_coord_center(r->central_stl_x);
        bed.y.val=subtile_coord_center(r->central_stl_y);
        bed.z.val=get_floor_height_at(&bed);
        reveal_map_area(p,slab_subtile(hx-7,0),slab_subtile(hx+13,2),slab_subtile(hy-2,0),slab_subtile(hy+2,2));
        game.map_changed_for_navigation=1;
        struct Thing *u=create_creature(&bed,get_id(creature_desc,"ORC"),p);
        if (!thing_exists(u) || !creature_place_lair_totem(u,r,&bed))
        {
            rt_check("bed",false,"could not make the Orc's bed");
            rt_done();
            return;
        }
        id=u->index;
        struct CreatureControl *c=creature_control_get_from_thing(u);
        u->health=c->max_health/4;
        c->stopped_for_hand_turns=150;
        rt_check("bed",creature_has_lair_room(u),"wounded Orc %d beside its own bed",id);
        set_autopilot_type(p,KaiA_Move+1);
        if (!(get_players_num_dungeon(p)->computer_enabled&1)) toggle_computer_player(p);
    }
    struct Thing *u=thing_get(id);
    if (!thing_exists(u) || u->owner!=p || u->creation_turn!=220)
    {
        rt_check("rest",false,"lost the original fighter");
        rt_done();
        return;
    }
    if (t==350)
    {
        rt_check("rest",!home && !holding,"hand pickups beside the bed %d",home);
        if (holding) { rt_done(); return; }
        struct Coord3d hall=bed;
        hall.x.val=subtile_coord_center(slab_subtile_center(hx+12));
        hall.z.val=get_floor_height_at(&hall);
        initialise_thing_state(u,CrSt_CreatureDoingNothing);
        move_thing_in_map(u,&hall);
        reset_interpolation_of_thing(u);
        creature_control_get_from_thing(u)->stopped_for_hand_turns=180;
        creature_control_get_from_thing(u)->paydays_owed=1;
    }
    if (t==420)
    {
        rt_check("pay",!away && !holding,"hand pickups before settling wages %d",away);
        creature_control_get_from_thing(u)->paydays_owed=0;
    }
    const int held=thing_is_picked_up(u) && thing_is_in_computer_power_hand_list(u,p);
    if (held && !holding)
    {
        if (t<350) ++home;
        else ++away;
    }
    holding=held;
    if (away && !held && get_2d_distance(&u->mappos,&bed)<2*COORD_PER_SLB) back=1;
    if (t>=630)
    {
        rt_check("carry",away==1 && back,"pickups from the hall %d, returned to bed %d",away,back);
        rt_done();
    }
}

/* Even the last fit fighter must be able to answer a Heart attack.
 * Start it on the other side of the dungeon and observe the real hand. */
static void rt_assiststand_server(void)
{
    const TbBool crown=!strcmp(rt_scen()->name,"assistcrown");
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    MapSlabCoord hx,hy;
    if (p<0 || t<220 || !rt_heart_slab(p,&hx,&hy)) return;
    static ThingIndex id;
    static int held,arrived;
    if (t==220)
    {
        for (int i=-6;i<=17;++i)
            if (abs(i)>2) rt_slab(p,hx+i,hy,SlbT_CLAIMED);
        reveal_map_area(p,slab_subtile(hx-6,0),slab_subtile(hx+17,2),slab_subtile(hy-1,0),slab_subtile(hy+1,2));
        game.map_changed_for_navigation=1;
        struct Thing *fighter=rt_make_one(p,"ORC",6,48,0);
        struct Coord3d pos=find_players_dungeon_heart(p)->mappos;
        pos.x.val=subtile_coord_center(slab_subtile_center(hx-4));
        pos.z.val=get_floor_height_at(&pos);
        struct Thing *foe=create_creature(&pos,get_id(creature_desc,"DWARFA"),PLAYER_GOOD);
        if (!thing_exists(fighter) || !thing_exists(foe))
        {
            rt_check("last",false,"missing Orc or Dwarf");
            rt_done();
            return;
        }
        creature_control_get_from_thing(foe)->stopped_for_hand_turns=240;
        id=fighter->index;
        if (crown)
        {
            creature_control_get_from_thing(fighter)->stopped_for_hand_turns=110;
            world_champion_packet_choose(p,id);
            world_assist_command(-1,p,"guard manual");
        }
        set_autopilot_type(p,KaiA_Move+1);
        struct Dungeon *d=get_players_num_dungeon(p);
        if (!(d->computer_enabled&1)) toggle_computer_player(p);
        rt_check("last",d->num_active_creatrs==1 && !world_assist_locked(fighter),
            "%d fighters, Orc %d is the only defender",d->num_active_creatrs,id);
    }
    const struct Thing *u=thing_get(id);
    if (thing_exists(u) && u->owner==p && u->creation_turn==220)
    {
        if (thing_is_in_computer_power_hand_list(u,p)) held=1;
        if (held && !thing_is_picked_up(u) &&
            (crown ? abs(subtile_slab(u->mappos.x.stl.num)-hx)<=4 : subtile_slab(u->mappos.x.stl.num)<hx)) arrived=1;
    }
    if (crown && t==345)
    {
        rt_check("manual",!held && thing_exists(u) && world_champion_is(u),"Champion %d, picked up %d",id,held);
        world_assist_command(-1,p,"guard auto");
    }
    if (t>=(crown ? 485 : 370))
    {
        rt_check("answer",held && arrived,"one requested, lifted %d, reached the threatened area %d",held,arrived);
        rt_done();
    }
}

/* A retreating regular is neither an Imp nor a Champion. Check the
 * actual hand and where each preset leaves the fighter after the drop. */
static void rt_assisttriage_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    MapSlabCoord hx,hy;
    if (p<0 || t<220 || !rt_heart_slab(p,&hx,&hy)) return;
    static ThingIndex id;
    static int carried,back;
    static const int modes[]={KaiA_Defensive,KaiA_Move,KaiA_Aggressive};
    static const char *const label[]={"defensive","move","aggressive"};
    const int k=(t-220)/260,step=(t-220)%260;
    if (k>=3) return;
    const struct Coord3d heart=find_players_dungeon_heart(p)->mappos;
    if (!step)
    {
        struct Dungeon *d=get_players_num_dungeon(p);
        for (int i=3;i<=13;++i) rt_slab(p,hx+i,hy,SlbT_CLAIMED);
        reveal_map_area(p,slab_subtile(hx,0),slab_subtile(hx+13,2),slab_subtile(hy-1,0),slab_subtile(hy+1,2));
        game.map_changed_for_navigation=1;
        struct Thing *tng=rt_make_one(p,"ORC",6,36,0);
        if (!thing_exists(tng)) { rt_check(label[k],false,"missing fighter"); rt_done(); return; }
        id=tng->index;
        carried=back=0;
        const long hp=creature_control_get_from_thing(tng)->max_health;
        initialise_thing_state(tng,CrSt_CreatureCombatFlee);
        tng->health=hp/5;
        if (!k)
        {
            set_autopilot_type(p,KaiA_Build+1);
            if (!(d->computer_enabled&1)) toggle_computer_player(p);
            struct Computer2 *build=get_computer_player(p);
            world_assist_plan(p,KaiA_Build,build,&heart,NULL);
            rt_check("build",!is_task_in_progress(build,CTT_MoveCreatureToPos),"no rescue hand in Construction Only");
        }
        set_autopilot_type(p,modes[k]+1);
        struct Computer2 *comp=get_computer_player(p);
        if (!k)
        {
            char line[48];
            snprintf(line,sizeof(line),"lock creature %d",id);
            world_assist_command(-1,p,line);
            world_assist_plan(p,modes[k],comp,&heart,NULL);
            rt_check("lock",world_assist_locked(tng) && !is_task_in_progress(comp,CTT_MoveCreatureToPos),
                "player lock on fleeing Orc %d",id);
            snprintf(line,sizeof(line),"unlock creature %d",id);
            world_assist_command(-1,p,line);
            tng->health=hp*3/4;
            world_assist_plan(p,modes[k],comp,&heart,NULL);
            rt_check("fit",!is_task_in_progress(comp,CTT_MoveCreatureToPos),"no emergency lift at 75 percent health");
            tng->health=hp/5;
        }
        world_assist_plan(p,modes[k],comp,&heart,NULL);
    }
    const struct Thing *u=thing_get(id);
    if (thing_exists(u) && u->owner==p)
    {
        carried|=thing_is_picked_up(u);
        if (carried && !thing_is_picked_up(u) &&
            max(abs(u->mappos.x.stl.num-heart.x.stl.num),abs(u->mappos.y.stl.num-heart.y.stl.num))<9) back=1;
    }
    if (step==240)
    {
        rt_check(label[k],carried && back,"Orc %d carried %d, returned to shelter %d",id,carried,back);
        if (k==2) rt_done();
    }
}

/* Exercise the same permanent actions and the same rescue hand that
 * manage a Keeper's own Champion. No enemy Keeper or instant healing. */
static void rt_assistguard_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    MapSlabCoord hx,hy;
    if (p<0 || t<220 || !rt_heart_slab(p,&hx,&hy)) return;
    static ThingIndex id;
    static int carried,near;
    struct Dungeon *d=get_players_num_dungeon(p);
    const struct Coord3d heart=find_players_dungeon_heart(p)->mappos;
    if (t==220)
    {
        for (int i=3;i<=13;++i) rt_slab(p,hx+i,hy,SlbT_CLAIMED);
        reveal_map_area(p,slab_subtile(hx,0),slab_subtile(hx+13,2),slab_subtile(hy-1,0),slab_subtile(hy+1,2));
        game.map_changed_for_navigation=1;
        struct Thing *unit=rt_make_one(p,"ORC",8,36,0);
        const int gem=rt_att_gem(p,WksS_Health,100,WksP_Displacement,15,0);
        const int spare=rt_att_gem(p,WksS_Health,100,WksP_Displacement,15,0);
        if (!thing_exists(unit) || gem<0 || spare<0 || gem==spare)
        {
            rt_check("appoint",false,"missing guard or gems");
            rt_done();
            return;
        }
        id=unit->index;
        set_autopilot_type(p,4);
        if (!(d->computer_enabled&1)) toggle_computer_player(p);
        struct Computer2 *comp=get_computer_player(p);
        world_assist_command(-1,p,"guard manual");
        world_assist_command(-1,p,"champion auto");
        world_assist_command(-1,p,"gems auto");
        world_assist_plan(p,KaiA_Move,comp,&heart,NULL);
        rt_check("appoint",game.world_ch_thing[p]==id && world_champion_wait_seconds(p)>0,
            "appointed %d of %d, weekly wait %ld",game.world_ch_thing[p],id,world_champion_wait_seconds(p));
        rt_check("conserve",game.world_keepsakes[p][gem].id && game.world_keepsakes[p][spare].id,
            "both grade two gems in storage at level eight");
        init_creature_level(unit,11);
        unit->health=creature_control_get_from_thing(unit)->max_health;
        world_assist_plan(p,KaiA_Move,comp,&heart,NULL);
        world_assist_plan(p,KaiA_Move,comp,&heart,NULL);
        const int left=!!game.world_keepsakes[p][gem].id + !!game.world_keepsakes[p][spare].id;
        const int dodge=world_keepsake_passive(unit,WksP_Displacement);
        rt_check("overlap",left==1 && dodge>0,"%d matching gems unused, displacement %d",left,dodge);
        unit->health=creature_control_get_from_thing(unit)->max_health/3;
        world_assist_plan(p,KaiA_Move,comp,&heart,NULL);
        rt_check("manual",!is_task_in_progress(comp,CTT_MoveCreatureToPos),"no hand rescue while manual");
        world_assist_command(-1,p,"guard auto");
        world_assist_plan(p,KaiA_Move,comp,&heart,NULL);
    }
    struct Thing *unit=thing_get(id);
    if (thing_exists(unit) && world_champion_is(unit))
    {
        carried|=thing_is_picked_up(unit);
        if (carried && !thing_is_picked_up(unit) &&
            max(abs(unit->mappos.x.stl.num-heart.x.stl.num),abs(unit->mappos.y.stl.num-heart.y.stl.num))<9)
            near=1;
    }
    if (t==480)
    {
        rt_check("rescue",carried && near,"picked up %d, returned near the Heart %d",carried,near);
        if (thing_exists(unit) && world_champion_is(unit))
        {
            struct Coord3d away=heart;
            away.x.val=subtile_coord_center(slab_subtile_center(hx+12));
            away.z.val=get_floor_height_at(&away);
            move_thing_in_map(unit,&away);
            reset_interpolation_of_thing(unit);
            kill_creature(unit,INVALID_THING,-1,CrDed_Default);
            const int moved=get_2d_distance(&unit->mappos,&away)/COORD_PER_SLB;
            const int drift=get_2d_distance(&unit->mappos,&unit->previous_mappos);
            rt_check("return",moved>6 && !drift && unit->previous_mappos.z.val==unit->mappos.z.val,
                "Champion returned %d slabs, residual motion %d units",moved,drift);
        }
    }
    if (t==512)
    {
        set_autopilot_type(p,1);
        const struct AssistOrders o=world_assist_plan(p,KaiA_Aggressive,get_computer_player(p),&heart,NULL);
        char panel[288]={0};
        world_assist_panel(p,NULL,panel,sizeof(panel));
        rt_check("fallen",world_champion_debuff(p) && game.world_ch_thing[p]==id && o.phase==AsRecover &&
            !o.party && strstr(panel,"half damage"),"debuff %d, original Champion %d, phase %d, party %d, warning %d",
            world_champion_debuff(p),game.world_ch_thing[p]==id,o.phase,o.party,!!strstr(panel,"half damage"));
        rt_done();
    }
}

/* Switch at the worst instant, between the stock task's pickup and
 * drop. Replacing Computer2 must not leave a creature in limbo or a
 * reserved slot in the shared task pool. */
static void rt_assistswitch_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    if (p<0 || t!=220) return;
    struct Thing *unit=rt_make_one(p,"ORC",5,2,2);
    struct Dungeon *d=get_players_num_dungeon(p);
    set_autopilot_type(p,1);
    if (!(d->computer_enabled&1)) toggle_computer_player(p);
    struct Computer2 *comp=get_computer_player(p);
    const struct Coord3d home=find_players_dungeon_heart(p)->mappos;
    if (!thing_exists(unit) || !create_task_move_creature_to_pos(comp,unit,home,CrSt_CreatureDoingNothing))
    {
        rt_check("pickup",false,"could not queue a pickup");
        rt_done();
        return;
    }
    struct ComputerTask *first=get_computer_task(comp->task_idx);
    comp->tasks_did=1;
    process_tasks(comp);
    rt_check("pickup",thing_is_picked_up(unit) && comp->held_thing_idx==unit->index,
        "unit %d, computer hand %d",unit->index,comp->held_thing_idx);
    set_autopilot_type(p,4);
    rt_check("release",!thing_is_picked_up(unit) && !comp->held_thing_idx && world_assist_mode(p)==KaiA_Move,
        "picked up %d, hand %d, mode %d",thing_is_picked_up(unit),comp->held_thing_idx,world_assist_mode(p));
    rt_check("reclaim",!computer_task_invalid(first) && !(first->flags&ComTsk_Unkn0001) && !comp->task_idx,
        "old slot in use %d, current task %d",!!(first->flags&ComTsk_Unkn0001),comp->task_idx);
    int cleared=0;
    for (int i=0;i<24;++i)
    {
        if (!create_task_move_creature_to_pos(comp,unit,home,CrSt_CreatureDoingNothing)) break;
        const struct ComputerTask *task=get_computer_task(comp->task_idx);
        if (i%4==3) toggle_computer_player(p);
        else set_autopilot_type(p,i%4+1);
        if (!comp->task_idx && !(task->flags&ComTsk_Unkn0001)) ++cleared;
        if (!(d->computer_enabled&1)) toggle_computer_player(p);
    }
    rt_check("repeat",cleared==24,"%d of 24 task slots released on mode change or toggle",cleared);
    rt_done();
}

/* Day one has an optional morning window adjoining a guaranteed
 * afternoon window. Keep working locally, then close the frontier
 * before the latter opens even if the first never produces a party. */
static void rt_assistraid_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    static int local,big,paused,guard,defend,quiet;
    static GameTurn landed,closed,resumed;
    if (p<0 || t<100) return;
    if (t==100)
    {
        player_add_offmap_gold(p,90000);
        for (int i=0;i<14;++i)
            rt_make_one(p,i%3 ? "ORC" : "DARK_MISTRESS",7,i%5-2,i/5+2);
        set_autopilot_type(p,1);
        if (!(get_players_num_dungeon(p)->computer_enabled&1)) toggle_computer_player(p);
    }
    if (t%16) return;
    char plan[288];
    if (!world_assist_panel(p,"",plan,sizeof(plan))) return;
    const int marks=12-world_assist_mark_space(p);
    if (t>=1280 && t<3200 && strstr(plan,"Preparing"))
    {
        ++local;
        big=max(big,marks);
    }
    if (t>=3200 && t<3600 && strstr(plan,"Fortifying") && !marks) ++paused;
    if (world_raid_on(p))
    {
        if (!landed) landed=t;
        if (strstr(plan,"Preparing")) ++guard;
        if (strstr(plan,"Defending") && !marks) ++defend;
    }
    else if (landed && !closed && strstr(plan,"Recovering")) closed=t;
    if (world_safe_day() && closed && strstr(plan,"Expanding"))
    {
        ++quiet;
        if (!resumed) resumed=t;
    }
    if (t%800==0) rt_value("window","%s",plan+3+ASSIST_PANEL_FIELDS+1);
    if (quiet>=8 || t>=15040)
    {
        rt_check("local",local && big<=5,"%d local samples, at most %d marks",local,big);
        rt_check("overlap",paused>0,"%d samples with no marks before guaranteed window",paused);
        rt_check("approach",landed>=3600 && guard>0,"arrived %lu, watched from afar %d samples",(unsigned long)landed,guard);
        rt_check("defend",defend>0 && closed>landed,"defended %d samples, recovering %lu",defend,(unsigned long)closed);
        rt_check("safe",resumed>closed && resumed>=closed+540,"safe day expansion %lu",(unsigned long)resumed);
        rt_done();
    }
}

/* The same settled garrison with two outcomes. An isolated gate can
 * be raided from a prepared landing. A deliberately opened tunnel
 * turns the waiting troops into public map dots, even with raids off. */
static void rt_assistcamp_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    const TbBool sally=!strcmp(rt_scen()->name,"assistsally");
    static MapSlabCoord x1,y1,x2,y2,ex,ey;
    static int marching,noticed,defending,landed;
    static GameTurn cleared;
    static int revisit;
    MapSlabCoord hx,hy;
    if (p<0 || t<220 || !rt_heart_slab(p,&hx,&hy)) return;
    if (t==220)
    {
        const int count=3;
        ThingIndex group[3]={0};
        for (int i=0;i<count;++i)
        {
            const struct Thing *u=rt_make_hero(p,i ? "ARCHER" : "KNIGHT",3);
            if (thing_exists(u)) group[i]=u->index;
        }
        uint8_t settled=0;
        TbBool open=false;
        if (!group[0] || !group[1] || !group[2] || !world_siegecamp_settle(p,2,1,&count,group,&settled) ||
            !world_siegecamp_get(p,0,&x1,&y1,&x2,&y2,&ex,&ey,&open))
        {
            rt_check("camp",false,"no camp");
            rt_done();
            return;
        }
        MapSlabCoord x,y;
        rt_check("camp",settled && !open && !world_siegecamp_seen_gate(p,0,&x,&y),
            "hidden camp %d slabs from the Heart, open %d",max(abs(ex-hx),abs(ey-hy)),open);
        player_add_offmap_gold(p,90000);
        for (int i=0;i<14;++i)
            rt_make_one(p,i%3 ? "ORC" : "DARK_MISTRESS",8,i%5-2,i/5+2);
        set_autopilot_type(p,3);
        if (!(get_players_num_dungeon(p)->computer_enabled&1)) toggle_computer_player(p);
        reveal_map_area(p,slab_subtile(ex-1,0),slab_subtile(ex+1,2),slab_subtile(ey-1,0),slab_subtile(ey+1,2));
    }
    if (t%16!=0 || !ex) return;
    world_load_chunks_round(ex,ey,1);
    char plan[288];
    if (!world_assist_panel(p,"",plan,sizeof(plan))) return;
    if (t==384)
    {
        rt_check("isolate",!world_assist_safe_route(p,ex,ey,INT64_MAX,INT64_MAX) &&
            !strstr(plan,"Campaigning") && !strstr(plan,"Siege camp on") && !strstr(plan,"Defending"),
            "Construction Only at a settled camp, %.90s",plan+3+ASSIST_PANEL_FIELDS+1);
        if (sally)
        {
            set_autopilot_type(p,4);
            TbBool reached;
            const int dug=rc_dig_way(p,ex,ey,hx,hy,&reached);
            rt_check("road",reached,"%d slabs dug by the fixture",dug);
        }
        else
        {
            const int dx=(ex==x2)-(ex==x1),dy=(ey==y2)-(ey==y1);
            for (int a=-1;a<=1;++a)
                for (int d=1;d<=2;++d)
                    rt_slab(p,ex+dx*d+dy*a,ey+dy*d+dx*a,SlbT_CLAIMED);
            set_autopilot_type(p,1);
        }
        return;
    }
    if (t<400) return;
    int guard=0;
    for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index;i && guard++<CREATURES_COUNT;)
    {
        const struct Thing *u=thing_get(i);
        if (thing_is_invalid(u)) break;
        i=u->next_of_class;
        if (thing_is_picked_up(u) || creature_is_dying(u)) continue;
        if (world_siegecamp_hero(u) && !world_siegecamp_hidden(u)) ++marching;
        if (u->owner==p && !thing_is_creature_digger(u) && rc_camp_of(p,u)==0) ++landed;
    }
    if (strstr(plan,"Siege camp on") && !world_raid_on(p)) ++noticed;
    if (strstr(plan,"Defending") && world_assist_mark_space(p)==12) ++defending;
    if (t%640==0) rt_value("watch","%.130s",plan+3+ASSIST_PANEL_FIELDS+1);
    if (!sally && !world_siegecamp_count(p))
    {
        if (!cleared) cleared=t;
        if (t>cleared+480 && strstr(plan,"Campaigning")) ++revisit;
        if (t<cleared+2000) return;
    }
    if (t>=5200 || !world_siegecamp_count(p))
    {
        if (sally)
        {
            rt_check("march",marching && noticed,"march sightings %d, warnings %d",marching,noticed);
            rt_check("respond",defending && thing_exists(find_players_dungeon_heart(p)),
                "Move Only defended on %d samples",defending);
        }
        else
        {
            rt_check("assault",landed && !marching,"fighter sightings inside %d, marching heroes %d",landed,marching);
            rt_check("return",cleared && !revisit,"%d campaign samples after clearing the camp",revisit);
        }
        rt_check("clear",!world_siegecamp_count(p),"remaining camps %d",world_siegecamp_count(p));
        rt_done();
    }
}

/* One straight approach and paid plans. At first there is enough to
 * buy a Wooden Door only by eating into the Siege payroll. Fund the
 * Workshop and watch actual plans, crates and delivery before dawn. */
static void rt_assistline_server(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    MapSlabCoord hx,hy;
    if (p<0 || t<2480 || !rt_heart_slab(p,&hx,&hy)) return;
    static int reserved,doors,traps,completed,armed,locked,extra_traps,extra_doors;
    struct Dungeon *d=get_players_num_dungeon(p);
    if (t==2480)
    {
        set_room_available(p,RoK_WORKSHOP,1,1);
        set_door_buildable_and_add_to_amount(p,get_id(door_desc,"WOOD"),1,0);
        set_trap_buildable_and_add_to_amount(p,get_id(trap_desc,"ALARM"),1,0);
        rt_room_beside_heart(p,"WORKSHOP",-1);
        rt_give(p,"TROLL",4,8);
        world_level_focus_packet(p,WRL_LEVEL_SWITCH+2);
        for (int i=3;i<=17;++i)
        {
            rt_slab(p,hx+i,hy,SlbT_CLAIMED);
            rt_slab(p,hx+i,hy+1,SlbT_WALLDRAPE);
            rt_slab(p,hx+i,hy-1,SlbT_WALLDRAPE);
        }
        reveal_map_area(p,slab_subtile(hx,0),slab_subtile(hx+17,2),slab_subtile(hy-1,0),slab_subtile(hy+1,2));
        game.map_changed_for_navigation=1;
    }
    if (t==2620)
    {
        reserved=max(2000L,2L*d->creatures_total_pay+1000)+1000;
        if (d->total_money_owned>reserved+100)
            take_money_from_dungeon(p,d->total_money_owned-reserved-100,true);
        else player_add_offmap_gold(p,reserved+100-d->total_money_owned);
        set_autopilot_type(p,1);
        if (!(d->computer_enabled&1)) toggle_computer_player(p);
    }
    if (t<2624 || t%8) return;
    int gates=0,plates=0;
    for (int i=3;i<=17;++i)
    {
        const int sx=slab_subtile_center(hx+i),sy=slab_subtile_center(hy);
        const struct Thing *door=get_door_for_position(sx,sy);
        const struct Thing *trap=get_trap_for_slab_position(hx+i,hy);
        if (thing_exists(door) && door->owner==p)
        {
            ++gates;
            if (subtile_has_locked_door(sx,sy)) ++locked;
            if (!world_door_is_plan(door)) completed=1;
        }
        if (thing_exists(trap) && trap->owner==p)
        {
            ++plates;
            if (trap->trap.num_shots) armed=1;
        }
    }
    if (t==2640)
    {
        rt_check("payroll",!gates && !plates && d->total_money_owned>=reserved,
            "%d doors and %d traps with %ld gold, %d reserved",gates,plates,(long)d->total_money_owned,reserved);
        /* Launch the same KeeperFX order on both sides of the reserve.
         * Keep the normal price, target rules and actual gold deduction. */
        set_power_available(p,PwrK_SPEEDCRTR,1,1);
        const long before=d->total_money_owned;
        const long price=compute_power_price(p,PwrK_SPEEDCRTR,2);
        const ThingIndex target=d->creatr_list_start;
        const TbResult lean=game_action(p,GA_UsePwrSpeedUp,2,0,0,target,0);
        const long paid=before-d->total_money_owned;
        player_add_offmap_gold(p,price+1000);
        const long budget=d->total_money_owned;
        const TbResult rich=game_action(p,GA_UsePwrSpeedUp,2,0,0,target,0);
        rt_check("spell",price>before-reserved && !paid && lean==Lb_FAIL &&
            rich==Lb_SUCCESS && budget-d->total_money_owned==price,
            "Speed price %ld, deducted %ld near payroll, %ld when funded",price,paid,budget-d->total_money_owned);
        player_add_offmap_gold(p,60000);
    }
    if (t<=2640) return;
    /* A crate carried away for a paid plan is no longer on the shelf.
       A later manufacture can correct the count and hide a stale slot. */
    const int alarm=get_id(trap_desc,"ALARM"), wood=get_id(door_desc,"WOOD");
    if (alarm>0 && wood>0) {
        const int loose_traps=d->mnfct_info.trap_amount_placeable[alarm] -
            d->mnfct_info.trap_amount_stored[alarm] - d->mnfct_info.trap_amount_offmap[alarm];
        const int loose_doors=d->mnfct_info.door_amount_placeable[wood] -
            d->mnfct_info.door_amount_stored[wood] - d->mnfct_info.door_amount_offmap[wood];
        extra_traps=max(extra_traps,loose_traps);
        extra_doors=max(extra_doors,loose_doors);
    }
    doors=max(doors,gates);
    traps=max(traps,plates);
    if (t%480==0)
        rt_value("line","%d doors, %d traps, Workshop boxes %ld, ready %d/%d",gates,plates,
            (long)d->lvstats.manufactured_items,completed,armed);
    if ((armed && completed) || t>=5160)
    {
        rt_check("prepare",doors && traps,"%d door and %d trap plans on the approach",doors,traps);
        rt_check("passage",doors && !locked,"%d locked door sightings",locked);
        rt_check("stock",alarm>0 && wood>0 && armed && completed && !extra_traps && !extra_doors,
            "excess placeable stock during delivery: %d traps and %d doors",extra_traps,extra_doors);
        rt_check("ready",armed && completed && d->lvstats.manufactured_items>=2,
            "built door %d, armed trap %d, %ld boxes",completed,armed,(long)d->lvstats.manufactured_items);
        rt_done();
    }
}
