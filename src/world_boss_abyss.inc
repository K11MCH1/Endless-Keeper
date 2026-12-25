/* Blackglass Citadel. Relative coordinates are those of the Unearth map.
 * Keep encounter state in WbBattle so an interrupted assault can resume. */
#include "world_boss_keep.inc"

static struct Coord3d wb_keep_pos(int x, int y)
{
    struct Coord3d pos = {0};
    pos.x.val = subtile_coord_center(slab_subtile_center(x));
    pos.y.val = subtile_coord_center(slab_subtile_center(y));
    pos.z.val = get_floor_height_at(&pos);
    return pos;
}

TbBool world_boss_is_throne(const struct Thing *thing)
{
    return wb.chair.index && thing->index==wb.chair.index && thing->creation_turn==wb.chair.born &&
        thing->class_id==TCls_Object && thing->model==get_id(object_desc,"LAIR_VAMPIRE_LORD");
}

/* The empty throne occupies one slab flush against the north wall. */
static const struct Thing *wb_empty_throne(void)
{
    if (!wb.chair.index || !WB_BLACKGLASS || !world_mode_active())
        return NULL;
    const struct Thing *chair=thing_get(wb.chair.index);
    return thing_exists(chair) && world_boss_is_throne(chair) ? chair : NULL;
}

TbBool world_boss_throne_at(int x, int y)
{
    const struct Thing *chair=wb_empty_throne();
    return chair && abs(x-chair->mappos.x.stl.num)<=1 && abs(y-chair->mappos.y.stl.num)<=1;
}

TbBool world_boss_throne_blocks(const struct Thing *thing, const struct Coord3d *pos)
{
    const struct Thing *chair=wb_empty_throne();
    if (!chair) return false;
    const int extent=(COORD_PER_SLB+thing->clipbox_size_xy)/2;
    return abs(pos->x.val-chair->mappos.x.val)<extent && abs(pos->y.val-chair->mappos.y.val)<extent;
}

static void wb_throne_navigation(const struct Coord3d *at)
{
    const int x=at->x.stl.num, y=at->y.stl.num;
    update_navigation_triangulation(x-1,y-1,x+1,y+1);
}

static void wb_keep_clear(void)
{
    if (wb.chair.index)
    {
        struct Thing *chair=thing_get(wb.chair.index);
        if (thing_exists(chair) && world_boss_is_throne(chair))
        {
            struct Coord3d at=chair->mappos;
            delete_thing_structure(chair,0);
            wb_throne_navigation(&at);
        }
        wb.chair=(struct WbMark){0};
    }
    for (ThingIndex i = get_list_for_thing_class(TCls_Door)->index; i; )
    {
        struct Thing *t = thing_get(i);
        if (!thing_exists(t))
            break;
        i = t->next_of_class;
        if (world_apart_thing(t) && t->owner==PLAYER_GOOD)
        {
            t->flags &= ~TAF_Sealed;
            destroy_door(t);
        }
    }
}

/* Motion advances by at most one subtile. Test the whole 3x3 seal,
 * including flying units and missiles that ignore ordinary doors. */
TbBool world_boss_seal_at(const struct Coord3d *at)
{
    if (!WB_BLACKGLASS || game.world_boss_phase!=WBP_Fight || !world_mode_active())
        return false;
    const int x=at->x.stl.num, y=at->y.stl.num;
    if (!world_apart_engine_slab(subtile_slab(x),subtile_slab(y)))
        return false;
    const struct Thing *door=get_door_for_position(x,y);
    return thing_exists(door) && undead_sealed(door);
}

static TbBool wb_keep_build(int x1,int y1)
{
    for (int j=0; j<73; ++j)
        for (int i=0; i<39; ++i)
        {
            const int x=x1+i, y=y1+j;
            const char c=wb_keep[j][i];
            const SlabKind kind = c==' ' ? SlbT_ROCK : c=='#' ? SlbT_WALLDRAPE : c=='T' ? SlbT_WALLTORCH :
                c=='~' || c=='o' ? SlbT_WATER : SlbT_CLAIMED;
            const int pack = c==' ' ? 1 : c=='o' ? 20 : c==':' || c=='#' || c=='T' ? 13 : 11;
            struct SlabMap *slb = get_slabmap_block(x,y);
            if (slabmap_block_invalid(slb))
                return false;
            *slab_ext_ptr(get_slab_number(x,y)) = *slab_ext_initial_ptr(get_slab_number(x,y)) = pack;
            const PlayerNumber owner = kind==SlbT_ROCK || kind==SlbT_WATER ? game.neutral_player_num : PLAYER_GOOD;
            slb->kind = alter_rock_style(kind, x, y, owner);
            set_slab_owner(x, y, owner);
        }
    for (int j=0; j<73; ++j)
        for (int i=0; i<39; ++i)
        {
            const int x=x1+i, y=y1+j;
            struct SlabMap *slb = get_slabmap_block(x,y);
            place_single_slab_type_on_map(slb->kind, x, y, slabmap_owner(slb));
        }
    panel_map_update(slab_subtile(x1, 0), slab_subtile(y1, 0), 39 * STL_PER_SLB, 73 * STL_PER_SLB);
    update_blocks_in_area(slab_subtile(x1 - 1, 0), slab_subtile(y1 - 1, 0),
        slab_subtile(x1 + 39, 2), slab_subtile(y1 + 73, 2));
    for (int j=0; j<73; ++j)
        for (int i=0; i<39; ++i)
        {
            const int x=x1+i, y=y1+j;
            const char c=wb_keep[j][i];
            if (c=='D' || c=='H')
            {
                struct Coord3d pos = wb_keep_pos(x,y);
                struct Thing *door = create_door(&pos,4,c=='H',PLAYER_GOOD,true);
                if (!thing_exists(door))
                    return false;
                door->flags |= TAF_Sealed;
                /* create_door built the ordinary enemy-door route before
                 * the seal was set. Invalidate that route immediately. */
                const int sx=pos.x.stl.num,sy=pos.y.stl.num;
                update_navigation_triangulation(sx-1,sy-1,sx+2,sy+2);
            }
            else if (c=='S' || c=='s')
                wb_furnish("TEMPLE_STATUE",x,y);
            else if ((c=='.' || c==':') && i%5==4 && j%5==2)
                wb_furnish("CANDLESTCK",x,y);
        }
    return true;
}

