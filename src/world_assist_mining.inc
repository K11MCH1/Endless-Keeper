/* A keeper's own scouts reveal minerals even when the Treasury is full.
 * Check the nearby start on activation and rotate through loaded pages
 * for scattered discoveries. Never ask the streamer for more ground. */
static void survey_gems(struct Situation *b)
{
    if (!b->s->valid || !world_paged)
    {
        const int stride=world_paged ? 1 : 8;
        for (int dy=-32+(game.play_gameturn/64)%stride;dy<=32;dy+=stride)
            for (int dx=-32;dx<=32;++dx)
            {
                MapSlabCoord x,y;
                if (world_engine_slab(b->hx+dx,b->hy+dy,&x,&y) && seen(b->p,x,y) &&
                    get_slabmap_block(x,y)->kind==SlbT_GEMS && !world_apart_slab(b->hx+dx,b->hy+dy))
                    remember(b,b->hx+dx,b->hy+dy,Mine,0,4);
            }
    }
    const int pages=world_paged ? wp_cells_begin() : 0;
    for (int i=0;i<min(16,pages);++i)
    {
        if (b->s->gem_cursor>=pages) b->s->gem_cursor=0;
        struct WorldPage *pg=wp_cells_page(b->s->gem_cursor++);
        if (!pg) continue;
        for (int k=0;k<WP_CHUNK_SLAB_CELLS;++k)
        {
            const int xx=k%WP_CHUNK_SLABS,yy=k/WP_CHUNK_SLABS;
            const int at=slab_subtile_center(yy)*WP_CHUNK_STL+slab_subtile_center(xx);
            if (!map_block_revealed(&pg->map[at],b->p) || pg->slab[k].kind!=SlbT_GEMS) continue;
            int64_t wx,wy;
            world_slab_to_world(pg->cx*WP_CHUNK_SLABS+xx,pg->cy*WP_CHUNK_SLABS+yy,&wx,&wy);
            if (!world_apart_slab(wx,wy)) remember(b,wx,wy,Mine,0,4);
        }
    }
}

static const int mine_dx[4]={1,0,-1,0},mine_dy[4]={0,1,0,-1};

static TbBool mine_treasury(PlayerNumber p,int x,int y)
{
    if (!seen(p,x,y)) return false;
    const struct SlabMap *s=get_slabmap_block(x,y);
    if (!s->room_index || slabmap_owner(s)!=p) return false;
    const struct Room *r=room_get(s->room_index);
    return room_exists(r) && r->kind==RoK_TREASURE && r->owner==p;
}

/* Only our Gem job restricts the working side. The player's own
 * tags, including ones taken back by hand, keep the normal choices.
 * At most three Imps can stand on the edge of a one-slab Treasury. */
TbBool world_assist_gem_side(PlayerNumber p,MapSlabCoord gx,MapSlabCoord gy,MapSlabCoord x,MapSlabCoord y)
{
    const struct Plan *a=&plans[p];
    int64_t wx,wy;
    world_slab_to_world(gx,gy,&wx,&wy);
    for (int i=0;i<12;++i)
        if ((a->marks&(1u<<i)) && a->dig_x[i]==wx && a->dig_y[i]==wy)
            return mine_treasury(p,x,y);
    return true;
}

static TbBool mine_plot(PlayerNumber p,int x,int y)
{
    const struct SlabMap *s=get_slabmap_block(x,y);
    return s->kind==SlbT_CLAIMED && slabmap_owner(s)==p && !s->room_index &&
        !slab_has_trap_on(x,y) && find_from_task_list_by_slab(p,x,y)<0 &&
        !world_assist_unsafe_claim(p,x,y) && can_build_room_at_slab(p,RoK_TREASURE,x,y);
}

static TbBool build_mine_store(struct Situation *b,struct Computer2 *comp,int x,int y,TbBool gems)
{
    const PlayerNumber p=b->p;
    if (b->bought || b->raid || b->urgent || !is_room_available(p,RoK_TREASURE) || !mine_plot(p,x,y))
        return false;
    const long cost=world_pentagram_room_cost(p,RoK_TREASURE,get_room_kind_stats(RoK_TREASURE)->cost);
    if (b->d->total_money_owned-cost<b->reserve ||
        try_game_action(comp,p,GA_PlaceRoom,0,slab_subtile_center(x),slab_subtile_center(y),1,RoK_TREASURE)<=Lb_OK ||
        !mine_treasury(p,x,y)) return false;
    b->bought=true;
    int64_t wx,wy;
    world_slab_to_world(x,y,&wx,&wy);
    SYNCLOG("Assist player %d paid %ld for a Treasury at (%ld,%ld) beside %s",
        (int)p,cost,(long)wx,(long)wy,gems ? "Gems" : "gold");
    return true;
}

