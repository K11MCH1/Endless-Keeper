#include "world_setpiece.h"
/* The plan owns stable positions, OPS owns progress. Thing indices are
 * short-lived views of that state, discarded on every streaming pass. */
#define SH_CHANT 720
static ThingIndex sh_targets[THINGS_COUNT];

static int sh_count(const struct OpPlan *p, const struct ShMission *m, int kind)
{
    int count=0;
    for (int i=0; i<p->goals; i++)
        if (p->goal[i].kind==kind && m->hp[i]) ++count;
    return count;
}

static int sh_commander_slot(const struct OpPlan *p)
{
    return p->islands ? 4 : 2;
}

const char *world_sh_hint(const struct Thing *t)
{
    static const char *const names[]={
        "Sacred Sword. Break all the glowing swords to open the golden keep doors.",
        "Royal Standard. Tear it down to stop unspent reinforcements at the wing portals.",
        "Alarm Bell. Intercept the runner or smash the bell before the reserves answer.",
        "Holy Fountain. Heals nearby heroes. Claim three adjacent slabs to corrupt it for your creatures.",
        "Armoury. Destroy the rack to remove one layer of armour from the garrison.",
        "Prisoners. Break the cage to free the captives. They will attack their captors independently.",
        "Ritual Altar. Destroy it to interrupt the ritual or end its blessing."
    };
    if (!thing_exists(t)) return NULL;
    if (t->flags & TAF_ShSealed)
        return "Sacred seal. Break every Sacred Sword and defeat the Royal Champion if present.";
    if ((t->flags & TAF_ShObjective) && (unsigned)t->valuable.unusedparam<ShO_COUNT)
        return t->valuable.unusedparam==ShO_Fountain && t->owner!=PLAYER_GOOD ?
            "Corrupted Fountain. Heals its Keeper's creatures." : names[t->valuable.unusedparam];
    return NULL;
}

static void sh_world(const struct Thing *t, int64_t *x, int64_t *y)
{
    world_slab_to_world(subtile_slab(t->mappos.x.stl.num),subtile_slab(t->mappos.y.stl.num),x,y);
}

static TbBool sh_contains(const struct OpPlan *p, int64_t x, int64_t y)
{
    return x>=p->x0 && y>=p->y0 && x<p->x0+p->n && y<p->y0+p->n;
}

/* All heroes on the grounds benefit, including newly arrived reinforcements.
 * Consult the same site record on clients when drawing the creature's stats. */
int world_sh_bonus(const struct Thing *t, int stat)
{
    if (!game.sh_reports || t->owner!=PLAYER_GOOD || !world_endless_active()) return 100;
    int64_t x,y;
    sh_world(t,&x,&y);
    for (int i=0; i<game.sh_reports && i<SH_INTEL; ++i)
    {
        const struct ShIntel *v=&game.sh_intel[i];
        if (llabs(x-v->x)>v->half || llabs(y-v->y)>v->half) continue;
        if (stat==ShStat_Armour) return 100+10*v->racks+15*(v->commander==ShL_Knight);
        if (stat==ShStat_Healing) return v->commander==ShL_Priest ? 125 : 100;
        if (stat==ShStat_Magic) return v->commander==ShL_Mage ? 75 : 100;
        return 100+20*v->blessing+20*(stat==ShStat_Ranged && v->commander==ShL_Archer);
    }
    return 100;
}

struct Thing *world_sh_target(struct Thing *c)
{
    struct Thing *best=INVALID_THING;
    if (!world_endless_active() || c->owner==PLAYER_GOOD || !sh_new()) return best;
    long distance=12*COORD_PER_STL;
    for (int i=0; i<sh_ntargets; ++i)
    {
        struct Thing *t=thing_get(sh_targets[i]);
        if (!thing_exists(t) || !(t->flags & TAF_ShObjective) || (t->flags & TAF_ShSealed) ||
            t->health<=0 || !players_are_enemies(c->owner,t->owner)) continue;
        long d=get_2d_distance(&c->mappos,&t->mappos);
        if (d<distance && creature_can_have_combat_with_object(c,t,d,1,0)!=AttckT_Unset)
        {
            distance=d;
            best=t;
        }
    }
    return world_setpiece_sh_target(c,best,&distance);
}

