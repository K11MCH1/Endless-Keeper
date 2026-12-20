/* Treat the same objects, shelves and clues the player can see. The
 * layout generator, solution coordinate and dormant state are never
 * queried. Try at most one interaction per thought, with an empty hand. */
enum { PuzzleStatue=1, PuzzleBowl, PuzzleLibrary };
static struct Puzzle *puzzle_at(struct Plan *a,int kind,int64_t x,int64_t y,TbBool create)
{
    struct Puzzle *slot=&a->puzzle[0];
    for (int i=0;i<8;++i)
    {
        struct Puzzle *v=&a->puzzle[i];
        if (v->kind==kind && v->x==x && v->y==y) return v;
        if (v->seen<slot->seen) slot=v;
    }
    if (!create) return NULL;
    *slot=(struct Puzzle){.x=x,.y=y,.kind=kind,.seen=game.play_gameturn};
    return slot;
}

static TbBool puzzle_near(const struct Situation *b,int x,int y,int64_t *wx,int64_t *wy)
{
    if (!seen(b->p,x,y)) return false;
    world_slab_to_world(x,y,wx,wy);
    const int reach=b->reach;
    return max(llabs(*wx-b->hx),llabs(*wy-b->hy))<=reach && !world_apart_slab(*wx,*wy);
}

static TbBool statue_solved(struct Situation *b,const struct Thing *t)
{
    int64_t x,y;
    world_slab_to_world(subtile_slab(t->mappos.x.stl.num),subtile_slab(t->mappos.y.stl.num),&x,&y);
    const struct Puzzle *v=puzzle_at(b->a,PuzzleStatue,x,y,false);
    return v && v->step;
}

/* The mask belongs to this Keeper, whether they or Assist cast it.
 * Outside that mask disguised earth looks just like the stone beside
 * it. Remember the revealed entrance, never the shape of the vault. */
static void survey_sight(struct Situation *b,const struct Thing *marker)
{
    const struct Dungeon *d=b->d;
    const struct Thing *eye=thing_get(d->sight_casted_thing_idx);
    if (!thing_exists(eye) || eye->class_id!=TCls_Object || eye->model!=ObjMdl_PowerSight ||
        eye->owner!=b->p || b->mode==KaiA_Move) return;
    /* Use the same entrance marker and the slowest sector of the
     * expanding ring as vault_frame. Explored flags outlast the glow. */
    const int age=game.play_gameturn-d->sight_casted_gameturn;
    const int data=marker->valuable.gold_stored,turn=data&3;
    if (age<8 || (data>>4)) return;
    const int x=subtile_slab(marker->mappos.x.stl.num)+vault_dx(turn,1,0);
    const int y=subtile_slab(marker->mappos.y.stl.num)+vault_dy(turn,1,0);
    const int sx=slab_subtile_center(x),sy=slab_subtile_center(y);
    if (!world_slab_loaded(x,y) || !power_sight_explored(sx,sy,b->p) ||
        !vault_dirt(get_slabmap_block(x,y)->kind)) return;
    const int radius=power_sight_radius(b->p,d->sight_casted_power_level,age);
    const int swept=power_sight_radius(b->p,d->sight_casted_power_level,age-7);
    const int r=min(radius,swept);
    const int64_t dx=subtile_coord_center(sx)-eye->mappos.x.val;
    const int64_t dy=subtile_coord_center(sy)-eye->mappos.y.val;
    if (dx*dx+dy*dy>=(int64_t)r*r) return;
    int64_t wx,wy;
    world_slab_to_world(x,y,&wx,&wy);
    if (!world_apart_slab(wx,wy)) remember(b,wx,wy,Passage,0,4);
}

/* A paid look at the nearest anonymous expedition mark. Do not
 * interrupt a player's eye, force a chunk load or cast at an
 * unrevealed generator coordinate. The mark's type is private. */
static TbBool scout_mark(struct Situation *b)
{
    const PlayerNumber p=b->p;
    const struct Dungeon *d=b->d;
    if (d->sight_casted_thing_idx>0 || game.play_gameturn<b->s->next_sight ||
        !is_power_available(p,PwrK_SIGHT))
        return false;
    MapSlabCoord sx=0,sy=0;
    int best=b->reach+1;
    for (int i=0;i<WORLD_EXPEDITION_MARKS;++i)
    {
        const struct WorldExpeditionMark *m=&game.world_expedition_mark[p][i];
        MapSlabCoord x,y;
        if (!m->used || world_apart_slab(m->x,m->y) || !world_engine_slab(m->x,m->y,&x,&y) || seen(p,x,y)) continue;
        const int64_t distance=max(llabs(m->x-b->hx),llabs(m->y-b->hy));
        if (distance>=best) continue;
        best=(int)distance;
        sx=x; sy=y;
    }
    const TbBool mark=best<=b->reach;
    if (!mark)
    {
        /* A frontier is chosen from the ends of our own roads. The
         * expedition and the eye do not need to scout the same spot. */
        if (!b->a->target || d->num_active_diggers<6) return false;
        const struct Site *m=&b->a->site[b->a->target-1];
        if (m->kind!=Scout || !world_engine_slab(m->x,m->y,&sx,&sy) || seen(p,sx,sy)) return false;
        for (int i=0;i<WORLD_EXPEDITIONS_MAX;++i)
            if (game.world_expedition[p][i].used) return false;
    }
    const MapSubtlCoord x=slab_subtile_center(sx),y=slab_subtile_center(sy);
    /* A basic eye stops before the second slab. At a clue, buy the
     * smallest charge that covers a two-slab search in every direction.
     * Radius upgrades can reduce the cost. */
    int level=0;
    while (mark && level<POWER_MAX_LEVEL &&
        power_sight_radius(p,level,96)<2*STL_PER_SLB*COORD_PER_STL+COORD_PER_STL/2) ++level;
    if (d->total_money_owned-compute_power_price(p,PwrK_SIGHT,level)<2*b->reserve ||
        !can_cast_power_at_xy(p,PwrK_SIGHT,x,y,PwCast_None) ||
        magic_use_available_power_on_subtile(p,PwrK_SIGHT,level,x,y,PwCast_None,PwMod_Default)!=Lb_SUCCESS) return false;
    b->s->next_sight=game.play_gameturn+2*Minute;
    SYNCLOG("Assist player %d scouts %s with Sight of Evil",(int)p,mark ? "an Expedition mark" : "the frontier");
    return true;
}

