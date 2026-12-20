/* Tactical orders for an assistant's own party. Use what a Keeper can
 * see on loaded slabs. No site plans, generators, remote page requests,
 * free spells, damage calls or bypasses of ordinary combat. */
/* A Castle's first room or eye can be several corridors from the
 * entrance. Follow revealed Black ground out to the surrounding earth.
 * An unbroken ring of rock gives no approach, even if the Heart is seen. */
static void castle_entrance(struct Situation *b, PlayerNumber enemy, int x, int y)
{
    enum { R=128, N=2*R+1, Center=N*N/2 };
    static unsigned char visited[N*N];
    static int queue[N*N];
    static const int castle_step[]={1,-1,N,-N};
    memset(visited,0,sizeof(visited));
    int count=1, score=INT_MIN;
    int64_t wx=0,wy=0;
    queue[0]=Center;
    visited[Center]=1;
    for (int i=0; i<count; ++i)
    {
        const int u=queue[i];
        for (int j=0; j<4; ++j)
        {
            const int v=u+castle_step[j];
            if (v<0 || v>=N*N || abs(v%N-u%N)>1 || visited[v]) continue;
            visited[v]=1;
            const int nx=x+v%N-R, ny=y+v/N-R;
            if (!seen(b->p,nx,ny)) continue;
            const struct SlabMap *s=get_slabmap_block(nx,ny);
            const PlayerNumber owner=slabmap_owner(s);
            if (owner==enemy || s->kind==SlbT_WATER)
            {
                if (s->kind!=SlbT_ROCK) queue[count++]=v;
                continue;
            }
            const int sx=x+u%N-R,sy=y+u/N-R;
            const struct SlabMap *inside=get_slabmap_block(sx,sy);
            if (slabmap_owner(inside)!=enemy || inside->kind!=SlbT_CLAIMED) continue;
            if (owner==b->p ? s->kind!=SlbT_CLAIMED && s->kind!=SlbT_BRIDGE :
                owner!=game.neutral_player_num || (s->kind!=SlbT_EARTH && s->kind!=SlbT_TORCHDIRT &&
                !slab_kind_is_unowned_floor(s->kind) && s->kind!=SlbT_GOLD)) continue;
            int64_t tx,ty;
            world_slab_to_world(sx,sy,&tx,&ty);
            const int value=(owner==b->p ? 10000 : 0)-max(llabs(tx-b->hx),llabs(ty-b->hy));
            if (value>score) { score=value; wx=tx; wy=ty; }
        }
    }
    if (score!=INT_MIN)
        remember(b,wx,wy,Castle,12,score>0 ? 14 : 5);
}

enum FieldAction {
    FieldWait, FieldEnter, FieldExplore, FieldDoor, FieldSword, FieldRitual,
    FieldRescue, FieldBell, FieldStandard, FieldRack, FieldFountain, FieldCaptain,
    FieldAvatar, FieldEye, FieldVampire, FieldHeart, FieldWard, FieldFight, FieldLure, FieldPatrol
};
static const char *const field_names[] = {
    "rally", "approach", "scout wing", "breach door", "Sacred Sword", "ritual altar",
    "free prisoners", "alarm bell", "Royal Standard", "armoury", "fountain", "commander",
    "Avatar", "Eye Stalk", "castle vampire", "Heart", "garnet ward", "guard",
    "draw Lord onto dry ground", "patrol shielded Heart"
};

enum { FieldRadius = 128, FieldN = 2*FieldRadius+1, Cells = FieldN*FieldN, Mid = Cells/2 };
struct FieldMap {
    /* Reused scratch. Run one flood for the group, not one per fighter. */
    int32_t from[Cells], queue[Cells];
    uint32_t distance[Cells];
    uint8_t risk[Cells], hazard[Cells];
    TbBool detour;
    int x0, y0, count, best, score, action;
    int previous, previous_action;
    struct Thing *target;
    const struct ShIntel *report;
    const struct Thing *lord;
};

static void field_start(struct Field *f, int64_t wx, int64_t wy)
{
    memset(f,0,offsetof(struct Field,hazard));
    f->began = f->progress = game.play_gameturn;
    f->x = wx;
    f->y = wy;
}

static int field_index(const struct FieldMap *g, int x, int y)
{
    x -= g->x0;
    y -= g->y0;
    if (x < 0 || y < 0 || x >= FieldN || y >= FieldN) return -1;
    return y*FieldN+x;
}