/* Distance to the nearest connected Treasury slab, measured down the
 * claimed roads. Seed every usable tile, including the ends of long
 * rooms. An inaccessible Treasury cannot shorten a trip. */
static int road_index(int dx,int dy)
{
    return (int)roads.slot[road_slot(dx,dy)]-1;
}

static uint16_t haul[MaxRoad];
static void measure_hauls(const struct Situation *b)
{
    if (roads.measured) return;
    roads.measured=true;
    static uint16_t queue[MaxRoad];
    int end=0;
    for (int i=0;i<roads.count;++i)
    {
        MapSlabCoord x,y;
        haul[i]=UINT16_MAX;
        if (!world_engine_slab(b->hx+roads.dx[i],b->hy+roads.dy[i],&x,&y) ||
            !mine_treasury(b->p,x,y)) continue;
        haul[i]=0;
        queue[end++]=i;
    }
    for (int j=0;j<end;++j)
    {
        const int i=queue[j];
        for (int k=0;k<4;++k)
        {
            const int v=road_index(roads.dx[i]+mine_dx[k],roads.dy[i]+mine_dy[k]);
            if (v<0 || haul[v]!=UINT16_MAX) continue;
            haul[v]=haul[i]+1;
            queue[end++]=v;
        }
    }
}

static TbBool finite_ore(SlabKind kind)
{
    return kind==SlbT_GOLD || kind==SlbT_DENSEGOLD;
}

static long gold_left(const struct SlabMap *s)
{
    const struct SlabConfigStats *stats=get_slab_stats(s);
    const int health=max(1,game.block_health[stats->block_health_index]);
    return (int64_t)stats->gold_held*min(health,max(0,s->health))/health;
}

/* The order in which the Keeper sees two veins should not decide
 * which one gets the Imps. Allow for digging time as well as the walk
 * and favour the higher yield on comparable trips. */
static void work_faces(struct Situation *b)
{
    if (b->raid || b->urgent || !b->d->num_active_diggers || !roads.faces ||
        b->d->total_money_owned>=b->reserve+15000) return;
    int space=world_assist_mark_space(b->p)-(b->local_work ? 9 : 4);
    space=min(space,face_limit(b)-active_faces(b->a));
    if (space<=0) return;
    measure_hauls(b);
    for (int i=0;i<roads.faces;++i)
    {
        struct OreFace *f=&roads.face[i];
        int64_t wx,wy;
        world_slab_to_world(f->x,f->y,&wx,&wy);
        if ((b->local_work && !local_target(b,wx,wy)) || find_from_task_list_by_slab(b->p,f->x,f->y)>=0) continue;
        const long steps=haul[f->edge]==UINT16_MAX ? llabs(wx-b->hx)+llabs(wy-b->hy) : haul[f->edge];
        f->value=1000LL*gold_left(get_slabmap_block(f->x,f->y))/(9+steps);
    }
    while (space>0)
    {
        struct OreFace *top=NULL;
        for (int i=0;i<roads.faces;++i)
            if (roads.face[i].value>0 && (!top || roads.face[i].value>top->value)) top=&roads.face[i];
        if (!top) break;
        top->value=0;
        if (!world_keeper_ai_imp_job_ok(b->p,slab_subtile_center(top->x),slab_subtile_center(top->y),DigTsk_DigOrMine) ||
            !world_assist_work_face(b->p,top->x,top->y)) continue;
        world_assist_mark(b->p,top->x,top->y,3);
        --space;
    }
}

/* Start from a worked face. Only count what the Imps can get to by
 * walking the open floor or mining connected ore. Unknown tiles,
 * ordinary earth, traps, walls and other Keepers break the chain. */
