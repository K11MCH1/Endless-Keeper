/* Accessible ends of a Keeper's roads. A nearest point on a straight
 * line to the Heart misses bends, and sends the Imps back to the start.
 * Build this list once per planning turn, then use it for both picking a
 * frontier and following a route. Never open a page for a search. */
/* The final Aggressive tier is limited only by the world's coordinates.
 * A sparse set of connected slabs keeps the cost independent of the
 * search radius. It also follows a migrated Heart without reindexing. */
enum { MaxRoad=32768, RoadSlots=MaxRoad*2, MaxFaces=128 };
struct OreFace {
    MapSlabCoord x,y;
    uint16_t edge;
    long value;
};
struct RoadMap {
    int32_t dx[MaxRoad],dy[MaxRoad];
    int count;
    uint16_t slot[RoadSlots],parent[MaxRoad];
    struct OreFace face[MaxFaces];
    int faces;
    TbBool measured;
};
static struct RoadMap roads;

static int heading_of(int64_t x,int64_t y)
{
    if (llabs(y)*2<llabs(x)) return x>0 ? 0 : 4;
    if (llabs(x)*2<llabs(y)) return y>0 ? 2 : 6;
    return y>0 ? (x>0?1:3) : (x>0?7:5);
}

static void assess_reach(struct Situation *b)
{
    static const int limit[KaiA_COUNT][5]={
        {80,160,320,640,WP_PAGED_TILES},{60,100,160,240,320},{60,120,200,320,480},{0}
    };
    const struct Dungeon *d=b->d;
    const int imps=d->num_active_diggers;
    const TbBool spare=d->total_money_owned>=2*b->reserve;
    const TbBool undead = world_undead_player(d->owner);
    const TbBool established=d->room_list_start[RoK_ENTRANCE] &&
        d->room_list_start[undead ? RoK_GRAVEYARD : RoK_LAIR] &&
        d->room_list_start[undead ? RoK_BLOODY_POOL : RoK_GARDEN];
    const TbBool trained=d->room_list_start[RoK_LIBRARY] && d->room_list_start[RoK_TRAINING];
    int stage=0;
    if (spare && ((established && imps>=6) || b->fighters>=6)) stage=1;
    if (spare && ((trained && imps>=8 && (b->fighters>=8 || b->full)) || b->seasoned>=8)) stage=2;
    if (spare && ((trained && imps>=10 && b->seasoned>=8 && d->total_area>=650) || b->veterans>=12)) stage=3;
    if (spare && b->veterans>=16 && (imps>=10 || b->fighters>=18)) stage=4;
    b->s->stage=b->stage=stage;
    b->s->reach=b->reach=limit[b->mode][stage];
    b->s->routes=b->s->distance=0;
    struct Journey *j=&b->a->journey;
    if (!j->base_known || llabs(b->hx-j->origin_x)>8 || llabs(b->hy-j->origin_y)>8)
    {
        j->base_known=1;
        j->origin_x=b->hx;
        j->origin_y=b->hy;
        memset(j->sent,0,sizeof(j->sent));
        j->heading=0;
    }
}

static unsigned road_slot(int dx,int dy)
{
    unsigned h=((uint32_t)dx*2654435761u)^((uint32_t)dy*2246822519u);
    h=(h^(h>>16))&(RoadSlots-1);
    while (roads.slot[h])
    {
        const int k=roads.slot[h]-1;
        if (roads.dx[k]==dx && roads.dy[k]==dy) break;
        h=(h+1)&(RoadSlots-1);
    }
    return h;
}

