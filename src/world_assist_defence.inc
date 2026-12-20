/* A parchment dot gives a position, not a model, level or view of its
 * surroundings. Aggregate by bearing, then send guards to the threatened
 * entrances that have the least cover. Only the server assigns fighters. */
struct Approach {
    int x, y, distance, size, weight, cover, value;
    struct Thing *contact;
};

/* The white banner is public. It marks the seam, never the landing.
 * Ignore alarms far from our own ground. A later group can arrive
 * without a fresh banner, including on a Safe Day. */
static TbBool mine_warning(PlayerNumber p)
{
    MapCoord x[8],y[8];
    const int n=world_alarm_flags(x,y,8);
    for (int i=0;i<n;++i)
    {
        const int sx=subtile_slab(coord_subtile(x[i])),sy=subtile_slab(coord_subtile(y[i]));
        for (int dx=-2;dx<=2;++dx) for (int dy=-2;dy<=2;++dy)
            if (seen(p,sx+dx,sy+dy) && slabmap_owner(get_slabmap_block(sx+dx,sy+dy))==p)
                return true;
    }
    return false;
}

static int approaches(struct Situation *b,struct Approach *front,const struct Coord3d *intruder)
{
    const PlayerNumber p=b->p;
    struct Plan *a=b->a;
    struct Journey *j=&a->journey;
    int distance=INT_MAX,guard=0;
    const TbBool invasion=b->raid;
    b->s->alarm_party=false;
    for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index;i && guard++<CREATURES_COUNT;)
    {
        struct Thing *u=thing_get(i);
        if (thing_is_invalid(u)) break;
        i=u->next_of_class;
        if (u->owner!=PLAYER_GOOD || creature_is_dying(u) || world_raid_hero_retreating(u) ||
            thing_is_picked_up(u) || creature_is_kept_in_custody(u)) continue;
        if (!invasion || world_raid_hero_target(u)!=p)
        {
            /* An Alarm Bell party has no raid dots. Never track it
             * through fog. A marching camp has normal public dots. */
            if (world_alarm_hero(u))
            {
                if (creature_is_invisible(u) || !thing_revealed(u,p) ||
                    !subtile_revealed(u->mappos.x.stl.num,u->mappos.y.stl.num,p) ||
                    creature_is_being_unconscious(u)) continue;
                if (creature_control_get_from_thing(u)->party.target_plyr_idx!=p) continue;
                if (!invasion) b->s->alarm_party=true;
            }
            else if (!world_siegecamp_hero(u) || world_siegecamp_hidden(u) ||
                creature_control_get_from_thing(u)->party.target_plyr_idx!=p) continue;
            b->raid=true;
        }
        int64_t x,y;
        const MapSlabCoord sx=subtile_slab(u->mappos.x.stl.num),sy=subtile_slab(u->mappos.y.stl.num);
        world_slab_to_world(sx,sy,&x,&y);
        const int d=max(llabs(x-b->hx),llabs(y-b->hy));
        const int h=heading_of(x-b->hx,y-b->hy);
        struct Approach *f=&front[h];
        if (!f->size || d<f->distance)
        {
            f->x=x;
            f->y=y;
            f->distance=d;
        }
        ++f->size;
        ++f->weight;
        distance=min(distance,d);
        if (!creature_is_invisible(u) && seen(p,sx,sy))
        {
            const struct CreatureControl *c=creature_control_get_from_thing(u);
            if (!creature_control_invalid(c))
                f->weight+=min(5,c->exp_level/4);
            if (d<=20 && !creature_is_being_unconscious(u) && !creature_is_being_dropped(u) &&
                thing_revealed(u,p) && (!f->contact || d<=f->distance))
                f->contact=u;
        }
    }
    if (intruder)
    {
        int64_t x,y;
        world_slab_to_world(subtile_slab(intruder->x.stl.num),subtile_slab(intruder->y.stl.num),&x,&y);
        const int h=heading_of(x-b->hx,y-b->hy);
        const int d=max(llabs(x-b->hx),llabs(y-b->hy));
        struct Approach *f=&front[h];
        if (!f->size || d<f->distance)
        {
            f->x=x;
            f->y=y;
            f->distance=d;
            f->weight++;
            f->size++;
        }
    }
    int best=-1;
    for (int h=0;h<8;++h)
    {
        struct Approach *f=&front[h];
        if (!f->size) continue;
        ++b->enemy_fronts;
        b->largest=max(b->largest,f->size);
        f->value=(f->distance<=6 ? 2000 : f->distance<=14 ? 480 : f->distance<=25 ? 190 : 0)
            + min(60,f->weight)*4 + min(12,j->shocks[h])*3 - min(120,f->distance)*3;
        if (best<0 || f->value>front[best].value) best=h;
        j->fight_x[h]=f->x;
        j->fight_y[h]=f->y;
        j->force[h]=min(65535,f->weight);
    }
    b->s->fronts=b->enemy_fronts;
    if (best>=0)
    {
        a->front=1;
        a->front_x=front[best].x;
        a->front_y=front[best].y;
        j->prior=best;
    }
    return distance;
}