static struct Hazard *field_risk(struct Field *f, int64_t x, int64_t y, TbBool record)
{
    struct Hazard *replace = &f->hazard[0];
    for (int j=0; j<8; ++j)
    {
        struct Hazard *h = &f->hazard[j];
        if (h->until > game.play_gameturn && h->x == x && h->y == y) return h;
        if (h->until < replace->until) replace = h;
    }
    if (!record) return NULL;
    *replace = (struct Hazard){.x=x,.y=y};
    return replace;
}

static TbBool field_trap(PlayerNumber p, int x, int y)
{
    const struct Thing *t = get_trap_for_slab_position(x,y);
    return thing_exists(t) && t->owner != p && (t->owner == PLAYER_GOOD || undead_keeper(t->owner)) &&
        (t->trap.revealed || !get_trap_model_stats(t->model)->hidden) && t->trap.num_shots != 0;
}

/* A relieved member frees their place in the party. Keep the injury
 * sample with the same fighter when a later slot moves down. */
static void field_relieve(struct Plan *a,int idx)
{
    const int last=--a->committed;
    a->party[idx]=a->party[last];
    a->field.hp[idx]=a->field.hp[last];
    a->party[last]=0;
    a->field.hp[last]=0;
}

/* A boulder can cross a slab in twelve turns. Watch the visible shot
 * between orders, before it hits a whole group in a narrow passage.
 * The ordinary computer hand can save one creature at a time. */
static void field_take_cover(struct Situation *b, struct Computer2 *comp, const struct Coord3d *heart)
{
    const struct StructureList *shots=get_list_for_thing_class(TCls_Shot);
    const PlayerNumber p=b->p;
    int guard=0, closest=INT_MAX;
    struct Thing *at_risk=NULL;
    const struct Thing *rock=NULL;
    for (ThingIndex i=shots->index; i && guard++<THINGS_COUNT;)
    {
        const struct Thing *u=thing_get(i);
        if (thing_is_invalid(u)) break;
        i=u->next_of_class;
        if (!shot_is_boulder(u) || u->health<=0 || !thing_revealed(u,p)) continue;
        const int vx=u->velocity.x.val,vy=u->velocity.y.val;
        if (!vx && !vy) continue;
        int n=0;
        for (ThingIndex j=b->d->creatr_list_start;j && n++<CREATURES_COUNT;)
        {
            struct Thing *t=thing_get(j);
            const struct CreatureControl *c=creature_control_get_from_thing(t);
            if (thing_is_invalid(t) || creature_control_invalid(c)) break;
            j=c->players_next_creature_idx;
            if (party_member(b->a,c->misdeed_id)<0 || !available(t) ||
                (get_creature_model_flags(t)&CMF_ImmuneToBoulder)) continue;
            const int dx=t->mappos.x.val-u->mappos.x.val,dy=t->mappos.y.val-u->mappos.y.val;
            const int dist=max(abs(dx),abs(dy));
            if (dist>12*COORD_PER_STL || dist>=closest || dx*vx+dy*vy<0 ||
                abs(dx*vy-dy*vx)>2*COORD_PER_STL*max(abs(vx),abs(vy))) continue;
            b->s->cover_until=game.play_gameturn+120;
            if (!can_thing_be_picked_up_by_player(t,p)) continue;
            closest=dist;
            at_risk=t;
            rock=u;
        }
    }
    if (!at_risk || is_task_in_progress_using_hand(comp) || is_task_in_progress(comp,CTT_MoveCreatureToPos)) return;
    MapSlabCoord x,y;
    int sx,sy;
    const struct Field *f=&b->a->field;
    if (world_engine_slab(f->x,f->y,&x,&y) && staging_ground(p,x,y,&sx,&sy)<=6)
    {
        const int dx=slab_subtile_center(sx)-rock->mappos.x.stl.num;
        const int dy=slab_subtile_center(sy)-rock->mappos.y.stl.num;
        const int vx=rock->velocity.x.val,vy=rock->velocity.y.val;
        if ((dx*vx+dy*vy<0 || abs(dx*vy-dy*vx)>3*max(abs(vx),abs(vy))) &&
            create_task_move_creature_to_subtile(comp,at_risk,slab_subtile_center(sx),slab_subtile_center(sy),CrSt_CreatureDoingNothing))
        {
            SYNCLOG("Assist player %d pulls %s clear of a boulder at the gate",(int)p,thing_model_name(at_risk));
            return;
        }
    }
    if (create_task_move_creature_to_pos(comp,at_risk,*heart,CrSt_CreatureDoingNothing))
    {
        const int idx=party_member(b->a,creature_control_get_from_thing(at_risk)->misdeed_id);
        if (idx>=0 && idx<b->a->committed)
        {
            /* A successful evacuation is not a casualty. The one-shot
             * trap has fired, so regroup after the rock has rolled on. */
            field_relieve(b->a,idx);
            if (!b->a->committed) b->a->next_party=b->s->cover_until;
        }
        SYNCLOG("Assist player %d recalls %s out of a boulder's path",(int)p,thing_model_name(at_risk));
    }
}