static void map_roads(struct Situation *b)
{
    static const int dirx[]={1,0,-1,0},diry[]={0,1,0,-1};
    memset(roads.slot,0,sizeof(roads.slot));
    roads.count=1;
    roads.dx[0]=roads.dy[0]=0;
    roads.slot[0]=1;
    roads.faces=0;
    roads.measured=false;
    for (int i=0; i<roads.count; ++i)
        for (int d=0; d<4; ++d)
        {
            const int dx=roads.dx[i]+dirx[d],dy=roads.dy[i]+diry[d];
            if (max(abs(dx),abs(dy))>b->reach) continue;
            const unsigned v=road_slot(dx,dy);
            if (roads.slot[v]) continue;
            MapSlabCoord x,y;
            if (!world_engine_slab(b->hx+dx,b->hy+dy,&x,&y) || !seen(b->p,x,y)) continue;
            const struct SlabMap *s=get_slabmap_block(x,y);
            /* Newly exposed faces are ready now, even on the far side
             * of a long road outside this turn's survey strip. */
            if (s->kind==SlbT_GEMS)
                remember(b,b->hx+dx,b->hy+dy,Mine,0,5);
            else if (roads.faces<MaxFaces && (s->kind==SlbT_GOLD || s->kind==SlbT_DENSEGOLD))
                roads.face[roads.faces++]=(struct OreFace){x,y,i,0};
            if (slabmap_owner(s)!=b->p || (!s->room_index && s->kind!=SlbT_CLAIMED &&
                s->kind!=SlbT_BRIDGE && !slab_kind_is_door(s->kind))) continue;
            if (slab_kind_is_door(s->kind) && subtile_has_locked_door(slab_subtile_center(x),slab_subtile_center(y))) continue;
            roads.slot[v]=roads.count+1;
            roads.parent[roads.count]=i;
            roads.dx[roads.count]=dx;
            roads.dy[roads.count]=dy;
            if (++roads.count==MaxRoad) return;
        }
}

static int road_end(const struct Situation *b,const struct Site *m,struct AssistOrders *o)
{
    int best=INT_MAX;
    for (int i=0; i<roads.count; ++i)
    {
        const int64_t wx=b->hx+roads.dx[i], wy=b->hy+roads.dy[i];
        if (b->local_work && !local_target(b,wx,wy)) continue;
        const int dist=llabs(wx-m->x)+llabs(wy-m->y);
        if (dist>=best) continue;
        best=dist;
        o->edge_x=wx;
        o->edge_y=wy;
    }
    return best;
}

/* A road can end in a pocket of rock or behind a protected door.
 * Before shelving the destination, try an opening on a different
 * stretch of connected road. Use a revealed face that closes part of
 * the distance. The normal route search still validates every slab. */
static void alternate_approach(const struct Situation *b,int remaining,struct AssistOrders *o)
{
    const struct Journey *j=&b->a->journey;
    if (!j->blocked || b->local_work || b->raid || b->urgent || b->a->committed || !remaining) return;
    const int64_t start_x=o->edge_x,start_y=o->edge_y;
    int best=remaining+29;
    for (int i=0;i<roads.count;++i)
    {
        const int64_t wx=b->hx+roads.dx[i],wy=b->hy+roads.dy[i];
        const int d=llabs(wx-o->x)+llabs(wy-o->y);
        if (d>=best || max(llabs(wx-start_x),llabs(wy-start_y))<4) continue;
        for (int axis=0;axis<2;++axis)
        {
            const int dx=axis ? 0 : (o->x>wx)-(o->x<wx);
            const int dy=axis ? (o->y>wy)-(o->y<wy) : 0;
            if (!(dx || dy)) continue;
            MapSlabCoord x,y;
            if (!world_engine_slab(wx+dx,wy+dy,&x,&y) || !seen(b->p,x,y)) continue;
            const struct SlabMap *s=get_slabmap_block(x,y);
            if (slabmap_owner(s)!=game.neutral_player_num ||
                (!vault_dirt(s->kind) && s->kind!=SlbT_GOLD && s->kind!=SlbT_DENSEGOLD) ||
                !world_assist_safe_route(b->p,x,y,o->x,o->y)) continue;
            o->step_x=dx;
            o->step_y=dy;
            o->edge_x=wx;
            o->edge_y=wy;
            best=d;
            break;
        }
    }
}