static void sh_win(struct OpState *st, const struct OpPlan *p, const struct Thing *at)
{
    if (st->flags&(OPF_Looted|OPF_Razed)) return;
    st->flags|=OPF_Looted;
    st->defence.mission.resolved=1;
    if (p->ritual && world_keepsake_circle_at(&at->mappos)>=3)
        world_keepsake_site_drop(at,p->family==ShF_Fortress ? WksSrc_Fortress : WksSrc_HeroHeart,"ritual");
    if (!p->family)
    {
        const int books=sh_books_for(p->tier,op_mix(world_seed() ^ (uint64_t)p->rx * 0x2545F491ULL ^
            (uint64_t)p->ry ^ 0x48525442ULL));
        for (int b=0; b<books; ++b)
            world_progress_drop_outpost_book(at->mappos.x.stl.num+3*sh_dx[b%4],at->mappos.y.stl.num+3*sh_dy[b%4]);
    }
}

long world_sh_damage(struct Thing *t, long hit)
{
    if (hit<=0 || t->health<=0 || (t->flags & TAF_ShSealed)) return 0;
    int64_t x,y;
    sh_world(t,&x,&y);
    for (int k=0; k<op_state_count; ++k)
    {
        struct OpState *st=&op_states[k];
        if (llabs(st->cx-x)>SH_SIDE/2 || llabs(st->cy-y)>SH_SIDE/2 || st->tier>=ShT_COUNT) continue;
        const struct OpPlan *p=op_plan_of(st);
        if (!p || !sh_contains(p,x,y)) continue;
        struct ShMission *m=&st->defence.mission;
        for (int i=0; i<p->goals; ++i)
        {
            const struct ShGoal *a=&p->goal[i];
            if (a->x!=x-p->x0 || a->y!=y-p->y0 || !m->hp[i]) continue;
            hit=min(hit,m->hp[i]);
            m->hp[i]-=hit;
            t->health=m->hp[i];
            t->last_turn_damaged=game.play_gameturn;
            if (t->health) return hit;
            create_effect(&t->mappos,TngEff_ImpSpangleYellow,PLAYER_GOOD);
            if (a->kind==ShO_Standard) st->gates_done|=((1u<<p->ngates)-1u)&~1u;
            if (a->kind==ShO_Altar)
            {
                m->blessed=0;
                if (p->ritual && !m->avatar) sh_win(st,p,t);
            }
            t->health=-1; /* normal object deletion on the next update */
            return hit;
        }
    }
    return world_setpiece_sh_damage(t,hit);
}

static struct Thing *sh_heart(const struct OpPlan *p)
{
    MapSlabCoord x,y;
    if (p->ritual || !world_engine_slab(p->x0+p->hx,p->y0+p->hy,&x,&y)) return INVALID_THING;
    struct Map *block=get_map_block_at(slab_subtile_center(x),slab_subtile_center(y));
    if (map_block_invalid(block)) return INVALID_THING;
    int guard=0;
    for (ThingIndex i=get_mapwho_thing_index(block); i && ++guard<=THINGS_COUNT;)
    {
        struct Thing *t=thing_get(i);
        if (thing_is_invalid(t)) break;
        if (t->class_id==TCls_Object && t->owner==PLAYER_GOOD && thing_is_dungeon_heart(t)) return t;
        i=t->next_on_mapblk;
    }
    return INVALID_THING;
}

static void sh_seals(const struct OpPlan *p, TbBool locked, TbBool protected_core)
{
    int r=3+p->tier/2;
    for (int i=0; i<4; i++)
    {
        int x=p->hx+r*sh_dx[i],y=p->hy+r*sh_dy[i];
        MapSlabCoord sx,sy;
        if (!sh_inner_door(p,x,y) || !world_engine_slab(p->x0+x,p->y0+y,&sx,&sy)) continue;
        struct Thing *t=get_door_for_position(slab_subtile_center(sx),slab_subtile_center(sy));
        if (!thing_exists(t) || t->owner!=PLAYER_GOOD) continue;
        if (locked) seal_objective_door(t);
        else
        {
            t->flags&=~TAF_ShSealed;
            destroy_door(t);
        }
    }
    struct Thing *heart=sh_heart(p);
    if (thing_exists(heart))
    {
        if (protected_core) heart->flags|=TAF_ShSealed;
        else heart->flags&=~TAF_ShSealed;
    }
}