static long remaining_vein(const struct Situation *b,int x,int y)
{
    enum { R=5, N=2*R+1, Centre=R*N+R };
    uint8_t visited[N*N]={0},queue[N*N]={Centre};
    visited[Centre]=1;
    int end=1;
    long sum=0;
    for (int j=0;j<end;++j)
    {
        const int at=queue[j],dx=at%N,dy=at/N;
        const int u=x+dx-R,v=y+dy-R;
        if (!seen(b->p,u,v)) continue;
        const struct SlabMap *s=get_slabmap_block(u,v);
        const PlayerNumber owner=slabmap_owner(s);
        if (owner!=game.neutral_player_num && owner!=b->p) continue;
        const TbBool ore=finite_ore(s->kind);
        if (!ore && s->kind!=SlbT_CLAIMED && !slab_kind_is_unowned_floor(s->kind)) continue;
        if (world_assist_unsafe_claim(b->p,u,v) || !world_assist_safe_route(b->p,u,v,INT64_MAX,INT64_MAX)) continue;
        if (ore) sum+=gold_left(s);
        for (int k=0;k<4;++k)
        {
            const int a=dx+mine_dx[k],c=dy+mine_dy[k];
            if (a<0 || a>=N || c<0 || c>=N || visited[c*N+a]) continue;
            visited[c*N+a]=1;
            queue[end++]=c*N+a;
        }
    }
    return sum;
}

/* Use expected work saved, so a deposit cannot win a fresh roll every
 * thought. An ordinary slab carried one step is one unit. A short haul,
 * a lone slab or a seam behind an obstruction cannot earn a Treasury. */
static void shorten_hauls(struct Situation *b,struct Computer2 *comp)
{
    if (b->bought || b->raid || b->urgent || b->local_work || b->a->committed ||
        !b->d->room_list_start[RoK_TREASURE] || !is_room_available(b->p,RoK_TREASURE) ||
        b->d->total_money_owned<b->reserve || !b->d->num_active_diggers) return;
    const long normal=max(1L,(long)get_slab_kind_stats(SlbT_GOLD)->gold_held);
    int bx=0,by=0,trip=0;
    int64_t best=0;
    long value=0;
    for (int i=0;i<12;++i)
    {
        if (!(b->a->marks&(1u<<i))) continue;
        const int64_t wx=b->a->dig_x[i],wy=b->a->dig_y[i];
        MapSlabCoord x,y;
        if (!world_engine_slab(wx,wy,&x,&y) || !seen(b->p,x,y) ||
            !finite_ore(get_slabmap_block(x,y)->kind) || find_from_task_list_by_slab(b->p,x,y)<0) continue;
        measure_hauls(b);
        int shortest=UINT16_MAX,plot=-1;
        for (int k=0;k<4;++k)
        {
            const int v=road_index(wx-b->hx+mine_dx[k],wy-b->hy+mine_dy[k]);
            if (v<0) continue;
            shortest=min(shortest,haul[v]);
            if (plot<0 && mine_plot(b->p,x+mine_dx[k],y+mine_dy[k])) plot=k;
        }
        if (plot<0 || shortest==UINT16_MAX || shortest+1<20) continue;
        const long gold=remaining_vein(b,x,y);
        if (gold<3*normal) continue;
        const int64_t saved=(int64_t)gold*shortest;
        if (saved<120*normal || saved<=best) continue;
        best=saved;
        value=gold;
        trip=shortest+1;
        bx=x+mine_dx[plot];
        by=y+mine_dy[plot];
    }
    if (best && build_mine_store(b,comp,bx,by,false))
        SYNCLOG("Assist player %d cuts the haul from %d steps to 1, %ld gold in sight",(int)b->p,trip,value);
}

static TbBool safe_mine(const struct Situation *b,MapSlabCoord x,MapSlabCoord y)
{
    return !world_assist_unsafe_claim(b->p,x,y) && world_keeper_ai_imp_job_ok(b->p,
        slab_subtile_center(x),slab_subtile_center(y),DigTsk_DigOrMine);
}

/* Full hoards send the next carrier back across the map. Grow the
 * room in use, one paid tile per thought, within two steps of the
 * mine. Spending stops as soon as local capacity catches up. */