/* Use the battle counter instead of roster deltas. Recruitment and
 * ordinary departures during a long Siege otherwise hide the losses.
 * Deliveries and unarmed plans are accounted for separately. */
static void after_action(struct Situation *b,const struct Approach *front,TbBool breach)
{
    struct Plan *a=b->a;
    struct Journey *j=&a->journey;
    const uint32_t now=game.play_gameturn;
    if (b->enemy_fronts || b->raid || breach)
    {
        if (!j->danger)
        {
            j->casualties=0;
            j->lost_doors=j->lost_traps=0;
            j->wounds=0;
            j->danger=1;
        }
        else
        {
            j->casualties+=(uint16_t)(b->d->battles_lost-j->battle_count);
            j->lost_doors+=max(0,(int)j->first_doors-b->doors);
            j->lost_traps+=max(0,(int)j->first_traps-b->traps);
        }
        j->last_battle=now;
        j->wounds=max(j->wounds,min(b->hurt,255));
        for (int h=0;h<8;++h)
            if (front[h].size && front[h].distance<=12 && (breach || front[h].distance<=6))
                j->shocks[h]=min(20,j->shocks[h]+1);
    }
    else if (j->danger)
    {
        j->danger=0;
        if (j->casualties || j->lost_doors || j->lost_traps || j->wounds>=3)
        {
            a->pressure=min(6,a->pressure+1+(j->casualties>2));
            const int seconds=30+min(90,10*(int)j->casualties+3*j->wounds+5*j->lost_doors+2*j->lost_traps);
            a->recover=max(a->recover,now+20*seconds);
        }
        SYNCLOG("Assist player %d after attack: %lu losses, %d wounded, %d doors and %d traps lost",
            (int)b->p,(unsigned long)j->casualties,j->wounds,j->lost_doors,j->lost_traps);
    }
    /* A failed attack may be the last raid for several days. Do not
     * require another invasion to lift the restrictions from that one.
     * Keep the damaged bearings in memory for the next warning. */
    if (a->pressure && !j->danger && now>a->recover && !b->urgent && !b->siege_warning &&
        j->last_battle && now>j->last_battle)
    {
        const uint32_t quiet=now-j->last_battle;
        if (quiet>=3*Minute && quiet%(3*Minute)<64)
            --a->pressure;
    }
    j->battle_count=b->d->battles_lost;
    j->first_doors=b->doors;
    j->first_traps=b->traps;
    b->s->casualties=j->casualties;
}

/* Paid defences are orders for the Workshop, not finished equipment.
 * Never spend the wages held back for an attack, buy dormant orders
 * without a Workshop, or turn a Keeper's road into lava. */