/* Damage on a known trapped slab is reason to prefer another route on
 * the next sortie. A hidden trap never enters this memory by inspection. */
static void field_injury(struct Field *f, struct Thing *t, int idx)
{
    const int hp = get_creature_health_permil(t);
    const int x = subtile_slab(t->mappos.x.stl.num), y = subtile_slab(t->mappos.y.stl.num);
    if (f->hp[idx] > hp+80)
    {
        for (int k=0; k<5; ++k)
        {
            const int sx=x+(k==1)-(k==2), sy=y+(k==3)-(k==4);
            if (!seen(t->owner,sx,sy) || !field_trap(t->owner,sx,sy)) continue;
            int64_t wx,wy;
            world_slab_to_world(sx,sy,&wx,&wy);
            struct Hazard *h=field_risk(f,wx,wy,true);
            h->losses=min(8,h->losses+1);
            h->until=game.play_gameturn+30*Minute;
            break;
        }
    }
    f->hp[idx]=max(0,hp);
}

static void field_offer(struct FieldMap *g, int k, struct Thing *target, int action, int base)
{
    if (k<0 || g->from[k]<0) return;
    /* Two doors can trade places in the ranking every time the
     * front pair moves. Prefer the same usable approach over a small
     * saving in walking distance. A closed path, a high risk or an
     * urgent objective can still redirect the party immediately. */
    const int continuity=k==g->previous && action==g->previous_action ?
        (action==FieldDoor ? 42 : action==FieldExplore ? 18 : 0) : 0;
    const int score = base + continuity - 3*g->distance[k] - 10*g->risk[k];
    if (score<=g->score) return;
    g->score = score;
    g->target = target;
    g->best = k;
    g->action = action;
}

/* Stop the flood at a closed door. It is an attack target on this side,
 * never a route to a goal on the other side. */