static int sh_full_health(int kind, int tier)
{
    static const int hp[ShO_COUNT]={320,180,160,240,210,160,450};
    return hp[kind]+40*tier;
}

static struct Thing *sh_materialise(const struct ShGoal *a, int tier, MapSlabCoord sx, MapSlabCoord sy, int hp, int keeper)
{
    static const char *const art[]={"SH_SWORD","SH_STANDARD","SH_BELL","SH_FOUNTAIN","SH_RACK","SH_CAGE","SH_ALTAR"};
    const long model=get_id(object_desc,"STATUE2");
    const int x=slab_subtile_center(sx),y=slab_subtile_center(sy);
    struct Thing *t=get_object_at_subtile_of_model_and_owned_by(x,y,model,-1);
    if (!hp)
    {
        if (thing_exists(t) && (t->flags & TAF_ShObjective)) t->health=-1;
        return INVALID_THING;
    }
    if (thing_is_invalid(t))
    {
        struct Coord3d pos;
        pos.x.val=subtile_coord_center(x);
        pos.y.val=subtile_coord_center(y);
        pos.z.val=get_floor_height_at(&pos);
        t=create_object(&pos,model,PLAYER_GOOD,-1);
        if (thing_is_invalid(t)) return INVALID_THING;
    }
    int owner=keeper ? keeper-1 : PLAYER_GOOD;
    if (!(t->flags & TAF_ShObjective) || t->owner!=owner || (keeper && t->anim_sprite!=get_anim_id_("SH_TAINTED")))
    {
        t->owner=owner;
        int anim=get_anim_id_(keeper ? "SH_TAINTED" : art[a->kind]);
        if (anim>0) set_thing_animation(t,anim,160);
    }
    t->flags|=TAF_ShObjective;
    t->valuable.unusedparam=a->kind;
    // The statue has no gold. Keep its initial HP in the replicated object payload
    // so late joiners and thawed sites show the same fraction after damage.
    t->valuable.gold_stored=sh_full_health(a->kind,tier);
    t->movement_flags|=TMvF_Immobile;
    t->health=hp;
    t->sprite_size=260;
    t->solid_size_xy=t->clipbox_size_xy=176;
    t->solid_size_z=t->clipbox_size_z=384;
    if (sh_ntargets<THINGS_COUNT) sh_targets[sh_ntargets++]=t->index;
    return t;
}

static TbBool sh_walk(struct Thing *t, MapSlabCoord x, MapSlabCoord y)
{
    struct Coord3d dest;
    dest.x.val=subtile_coord_center(slab_subtile_center(x));
    dest.y.val=subtile_coord_center(slab_subtile_center(y));
    dest.z.val=get_floor_height_at(&dest);
    if (!setup_person_move_to_coord(t,&dest,NavRtF_Default)) return false;
    t->continue_state=t->owner==PLAYER_GOOD ? CrSt_GoodDoingNothing : CrSt_CreatureDormant;
    return true;
}