static struct Thing *wb_marked(struct WbMark mark)
{
    struct Thing *t = thing_get(mark.index);
    if (!mark.index || !thing_exists(t) || t->creation_turn != mark.born || t->health <= 0 ||
        (t->class_id == TCls_Creature && (creature_is_dying(t) || creature_is_being_unconscious(t))))
        return INVALID_THING;
    return t;
}

static struct WbMark wb_guard(const char *name, int x, int y, int level, int hp_factor)
{
    struct Coord3d pos = wb_keep_pos(x,y);
    const long model = get_id(creature_desc,name);
    struct Thing *t = model > 0 ? create_thing_at_position_then_move_to_valid_and_add_light(&pos,TCls_Creature,model,PLAYER_GOOD) : INVALID_THING;
    if (!thing_exists(t))
        return (struct WbMark){0};
    init_creature_level(t,level-1);
    struct CreatureControl *ctrl = creature_control_get_from_thing(t);
    ctrl->max_health *= hp_factor;
    t->health = ctrl->max_health;
    set_start_state(t);
    return (struct WbMark){t->creation_turn,t->index};
}

static struct WbMark wb_mid_guard(const char *name, int x, int y, int level)
{
    struct WbMark mark=wb_guard(name,x,y,level,4);
    struct Thing *t=wb_marked(mark);
    if (thing_exists(t))
        t->sprite_size=game.conf.crtr_conf.sprite_size*WB_SIZE_PERCENT/200;
    return mark;
}

static struct WbMark wb_eye(int x,int y,TbBool shield)
{
    struct Coord3d pos = wb_keep_pos(x,y);
    const long model = get_id(object_desc,"SCAVENGE_EYE");
    struct Thing *t = model > 0 ? create_object(&pos,model,PLAYER_GOOD,-1) : INVALID_THING;
    if (!thing_exists(t))
        return (struct WbMark){0};
    t->flags |= TAF_Eyestalk | (shield ? TAF_HeartShield : 0);
    /* Persistent castle eyes use this slot for the ward plan index.
     * Arena eyes instead carry their full HP to the renderer and joined players. */
    t->valuable.unusedparam = 2000;
    t->health = t->valuable.unusedparam;
    t->solid_size_xy = t->clipbox_size_xy = 176;
    t->solid_size_z = t->clipbox_size_z = 384;
    set_thing_animation(t,130,128);
    return (struct WbMark){t->creation_turn,t->index};
}

static const int wb_gate_count[] = {2,4,4,1,2,2};
static const char *const wb_goals[] = {"Destroy the southern Eyestalks","Destroy the courtyard Eyestalks",
    "Defeat the guardians","Destroy the central Eyestalk","Defeat the Skeletons","Defeat the Zombies"};

/* Guards are placed before the assault. Stage changes only select the
 * existing objective creatures and wake the room. The first entries of
 * each guardian room are its objectives, in the order used below. */