static int frontier(struct Situation *b,int reach)
{
    static const int dx[]={1,1,0,-1,-1,-1,0,1}, dy[]={0,1,1,1,0,-1,-1,-1};
    const int first=b->a->direction++%8;
    int top=INT_MIN;
    int64_t wx=0,wy=0;
    /* Start close to home. Once a portal, workforce and reserve are
     * secure, Aggressive can extend the ends of roads to reach new
     * chunks. Rotate the heading and keep some surveys near home. */
    const TbBool push=b->mode==KaiA_Aggressive && !b->raid && b->healthy>=5 &&
        b->d->num_active_diggers>=8 && b->d->room_list_start[RoK_ENTRANCE] &&
        b->d->total_money_owned>=2*b->reserve && (b->a->direction%4);

    for (int i=roads.count-1; i>=0; --i)
    {
        if (b->local_work && max(abs(roads.dx[i]),abs(roads.dy[i]))>32) continue;
        for (int j=0; j<8; ++j)
        {
            const int dir=(first+j)%8;
            const int step=b->local_work ? 7 : 14;
            const int64_t x=b->hx+roads.dx[i]+dx[dir]*step,y=b->hy+roads.dy[i]+dy[dir]*step;
            if (max(llabs(x-b->hx),llabs(y-b->hy))>reach || (b->local_work && !local_target(b,x,y))) continue;
            const int r=max(abs(roads.dx[i]),abs(roads.dy[i]));
            const int outward=max(llabs(x-b->hx),llabs(y-b->hy))-r;
            const int score=push ? r+2*outward-j*12 : -j*4-r;
            if (score<=top) continue;
            MapSlabCoord ex,ey;
            if (world_apart_slab(x,y) || (world_engine_slab(x,y,&ex,&ey) && seen(b->p,ex,ey))) continue;
            if (world_engine_slab(x-dx[dir]*(step-1),y-dy[dir]*(step-1),&ex,&ey) && seen(b->p,ex,ey))
            {
                const struct SlabMap *s=get_slabmap_block(ex,ey);
                if (s->kind==SlbT_ROCK || s->kind==SlbT_GEMS || slab_kind_is_fortified_wall(s->kind) ||
                    (slabmap_owner(s)!=b->p && slabmap_owner(s)!=game.neutral_player_num)) continue;
            }
            TbBool blocked=false;
            for (int k=0; k<Sites; ++k)
            {
                const struct Site *m=&b->a->site[k];
                if (m->kind==Scout && m->retry>game.play_gameturn && llabs(x-m->x)<6 && llabs(y-m->y)<6)
                { blocked=true; break; }
            }
            if (blocked) continue;
            top=score;
            wx=x;
            wy=y;
        }
    }
    if (top==INT_MIN) return -1;
    remember(b,wx,wy,Scout,0,0);
    for (int i=0; i<Sites; ++i)
    {
        const struct Site *m=&b->a->site[i];
        if (m->kind==Scout && llabs(m->x-wx)<=1 && llabs(m->y-wy)<=1 && m->retry<=game.play_gameturn)
            return i;
    }
    return -1;
}

/* Store only part of a vein. A visible neighbouring slab can replace
 * it after excavation. Sample a rotating slice of the road network. */
static void survey_mines(struct Situation *b)
{
    /* A keeper may have revealed a vein from across a lake or in a
     * side cavern. When cash is tight, also check one strip per turn. */
    if (b->d->total_money_owned<b->reserve+12000)
        for (int dy=(int)(game.play_gameturn/64%8)-32;dy<=32;dy+=8)
            for (int dx=-32;dx<=32;++dx)
            {
                MapSlabCoord x,y;
                if (!world_engine_slab(b->hx+dx,b->hy+dy,&x,&y) || !seen(b->p,x,y)) continue;
                const int kind=get_slabmap_block(x,y)->kind;
                if (kind==SlbT_GOLD || kind==SlbT_DENSEGOLD || kind==SlbT_GEMS)
                    remember(b,b->hx+dx,b->hy+dy,kind==SlbT_GEMS ? Mine : Ore,0,kind==SlbT_GEMS ? 4 : 0);
            }
    const int start=(game.play_gameturn/64*53u)%roads.count;
    for (int i=0;i<min(48,roads.count);++i)
    {
        const int k=(start+i)%roads.count;
        const int64_t wx=b->hx+roads.dx[k],wy=b->hy+roads.dy[k];
        for (int dy=-2;dy<=2;++dy)
            for (int dx=-2;dx<=2;++dx)
            {
                MapSlabCoord x,y;
                if (!world_engine_slab(wx+dx,wy+dy,&x,&y) || !seen(b->p,x,y)) continue;
                const int kind=get_slabmap_block(x,y)->kind;
                if (kind==SlbT_GOLD || kind==SlbT_DENSEGOLD || kind==SlbT_GEMS)
                    remember(b,wx+dx,wy+dy,kind==SlbT_GEMS ? Mine : Ore,0,kind==SlbT_GEMS ? 4 : 0);
            }
    }
}