TbBool world_assist_can_place(PlayerNumber p,ThingClass cls,ThingModel model)
{
    const int mode=world_assist_mode(p);
    if (mode<0) return true;
    if (mode==KaiA_Move || model<=0) return false;
    if (cls==TCls_Trap)
    {
        if (model>=game.conf.trapdoor_conf.trap_types_count) return false;
        const char *name=trap_code_name(model);
        if (!name || !strcmp(name,"LAVA") || !strcmp(name,"BOULDER") || !strcmp(name,"TNT")) return false;
    }
    else if (cls!=TCls_Door || model>=game.conf.trapdoor_conf.door_types_count ||
        (get_door_model_stats(model)->model_flags & DoMF_Midas)) return false;
    if (!world_workshop_rules(p)) return true;
    const struct Dungeon *d=get_players_num_dungeon(p);
    const struct Status *s=&status[p];
    if (!s->valid || !s->orders_left || !d->room_list_start[RoK_WORKSHOP]) return false;
    return world_trapdoor_ai_can_buy(p,cls,model) && d->total_money_owned-world_trapdoor_price(p,cls,model)>=s->reserve;
}

void world_assist_order_placed(PlayerNumber p)
{
    if (world_assist_mode(p)>=0 && status[p].orders_left>0) --status[p].orders_left;
}

ThingModel world_assist_pick_trap(PlayerNumber p)
{
    ThingModel best=0;
    int score=INT_MIN;
    for (ThingModel i=1;i<game.conf.trapdoor_conf.trap_types_count;++i)
    {
        if (!world_assist_can_place(p,TCls_Trap,i) || !is_trap_placeable(p,i)) continue;
        const char *name=trap_code_name(i);
        const int v=!strcmp(name,"LIGHTNING") ? 65 :
            !strcmp(name,"WORD_OF_POWER") ? (status[p].fronts>1 ? 80 : 55) :
            !strcmp(name,"ALARM") ? (status[p].alarms ? 20 : 75) :
            !strcmp(name,"POISON_GAS") ? 35 : 40;
        if (v>score) { best=i; score=v; }
    }
    return best;
}

/* Alternate a primary entrance with another exposed approach. After a
 * battle, reinforce approaches that actually suffered a penetration. */
static void defence_line(const struct Situation *b,const struct Approach *front,struct AssistOrders *o)
{
    const struct Plan *a=b->a;
    const struct Journey *j=&a->journey;
    o->front_x=a->front ? a->front_x : b->hx+15;
    o->front_y=a->front ? a->front_y : b->hy;
    if (!o->fortify) return;
    const unsigned cycle=game.play_gameturn/256;
    int best=-1,score=INT_MIN;
    for (int i=0;i<8;++i)
    {
        const int h=(i+cycle)%8;
        if (b->enemy_fronts ? !front[h].size : !j->force[h]) continue;
        const int value=(b->enemy_fronts ? front[h].value : (int)j->force[h]+4*j->shocks[h]) -
            (j->prior==h && cycle%3==1 ? 300 : 0);
        if (value>score) { best=h; score=value; }
    }
    if (best<0) return;
    o->front_x=j->fight_x[best];
    o->front_y=j->fight_y[best];
}

/* Pick a legal defensive drop inside the dungeon, on the near side of
 * the front. A public dot alone never licenses a drop onto its ground. */
static TbBool place_guard(const struct Situation *b,const struct Approach *f,MapSubtlCoord *sx,MapSubtlCoord *sy)
{
    const int dx=f->x-b->hx,dy=f->y-b->hy;
    const int dist=max(1,f->distance);
    const int depth=min(16,max(2,dist-2));
    int best=INT_MAX;
    for (int k=depth;k>=2;k-=2)
    {
        MapSlabCoord x,y;
        if (!world_engine_slab(b->hx+dx*k/dist,b->hy+dy*k/dist,&x,&y)) continue;
        for (int a=-3;a<=3;++a) for (int z=-3;z<=3;++z)
        {
            if (!seen(b->p,x+a,y+z)) continue;
            const struct SlabMap *slb=get_slabmap_block(x+a,y+z);
            if (slabmap_owner(slb)!=b->p || slb->kind!=SlbT_CLAIMED) continue;
            const MapSubtlCoord u=slab_subtile_center(x+a),v=slab_subtile_center(y+z);
            if (is_dangerous_drop_subtile(u,v) || !can_drop_thing_here_as(u,v,b->p,0,true)) continue;
            const int d=abs(a)+abs(z)+depth-k;
            if (d<best) { *sx=u; *sy=v; best=d; }
        }
        if (best<=depth-k+2) break;
    }
    return best<INT_MAX;
}