static void grow_mine_store(struct Situation *b,struct Computer2 *comp)
{
    if (b->bought || b->raid || b->urgent || b->local_work || b->a->committed ||
        b->d->total_money_owned<=b->reserve || !is_room_available(b->p,RoK_TREASURE)) return;
    int best=0,bx=0,by=0;
    TbBool gems=false;
    for (int i=0;i<12;++i)
    {
        if (!(b->a->marks&(1u<<i)) || b->a->journey.dig_route[i]!=3) continue;
        const int64_t wx=b->a->dig_x[i],wy=b->a->dig_y[i];
        MapSlabCoord gx,gy;
        if (!world_engine_slab(wx,wy,&gx,&gy) || !seen(b->p,gx,gy)) continue;
        const SlabKind kind=get_slabmap_block(gx,gy)->kind;
        const TbBool gem=kind==SlbT_GEMS;
        if (!gem && !finite_ore(kind)) continue;
        for (int k=0;k<4;++k)
        {
            const int x=gx+mine_dx[k],y=gy+mine_dy[k];
            if (!mine_treasury(b->p,x,y)) continue;
            const RoomIndex index=get_slabmap_block(x,y)->room_index;
            const struct Room *r=room_get(index);
            if (r->slabs_count>=(gem ? 9 : 4) || !r->capacity_used_for_storage ||
                4*r->used_capacity<3*r->total_capacity) continue;
            if (!gem && remaining_vein(b,gx,gy)<3L*get_slab_kind_stats(SlbT_GOLD)->gold_held) continue;
            for (int dy=-2;dy<=2;++dy) for (int dx=-2;dx<=2;++dx)
            {
                const int u=gx+dx,v=gy+dy;
                if (road_index(wx+dx-b->hx,wy+dy-b->hy)<0 || !mine_plot(b->p,u,v) ||
                    !safe_mine(b,u,v)) continue;
                int sides=0;
                TbBool joins=false;
                for (int j=0;j<4;++j)
                {
                    const int a=u+mine_dx[j],c=v+mine_dy[j];
                    if (!mine_treasury(b->p,a,c)) continue;
                    if (get_slabmap_block(a,c)->room_index==index) ++sides;
                    else joins=true;
                }
                if (!sides || joins) continue;
                const int score=50*gem+6*sides-abs(dx)-abs(dy);
                if (score>best) { best=score; bx=u; by=v; gems=gem; }
            }
        }
    }
    if (best) build_mine_store(b,comp,bx,by,gems);
}

static TbBool served_gem(const struct Situation *b,int64_t wx,int64_t wy,MapSlabCoord x,MapSlabCoord y)
{
    for (int k=0;k<4;++k)
        if (road_index(wx-b->hx+mine_dx[k],wy-b->hy+mine_dy[k])>=0 &&
            mine_treasury(b->p,x+mine_dx[k],y+mine_dy[k])) return true;
    return false;
}

/* Recheck the actual order, including after a sale, lost road or
 * save from an earlier build. A warning can leave one safe local
 * income in place. Active defence recalls every assistant job. */
static void check_faces(struct Situation *b,TbBool pause,const struct Site *shelter)
{
    struct Plan *a=b->a;
    for (int i=0;i<12;++i)
    {
        if (!(a->marks&(1u<<i))) continue;
        const int64_t wx=a->dig_x[i],wy=a->dig_y[i];
        MapSlabCoord x,y;
        const TbBool loaded=world_engine_slab(wx,wy,&x,&y) && seen(b->p,x,y);
        const TbBool gem=loaded && get_slabmap_block(x,y)->kind==SlbT_GEMS;
        if (a->journey.dig_route[i]!=3 && !gem) continue;
        const TbBool protected_job=shelter && gem && shelter->x==wx && shelter->y==wy;
        const struct Site spot={.x=wx,.y=wy};
        if (!loaded || b->d->total_money_owned>=b->reserve+15000 || world_gold_capped(b->p) ||
            (!protected_job && (pause || b->urgent || b->raid) && (!gem || b->raid ||
             b->d->num_active_diggers<4 || range(b,&spot)>24 || !local_target(b,wx,wy))) ||
            !safe_destination(b,&spot) || !safe_mine(b,x,y) ||
            (gem && (b->gem_running || !served_gem(b,wx,wy,x,y))))
        {
            clear_mark(b->p,i);
            continue;
        }
        if (gem)
        {
            a->journey.dig_route[i]=3;
            b->gem_running=true;
        }
    }
}