static void field_flood(struct Situation *b, struct FieldMap *g, int sx, int sy, int kind, TbBool retrace)
{
    const PlayerNumber p = b->p;
    struct Field *f = &b->a->field;
    g->x0=sx-FieldRadius;
    g->y0=sy-FieldRadius;
    MapSlabCoord prior_x,prior_y;
    g->previous_action=f->stage;
    g->previous=(f->stage==FieldDoor || f->stage==FieldExplore) &&
        world_engine_slab(f->goal_x,f->goal_y,&prior_x,&prior_y) ? field_index(g,prior_x,prior_y) : -1;
    g->score=INT_MIN;
    g->action=FieldWait;
    g->best=Mid;
    g->target=INVALID_THING;
    g->lord=NULL;
    g->report=kind==Castle || kind==Wards ? NULL : site_report(f->x,f->y);
    g->count=1;
    memset(g->from,-1,sizeof(g->from));
    g->queue[0]=g->from[Mid]=Mid;
    g->distance[Mid]=g->risk[Mid]=g->hazard[Mid]=0;
    g->detour=false;
    for (int head=0; head<g->count; ++head)
    {
        const int u=g->queue[head], x=g->x0+u%FieldN, y=g->y0+u/FieldN;
        const struct SlabMap *here=get_slabmap_block(x,y);
        const PlayerNumber who=slabmap_owner(here);
        for (int d=0; d<4; ++d)
        {
            const int nx=x+(d==0)-(d==1), ny=y+(d==2)-(d==3);
            const int v=field_index(g,nx,ny);
            if (v<0 || g->from[v]>=0) continue;
            if (!seen(p,nx,ny))
            {
                /* Explore from inside the site, never by telling creatures
                 * where its hidden objectives are. */
                int64_t wx,wy;
                world_slab_to_world(x,y,&wx,&wy);
                /* A scout can depart before the column reaches its door.
                 * Approach the last known location along visible floors.
                 * The far side is unknown until the party reveals it again. */
                const int64_t prior=retrace ? llabs(wx-f->goal_x)+llabs(wy-f->goal_y) : INT_MAX;
                if (prior<=FieldRadius)
                    field_offer(g,u,INVALID_THING,FieldExplore,185-(int)prior);
                if (who==PLAYER_GOOD || undead_keeper(who) || (g->report &&
                    llabs(wx-g->report->x)<g->report->half && llabs(wy-g->report->y)<g->report->half))
                {
                    const int base=g->report ? 155-min(55L,llabs(wx-g->report->x)+llabs(wy-g->report->y)) : 100;
                    field_offer(g,u,INVALID_THING,FieldExplore,base);
                }
                continue;
            }
            const struct SlabMap *s=get_slabmap_block(nx,ny);
            const PlayerNumber owner=slabmap_owner(s);
            if (owner!=p && owner!=PLAYER_GOOD && owner!=game.neutral_player_num && !undead_keeper(owner)) continue;
            int64_t wx,wy;
            world_slab_to_world(nx,ny,&wx,&wy);
            if ((kind==Wards || kind==Camp || kind==Pack) && max(llabs(wx-f->x),llabs(wy-f->y))>16) continue;
            /* The drop search can start six slabs outside the gate.
             * Include that entire approach even at the edge of a site. */
            if (g->report && (llabs(wx-g->report->x)>g->report->half+4 ||
                llabs(wy-g->report->y)>g->report->half+4) &&
                max(llabs(wx-f->x),llabs(wy-f->y))>6) continue;
            if (slab_kind_is_door(s->kind) && owner!=p)
            {
                struct Thing *door=get_door_for_position(slab_subtile_center(nx),slab_subtile_center(ny));
                if (thing_exists(door) && (door->owner==PLAYER_GOOD || undead_keeper(door->owner)) &&
                    !(door->flags&TAF_ShSealed) && !undead_sealed(door) && !door_is_hidden_to_player(door,p))
                    field_offer(g,u,door,FieldDoor,wx==f->x && wy==f->y ? 320 : 190);
                continue;
            }
            if (s->kind!=SlbT_CLAIMED && s->kind!=SlbT_WATER && !slab_kind_is_unowned_floor(s->kind) &&
                !s->room_index && !slab_kind_is_door(s->kind)) continue;
            if (kind==Castle && owner==game.neutral_player_num && s->kind!=SlbT_WATER &&
                max(llabs(wx-f->x),llabs(wy-f->y))>8) continue;
            int risk=0;
            if (s->kind==SlbT_WATER && bloody_pool_at(slab_subtile_center(nx),slab_subtile_center(ny))) risk=8;
            if (owner!=p && field_trap(p,nx,ny))
            {
                const struct Hazard *h=field_risk(f,wx,wy,false);
                risk+=h ? 6+h->losses*2 : 2;
            }
            g->hazard[v]=risk;
            if (risk) g->detour=true;
            g->risk[v]=min(255,g->risk[u]+risk);
            g->distance[v]=g->distance[u]+1;
            g->from[v]=u;
            g->queue[g->count++]=v;
        }
    }
}

/* Approach a visible protected Lord from dry ground. When a shielded
 * Heart is all the scouts can see, patrol its approaches instead of
 * hitting the shield or looking up the hidden survivors. */
static void field_castle_watch(struct Situation *b,struct FieldMap *g,const struct Thing *t,TbBool lure)
{
    const int x=subtile_slab(t->mappos.x.stl.num),y=subtile_slab(t->mappos.y.stl.num);
    const int arm=(game.play_gameturn/240)%4;
    const int dx=(arm==0)-(arm==2),dy=(arm==1)-(arm==3);
    const int reach=lure ? 4 : 6;
    const int prior=g->score;
    for (int j=-reach;j<=reach;++j)
        for (int i=-reach;i<=reach;++i)
        {
            const int k=field_index(g,x+i,y+j);
            if (k<0 || g->from[k]<0 || g->hazard[k] || abs(i)+abs(j)<2 ||
                !seen(b->p,x+i,y+j)) continue;
            const struct SlabMap *s=get_slabmap_block(x+i,y+j);
            if (s->kind==SlbT_WATER || slab_kind_is_door(s->kind) || slabmap_owner(s)!=t->owner) continue;
            const int offset=abs(i-3*dx)+abs(j-3*dy);
            field_offer(g,k,INVALID_THING,lure ? FieldLure : FieldPatrol,(lure ? 355 : 120)-12*offset);
        }
    if (lure && g->score>prior) g->lord=t;
}