static TbBool wb_stock_room(int stage, int x, int y, int level)
{
    struct WbRoom *room=&wb.rooms[stage];
    const int guard=wb.wave_level, elite=max(1,level*3/4);
    if (room->count || stage==3)
        return true;
    if (stage==WB_THRONE)
    {
        for (int i=0;i<4;++i)
        {
            room->guards[room->count++]=wb_guard("VAMPIRE",x+((i&1)?22:16),y+((i&2)?8:5),guard,1);
            room->guards[room->count++]=wb_guard(i<2?"GHOST":"ZOMBIE",x+((i&1)?21:17),y+((i&2)?9:4),guard,1);
            room->guards[room->count++]=wb_guard(i<2?"ZOMBIE":"GHOST",x+((i&1)?24:14),y+((i&2)?7:5),guard,1);
        }
    }
    else if (stage<2)
    {
        for (int i=0;i<wb_gate_count[stage];++i)
        {
            const int d=i&1 ? 1 : -1;
            const int ex=x+19+d*(stage?13:10), ey=y+(stage?(i<2?46:30):57);
            room->guards[room->count++]=wb_guard("SKELETON",ex-5*d,ey,guard,1);
            room->guards[room->count++]=wb_guard("GHOST",ex-5*d,ey+(i<2?1:-1),guard,1);
            room->guards[room->count++]=wb_guard(stage?"ZOMBIE":"SKELETON",ex-2*d,ey,guard,1);
            room->guards[room->count++]=wb_guard(stage?"VAMPIRE":"ZOMBIE",ex+d,ey,guard,1);
            room->guards[room->count++]=wb_guard(stage?"SKELETON":"VAMPIRE",ex-d,ey+1,guard,1);
        }
    }
    else if (stage==2)
    {
        for (int i=0;i<4;++i)
        {
            const int d=i&1 ? 1 : -1;
            room->guards[room->count++]=wb_guard(i<2?"ZOMBIE":"SKELETON",x+19+2*d,y+(i<2?40:36),elite,2);
            room->guards[room->count++]=wb_guard(i<2?"GHOST":"VAMPIRE",x+19+4*d,y+(i<2?39:37),elite,2);
        }
        for (int d=-1;d<=1;d+=2)
            room->guards[room->count++]=wb_guard("ZOMBIE",x+19+3*d,y+38,guard,1);
    }
    else
    {
        const int row=y+(stage==4?21:15);
        for (int d=-1;d<=1;d+=2)
        {
            room->guards[room->count++]=wb_mid_guard(stage==4?"SKELETON":"ZOMBIE",x+19+2*d,row,level);
        }
        for (int d=-1;d<=1;++d)
            room->guards[room->count++]=wb_guard(stage==4?"GHOST":"VAMPIRE",x+19+3*d,row+1,guard,1);
    }
    for (int i=0;i<room->count;++i)
        if (!room->guards[i].index)
            return false;
    return true;
}

static TbBool wb_keep_stage(int stage,struct Thing *boss)
{
    MapSlabCoord x,y,x2,y2;
    if (!wb_engine_box(&x,&y,&x2,&y2))
        return false;
    struct WbAbyss *a = &wb.abyss;
    a->stage = stage;
    memset(a->targets,0,sizeof(a->targets));
    memset(wb.extra_guardians,0,sizeof(wb.extra_guardians));
    const int level = creature_control_get_from_thing(boss)->exp_level+1;
    wb.wave_level = level/2+3;
    /* An older save may still need to populate the remaining rooms. */
    for (int room=stage;room<=WB_THRONE;++room)
        if (!wb_stock_room(room,x,y,level))
            return false;
    SYNCLOG("Blackglass: stage %d at turn %lu, Lord %d, vampires %d",stage,(unsigned long)game.play_gameturn,level,wb.wave_level);
    if (stage==WB_THRONE)
        return true;
    if (stage==2)
    {
        a->shrine=wb_eye(x+19,y+38,true);
        if (!a->shrine.index)
            return false;
    }
    for (int i=0;i<wb_gate_count[stage];++i)
    {
        if (stage<2)
        {
            const int d=i&1 ? 1 : -1;
            a->targets[i]=wb_eye(x+19+d*(stage?13:10),y+(stage?(i<2?46:30):57),false);
        }
        else if (stage==2)
        {
            a->targets[i]=wb.rooms[stage].guards[2*i];
            wb.extra_guardians[i]=wb.rooms[stage].guards[2*i+1];
        }
        else if (stage==3)
        {
            struct Thing *eye=wb_marked(a->shrine);
            if (!thing_exists(eye))
                return false;
            eye->flags &= ~TAF_HeartShield;
            create_effect(&eye->mappos,TngEff_RoomSparkeMedium,PLAYER_GOOD);
            a->targets[i]=a->shrine;
        }
        else
            a->targets[i]=wb.rooms[stage].guards[i];
        if (!a->targets[i].index)
            return false;
    }
    return true;
}

static TbBool wb_in_throne_room(const struct Thing *t,int x,int y)
{
    int dx=subtile_slab(t->mappos.x.stl.num)-x, dy=subtile_slab(t->mappos.y.stl.num)-y;
    return dx>=0 && dx<39 && dy>=2 && dy<=10 && (wb_keep[dy][dx]=='.' || wb_keep[dy][dx]==':');
}

static int wb_objectives(struct Thing **out)
{
    int n=0;
    if (wb.abyss.stage==WB_THRONE)
    {
        const struct WbRoom *room=&wb.rooms[WB_THRONE];
        for (int i=0;i<room->count && i<WB_ROOM_CAPACITY;++i)
        {
            struct Thing *t=wb_marked(room->guards[i]);
            if (thing_exists(t) && t->class_id==TCls_Creature && t->owner==PLAYER_GOOD)
                out[n++]=t;
        }
        /* A pursuer from another room can still be fighting in here. */
        MapSlabCoord x,y,x2,y2;
        if (!n && wb_engine_box(&x,&y,&x2,&y2))
        {
            for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index; i && n<WB_ROOM_CAPACITY;)
            {
                struct Thing *t=thing_get(i);
                if (!thing_exists(t)) break;
                i=t->next_of_class;
                if (t->index!=wb_boss_idx && t->owner==PLAYER_GOOD && wb_in_throne_room(t,x,y) &&
                    !creature_is_dying(t) && !creature_is_being_unconscious(t) && !thing_is_picked_up(t))
                    out[n++]=t;
            }
        }
        return n;
    }
    for (int i=0; i<4; ++i)
    {
        struct Thing *t=wb_marked(wb.abyss.targets[i]);
        if (thing_exists(t))
            out[n++]=t;
        if (wb.abyss.stage==2)
        {
            t=wb_marked(wb.extra_guardians[i]);
            if (thing_exists(t))
                out[n++]=t;
        }
    }
    return n;
}