static void sh_fountain(struct ShMission *m, MapSlabCoord sx, MapSlabCoord sy, int leader)
{
    if (!m->corrupted)
        for (int i=0; i<4; ++i)
        {
            int player=slabmap_owner(get_slabmap_block(sx+sh_dx[i],sy+sh_dy[i]));
            if (!op_keeper_owner(player)) continue;
            int held=0;
            for (int j=0; j<4; ++j)
                held+=slabmap_owner(get_slabmap_block(sx+sh_dx[j],sy+sh_dy[j]))==player;
            if (held>=3) m->corrupted=player+1;
        }
    if (game.play_gameturn%24!=3) return;
    const struct StructureList *list=get_list_for_thing_class(TCls_Creature);
    int limit=list->count+1;
    for (ThingIndex id=list->index; id && --limit>=0;)
    {
        struct Thing *t=thing_get(id);
        if (thing_is_invalid(t)) break;
        id=t->next_of_class;
        if (t->owner!=(m->corrupted ? m->corrupted-1 : PLAYER_GOOD) || t->health<=0 || thing_is_picked_up(t)) continue;
        struct CreatureControl *cc=creature_control_get_from_thing(t);
        if (creature_control_invalid(cc) || t->health>=cc->max_health || creature_is_kept_in_custody(t)) continue;
        int d=abs(subtile_slab(t->mappos.x.stl.num)-sx)+abs(subtile_slab(t->mappos.y.stl.num)-sy);
        if (d<=3)
        {
            int rate=4+2*(t->model==get_id(creature_desc,"MONK"))+2*(!m->corrupted && leader==ShL_Priest);
            apply_health_to_thing_and_display_health(t,max(1,cc->max_health*rate/100));
        }
        else if (!m->corrupted && d<=9 && t->health<cc->max_health/3 && sh_slot(cc)>=0 && !cc->combat_flags)
            sh_walk(t,sx,sy);
    }
}


/* Freed captives belong to no Keeper. Preserve their objective through the
 * normal freeze/thaw byte, including each step of their departure. */
TbBool world_sh_freed(const struct Thing *t)
{
    if (!thing_exists(t) || t->owner!=game.neutral_player_num || t->class_id!=TCls_Creature || !world_endless_active() || !sh_new()) return false;
    struct CreatureControl *cc=creature_control_get_from_thing(t);
    return !creature_control_invalid(cc) && (cc->party.original_objective==SH_FREED ||
        (cc->party.original_objective>=SH_LEAVE && cc->party.original_objective<=SH_LEAVE+48));
}

/* Prisoners are independent of the camera and the Keeper's units. Keep
 * their route and destination in the normal streaming budget until they
 * die or leave. A frozen wing otherwise looks like an empty wing. */
void world_sh_rescue_pages(const struct Thing *t, void (*want)(int64_t,int64_t,int))
{
    if (!world_sh_freed(t) || t->health<=0) return;
    int64_t x,y;
    sh_world(t,&x,&y);
    for (int i=0; i<op_state_count; ++i)
    {
        const struct OpState *st=&op_states[i];
        if (st->tier>=ShT_COUNT || !st->defence.mission.freed) continue;
        const int r=sh_layout_size(st->family,st->tier)/2;
        if (llabs(x-st->cx)>r || llabs(y-st->cy)>r) continue;
        for (int dy=-r; dy<r+WG_CHUNK; dy+=WG_CHUNK)
            for (int dx=-r; dx<r+WG_CHUNK; dx+=WG_CHUNK)
                want(st->cx+min(dx,r),st->cy+min(dy,r),0);
        return;
    }
}

static void sh_release(struct ShMission *m, MapSlabCoord x, MapSlabCoord y, int level)
{
    while (m->freed<2 && creature_count_below_map_limit(0))
    {
        struct Coord3d pos;
        pos.x.val=subtile_coord_center(slab_subtile(x,m->freed*2));
        pos.y.val=subtile_coord_center(slab_subtile_center(y));
        pos.z.val=get_floor_height_at(&pos);
        int model=get_id(creature_desc,m->freed ? "ORC" : "TROLL");
        if (model<=0) break;
        struct Thing *c=create_thing_at_position_then_move_to_valid_and_add_light(&pos,TCls_Creature,model,game.neutral_player_num);
        if (!thing_exists(c)) break;
        init_creature_level(c,max(0,level-1));
        creature_control_get_from_thing(c)->party.original_objective=SH_FREED;
        ++m->freed;
    }
}