static void open_gem(struct Situation *b,const struct Site *m)
{
    MapSlabCoord gx,gy;
    if (!world_engine_slab(m->x,m->y,&gx,&gy)) return;
    if (find_from_task_list_by_slab(b->p,gx,gy)>=0) { b->gem_running=true; return; }
    if (b->d->total_money_owned>=b->reserve+12000 || world_gold_capped(b->p) ||
        world_assist_mark_space(b->p)<=0 || active_faces(b->a)>=face_limit(b)) return;
    if (world_assist_work_face(b->p,gx,gy))
    {
        world_assist_mark(b->p,gx,gy,3);
        b->gem_running=true;
        SYNCLOG("Assist player %d opens the Gem mine at (%ld,%ld) beside its Treasury",
            (int)b->p,(long)m->x,(long)m->y);
    }
}

/* A Gem job has two steps. Choose the most promising side as the
 * destination of the road, then use that floor for the Treasury.
 * Leave the slab itself untouched until the room is connected. */
static void secure_gems(struct Situation *b,struct Computer2 *comp)
{
    if (b->gem_running || b->urgent || b->raid || !b->d->num_active_diggers ||
        !is_room_available(b->p,RoK_TREASURE)) return;
    int best=INT_MAX,selected=-1;
    const long cost=world_pentagram_room_cost(b->p,RoK_TREASURE,get_room_kind_stats(RoK_TREASURE)->cost);
    const TbBool afford=b->d->total_money_owned-cost>=b->reserve;
    for (int i=0;i<Sites;++i)
    {
        const struct Site *m=&b->a->site[i];
        if (m->kind!=Mine || m->retry>game.play_gameturn || range(b,m)>b->reach ||
            (b->local_work && !local_target(b,m->x,m->y)) || !safe_destination(b,m)) continue;
        MapSlabCoord gx,gy;
        const TbBool known=world_engine_slab(m->x,m->y,&gx,&gy) && seen(b->p,gx,gy);
        if (b->recovering && !known) continue;
        if (known && (get_slabmap_block(gx,gy)->kind!=SlbT_GEMS || !safe_mine(b,gx,gy))) continue;
        for (int k=0;k<4;++k)
        {
            const struct Site pad={.x=m->x+mine_dx[k],.y=m->y+mine_dy[k]};
            if (range(b,&pad)>b->reach || world_apart_slab(pad.x,pad.y) || !safe_destination(b,&pad) ||
                (b->local_work && !local_target(b,pad.x,pad.y))) continue;
            MapSlabCoord x,y;
            const TbBool visible=world_engine_slab(pad.x,pad.y,&x,&y) && seen(b->p,x,y);
            const TbBool connected=visible && road_index(pad.x-b->hx,pad.y-b->hy)>=0;
            const TbBool store=connected && mine_treasury(b->p,x,y);
            if (!store && !afford) continue;
            if (visible)
            {
                const struct SlabMap *s=get_slabmap_block(x,y);
                if (!safe_mine(b,x,y)) continue;
                if (connected)
                {
                    if (!store && !mine_plot(b->p,x,y)) continue;
                }
                else if (slabmap_owner(s)!=game.neutral_player_num ||
                    (!vault_dirt(s->kind) && !finite_ore(s->kind) && !slab_kind_is_unowned_floor(s->kind)) ||
                    (vault_dirt(s->kind) && vault_false_wall(x,y))) continue;
            }
            struct AssistOrders tmp={0};
            const int steps=connected ? 0 : road_end(b,&pad,&tmp);
            if (steps==INT_MAX) continue;
            const int score=(store ? -100000 : connected ? -50000 : min(100000,steps)*8+(!visible)*4) +
                min(1000L,range(b,m)) - 6*(b->a->target==i+1);
            if (score>=best) continue;
            best=score;
            selected=i;
            b->mine_pad=pad;
            b->mine_steps=steps;
        }
    }
    if (selected<0) return;
    if (b->mine_steps) { b->gem_route=selected+1; return; }
    const struct Site *m=&b->a->site[selected];
    MapSlabCoord x,y,gx,gy;
    if (!world_engine_slab(m->x,m->y,&gx,&gy) || !seen(b->p,gx,gy) ||
        !world_engine_slab(b->mine_pad.x,b->mine_pad.y,&x,&y)) return;
    if (!mine_treasury(b->p,x,y) && !build_mine_store(b,comp,x,y,true)) return;
    open_gem(b,m);
}