/* Each set of gates leads to a single room. Release every seal in
 * the set, but a single physical breach is enough to enter. */
static const int wb_gates[][3]={{0,19,51},{1,19,44},{1,13,38},{1,25,38},{1,19,32},{3,19,25},{4,19,18},{5,19,11}};

static struct Thing *wb_gate_at(int i, int x, int y)
{
    return get_door_for_position(slab_subtile_center(x+wb_gates[i][1]),slab_subtile_center(y+wb_gates[i][2]));
}

/* Pick a nearby unshielded entrance. Do not send the expedition to
 * another gate once a passage into this room is open. */
static struct Thing *wb_breach_target(const struct Thing *t)
{
    MapSlabCoord x,y,x2,y2;
    if (!wb_engine_box(&x,&y,&x2,&y2))
        return INVALID_THING;
    struct Thing *best=INVALID_THING;
    long distance=LONG_MAX;
    for (int i=0;i<8;++i)
    {
        if (wb_gates[i][0]!=wb.abyss.stage)
            continue;
        struct Thing *door=wb_gate_at(i,x,y);
        if (!thing_exists(door) || undead_sealed(door))
            return INVALID_THING;
        /* With no fighter, report the gate closest to falling on the HUD. */
        long dist=t ? get_2d_distance(&t->mappos,&door->mappos) : door->health;
        if (dist<distance)
        {
            best=door;
            distance=dist;
        }
    }
    return best;
}

static void wb_keep_drive(struct Thing *t,int k)
{
    struct Thing *live[WB_ROOM_CAPACITY];
    int n=wb_objectives(live);
    if (!n && wb.abyss.stage==WB_THRONE)
    {
        /* Ranged teams may finish the guards from outside the room. */
        MapSlabCoord x,y,x2,y2;
        if (wb_engine_box(&x,&y,&x2,&y2))
        {
            struct Coord3d goal=wb_keep_pos(x+19,y+8);
            if (setup_person_move_to_coord(t,&goal,NavRtF_Default))
                t->continue_state=CrSt_CreatureDoingNothing;
        }
        return;
    }
    struct Thing *target=n ? live[k%n] : wb_breach_target(t);
    if (!thing_exists(target))
        return;
    const int stage=wb.abyss.stage;
    if (stage<2)
    {
        /* Keep each flank together. Reassign to the closest remaining
         * room only when its Eyestalk falls, never to a sealed gate. */
        long best=LONG_MAX;
        for (int i=0;i<n;++i)
        {
            long dist=get_2d_distance(&t->mappos,&live[i]->mappos);
            if (dist<best)
            {
                best=dist;
                target=live[i];
            }
        }
    }
    struct Coord3d goal=target->mappos;
    if (target->class_id==TCls_Door)
    {
        /* Give the normal combat code the actual door. Approach from
         * outside so an automatic Teleport cannot land inside the gate. */
        const long dist=get_combat_distance(t,target);
        if (dist<=2*WB_SLAB && (dist<=WB_SLAB || creature_can_see_combat_path(t,target,dist)) &&
            set_creature_door_combat(t,target))
            return;
        MapSlabCoord x,y,x2,y2;
        if (!wb_engine_box(&x,&y,&x2,&y2))
            return;
        int dx=subtile_slab(goal.x.stl.num)-x,dy=subtile_slab(goal.y.stl.num)-y;
        if (dx!=19)
            dx+=dx<19 ? -1 : 1;
        else
            dy+=dy==32 ? -1 : 1;
        goal=wb_keep_pos(x+dx,y+dy);
    }
    else if (undead_eye(target))
    {
        const long dist=get_2d_distance(&t->mappos,&goal);
        if (dist<=2*WB_SLAB && creature_can_have_combat_with_object(t,target,dist,1,0)!=AttckT_Unset &&
            set_creature_object_combat(t,target))
            return;
        /* Aim inside the open entrance first, not into the solid eye.
         * Northern routes go up the side aisles, clear of the four seals. */
        if (stage<2 && dist>3*WB_SLAB)
        {
            MapSlabCoord x,y,x2,y2;
            if (!wb_engine_box(&x,&y,&x2,&y2))
                return;
            const int ex=subtile_slab(goal.x.stl.num)-x, ey=subtile_slab(goal.y.stl.num)-y;
            const int sx=subtile_slab(t->mappos.x.stl.num)-x, sy=subtile_slab(t->mappos.y.stl.num)-y;
            const int d=ex<19 ? -1 : 1;
            if (stage==1 && ey==30 && sy>=44 && (sx-19)*d<7)
                goal=wb_keep_pos(x+19+8*d,y+47);
            else
                goal=wb_keep_pos(x+ex-2*d,y+ey);
        }
    }
    const struct CreatureControl *ctrl=creature_control_get_from_thing(t);
    if (t->active_state==CrSt_MoveToPosition && get_chessboard_distance(&ctrl->moveto_pos,&goal)<COORD_PER_STL)
        return;
    cleanup_current_thing_state(t);
    if (setup_person_move_to_coord(t,&goal,NavRtF_Default))
        t->continue_state=CrSt_CreatureDoingNothing;
    else
        set_start_state(t);
}