/* A sentry can be passed without ever fighting, particularly when
 * raiders turn at a junction. Meet the nearest visible group, using
 * normal movement and combat checks. A map dot never supplies a target. */
static int intercept(struct Situation *b,struct Thing *t,const struct Approach *front,int slot)
{
    const struct CreatureControl *c=creature_control_get_from_thing(t);
    if (c->combat_flags || c->instance_id || c->paydays_owed || creature_is_called_to_arms(t) ||
        creature_is_fleeing_combat(t) || creature_is_sleeping(t) || hunger_is_creature_hungry(t) ||
        anger_is_creature_angry(t) || world_champion_is(t) || c->work_room_id ||
        (get_creature_state_type(t)!=CrStTyp_Idle && !(slot>=0 && t->active_state==CrSt_MoveToPosition &&
            t->continue_state==CrSt_CreatureDoingNothing))) return -1;
    int best=-1;
    long closest=(slot<0 ? 3 : 7)*COORD_PER_SLB+1;
    for (int h=0;h<8;++h)
    {
        struct Thing *foe=front[h].contact;
        if (!foe) continue;
        const long d=get_2d_distance(&t->mappos,&foe->mappos);
        if (d<closest) { closest=d; best=h; }
    }
    if (best<0) return -1;
    struct Thing *foe=front[best].contact;
    if (creature_too_scared_for_combat(t,foe)) return -1;
    if (closest<=3*COORD_PER_SLB && can_change_from_state_to(t,t->active_state,CrSt_CreatureInCombat))
    {
        const CrAttackType attack=creature_can_have_combat_with_creature(t,foe,closest,1,0);
        if (attack!=AttckT_Unset)
        {
            set_creature_in_combat(t,foe,attack);
            if (c->combat_flags) return best;
        }
    }
    if (slot<0) return -1;
    const MapSubtlCoord x=foe->mappos.x.stl.num,y=foe->mappos.y.stl.num;
    if (slabmap_owner(get_slabmap_for_subtile(x,y))!=b->p || is_dangerous_drop_subtile(x,y)) return -1;
    if (t->active_state==CrSt_MoveToPosition && subtile_slab(c->moveto_pos.x.stl.num)==subtile_slab(x) &&
        subtile_slab(c->moveto_pos.y.stl.num)==subtile_slab(y)) return best;
    if (!setup_person_move_to_position(t,x,y,NavRtF_Default)) return -1;
    t->continue_state=CrSt_CreatureDoingNothing;
    return best;
}

/* A road can bend across a compass boundary. Count the guard against
 * the approach they were sent to, and walk back if they wander away.
 * Do not interrupt a fight, the Keeper's orders or a personal need. */
static void hold_post(struct Situation *b,struct Thing *t,int slot,int64_t x,int64_t y)
{
    const struct CreatureControl *c=creature_control_get_from_thing(t);
    if (c->combat_flags || c->instance_id || creature_is_called_to_arms(t) || creature_is_fleeing_combat(t) ||
        c->paydays_owed || anger_is_creature_angry(t) || hunger_is_creature_hungry(t) ||
        get_creature_state_type(t)!=CrStTyp_Idle || t->active_state==CrSt_MoveToPosition) return;
    const int64_t wx=b->hx+b->s->post_x[slot],wy=b->hy+b->s->post_y[slot];
    if (max(llabs(x-wx),llabs(y-wy))<=2) return;
    MapSlabCoord u,v;
    if (!world_engine_slab(wx,wy,&u,&v) || !seen(b->p,u,v)) return;
    const struct SlabMap *tile=get_slabmap_block(u,v);
    if (slabmap_owner(tile)!=b->p || tile->kind!=SlbT_CLAIMED ||
        is_dangerous_drop_subtile(slab_subtile_center(u),slab_subtile_center(v))) return;
    if (setup_person_move_to_position(t,slab_subtile_center(u),slab_subtile_center(v),NavRtF_Default))
        t->continue_state=CrSt_CreatureDoingNothing;
}