static TbBool mining(const struct Situation *b,const struct Site *m)
{
    MapSlabCoord x,y;
    if (!world_engine_slab(m->x,m->y,&x,&y) || find_from_task_list_by_slab(b->p,x,y)<0) return false;
    const int dx=m->x-b->hx,dy=m->y-b->hy;
    return roads.slot[road_slot(dx-1,dy)] || roads.slot[road_slot(dx+1,dy)] ||
        roads.slot[road_slot(dx,dy-1)] || roads.slot[road_slot(dx,dy+1)];
}

/* A new destination should not cost the Keeper the rest of a vein.
 * Leave room for the way out, even when the Treasury is running low.
 * These jobs are part of the same twelve marks as exploration. */
static int active_faces(const struct Plan *a)
{
    int count=0;
    for (int i=0;i<12;++i)
        if ((a->marks&(1u<<i)) && a->journey.dig_route[i]==3) ++count;
    return count;
}

static int face_limit(const struct Situation *b)
{
    return b->local_work ? 2 : min(5,1+b->d->num_active_diggers/3);
}

static int danger_radius(const struct Site *m)
{
    if (m->kind==Camp) return 9;
    if (m->kind==Hostile || m->kind==Castle || m->kind==Fortress) return 6;
    if (m->kind==Pack || m->kind==Outpost) return 4;
    return 0;
}

static TbBool safe_destination(const struct Situation *b,const struct Site *m)
{
    for (int i=0;i<Sites;++i)
    {
        const struct Site *u=&b->a->site[i];
        const int r=danger_radius(u);
        if (r && max(llabs(u->x-m->x),llabs(u->y-m->y))<=r) return false;
    }
    return true;
}

/* A scouted enemy or camp remains a reason to turn a road aside, even
 * when its page freezes. Only a deliberate sortie may approach it. */
TbBool world_assist_safe_route(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, int64_t tx, int64_t ty)
{
    const struct Plan *a=&plans[p];
    int64_t wx,wy;
    world_slab_to_world(x,y,&wx,&wy);
    const struct Site *attack=a->target ? &a->site[a->target-1] : NULL;
    for (int i=0;i<Sites;++i)
    {
        const struct Site *m=&a->site[i];
        const int r=danger_radius(m);
        if (!r || llabs(wx-m->x)>r || llabs(wy-m->y)>r) continue;
        if (attack && hostile_site(attack->kind) && attack->x==tx && attack->y==ty &&
            m->kind!=Hostile && llabs(tx-m->x)<=r && llabs(ty-m->y)<=r) continue;
        if (seen(p,x,y) && slabmap_owner(get_slabmap_block(x,y))==p) continue;
        return false;
    }
    return true;
}

static int portal_neighbours(const struct Situation *b,const struct Site *m)
{
    int extra=0;
    for (int i=0;i<Sites;++i)
    {
        const struct Site *u=&b->a->site[i];
        if (llabs(u->x-m->x)>14 || llabs(u->y-m->y)>14) continue;
        if (u->kind==Mine || u->kind==Book || u->kind==Special) extra=25;
        if (danger_radius(u)) return -120;
    }
    return extra;
}

/* Split the marking budget only when spare diggers can support it.
 * Secondary jobs are peaceful, discovered destinations. A new primary
 * campaign, an approaching raid or a tired workforce releases them. */