void world_sh_death(const struct Thing *t)
{
    if (t->owner!=PLAYER_GOOD || !world_endless_active() || !sh_new()) return;
    struct CreatureControl *cc=creature_control_get_from_thing(t);
    if (creature_control_invalid(cc) || cc->party.original_objective!=SH_AVATAR) return;
    int64_t x,y;
    sh_world(t,&x,&y);
    for (int k=0; k<op_state_count; k++)
    {
        struct OpState *st=&op_states[k];
        struct ShMission *m=&st->defence.mission;
        if (!m->avatar || m->resolved || llabs(x-m->ax)>8 || llabs(y-m->ay)>8) continue;
        const struct OpPlan *p=op_plan_of(st);
        if (p) sh_win(st,p,t);
        return;
    }
}

static void sh_depart(struct Thing *t, struct CreatureControl *cc, const struct OpPlan *p)
{
    int age=2*(cc->party.original_objective-SH_LEAVE);
    if (!age && game.play_gameturn%2)
    {
        set_start_state(t);
        set_creature_instance(t,CrInst_CELEBRATE_SHORT,0,NULL);
    }
    if (age==28 && game.play_gameturn%2)
    {
        MapSlabCoord sx,sy;
        if (world_engine_slab(p->x0+p->ex,p->y0+p->ey,&sx,&sy)) sh_walk(t,sx,sy);
    }
    if (age>=72)
    {
        if (age>=96)
        {
            delete_thing_structure(t,false);
            return;
        }
        if (!(age%8) && game.play_gameturn%2) create_effect(&t->mappos,TngEff_ImpSpangleWhite,game.neutral_player_num);
        t->rendering_flags=(t->rendering_flags & ~TRF_Transpar_Flags) | (age>83 ? TRF_Transpar_4 : TRF_Transpar_8);
        /* Shrink by the ratio of successive smoothstep samples. The saved
           phase is two turns wide, so update the scale on each turn. */
        int left=96-age-(game.play_gameturn%2);
        int now=left*left*(72-2*left);
        int before=(left+1)*(left+1)*(70-2*left);
        t->sprite_size=max(1,(int)t->sprite_size*now/before);
    }
    if (game.play_gameturn%2) cc->party.original_objective++;
}

/* Find the first closed door along a shortest route. Normal navigation
 * handles the open stretches. No attacks across walls or unbridged moats. */
/* Both sides use combat instances and cooldowns. Retain existing fights. */
TbBool world_sh_engage(struct Thing *c, struct Thing *target)
{
    if (!world_sh_freed(c) || !thing_is_creature(target) || target->owner!=PLAYER_GOOD) return false;
    const long range=get_2d_distance(&c->mappos,&target->mappos);
    if (range>8*COORD_PER_STL) return false;
    struct CreatureControl *def=creature_control_get_from_thing(target);
    CrAttackType attack=creature_can_have_combat_with_creature(c,target,range,1,0);
    if (!def->combat_flags && creature_will_attack_creature(target,c))
    {
        CrAttackType reply=creature_can_have_combat_with_creature(target,c,range,1,0);
        if (reply!=AttckT_Unset) set_creature_in_combat_to_the_death(target,c,reply);
    }
    return attack!=AttckT_Unset && creature_will_attack_creature(c,target) &&
        set_creature_in_combat_to_the_death(c,target,attack);
}