static void inspect_vaults(struct Situation *b)
{
    const PlayerNumber p=b->p;
    if (b->mode==KaiA_Move || b->a->committed || b->s->phase!=AsExpand || b->urgent ||
        !power_hand_is_empty(get_player(p))) return;
    const int puzzles=policy(b->a,b->mode,Puzzles);
    if (puzzles==Manual) return;
    for (int i=0; i<Sites; ++i)
    {
        const struct Site *m=&b->a->site[i];
        if (m->kind!=Passage && m->kind!=Wards) continue;
        snprintf(b->s->tip[Puzzles],128,"%s at (%ld,%ld).",m->kind==Passage ?
            "Investigate the revealed passage" : "Destroy both garnet wards",(long)m->x,(long)m->y);
        break;
    }
    if (b->mode==KaiA_Aggressive || puzzles==Suggest)
    {
        if (b->mode==KaiA_Aggressive && puzzles==Auto && scout_mark(b)) return;
        int guard=0;
        for (ThingIndex i=get_list_for_thing_class(TCls_Object)->index; i && guard++<THINGS_COUNT;)
        {
            struct Thing *t=thing_get(i);
            if (thing_is_invalid(t)) break;
            i=t->next_of_class;
            int kind=vault_object(t,VoStatue) ? PuzzleStatue : vault_object(t,VoCold) ? PuzzleBowl : 0;
            if (!kind || thing_is_picked_up(t) || !thing_revealed(t,p)) continue;
            const int sx=t->mappos.x.stl.num,sy=t->mappos.y.stl.num;
            int64_t x,y;
            if (!puzzle_near(b,subtile_slab(sx),subtile_slab(sy),&x,&y)) continue;
            struct Puzzle *v=puzzle_at(b->a,kind,x,y,false);
            if (v && v->step) continue;
            snprintf(b->s->tip[Puzzles],128,"%s at (%ld,%ld).",kind==PuzzleStatue ?
                "Slap the visible statue" : "Light the brazier with Lightning",(long)x,(long)y);
            if (puzzles!=Auto) return;
            if (kind==PuzzleStatue)
            {
                if (!object_is_slappable_by_player(t,p)) continue;
                if (slap_object(t)) SYNCLOG("Assist player %d activated a visible statue",(int)p);
            }
            else
            {
                const PowerKind spell=PwrK_LIGHTNING;
                if (!is_power_available(p,spell) || !can_cast_power_at_xy(p,spell,sx,sy,0) ||
                    b->d->total_money_owned-compute_power_price(p,spell,0)<b->reserve) continue;
                if (magic_use_available_power_on_subtile(p,spell,0,sx,sy,PwCast_None,PwMod_Default)!=Lb_SUCCESS)
                    continue;
                SYNCLOG("Assist player %d lit a visible brazier with Lightning",(int)p);
            }
            puzzle_at(b->a,kind,x,y,true)->step=1;
            return;
        }
    }
    if (policy(b->a,b->mode,Books)!=Auto || puzzles!=Auto) return;
    for (struct Room *r=start_rooms; r<end_rooms; ++r)
    {
        if (!room_exists(r) || r->owner!=game.neutral_player_num || r->kind!=RoK_LIBRARY) continue;
        const int cx=subtile_slab(r->central_stl_x),cy=subtile_slab(r->central_stl_y);
        int64_t x,y;
        if (!puzzle_near(b,cx,cy,&x,&y)) continue;
        struct Puzzle *v=puzzle_at(b->a,PuzzleLibrary,x,y,true);
        if (v->step>=9) continue;
        int sx=cx+v->step%3-1,sy=cy+v->step/3-1;
        if (!seen(p,sx,sy)) continue;
        ++v->step;
        const struct SlabMap *s=get_slabmap_block(sx,sy);
        if (s->kind!=SlbT_LIBRARY || slabmap_owner(s)!=game.neutral_player_num) continue;
        if (vault_shelf(p,slab_subtile_center(sx),slab_subtile_center(sy)))
        {
            v->step=9;
            SYNCLOG("Assist player %d opened a Library passage",(int)p);
        }
        return;
    }
}