static void secondary_routes(struct Situation *b,struct AssistOrders *o,const struct Site *primary)
{
    struct Journey *j=&b->a->journey;
    const int cap=b->mode==KaiA_Aggressive ? 2 : b->mode==KaiA_Build ? 1 : 0;
    for (int k=0;k<2;++k)
    {
        int best=-1,score=INT_MIN;
        const GameTurn now=game.play_gameturn;
        if (!o->first && !hostile_site(primary->kind) && !b->urgent && !b->local_work && k<cap &&
            b->d->num_active_diggers>=9+3*k && b->d->digger_stack_length<=2*b->d->num_active_diggers &&
            b->d->total_money_owned>=2*b->reserve && world_stream_can_scout())
            for (int i=0;i<Sites;++i)
            {
                const struct Site *m=&b->a->site[i];
                if (primary==m || (k && j->route[0]==i+1) || m->retry>now || range(b,m)>b->reach) continue;
                if (m->kind!=Portal && m->kind!=Book && m->kind!=Question && m->kind!=Special && m->kind!=Recruit) continue;
                if (max(llabs(primary->x-m->x),llabs(primary->y-m->y))<12 || !safe_destination(b,m)) continue;
                const int rank=100*(j->route[k]==i+1)+30*(m->kind==Portal || m->kind==Book)-min(200L,range(b,m)/3);
                if (rank>score) { score=rank; best=i; }
            }
        if (j->route[k]!=best+1 || best<0)
        {
            clear_route(b->p,k+1);
            j->route[k]=best+1;
            j->distance[k]=UINT32_MAX;
            j->stalled[k]=now;
        }
        if (best<0) continue;
        struct Site *m=&b->a->site[best];
        struct AssistOrders tmp={0};
        const unsigned remaining=road_end(b,m,&tmp);
        if (remaining<j->distance[k])
        {
            j->distance[k]=remaining;
            j->stalled[k]=now;
        }
        if (!remaining || now-j->stalled[k]>=3*Minute)
        {
            m->retry=now+3*Minute;
            clear_route(b->p,k+1);
            j->route[k]=0;
            continue;
        }
        o->extra[o->branches++]=(struct AssistBranch){m->x,m->y,tmp.edge_x,tmp.edge_y,k+1};
        b->s->routes++;
    }
}

/* Expeditions get a compass of their own. A new road end is usually
 * much too close to justify the gold or time of three or five Imps. */
static void launch_survey(struct Situation *b)
{
    const GameTurn now=game.play_gameturn;
    const PlayerNumber p=b->p;
    struct Plan *a=b->a;
    const int need=world_pentagram_fx(p,WFX_GRAND_EXPEDITION)>0 ? 5 : 3;
    if (now<a->next_expedition || b->d->num_active_diggers<need+6 || b->deadline<2*Minute ||
        !world_stream_can_scout()) return;
    const PowerKind spell=world_expedition_power_kind();
    if (spell<=0 || !is_power_available(p,spell) ||
        b->d->total_money_owned-compute_power_price(p,spell,0)<b->reserve+max(5000L,b->reserve)) return;
    for (int i=0;i<WORLD_EXPEDITIONS_MAX;++i) if (game.world_expedition[p][i].used) return;
    struct Journey *j=&a->journey;
    static const int radius[]={72,100,250,500,1000};
    static const int dx[]={1,1,0,-1,-1,-1,0,1},dy[]={0,1,1,1,0,-1,-1,-1};
    int h=j->heading%8;
    for (int k=1;k<8;++k)
    {
        int v=(j->heading+k)%8;
        if (j->sent[v]<j->sent[h]) h=v;
    }
    const int speed=max(16,(int)creature_stats_get(get_players_special_digger_model(p))->base_speed);
    const int steps=STL_PER_SLB*COORD_PER_STL;
    const int64_t budget=(int64_t)min(b->deadline-Minute,10000000L)*speed/steps;
    const int64_t next=j->sent[h] ? max((int64_t)radius[b->stage],j->sent[h]+100LL) : radius[b->stage];
    const long length=min((int64_t)b->reach,min(next,budget));
    if (length<60 || length<=j->sent[h]+24) return;
    const long offset=(h&1) ? length*707/1000 : length;
    const int64_t wx=b->hx+dx[h]*offset,wy=b->hy+dy[h]*offset;
    if (world_apart_slab(wx,wy) || llabs(wx)>=WP_ORIGIN_SLB || llabs(wy)>=WP_ORIGIN_SLB)
    {
        j->heading=(h+1)%8;
        return;
    }
    if (world_expedition_cast(p,wx,wy,false)==Lb_SUCCESS)
    {
        a->next_expedition=now+3*Minute;
        j->sent[h]=length;
        j->heading=(h+1)%8;
        SYNCLOG("Assist player %d sends %d Imps %ld slabs, bearing %d",(int)p,need,length,h);
    }
    else a->next_expedition=now+Minute;
}