static void send_guards(struct Situation *b,struct Computer2 *comp,struct Approach *front,struct AssistOrders *o)
{
    if (o->phase!=AsDefend || b->a->committed || (b->mode!=KaiA_Aggressive && b->mode!=KaiA_Move) ||
        (b->enemy_fronts<2 && !b->raid)) return;
    int guard=0,fighting=0,meeting=0;
    struct Thing *pick=NULL;
    double best=0;
    for (ThingIndex i=b->d->creatr_list_start;i && guard++<CREATURES_COUNT;)
    {
        struct Thing *t=thing_get(i);
        const struct CreatureControl *c=creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(c)) break;
        i=c->players_next_creature_idx;
        if (thing_is_creature_digger(t) || get_creature_health_permil(t)<650) continue;
        const int slot=guard_post(b->s,c->misdeed_id);
        if (slot>=0 && creature_is_being_dropped(t))
        {
            ++front[b->s->sector[slot]].cover;
            continue;
        }
        if (!available(t)) continue;
        int64_t x,y;
        world_slab_to_world(subtile_slab(t->mappos.x.stl.num),subtile_slab(t->mappos.y.stl.num),&x,&y);
        const int h=heading_of(x-b->hx,y-b->hy);
        const int engaged=intercept(b,t,front,slot);
        if (c->combat_flags) ++fighting;
        else if (engaged>=0) ++meeting;
        if (engaged>=0)
        {
            ++front[engaged].cover;
            if (slot>=0) b->s->sector[slot]=engaged;
            continue;
        }
        if (slot>=0)
        {
            struct Approach *post=&front[b->s->sector[slot]];
            /* A dead party or a change of road frees its guards for
             * reassignment. A posted fighter at a bend still counts. */
            const TbBool passed=post->contact && !c->combat_flags &&
                max(llabs(x-post->x),llabs(y-post->y))>7 && game.play_gameturn>c->dropped_turn+COMPUTER_REDROP_DELAY;
            if (post->size && !passed && post->distance<=36 && b->s->raid_range>6)
            {
                ++post->cover;
                hold_post(b,t,slot,x,y);
                continue;
            }
            b->s->relieved[slot]=0;
        }
        const int range=max(llabs(x-b->hx),llabs(y-b->hy));
        if (front[h].size && range>=3 && range<=20 && (c->combat_flags ||
            max(llabs(x-front[h].x),llabs(y-front[h].y))<=6))
        {
            ++front[h].cover;
            continue;
        }
        if (world_champion_is(t) || c->combat_flags || creature_is_called_to_arms(t) ||
            creature_is_sleeping(t) || c->paydays_owed || anger_is_creature_angry(t) ||
            hunger_is_creature_hungry(t) || !can_thing_be_picked_up_by_player(t,b->p)) continue;
        const double rating=world_threat_power(t->model,c->exp_level+1)*get_creature_health_permil(t);
        if (rating>best) { best=rating; pick=t; }
    }
    if (world_keeper_ai_trace() && game.play_gameturn%160==0)
        SYNCLOG("Assist defence %d: %d approaches, range %d, %d fighters, %d hurt, %d engaged, %d closing, hand %d",
            (int)b->p,b->enemy_fronts,b->s->raid_range,b->fighters,b->hurt,fighting,meeting,
            (int)is_task_in_progress_using_hand(comp));
    int sent=0,choice=-1,score=INT_MIN;
    for (int h=0;h<8;++h)
    {
        const struct Approach *f=&front[h];
        if (!f->size) continue;
        if (f->distance<=6) return; /* immediate Heart defence takes over */
        sent+=f->cover;
        if (f->distance>32 || f->cover>=min(10,f->weight+(f->contact ? 2 : 1))) continue;
        const int value=f->value+(!f->cover ? 250 : 0)+(f->contact ? 100 : 0)-f->cover*55;
        if (value>score) { choice=h; score=value; }
    }
    o->split=b->enemy_fronts>1;
    const int reserve=b->s->raid_range<=14 ? max(1,b->fighters/5) : max(2,b->fighters/3);
    if (choice<0 || !pick || sent>=max(1,b->fighters-b->hurt-reserve) ||
        is_task_in_progress_using_hand(comp) || is_task_in_progress(comp,CTT_MoveCreatureToPos)) return;
    MapSubtlCoord sx=0,sy=0;
    if (place_guard(b,&front[choice],&sx,&sy) &&
        create_task_move_creature_to_subtile(comp,pick,sx,sy,CrSt_CreatureDoingNothing))
    {
        int slot=0;
        for (int i=1;i<Party;++i)
            if (b->s->relieved[i]<b->s->relieved[slot]) slot=i;
        b->s->posted[slot]=world_misdeeds_record_of(pick);
        b->s->sector[slot]=choice;
        int64_t x,y;
        world_slab_to_world(subtile_slab(sx),subtile_slab(sy),&x,&y);
        b->s->post_x[slot]=x-b->hx;
        b->s->post_y[slot]=y-b->hy;
        b->s->relieved[slot]=game.play_gameturn+Minute;
        SYNCLOG("Assist player %d reinforces %s of %d approaches, %d already there",
            (int)b->p,bearings[choice],b->enemy_fronts,front[choice].cover);
    }
}