TbBool world_boss_breaching(const struct Thing *thing)
{
    return WB_BLACKGLASS && game.world_boss_phase==WBP_Fight &&
        game.world_boss_health==107 && world_apart_thing(thing);
}

static void wb_keep_status(void)
{
    /* Before the throne the shared bar counts remaining objectives. Values
     * above 100 distinguish the six labels on joined players' clients. */
    struct Thing *live[WB_ROOM_CAPACITY];
    if (wb.abyss.stage==WB_THRONE)
    {
        game.world_boss_health=108;
        game.world_boss_hp=wb_objectives(live);
        game.world_boss_hp_max=max(wb.rooms[WB_THRONE].count,game.world_boss_hp);
        return;
    }
    game.world_boss_health=101+wb.abyss.stage;
    game.world_boss_hp=wb_objectives(live);
    game.world_boss_hp_max=wb_gate_count[wb.abyss.stage]+(wb.abyss.stage==2 ? 4 : 0);
    if (!game.world_boss_hp)
    {
        struct Thing *door=wb_breach_target(NULL);
        if (thing_exists(door))
        {
            game.world_boss_health=107;
            game.world_boss_hp=door->health;
            game.world_boss_hp_max=get_door_model_stats(door->model)->health;
        }
    }
}

static const char *wb_keep_title(void)
{
    const int stage=(int)game.world_boss_health-101;
    if (WB_BLACKGLASS && stage==7)
        return "Defeat the throne guards";
    if (WB_BLACKGLASS && stage==6)
        return "Break through a gate";
    return WB_BLACKGLASS && stage>=0 && stage<WB_THRONE ? wb_goals[stage] : wb_boss_names[game.world_boss_kind];
}

static void wb_abyss_wave(struct Thing *boss,HitPoints hp)
{
    const int x=subtile_slab(boss->mappos.x.stl.num), y=subtile_slab(boss->mappos.y.stl.num);
    const HitPoints full=creature_control_get_from_thing(boss)->max_health;
    while (wb.waves<3 && (int64_t)hp*100 <= (int64_t)full*(70-30*wb.waves))
    {
        ++wb.waves;
        int made=0;
        static const int adjacent_slabs[][2]={{-1,0},{1,0},{0,-1},{0,1},{-1,-1},{1,-1},{1,1},{-1,1},{0,0}};
        const int count=5;
        /* At a wall or corner reuse valid floor for the remaining guards. */
        for (int i=0; i<9*count && made<count; ++i)
        {
            int sx=x+adjacent_slabs[i%9][0],sy=y+adjacent_slabs[i%9][1];
            struct Coord3d at=wb_keep_pos(sx,sy);
            if (!wb_floor(&at))
                continue;
            struct WbMark mark=made<3 ? wb_guard("VAMPIRE",sx,sy,wb.wave_level,1) :
                wb.waves<3 ? wb_guard("GHOST",sx,sy,wb.wave_level,1) :
                wb_mid_guard("SKELETON",sx,sy,creature_control_get_from_thing(boss)->exp_level+1);
            made+=mark.index!=0;
            struct Thing *t=wb_marked(mark);
            if (thing_exists(t))
                create_effect(&t->mappos,TngEff_RoomSparkeMedium,PLAYER_GOOD);
        }
        SYNCLOG("Blackglass: wave %d, %d vampires and %d %s",wb.waves,min(made,3),max(0,made-3),wb.waves<3?"ghosts":"skeletons");
    }
}

/* Drop protection on the lethal hit. The locked doors remain, and only
 * a physical breach advances the stage. Also reconcile gates on load. */
static TbBool wb_release_gates(int stage, TbBool *blocked)
{
    MapSlabCoord x,y,x2,y2;
    if (!wb_engine_box(&x,&y,&x2,&y2))
        return false;
    TbBool waiting=false, breached=false;
    for (int k=0;k<8;++k)
    {
        if (wb_gates[k][0]!=stage)
            continue;
        struct Thing *door=wb_gate_at(k,x,y);
        if (!thing_exists(door))
        {
            breached=true;
            continue;
        }
        waiting=true;
        if (undead_sealed(door))
        {
            door->flags &= ~TAF_Sealed;
            create_effect(&door->mappos,TngEff_RoomSparkeMedium,PLAYER_GOOD);
            const int sx=door->mappos.x.stl.num,sy=door->mappos.y.stl.num;
            update_navigation_triangulation(sx-1,sy-1,sx+2,sy+2);
        }
    }
    *blocked=waiting && !breached;
    return true;
}