static void sh_advance(struct Thing *c, struct Thing *target, const struct OpPlan *p)
{
    int64_t x,y,tx,ty;
    sh_world(c,&x,&y);
    sh_world(target,&tx,&ty);
    if (!sh_contains(p,x,y) || !sh_contains(p,tx,ty)) return;
    struct CreatureControl *ctrl=creature_control_get_from_thing(c);
    if (ctrl->combat_flags || creature_is_being_unconscious(c) || thing_is_picked_up(c)) return;
    if (target->class_id==TCls_Creature && world_sh_engage(c,target)) return;
    int from=OPI(p,x-p->x0,y-p->y0), to=OPI(p,tx-p->x0,ty-p->y0);
    static int prev[SH_SIDE*SH_SIDE], queue[SH_SIDE*SH_SIDE];
    memset(prev,-1,p->n*p->n*sizeof(*prev));
    int n=1;
    queue[0]=prev[from]=from;
    for (int h=0; h<n && prev[to]<0; ++h)
        for (int j=0; j<4; ++j)
        {
            int xx=queue[h]%p->n+sh_dx[j], yy=queue[h]/p->n+sh_dy[j];
            if (!sh_in(p,xx,yy)) continue;
            int cell=sh_at(p,xx,yy);
            if (cell!=OpC_Door && cell!=OpC_Hall && cell!=OpC_Room && cell!=OpC_Floor &&
                cell!=OpC_Yard && cell!=OpC_Path && cell!=OpC_Heart && cell!=OpC_Causeway) continue;
            if (cell==OpC_Door)
            {
                MapSlabCoord dx,dy;
                if (!world_engine_slab(p->x0+xx,p->y0+yy,&dx,&dy)) continue;
                struct Thing *door=get_door_for_position(slab_subtile_center(dx),slab_subtile_center(dy));
                if (thing_exists(door) && (door->flags & TAF_ShSealed)) continue;
            }
            int k=OPI(p,xx,yy);
            if (prev[k]>=0) continue;
            prev[k]=queue[h];
            queue[n++]=k;
        }
    if (prev[to]<0)
    {
        // Live terrain may contain a player bridge or breach missing from the plan.
        if (setup_person_move_close_to_position(c,target->mappos.x.stl.num,target->mappos.y.stl.num,NavRtF_Default))
            c->continue_state=CrSt_CreatureDormant;
        return;
    }
    int dest=to;
    MapSlabCoord sx,sy;
    for (int k=to; k!=from; k=prev[k])
    {
        if (p->cell[k]!=OpC_Door) continue;
        if (!world_engine_slab(p->x0+k%p->n,p->y0+k/p->n,&sx,&sy)) return;
        struct Thing *d=get_door_for_position(slab_subtile_center(sx),slab_subtile_center(sy));
        if (!thing_exists(d)) continue;
        if (d->owner!=PLAYER_GOOD || (d->flags & TAF_ShSealed)) return;
        target=d;
        dest=prev[k];
    }
    if (get_2d_distance(&c->mappos,&target->mappos)<=COORD_PER_STL*2 ||
        (target->class_id==TCls_Door && dest==from))
    {
        struct CreatureControl *cc=creature_control_get_from_thing(c);
        if (target->class_id==TCls_Creature || cc->instance_id!=CrInst_NULL) return;
        set_start_state(c);
        set_creature_instance(c,CrInst_SWING_WEAPON_SWORD,0,NULL);
        apply_damage_to_thing(target,max(1,calculate_correct_creature_strength(c)),c->owner);
        return;
    }
    // A route across a large site may be longer than the engine will accept.
    // Retry progressively closer waypoints on that route, down to the next slab.
    for (int k=dest,step=0; k!=from; k=prev[k],step++)
        if ((step%6==0 || prev[k]==from) &&
            world_engine_slab(p->x0+k%p->n,p->y0+k/p->n,&sx,&sy) && sh_walk(c,sx,sy)) return;
}