static void field_objectives(struct Situation *b, struct FieldMap *g, int kind)
{
    const int classes[]={TCls_Object,TCls_Creature};
    const struct Thing *shield=NULL;
    const int priority[]={470,330,365,190,255,405,410};
    const int action[]={FieldSword,FieldStandard,FieldBell,FieldFountain,FieldRack,FieldRescue,FieldRitual};
    for (int j=0; j<2; ++j)
    {
        const struct StructureList *list=get_list_for_thing_class(classes[j]);
        int limit=list->count+1;
        for (ThingIndex i=list->index; i && --limit>=0;)
        {
            struct Thing *t=thing_get(i);
            if (thing_is_invalid(t)) break;
            i=t->next_of_class;
            if ((kind==Castle ? !undead_keeper(t->owner) : t->owner!=PLAYER_GOOD) || t->health<=0 ||
                (t->flags&TAF_ShSealed) || thing_is_picked_up(t)) continue;
            const int x=subtile_slab(t->mappos.x.stl.num), y=subtile_slab(t->mappos.y.stl.num);
            const int k=field_index(g,x,y);
            if (k<0 || g->from[k]<0 || !thing_revealed(t,b->p) || !players_are_enemies(b->p,t->owner)) continue;
            if (j==0)
            {
                if (t->flags&TAF_ShObjective)
                {
                    const int a=t->valuable.unusedparam;
                    if ((unsigned)a>=ShO_COUNT) continue;
                    if (a==ShO_Fountain && g->report && !g->report->fighting) continue;
                    const int boost=a==ShO_Altar && g->report && g->report->ritual==2 ? 200 : 0;
                    field_offer(g,k,t,action[a],priority[a]+boost);
                }
                else if (undead_eye(t)) field_offer(g,k,t,FieldEye,460);
                else if (vault_object(t,VoWard)) field_offer(g,k,t,FieldWard,450);
                else if (thing_is_dungeon_heart(t))
                {
                    if (!undead_heart_guarded(t)) field_offer(g,k,t,FieldHeart,600);
                    else if (kind==Castle) shield=t;
                }
            }
            else
            {
                const struct CreatureControl *c=creature_control_get_from_thing(t);
                if (creature_control_invalid(c) || creature_is_invisible(t) || creature_is_kept_in_custody(t) ||
                    creature_is_being_unconscious(t) || creature_is_dying(t) || world_raid_hero(t)) continue;
                if (t->flags&TAF_ShCaptain)
                    field_offer(g,k,t,FieldCaptain,g->report && g->report->commander==ShL_Champion ? 495 : 335);
                else if (kind==Pack && world_wild_creature(t)) field_offer(g,k,t,FieldFight,550);
                else if (t->owner==PLAYER_GOOD && c->party.original_objective==SH_AVATAR)
                    field_offer(g,k,t,FieldAvatar,595);
                else if (undead_castle_vampire(t))
                {
                    if (!bloody_pool_protects(t)) field_offer(g,k,t,FieldVampire,420);
                    else field_castle_watch(b,g,t,true);
                }
                else if (g->distance[k]<=5) field_offer(g,k,t,FieldFight,240);
                else if (kind==Castle) field_offer(g,k,t,FieldFight,145);
            }
        }
    }
    if (shield && g->action==FieldWait) field_castle_watch(b,g,shield,false);
}

/* Reuse the explored graph after selecting an objective. A reverse
 * search gives every party member the next safe turn. Keep the ordinary
 * navigator for open ground, and when the only way in is through a trap.
 * Do not mistake unexplored cells for a bypass. */
static void field_bypass(struct FieldMap *g)
{
    if (!g->detour) return;
    for (int i=0;i<g->count;++i) g->from[g->queue[i]]=-2;
    int n=1;
    g->queue[0]=g->from[g->best]=g->best;
    g->distance[g->best]=0;
    static const int step[]={1,-1,FieldN,-FieldN};
    for (int i=0;i<n;++i)
    {
        const int u=g->queue[i];
        for (int j=0;j<4;++j)
        {
            const int v=u+step[j];
            if (v<0 || v>=Cells || abs(v%FieldN-u%FieldN)>1 || g->from[v]!=-2 || g->hazard[v]) continue;
            g->from[v]=u;
            g->distance[v]=g->distance[u]+1;
            g->queue[n++]=v;
        }
    }
}