void world_boss_eye_fell(const struct Thing *eye)
{
    const int stage=wb.abyss.stage;
    if (!WB_BLACKGLASS || game.world_boss_phase!=WBP_Fight || (stage!=0 && stage!=1 && stage!=3))
        return;
    for (int i=0;i<wb_gate_count[stage];++i)
    {
        const struct WbMark mark=wb.abyss.targets[i];
        if (mark.index!=eye->index || mark.born!=eye->creation_turn)
            continue;
        struct Thing *live[WB_ROOM_CAPACITY];
        TbBool blocked;
        if (!wb_objectives(live) && wb_release_gates(stage,&blocked))
            wb_keep_status();
        return;
    }
}


static TbBool wb_entered_throne(void)
{
    MapSlabCoord x,y,x2,y2;
    if (!wb_engine_box(&x,&y,&x2,&y2))
        return false;
    for (PlayerNumber p=0;p<PLAYERS_MAX;++p)
        for (int k=0;game.world_boss_joined[p]==1 && k<wb_pick_n[p];++k)
        {
            struct Thing *t;
            if (!wb_pick_alive(p,k,&t) || thing_is_picked_up(t) || creature_is_being_unconscious(t))
                continue;
            if (wb_in_throne_room(t,x,y))
                return true;
        }
    return false;
}

/* The voice belongs to the encounter. It must survive deletion of the
 * boss and play at the same volume for every keeper in the arena. */
static SoundSmplTblID wb_abyss_voice(const char *name)
{
    const SoundSmplTblID sample = sound_manager_get_id(name);
    if (sample > 0)
        for (PlayerNumber p = 0; p < PLAYERS_MAX; ++p)
            if (world_boss_player_away(p))
                play_player_sample(p, sample);
    return sample;
}

static void wb_throne_turn(struct Thing *boss)
{
    if (!wb.entered && wb.seated && wb_entered_throne())
    {
        wb.entered=true;
        const SoundSmplTblID id=wb_abyss_voice("ABYSS_LORD_INTRO");
        SYNCLOG("Blackglass: throne entry sample %d",(int)id);
    }
    struct Thing *live[WB_ROOM_CAPACITY];
    if (!wb.seated || !wb.entered || wb_objectives(live))
        return;
    wb.seated=false;
    struct Thing *chair=create_object(&boss->mappos,get_id(object_desc,"LAIR_VAMPIRE_LORD"),PLAYER_GOOD,-1);
    if (thing_exists(chair))
    {
        chair->lair.cssize=chair->lair.spr_size=chair->sprite_size=boss->sprite_size;
        wb.chair=(struct WbMark){chair->creation_turn,chair->index};
        /* Step the Lord and any guards still inside the footprint clear
         * before the pathfinder closes the slab. */
        for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index;i;)
        {
            struct Thing *t=thing_get(i);
            i=t->next_of_class;
            if (!world_boss_throne_blocks(t,&t->mappos)) continue;
            struct Coord3d out=t->mappos;
            out.y.val=chair->mappos.y.val+(COORD_PER_SLB+t->clipbox_size_xy)/2+1;
            move_thing_in_map(t,&out);
        }
        wb_throne_navigation(&chair->mappos);
    }
    set_start_state(boss);
    set_creature_graphic(boss);
}

static TbBool wb_keep_turn(struct Thing *boss)
{
    int stage=wb.abyss.stage;
    if (stage==WB_THRONE)
    {
        wb_throne_turn(boss);
        if (!wb.seated)
            wb_abyss_wave(boss,boss->health);
        return true;
    }
    struct Thing *live[WB_ROOM_CAPACITY];
    const int n=wb_objectives(live);
    if (stage>=4)
        for (int i=0;i<n;++i)
            live[i]->sprite_size = game.conf.crtr_conf.sprite_size*WB_SIZE_PERCENT/200;
    if (n)
        return true;
    TbBool blocked;
    if (!wb_release_gates(stage,&blocked))
        return false;
    return blocked || wb_keep_stage(stage+1,boss);
}

static void wb_change_level(struct Thing *t, int delta)
{
    struct CreatureControl *ctrl=creature_control_get_from_thing(t);
    int level=ctrl->exp_level+delta;
    remove_creature_score_from_owner(t);
    set_creature_level(t,level);
    t->creature.health_bar_turns=30;
}

static void wb_mist_restore(PlayerNumber p,TbBool force)
{
    for (int k=0;k<wb_pick_n[p];++k)
    {
        uint32_t drain=wb.abyss.drain[p][k];
        if (!drain || (!force && (int32_t)((game.play_gameturn<<2)-(drain&~3u))<0))
            continue;
        struct Thing *t;
        if (wb_pick_alive(p,k,&t) && (drain&3))
        {
            wb_change_level(t,drain&3);
            SYNCLOG("Blackglass: Mist restored %d levels to %d",drain&3,t->index);
        }
        wb.abyss.drain[p][k]=0;
    }
}

static void wb_fog(int x,int y)
{
    struct Coord3d centre=wb_keep_pos(x,y);
    for (int i=0;i<3;++i)
    {
        struct Coord3d at=wb_radial(&centre, (game.play_gameturn*89+i*683)&ANGLE_MASK, i?280:48);
        at.z.val+=100;
        struct Thing *cloud=create_effect_element(&at,TngEffElm_EntranceMist,PLAYER_GOOD);
        if (thing_exists(cloud))
            cloud->sprite_size=410;
    }
}