/* A raider can change roads while the economic planner is busy. Check
 * the public positions again before the next drop. Keep real combat,
 * player orders and the allowance for wages in force on these turns. */
static void defence_watch(PlayerNumber p)
{
    /* mp: server */
    if (netstate_is_client()) return;
    struct Status *s=&status[p];
    const int mode=world_assist_mode(p);
    if (mode!=s->mode || mode<0 || mode==KaiA_Build || world_boss_player_away(p) || plans[p].committed) return;
    struct Computer2 *comp=get_computer_player(p);
    const struct Thing *heart=find_players_dungeon_heart(p);
    if (computer_player_invalid(comp) || dungeon_invalid(comp->dungeon) || !thing_exists(heart)) return;
    struct Situation b={.p=p,.mode=mode,.a=&plans[p],.s=s,.d=comp->dungeon,.reserve=s->reserve,
        .raid=world_raid_on(p),.disabled=world_champion_debuff(p)};
    const struct Coord3d *home=&heart->mappos;
    world_slab_to_world(subtile_slab(home->x.stl.num),subtile_slab(home->y.stl.num),&b.hx,&b.hy);
    struct Thing *team[Party];
    int n=0,guard=0;
    for (ThingIndex i=b.d->creatr_list_start;i && guard++<CREATURES_COUNT;)
    {
        struct Thing *u=thing_get(i);
        const struct CreatureControl *c=creature_control_get_from_thing(u);
        if (thing_is_invalid(u) || creature_control_invalid(c)) break;
        i=c->players_next_creature_idx;
        if (thing_is_creature_digger(u) || !available(u)) continue;
        ++b.fighters;
        if (get_creature_health_permil(u)<700) ++b.hurt;
        if (world_champion_is(u)) b.champ=u;
        else if (n<Party && c->combat_flags && slabs(home,&u->mappos)<=20) team[n++]=u;
    }
    if (n && b.hurt && mode==KaiA_Aggressive) support_party(&b,comp,team,n);
    if (b.hurt) protect(&b,comp,home);
    if (mode==KaiA_Defensive || !s->under_attack) return;
    struct Approach front[8]={0};
    struct AssistOrders o={.phase=AsDefend};
    s->raid_range=approaches(&b,front,NULL);
    if (b.raid) send_guards(&b,comp,front,&o);
}