static int field_waypoint(const struct FieldMap *g,const struct Thing *t)
{
    if (!g->detour) return g->best;
    const int x=subtile_slab(t->mappos.x.stl.num),y=subtile_slab(t->mappos.y.stl.num);
    const int k=field_index(g,x,y);
    if (k<0 || g->from[k]<0 || k==g->best) return g->best;
    const int dx=g->best%FieldN-k%FieldN,dy=g->best/FieldN-k/FieldN;
    int risk=0;
    for (int j=-4;j<=4;++j)
        for (int i=-4;i<=4;++i)
        {
            if (i*dx+j*dy<0 && max(abs(i),abs(j))>1) continue;
            const int v=field_index(g,x+i,y+j);
            if (v>=0 && g->from[v]==-2 && g->hazard[v]>risk) risk=g->hazard[v];
        }
    if (!risk || g->distance[k]>(uint32_t)(abs(dx)+abs(dy)+6+2*risk)) return g->best;
    const int step=g->from[k]-k;
    int v=g->from[k];
    for (int j=1;j<4 && v!=g->best && g->from[v]-v==step;++j) v=g->from[v];
    return v;
}

static TbBool field_order(struct Thing *c, const struct FieldMap *g, TbBool hold)
{
    const struct CreatureControl *cc=creature_control_get_from_thing(c);
    if (creature_control_invalid(cc) || cc->combat_flags || cc->instance_id || creature_is_called_to_arms(c) ||
        creature_is_fleeing_combat(c) || creature_is_sleeping(c) || get_creature_health_permil(c)<500) return false;
    /* A healthy fighter between objectives can start an idle walk back
     * to bed. Keep them with the party. Respect an actual need to eat,
     * heal or sleep and leave other assignments alone. */
    const int state=get_creature_state_besides_interruptions(c);
    /* Some recruits resume their old routine at each door. Catch the
     * walk before they start a room job. Leave active workers alone. */
    const TbBool routine=c->continue_state==CrSt_AtLairToSleep || c->continue_state==CrSt_AtResearchRoom ||
        c->continue_state==CrSt_AtTrainingRoom || c->continue_state==CrSt_AtWorkshopRoom;
    const TbBool returning=c->active_state==CrSt_MoveToPosition && routine && !cc->work_room_id &&
        (c->continue_state!=CrSt_AtLairToSleep || get_creature_health_permil(c)>=850) &&
        !creature_requires_healing(c) && world_assist_on_duty(c);
    if (!returning && state!=CrSt_CreatureDoingNothing && state!=CrSt_CreatureDormant &&
        state!=CrSt_CreatureCannotFindAnythingToDo && get_creature_state_type(c)!=CrStTyp_Idle) return false;
    struct Thing *target=hold ? INVALID_THING : g->target;
    const int waypoint=hold ?
        field_index(g,subtile_slab(c->mappos.x.stl.num),subtile_slab(c->mappos.y.stl.num)) : field_waypoint(g,c);
    if (waypoint<0) return false;
    const int x=g->x0+waypoint%FieldN, y=g->y0+waypoint/FieldN;
    if (thing_exists(target))
    {
        const long d=get_2d_distance(&c->mappos,&target->mappos);
        if (target->class_id==TCls_Door)
        {
            if (d<=4*COORD_PER_STL && set_creature_door_combat(c,target)) return true;
        }
        else if (d<=9*COORD_PER_STL)
        {
            if (target->class_id==TCls_Creature)
            {
                CrAttackType attack=creature_can_have_combat_with_creature(c,target,d,1,0);
                if (attack!=AttckT_Unset && can_change_from_state_to(c,c->active_state,CrSt_CreatureInCombat) &&
                    !creature_too_scared_for_combat(c,target))
                {
                    set_creature_in_combat(c,target,attack);
                    return cc->combat_flags!=0;
                }
            }
            else if (creature_can_have_combat_with_object(c,target,d,1,0)!=AttckT_Unset &&
                set_creature_object_combat(c,target)) return true;
        }
    }
    if (c->active_state==CrSt_MoveToPosition && subtile_slab(cc->moveto_pos.x.stl.num)==x &&
        subtile_slab(cc->moveto_pos.y.stl.num)==y) return false;
    const MapSubtlCoord sx=slab_subtile_center(x), sy=slab_subtile_center(y);
    if (c->mappos.x.stl.num==sx && c->mappos.y.stl.num==sy &&
        (!hold || c->active_state!=CrSt_MoveToPosition)) return false;
    if (!setup_person_move_to_position(c,sx,sy,NavRtF_Default)) return false;
    c->continue_state=CrSt_CreatureDoingNothing;
    return true;
}