/* A connected distant Portal gets one small gold drop and an approach
 * for a trap. Never spend on an isolated island, block the gate, pave a
 * one-slab tunnel or displace a player's construction order. */
static void supply_point(struct Situation *b,struct Computer2 *comp)
{
    struct Journey *j=&b->a->journey;
    const GameTurn now=game.play_gameturn;
    const PlayerNumber p=b->p;
    if (now<j->next_base || b->stage<1 || b->urgent || b->raid || b->siege_warning || b->local_work ||
        b->healthy<5 || b->d->num_active_diggers<6 || !is_room_available(p,RoK_TREASURE) ||
        !b->d->room_list_start[RoK_TREASURE] || is_task_in_progress(comp,CTT_PlaceRoom)) return;
    const long cost=world_pentagram_room_cost(p,RoK_TREASURE,get_room_kind_stats(RoK_TREASURE)->cost);
    if (b->d->total_money_owned-cost<2*b->reserve) return;
    j->next_base=now+Minute/2;
    int guard=0;
    for (RoomIndex r=b->d->room_list_start[RoK_ENTRANCE];r && guard++<ROOMS_COUNT;)
    {
        const struct Room *portal=room_get(r);
        if (!room_exists(portal)) break;
        r=portal->next_of_owner;
        const int px=subtile_slab(portal->central_stl_x),py=subtile_slab(portal->central_stl_y);
        int64_t wx,wy;
        world_slab_to_world(px,py,&wx,&wy);
        if (max(llabs(wx-b->hx),llabs(wy-b->hy))<48 || !roads.slot[road_slot(wx-b->hx,wy-b->hy)]) continue;
        const struct Site spot={.x=wx,.y=wy};
        if (!safe_destination(b,&spot)) continue;
        int best=-1,bx=0,by=0,lane=-1,lx=0,ly=0;
        TbBool store=false,trap=false;
        for (int dy=-6;dy<=6;++dy) for (int dx=-6;dx<=6;++dx)
        {
            const int x=px+dx,y=py+dy;
            if (!seen(p,x,y)) continue;
            const struct SlabMap *slb=get_slabmap_block(x,y);
            if (slabmap_owner(slb)!=p) continue;
            if (slb->room_index && room_get(slb->room_index)->kind==RoK_TREASURE) store=true;
            if (slb->kind!=SlbT_CLAIMED || slb->room_index) continue;
            if (slab_has_trap_on(x,y)) { trap=true; continue; }
            if (!roads.slot[road_slot(wx+dx-b->hx,wy+dy-b->hy)] || find_from_task_list_by_slab(p,x,y)>=0) continue;
            static const int ax[]={1,0,-1,0},ay[]={0,1,0,-1};
            int sides=0;
            for (int k=0;k<4;++k)
            {
                const struct SlabMap *v=get_slabmap_block(x+ax[k],y+ay[k]);
                sides+=slabmap_owner(v)==p && (v->kind==SlbT_CLAIMED || v->room_index>0);
            }
            const int near=14-abs(dx)-abs(dy);
            if (sides>=3 && near>best && can_build_room_at_slab(p,RoK_TREASURE,x,y))
            { best=near; bx=x; by=y; }
            if (sides==2 && near>lane) { lane=near; lx=x; ly=y; }
        }
        if (!trap && lane>=0)
        {
            struct Coord3d at={0};
            at.x.val=subtile_coord_center(slab_subtile_center(lx));
            at.y.val=subtile_coord_center(slab_subtile_center(ly));
            add_to_trap_locations(comp,&at);
        }
        if (store || best<0) continue;
        if (try_game_action(comp,p,GA_PlaceRoom,0,slab_subtile_center(bx),slab_subtile_center(by),1,RoK_TREASURE)>Lb_OK)
        {
            SYNCLOG("Assist player %d built a Treasury beside Portal (%ld,%ld)",(int)p,(long)wx,(long)wy);
            j->next_base=now+3*Minute;
            return;
        }
    }
}