static void sh_rescue_turn(void)
{
    const struct StructureList *list=get_list_for_thing_class(TCls_Creature);
    int limit=list->count+1;
    for (ThingIndex id=list->index; id && --limit>=0;)
    {
        struct Thing *c=thing_get(id);
        if (thing_is_invalid(c)) break;
        id=c->next_of_class;
        if (c->health<=0 || !world_sh_freed(c)) continue;
        struct CreatureControl *cc=creature_control_get_from_thing(c);
        if (cc->party.original_objective==SH_FREED && game.play_gameturn%8!=3) continue;
        int64_t x,y;
        sh_world(c,&x,&y);
        for (int k=0; k<op_state_count; ++k)
        {
            struct OpState *st=&op_states[k];
            struct ShMission *m=&st->defence.mission;
            if (!m->freed || llabs(x-st->cx)>SH_SIDE/2 || llabs(y-st->cy)>SH_SIDE/2) continue;
            const struct OpPlan *p=op_plan_of(st);
            if (!p || !sh_contains(p,x,y)) continue;
            if (m->resolved)
            {
                if (cc->party.original_objective==SH_FREED) cc->party.original_objective=SH_LEAVE;
                sh_depart(c,cc,p);
                break;
            }
            struct Thing *best=INVALID_THING;
            int distance=INT_MAX;
            for (int j=0; j<sh_ntargets; ++j)
            {
                struct Thing *t=thing_get(sh_targets[j]);
                if (!thing_exists(t) || !(t->flags & TAF_ShObjective) || (t->flags & TAF_ShSealed) ||
                    t->owner!=PLAYER_GOOD || t->health<=0) continue;
                int64_t xx,yy;
                sh_world(t,&xx,&yy);
                if (!sh_contains(p,xx,yy)) continue;
                int d=get_2d_distance(&c->mappos,&t->mappos);
                if (t->valuable.unusedparam==ShO_Altar && p->ritual) d+=1000000;
                if (t->valuable.unusedparam==ShO_Sword) d-=100000;
                if (d<distance) { best=t; distance=d; }
            }
            if (!thing_exists(best)) best=sh_heart(p);
            /* A Champion blocks the last objective until defeated. */
            TbBool champion=thing_exists(best) && (best->flags & TAF_ShSealed);
            if (champion) best=INVALID_THING;
            /* A nearby defender can interrupt the march. Otherwise pursue the
             * blocking boss, then the mission target, then the nearest hero. */
            int priority=thing_exists(best) ? 2 : 4;
            distance=INT_MAX;
            int steps=list->count+1;
            for (ThingIndex i=list->index; i && --steps>=0;)
            {
                struct Thing *t=thing_get(i);
                if (thing_is_invalid(t)) break;
                i=t->next_of_class;
                if (t->owner!=PLAYER_GOOD || t->health<=0 || creature_is_kept_in_custody(t) ||
                    creature_is_being_unconscious(t) || thing_is_picked_up(t)) continue;
                int64_t xx,yy;
                sh_world(t,&xx,&yy);
                if (!sh_contains(p,xx,yy)) continue;
                int d=get_2d_distance(&c->mappos,&t->mappos);
                const TbBool boss=(champion && (t->flags & TAF_ShCaptain)) ||
                    (m->avatar && creature_control_get_from_thing(t)->party.original_objective==SH_AVATAR);
                int rank=boss ? 1 : 3;
                if (d<4*COORD_PER_STL && (priority>0 || d<distance) &&
                    creature_can_navigate_to(c,&t->mappos,NavRtF_Default)) rank=0;
                if (rank<priority || (rank==priority && d<distance))
                {
                    best=t;
                    priority=rank;
                    distance=d;
                }
            }
            if (thing_exists(best)) sh_advance(c,best,p);
            break;
        }
    }
}


static TbBool sh_ring(const struct OpPlan *p, struct OpState *st, const ThingIndex *alive,
    MapSlabCoord sx, MapSlabCoord sy)
{
    struct ShDefence *d=&st->defence;
    struct ShMission *m=&d->mission;
    if (m->rang || !m->started) return false;
    if (!m->runner)
    {
        for (int i=0; i<d->count; ++i)
            if (alive[i] && d->post[i]==-1) { m->runner=i+1; break; }
    }
    if (!m->runner || m->runner>d->count || !alive[m->runner-1]) return false;
    struct Thing *runner=thing_get(alive[m->runner-1]);
    if (creature_control_get_from_thing(runner)->combat_flags) return false;
    if (subtile_slab(runner->mappos.x.stl.num)!=sx || subtile_slab(runner->mappos.y.stl.num)!=sy)
    {
        sh_walk(runner,sx,sy);
        return false;
    }
    m->rang=1;
    m->bell_turn=game.play_gameturn;
    create_effect(&runner->mappos,TngEff_RoomSparkeLarge,PLAYER_GOOD);
    for (int i=0; i<d->count; i++)
        if (alive[i] && d->post[i]!=-2 && !creature_control_get_from_thing(thing_get(alive[i]))->combat_flags)
            sh_walk(thing_get(alive[i]),sx,sy);
    for (int j=0; j<op_state_count; ++j)
    {
        struct OpState *other=&op_states[j];
        if (other!=st && !other->family && other->tier<ShT_COUNT &&
            llabs(other->cx-st->cx)+llabs(other->cy-st->cy)<=96)
            world_outpost_answer(other->rx,other->ry,d->last_upper);
    }
    if (!p->family) world_crusade_outpost_alarm(st->rx,st->ry,d->last_upper);
    return true;
}