/* A melee crowd prevents a protected Lord from leaving his pool.
 * Break contact one fighter at a time with a legal hand order. A
 * withdrawn fighter remains on the roster and can walk in again. */
static void field_break_contact(struct Situation *b,const struct FieldMap *g,struct Thing **team,int n)
{
    if (g->action!=FieldLure || !g->lord) return;
    struct Computer2 *comp=get_computer_player(b->p);
    if (is_task_in_progress_using_hand(comp) || is_task_in_progress(comp,CTT_MoveCreatureToPos)) return;
    struct Thing *pick=NULL;
    int best=5*COORD_PER_STL;
    for (int i=0;i<n;++i)
    {
        struct Thing *t=team[i];
        const int d=get_2d_distance(&g->lord->mappos,&t->mappos);
        if (d>=best || !can_thing_be_picked_up_by_player(t,b->p)) continue;
        if (!bloody_pool_at(t->mappos.x.stl.num,t->mappos.y.stl.num) &&
            (d>3*COORD_PER_STL || !creature_control_get_from_thing(t)->combat_flags)) continue;
        best=d;
        pick=t;
    }
    if (!pick) return;
    MapSlabCoord x,y;
    int sx,sy;
    const struct Field *f=&b->a->field;
    if (world_engine_slab(f->x,f->y,&x,&y) && staging_ground(b->p,x,y,&sx,&sy)<=6 &&
        !bloody_pool_at(slab_subtile_center(sx),slab_subtile_center(sy)) &&
        create_task_move_creature_to_subtile(comp,pick,slab_subtile_center(sx),slab_subtile_center(sy),
            CrSt_CreatureDoingNothing))
        SYNCLOG("Assist player %d pulls %s away from the protected Lord",(int)b->p,thing_model_name(pick));
}

/* A party can spend two minutes at the same gate without seeing
 * another slab. Credit new damage to its visible objective. Orders,
 * a healing cycle and a reused thing slot cannot renew the timer. */
static TbBool field_damage(struct Status *s,const struct Thing *target)
{
    if (!thing_exists(target) || (target->class_id!=TCls_Door && target->class_id!=TCls_Object))
    {
        s->objective=0;
        return false;
    }
    if (s->objective!=target->index || s->objective_born!=target->creation_turn)
    {
        s->objective=target->index;
        s->objective_born=target->creation_turn;
        s->least_health=target->health;
        return false;
    }
    if (target->health>=s->least_health) return false;
    s->least_health=target->health;
    return true;
}