/* Both clouds use their north-west slab as an anchor. Check the authored
 * floor and the live terrain so a landing never straddles a statue, water,
 * a gate or a wall. */
static TbBool wb_mist_floor(int x,int y,int i,int j,int w,int h)
{
    for (int dy=0;dy<h;++dy)
        for (int dx=0;dx<w;++dx)
        {
            char tile=wb_keep[j+dy][i+dx];
            if (tile!='.' && tile!=':') return false;
            struct Coord3d at=wb_keep_pos(x+i+dx,y+j+dy);
            if (!wb_floor(&at)) return false;
        }
    return true;
}

static struct Coord3d wb_mist_centre(int x,int y,int w,int h)
{
    struct Coord3d centre=wb_keep_pos(x,y);
    centre.x.val+=(w-1)*WB_SLAB/2;
    centre.y.val+=(h-1)*WB_SLAB/2;
    return centre;
}

static void wb_mist_begin(const struct Thing *boss,const struct Thing *target)
{
    MapSlabCoord x,y,x2,y2;
    if (!wb_engine_box(&x,&y,&x2,&y2))
        return;
    struct WbAbyss *a=&wb.abyss;
    int tx=subtile_slab(target->mappos.x.stl.num), ty=subtile_slab(target->mappos.y.stl.num);
    long best=LONG_MAX;
    const TbBool wide=(int64_t)boss->health*100 <= (int64_t)creature_control_get_from_thing(boss)->max_health*40;
    int w=2,h=2;
    /* Prefer full coverage of the target. A statue beside a wall can leave
     * a one-slab pocket. Slide to the nearest clear patch in that case. */
    for (int shift=0;shift<=(wide ? 2 : 0) && best==LONG_MAX;++shift)
        for (int turn=0;turn<=(int)wide;++turn)
        {
            const int cw=wide && !turn ? 3 : 2, ch=turn ? 3 : 2;
            for (int sy=ty-ch+1-shift;sy<=ty+shift;++sy)
                for (int sx=tx-cw+1-shift;sx<=tx+shift;++sx)
                {
                    if (sx<x || sy<y || sx+cw-1>x2 || sy+ch-1>y2)
                        continue;
                    const int dx=max(0,max(sx-tx,tx-sx-cw+1)), dy=max(0,max(sy-ty,ty-sy-ch+1));
                    if (dx+dy!=shift || !wb_mist_floor(x,y,sx-x,sy-y,cw,ch))
                        continue;
                    struct Coord3d centre=wb_mist_centre(sx,sy,cw,ch);
                    long d=get_2d_distance(&target->mappos,&centre);
                    if (d>=best) continue;
                    best=d;
                    a->from_x=sx;
                    a->from_y=sy;
                    w=cw;
                    h=ch;
                }
        }
    if (best==LONG_MAX) return;
    const struct Coord3d from=wb_mist_centre(a->from_x,a->from_y,w,h);
    const long dist=get_2d_distance(&boss->mappos,&from);
    /* Sample across the entire citadel, then route-check only the selected
     * rectangles. All landing slabs are connected to the first one. */
    const int width=x2-x+2-w;
    uint16_t sites[sizeof(wb_keep)];
    int n=0;
    for (int j=0;j<y2-y+2-h;++j)
        for (int i=0;i<width;++i)
        {
            if (!wb_mist_floor(x,y,i,j,w,h)) continue;
            struct Coord3d at=wb_mist_centre(x+i,y+j,w,h);
            if (get_2d_distance(&at,&from)<4*WB_SLAB || get_2d_distance(&at,&boss->mappos)<=dist)
                continue;
            sites[n++]=j*width+i;
        }
    for (;;)
    {
        if (!n) return;
        int pick=GAME_RANDOM(n);
        int sx=x+sites[pick]%width,sy=y+sites[pick]/width;
        sites[pick]=sites[--n];
        struct Coord3d landing=wb_keep_pos(sx,sy);
        if (!creature_can_navigate_to(target,&landing,NavRtF_Default)) continue;
        a->to_x=sx;
        a->to_y=sy;
        break;
    }
    wb.mist_width=w;
    wb.mist_height=h;
    a->mist_end=game.play_gameturn+60;
    a->next_mist=game.play_gameturn+300;
    SYNCLOG("Blackglass: Mist %dx%d at %d,%d to %d,%d",w,h,a->from_x,a->from_y,a->to_x,a->to_y);
}

/* The rule fixture uses the north-west slab of each cloud. */
GameTurn world_boss_mist(struct Coord3d *from,struct Coord3d *to,int *width,int *height)
{
    const struct WbAbyss *a=&wb.abyss;
    if (!WB_BLACKGLASS || !a->mist_end || game.world_boss_phase!=WBP_Fight)
        return 0;
    *width=max(2,wb.mist_width);
    *height=max(2,wb.mist_height);
    *from=wb_keep_pos(a->from_x,a->from_y);
    *to=wb_keep_pos(a->to_x,a->to_y);
    return a->mist_end;
}