static void sh_invoke(const struct OpPlan *p, struct OpState *st, struct Thing *altar, struct OpRng *rng)
{
    struct ShMission *m=&st->defence.mission;
    if (!m->started || m->avatar || m->blessed || m->resolved || !thing_exists(altar)) return;
    if (m->elapsed<SH_CHANT) m->elapsed+=8;
    if (m->elapsed<SH_CHANT) return;
    if (p->ritual)
    {
        if (m->invader>=PLAYERS_COUNT) return;
        struct WorldArmy army;
        world_threat_army(m->invader,&army);
        int sx=subtile_slab(altar->mappos.x.stl.num),sy=subtile_slab(altar->mappos.y.stl.num);
        int id=op_spawn_model(sx,sy,get_id(creature_desc,"AVATAR"),army.best+2,rng,true);
        if (!id) return;
        struct Thing *avatar = thing_get(id);
        creature_control_get_from_thing(avatar)->party.original_objective=SH_AVATAR;
        update_creature_health_to_max(avatar);
        m->avatar=1;
        m->ax=p->x0+p->hx;
        m->ay=p->y0+p->hy;
        m->hp[0]=0;
        altar->health=-1;
    }
    else m->blessed=1;
    create_effect(&altar->mappos,TngEff_BallPuffYellow,PLAYER_GOOD);
}

static int sh_mission(const struct OpPlan *p, struct OpState *st, const ThingIndex *alive, struct OpRng *rng,
    PlayerNumber intruder, TbBool *alarm)
{
    struct ShDefence *d=&st->defence;
    struct ShMission *m=&d->mission;
    if (!m->ready)
    {
        for (int i=0; i<p->goals; ++i) m->hp[i]=sh_full_health(p->goal[i].kind,p->tier);
        m->ready=1;
    }
    if (intruder!=PLAYER_NONE && !m->started)
    {
        m->started=1;
        m->invader=intruder;
    }
    int captain=sh_commander_slot(p);
    int leader=alive[captain] ? p->commander : 0;
    if (leader)
    {
        struct Thing *t=thing_get(alive[captain]);
        t->flags|=TAF_ShCaptain;
        if (leader==ShL_Champion && !creature_control_get_from_thing(t)->combat_flags)
        {
            MapSlabCoord sx,sy;
            if (world_engine_slab(p->x0+p->gx[0],p->y0+p->gy[0],&sx,&sy)) sh_walk(t,sx,sy);
        }
    }
    TbBool sealed=sh_count(p,m,ShO_Sword)>0;
    TbBool guarded=sealed || leader==ShL_Champion;
    sh_seals(p,sealed,guarded);
    for (int i=0; i<p->goals; ++i)
    {
        const struct ShGoal *a=&p->goal[i];
        MapSlabCoord x,y;
        if (!world_engine_slab(p->x0+a->x,p->y0+a->y,&x,&y)) continue;
        if (a->kind==ShO_Cage && !m->hp[i]) sh_release(m,x,y,d->last_upper);
        if (a->kind==ShO_Fountain && m->hp[i]) sh_fountain(m,x,y,leader);
        struct Thing *t=sh_materialise(a,p->tier,x,y,m->hp[i],a->kind==ShO_Fountain ? m->corrupted : 0);
        if (!thing_exists(t)) continue;
        if (a->kind==ShO_Bell && sh_ring(p,st,alive,x,y)) *alarm=true;
        if (a->kind==ShO_Altar)
        {
            if (p->ritual && guarded) t->flags|=TAF_ShSealed;
            else t->flags&=~TAF_ShSealed;
            sh_invoke(p,st,t,rng);
        }
    }
    return leader;
}