static void field_advance(struct Situation *b, struct Thing **team, int n, int kind)
{
    if (!n) return;
    static struct FieldMap g;
    struct Plan *a=b->a;
    struct Field *f=&a->field;
    MapSlabCoord ox,oy;
    /* Only a waypoint may go to sleep. assist_campaign still requires
     * a loaded, revealed staging area. Use coordinates solely to select
     * the leading soldier, never to dereference a frozen slab. */
    const TbBool retrace=f->stage && !world_engine_slab(f->goal_x,f->goal_y,&ox,&oy);
    if ((retrace && !world_engine_slab_unloaded(f->goal_x,f->goal_y,&ox,&oy)) ||
        (!f->stage && !world_engine_slab(f->x,f->y,&ox,&oy)))
    {
        a->withdrawing=1;
        return;
    }
    int distance=INT_MAX, sx=0, sy=0;
    for (int i=0; i<n; ++i)
    {
        const int x=subtile_slab(team[i]->mappos.x.stl.num), y=subtile_slab(team[i]->mappos.y.stl.num);
        const int d=abs(x-ox)+abs(y-oy);
        if (d<distance) { distance=d; sx=x; sy=y; }
    }
    if (distance>FieldRadius) return;
    field_flood(b,&g,sx,sy,kind,retrace);
    field_objectives(b,&g,kind);
    if (kind==Castle) field_break_contact(b,&g,team,n);
    int64_t wx,wy;
    const GameTurn now=game.play_gameturn;
    world_slab_to_world(sx,sy,&wx,&wy);
    const int depth=max(llabs(wx-f->x),llabs(wy-f->y));
    if (g.report)
    {
        f->observed=g.report->half;
        f->centre_x=g.report->x;
        f->centre_y=g.report->y;
    }
    else if (f->observed && game.sh_reports<SH_INTEL)
    {
        /* The visible site lost its scouting report. Recall the party,
         * leave any remaining doors and return for the loot separately. */
        SYNCLOG("Assist player %d secured %s at (%ld,%ld)",(int)b->p,goals[kind],(long)f->centre_x,(long)f->centre_y);
        f->finished=1;
        a->withdrawing=1;
        return;
    }
    /* A party walking home for wages or food can also get farther
     * from the gate. Do not renew the assault for leaving the site. */
    const TbBool inside=!g.report ||
        (llabs(wx-g.report->x)<=g.report->half && llabs(wy-g.report->y)<=g.report->half);
    const TbBool damage=field_damage(b->s,g.target);
    if (damage || (inside && depth>f->depth) || min(g.count,UINT16_MAX)>f->explored)
    {
        if (inside) f->depth=max(f->depth,depth);
        f->explored=max(f->explored,min(g.count,UINT16_MAX));
        f->progress=now;
        a->return_by=min(f->began+(kind==Castle ? 12 : 5)*Minute,now+2*Minute);
    }
    if (g.action==FieldWait)
    {
        if (world_keeper_ai_trace() && now%320==0)
            SYNCLOG("Assist player %d holds at (%ld,%ld) after %d slabs, %d guards, %d swords, ritual %d",
                (int)b->p,(long)wx,(long)wy,g.count,g.report ? g.report->guards : -1,
                g.report ? g.report->swords : -1,g.report ? g.report->ritual : -1);
        if ((kind==Wards && f->stage==FieldDoor) || (kind==Pack && f->stage==FieldFight) ||
            now>=f->progress+Minute/2) a->withdrawing=1;
        return;
    }
    world_slab_to_world(g.x0+g.best%FieldN,g.y0+g.best/FieldN,&wx,&wy);
    field_bypass(&g);
    /* Explore a fresh doorway in pairs. Sending a packed column into
     * the same blind passage leaves no room to dodge a rolling trap.
     * Let the first two available ranks cross, hold free walkers where
     * they are for two seconds, and never interrupt an existing fight. */
    if (g.report && (g.action==FieldDoor || g.action==FieldExplore) &&
        (f->stage!=g.action || f->goal_x!=wx || f->goal_y!=wy) &&
        (!f->stage || now>=b->s->screen_until+80))
        b->s->screen_until=now+40;
    const TbBool screen=g.report && n>=5 && now<b->s->screen_until &&
        (g.action==FieldDoor || g.action==FieldExplore);
    int front=0;
    if (screen)
    {
        for (int slot=0;slot<a->committed && front<2;++slot)
            for (int j=front;j<n;++j)
                if (creature_control_get_from_thing(team[j])->misdeed_id==a->party[slot] &&
                    !creature_is_sleeping(team[j]) && get_creature_health_permil(team[j])>=500 &&
                    !creature_is_fleeing_combat(team[j]))
                {
                    struct Thing *swap=team[front];
                    team[front++]=team[j];
                    team[j]=swap;
                    break;
                }
    }
    int ordered=0;
    for (int i=0; i<n; ++i)
        if (field_order(team[i],&g,screen && i>=front)) ++ordered;
    if (f->stage!=g.action || f->goal_x!=wx || f->goal_y!=wy || now%320==0)
        SYNCLOG("Assist field %d %s at (%ld,%ld), %d of %d orders, %d explored, depth %d, objective hp %ld",
            (int)b->p,field_names[g.action],(long)wx,(long)wy,ordered,n,g.count,depth,
            (long)(b->s->objective ? b->s->least_health : 0));
    if (!ordered && now%320==0 && world_keeper_ai_trace())
    {
        const struct Thing *sample=team[0];
        const struct CreatureControl *cc=creature_control_get_from_thing(sample);
        SYNCLOG("Assist group sample state %d/%d type %ld, combat %d, instance %d, CTA %d, flee %d, hp %d, distance %d",
            sample->active_state,sample->continue_state,get_creature_state_type(sample),cc->combat_flags,
            cc->instance_id,creature_is_called_to_arms(sample),creature_is_fleeing_combat(sample),
            (int)get_creature_health_permil(sample),distance);
    }
    f->stage=g.action;
    f->goal_x=wx;
    f->goal_y=wy;
}
