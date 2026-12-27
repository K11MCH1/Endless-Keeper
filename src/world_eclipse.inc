/* Citadel of the Last Eclipse. The hero script owns PLAYER0 timers and the
 * usual PLAYER_GOOD objectives. Unused map player 2 stores the trial death
 * mask, three health caps, scaling mask and two cell lifts in SPS1. */
static int eclipse_boss(const struct Thing *t)
{
    if (eclipse_index < 0 || !t || t->class_id != TCls_Creature || t->owner != PLAYER_GOOD) return -1;
    const struct CreatureControl *cc = creature_control_get_from_thing(t);
    if (creature_control_invalid(cc)) return -1;
    const int slot = (int)cc->party.original_objective - (int)SH_TRIAL;
    return slot >= 0 && slot < 3 ? slot : -1;
}

static void eclipse_trial(struct Thing *boss, int slot, int32_t *flags)
{
    if (flags[0] & (1 << slot)) return;
    int32_t *cap = &flags[slot+1];
    int64_t team = 0;
    long strongest = 0;
    if (!(flags[4] & (1 << slot)))
    {
        const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
        ThingIndex id = list->index;
        for (uint32_t i=0; id && i<list->count; ++i)
        {
            const struct Thing *c = thing_get(id);
            if (thing_is_invalid(c)) break;
            id = c->next_of_class;
            if (c->health<=0 || !world_player_is_human(c->owner) || thing_is_picked_up(c) ||
                get_2d_distance(&c->mappos,&boss->mappos)>20*STL_PER_SLB*COORD_PER_STL) continue;
            const struct CreatureControl *cc = creature_control_get_from_thing(c);
            if (creature_control_invalid(cc)) continue;
            team += cc->max_health;
            strongest = max(strongest,cc->max_health);
        }
        if (team || boss->health < *cap)
        {
            if (team && boss->health >= *cap) *cap = 0;
            flags[4] |= 1 << slot;
        }
    }
    *cap = world_boss_prepare_guard(boss,team,strongest,*cap);
}

/* A disguised rock wall is never a diggable shortcut. Only release the
 * prisoners once the slab actually clears. Use SPW1's saved extra count. */
static void eclipse_cell(struct SpState *st, const struct SpPiece *p, struct SpHeroState *hs, int side)
{
    MapSlabCoord x,y,cx,cy;
    const int u = side ? 203 : 97;
    if (!world_engine_slab(st->x0+u,st->y0+258,&x,&y) ||
        !world_engine_slab(st->x0+u,st->y0+251,&cx,&cy)) return;
    for (int i=0; i<p->nhgoals; i++)
    {
        if (p->hgoals[i].group != 6+side) continue;
        int32_t *step = &st->run->flags[2][5+side];
        struct SlabMap *slb = get_slabmap_block(x,y);
        if (slb->kind == SlbT_ROCK)
        {
            if (!hs->hp[i] && *step<5) ++*step;
            if (*step<5)
            {
                slb->health = ARCHIVE_WALL_HEALTH + *step;
                return;
            }
            const MapSubtlCoord a=slab_subtile_center(x), b=slab_subtile_center(y);
            place_slab_type_on_map(SlbT_CLAIMED,a,b,PLAYER_GOOD,0);
            update_blocks_in_area(a-2,b-2,a+2,b+2);
        }
        if (!hs->hp[i] && *step==5)
            sp_hero_cage_release(hs,i,cx,cy,world_circles_level_at_slab(cx,cy,5,"Eclipse prisoners"));
        return;
    }
}

static void eclipse_help(struct Thing *c)
{
    struct CreatureControl *cc = creature_control_get_from_thing(c);
    if (cc->combat_flags || creature_is_being_unconscious(c) || thing_is_picked_up(c)) return;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    ThingIndex id = list->index;
    struct Thing *best = NULL;
    long nearest = 45*STL_PER_SLB*COORD_PER_STL;
    for (uint32_t i=0; id && i<list->count; ++i)
    {
        struct Thing *t = thing_get(id);
        if (thing_is_invalid(t)) break;
        id = t->next_of_class;
        if (t->owner!=PLAYER_GOOD || t->health<=0 || creature_is_being_unconscious(t) ||
            creature_is_kept_in_custody(t) || thing_is_picked_up(t)) continue;
        const long d = get_2d_distance(&t->mappos,&c->mappos);
        if (d < nearest && creature_can_navigate_to(c,&t->mappos,NavRtF_Default))
        {
            nearest = d;
            best = t;
        }
    }
    if (best && !world_sh_engage(c,best) && setup_person_move_to_coord(c,&best->mappos,NavRtF_Default))
        c->continue_state = CrSt_CreatureDormant;
}

static void eclipse_turn(struct SpState *st, const struct SpPiece *p, struct SpHeroState *hs)
{
    lion_room(st);
    for (int gate=0; gate<2; ++gate)
    {
        int32_t *step = &st->run->flags[3][gate];
        if (*step > 0 && *step <= EclipseLiftSteps) ++*step;
    }
    for (int side=0;side<2;++side)
    {
        eclipse_cell(st,p,hs,side);
        MapSlabCoord x,y;
        if (!world_engine_slab(st->x0+(side?218:188),st->y0+(side?204:216),&x,&y)) continue;
        struct Thing *door = get_door_for_position(slab_subtile_center(x),slab_subtile_center(y));
        if (thing_exists(door) && !door->door.is_locked && !world_player_is_human(door->owner))
            lock_door(door);
    }
    world_seek_lecterns(st->x0,st->y0);
    const PlayerNumber jailer = sp_keeper_player(st,p,0);
    if (jailer>=0 && (!players_are_enemies(jailer,PLAYER_GOOD) || !players_are_enemies(PLAYER_GOOD,jailer)))
    {
        set_ally_with_player(jailer,PLAYER_GOOD,false);
        set_ally_with_player(PLAYER_GOOD,jailer,false);
    }
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    ThingIndex id = list->index;
    for (uint32_t i=0; id && i<list->count; ++i)
    {
        struct Thing *t = thing_get(id);
        if (thing_is_invalid(t)) break;
        id=t->next_of_class;
        if (t->health<=0) continue;
        const int slot=eclipse_boss(t);
        if (slot>=0) eclipse_trial(t,slot,st->run->flags[2]);
        if (t->owner==game.neutral_player_num && !(game.play_gameturn%16) && world_sh_freed(t))
        {
            int64_t x,y;
            world_slab_to_world(subtile_slab(t->mappos.x.stl.num),subtile_slab(t->mappos.y.stl.num),&x,&y);
            if (x>=st->x0 && x<st->x0+300 && y>=st->y0 && y<st->y0+300) eclipse_help(t);
        }
    }
}