static void wb_mist_turn(void)
{
    struct WbAbyss *a=&wb.abyss;
    if (!a->mist_end)
        return;
    /* Older saves used square clouds without stored dimensions. */
    const int w=max(2,wb.mist_width),h=max(2,wb.mist_height);
    const TbBool warp=game.play_gameturn>=a->mist_end;
    /* Occupancy at resolution includes late arrivals and re-entry. */
    if (!warp)
    {
        if (game.play_gameturn%3) return;
        for (int dy=0;dy<h;++dy)
            for (int dx=0;dx<w;++dx)
            {
                wb_fog(a->from_x+dx,a->from_y+dy);
                wb_fog(a->to_x+dx,a->to_y+dy);
            }
        return;
    }
    for (PlayerNumber p=0;p<PLAYERS_MAX;++p)
        for (int k=0;game.world_boss_joined[p]==1 && k<wb_pick_n[p];++k)
        {
            struct Thing *t;
            if (!wb_pick_alive(p,k,&t) || thing_is_picked_up(t) || creature_is_being_unconscious(t))
                continue;
            const int dx=subtile_slab(t->mappos.x.stl.num)-a->from_x;
            const int dy=subtile_slab(t->mappos.y.stl.num)-a->from_y;
            if (dx<0 || dy<0 || dx>=w || dy>=h)
                continue;
            cleanup_current_thing_state(t);
            wb_move_to(t,a->to_x+dx,a->to_y+dy,k);
            set_start_state(t);
            int loss=a->drain[p][k]&3;
            if (!loss)
            {
                loss=min(2,creature_control_get_from_thing(t)->exp_level);
                if (loss)
                    wb_change_level(t,-loss);
            }
            a->drain[p][k]=((game.play_gameturn+1200)<<2)|loss;
            SYNCLOG("Blackglass: Mist took %d levels from %d",loss,t->index);
        }
    a->mist_end=0;
}

static TbBool wb_wolf(void)
{
    return WB_BLACKGLASS && wb.abyss.wolf_until!=0;
}

int world_boss_wolf_anim(const struct Thing *t,int seq)
{
    if (!wb_wolf() || !world_boss_is_active(t))
        return 0;
    return get_anim_id_(seq==CGI_Attack ? "WB_WOLF_ATTACK" :
        seq==CGI_CastSpell || seq==CGI_CastArmed ? "WB_WOLF_CASTSPELL" :
        seq==CGI_Ambulate || seq==CGI_AmbulateArmed ? "WB_WOLF_AMBULATE" : "WB_WOLF_STAND");
}

TbBool world_boss_escape(struct Thing *t)
{
    if (!WB_BLACKGLASS || !world_boss_is_active(t))
        return false;
    t->health=1;
    t->rendering_flags |= TRF_Invisible;
    if (!wb.abyss.defeated)
    {
        wb.abyss.defeated = true;
        const SoundSmplTblID scream = wb_abyss_voice("ABYSS_LORD_DEATH");
        SYNCLOG("Blackglass: Lord defeated, death sample %d, form %s", (int)scream, wb_wolf() ? "wolf" : "lord");
    }
    return true;
}

/* Form duration is independent of whether a live enemy can be selected. */
static void wb_form_turn(struct Thing *boss)
{
    struct WbAbyss *a=&wb.abyss;
    const GameTurn now=game.play_gameturn;
    if (wb.cast)
    {
        if (now-wb.begin<40)
            return;
        wb.cast=0;
        a->wolf_until=now+30*20;
        wb_give_abilities(boss);
        const SoundSmplTblID howl = wb_abyss_voice("ABYSS_WOLF_HOWL");
        SYNCLOG("Blackglass: Abyss Wolf at turn %lu, howl sample %d",(unsigned long)now,(int)howl);
    }
    if (wb_wolf())
    {
        if ((GameTurnDelta)(now-a->wolf_until)<0)
            return;
        clear_creature_instance(boss);
        a->wolf_until=0;
        SYNCLOG("Blackglass: returned to Lord at turn %lu",(unsigned long)now);
        wb_give_abilities(boss);
        const int stand=get_anim_id_("VLORD_STAND");
        if (stand>0)
            set_thing_animation(boss,stand,128);
        create_effect(&boss->mappos,TngEff_RoomSparkeMedium,PLAYER_GOOD);
    }
}

static TbBool wb_dark_lord_turn(struct Thing *boss,struct Thing *nearest,long distance)
{
    struct WbAbyss *a=&wb.abyss;
    if (a->stage<WB_THRONE || wb.cast)
        return false;
    const GameTurn now=game.play_gameturn;
    if (wb_wolf() || distance>3*WB_SLAB || creature_in_bat_form(boss))
        return true;
    if (!a->next_wolf)
        a->next_wolf=now+120;
    if (now>=a->next_wolf && !a->mist_end)
    {
        clear_creature_instance(boss);
        wb.cast=3;
        wb.begin=now;
        a->next_wolf=now+120*20;
        return false;
    }
    if (now>=a->next_mist && !a->mist_end)
        wb_mist_begin(boss,nearest);
    return true;
}
