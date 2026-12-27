/* Last Eclipse throne room. PLAYER6 is unused by this map's script. Its
 * SPS1 flags store the encounter, including partial waves at either portal.
 * The stage itself travels with the King in the saved hero objective byte. */
enum LionFlag { LionPlaced, LionGuards, LionAge, LionCap, LionWaves, LionWest, LionEast, LionWon };

static int32_t *lion_flags(void)
{
    if (eclipse_index < 0 || eclipse_index >= sp_state_count || !sp_states[eclipse_index].run) return NULL;
    return sp_states[eclipse_index].run->flags[6];
}

/* After victory the two wave counters are free. Store exact offsets in map
 * units from the authored site, so neither a moving window nor a new page
 * address moves the tear. Old saves with LionWon == 1 have no such offsets. */
static void lion_bind_rift(const struct SpState *st)
{
    const int32_t *f=st->run->flags[6];
    if (f[LionWon]!=2) return;
    MapSlabCoord x,y;
    game.lion_rift=world_engine_slab(st->x0+f[LionWest]/COORD_PER_SLB,
        st->y0+f[LionEast]/COORD_PER_SLB,&x,&y);
    if (!game.lion_rift) return;
    game.lion_x=x*COORD_PER_SLB+f[LionWest]%COORD_PER_SLB;
    game.lion_y=y*COORD_PER_SLB+f[LionEast]%COORD_PER_SLB;
    game.lion_z=f[LionAge];
}

static int lion_mark(const struct Thing *t)
{
    if (!t || t->class_id!=TCls_Creature || t->owner!=PLAYER_GOOD) return 0;
    const struct CreatureControl *cc=creature_control_get_from_thing(t);
    return creature_control_invalid(cc) ? 0 : cc->party.original_objective;
}

int world_lion_stage(const struct Thing *t)
{
    const int stage=lion_mark(t)-(int)SH_LION+LionWaiting;
    return stage>=LionWaiting && stage<=LionDeath ? stage : LionNone;
}

TbBool world_lion_knight(const struct Thing *t)
{
    const int mark=lion_mark(t);
    return mark==SH_LION_KNIGHT || mark==SH_LION_KNIGHT+1;
}

static struct Coord3d lion_pos(MapSlabCoord x, MapSlabCoord y)
{
    struct Coord3d p={0};
    p.x.val=subtile_coord_center(slab_subtile_center(x));
    p.y.val=subtile_coord_center(slab_subtile_center(y));
    p.z.val=get_floor_height_at(&p);
    return p;
}

static void lion_pose(struct Thing *t, int stage, int age)
{
    /* The break and exhaustion clips each play exactly once in three
     * seconds. Holy Light is purely a pose, never a spell instance. */
    const char *name=stage==LionHoly ? "HK_HOLYLIGHT" : stage==LionBreak ? "HK_SUNDERING" :
        stage==LionExhausted ? "HK_EXHAUSTION" : stage==LionDeath ? "HK_KNIGHTDEATH" : "HK_GUARD";
    const int id=get_anim_id_(name);
    if (id<=0) return;
    if (stage==LionWaiting || stage==LionHoly) t->move_angle_xy=ANGLE_SOUTH;
    set_thing_animation(t,id,0);
    const int fps=max(1,turns_per_second);
    const int frame=(stage==LionBreak || stage==LionExhausted) ? age*t->max_frames/(3*fps) : age*12/fps;
    t->current_frame=stage==LionWaiting ? frame%max(1,t->max_frames) : min(frame,(int)t->max_frames-1);
    t->anim_time=t->current_frame*256;
}

void world_lion_restore(struct Thing *t)
{
    if (world_lion_knight(t)) { sp_promote_midguard(t,false); return; }
    const int stage=world_lion_stage(t);
    int32_t *f=lion_flags();
    if (!stage || !f) return;
    f[LionCap]=world_boss_prepare_guard(t,0,0,f[LionCap]);
    if (stage!=LionPlate && stage!=LionTunic)
    {
        t->flags|=TAF_ShSealed;
        lion_pose(t,stage,f[LionAge]);
    }
}

static void lion_enter(struct Thing *t, int32_t *f, int stage)
{
    struct CreatureControl *cc=creature_control_get_from_thing(t);
    f[LionAge]=0;
    cc->party.original_objective=SH_LION+stage-LionWaiting;
    if (stage==LionPlate || stage==LionTunic)
    {
        t->flags&=~TAF_ShSealed;
        t->health=cc->max_health=f[LionCap];
        set_start_state(t);
        return;
    }
    t->flags|=TAF_ShSealed;
    if (stage>=LionBreak) t->health=1; /* reserve the real death until after the fall */
    clear_creature_instance(t);
    remove_all_traces_of_combat(t);
    cc->move_speed=cc->orthogn_speed=0;
    lion_pose(t,stage,0);
}

/* Record every crossed threshold before a lethal hit can start the next
 * phase. Portals consume the recorded waves even if a chunk loads late. */
TbBool world_lion_damage(struct Thing *t)
{
    int32_t *f=lion_flags();
    if (!f || f[LionWon]) return false;
    const int stage=world_lion_stage(t);
    if (stage==LionPlate || stage==LionTunic)
    {
        const int64_t hp=max(0,t->health);
        int reached=stage==LionTunic ? 3 : 0;
        for (int pct=70;pct>0;pct-=30)
            if (hp*100 <= (int64_t)f[LionCap]*pct) ++reached;
        f[LionWaves]=max(f[LionWaves],reached);
        if (t->health<=0) lion_enter(t,f,stage==LionPlate ? LionBreak : LionExhausted);
    }
    else if (t->health<=0) t->health=1;
    return true;
}

static struct Thing *lion_army(struct Thing *king, int32_t *f, TbBool scale)
{
    const struct StructureList *list=get_list_for_thing_class(TCls_Creature);
    ThingIndex id=list->index;
    struct Thing *best=NULL;
    long nearest=LONG_MAX, strongest=0;
    int64_t team=0;
    const struct SpState *st=&sp_states[eclipse_index];
    for (uint32_t i=0;id && i<list->count;++i)
    {
        struct Thing *t=thing_get(id);
        if (thing_is_invalid(t)) break;
        id=t->next_of_class;
        if (!world_player_is_human(t->owner) || t->health<=0 || thing_is_picked_up(t) ||
            creature_is_being_unconscious(t) || creature_is_kept_in_custody(t)) continue;
        int64_t x,y;
        world_slab_to_world(subtile_slab(t->mappos.x.stl.num),subtile_slab(t->mappos.y.stl.num),&x,&y);
        if (x<st->x0+108 || x>st->x0+192 || y<st->y0+7 || y>st->y0+57) continue;
        const struct CreatureControl *cc=creature_control_get_from_thing(t);
        if (creature_control_invalid(cc)) continue;
        team+=cc->max_health;
        strongest=max(strongest,cc->max_health);
        const long d=get_2d_distance(&king->mappos,&t->mappos);
        if (d<nearest && creature_will_attack_creature(king,t)) { nearest=d; best=t; }
    }
    if (scale) f[LionCap]=world_boss_prepare_guard(king,team,strongest,0);
    return best;
}

/* Run on creature turns, never on rendering frames or while frozen. */
TbBool world_lion_update(struct Thing *t)
{
    int32_t *f=lion_flags();
    if (!f || f[LionWon]) return false;
    const int stage=world_lion_stage(t);
    if (stage==LionPlate || stage==LionTunic)
    {
        world_lion_damage(t);
        if (t->flags & TAF_ShSealed) return true;
        struct CreatureControl *cc=creature_control_get_from_thing(t);
        if (!cc->combat_flags && !(game.play_gameturn%8))
        {
            struct Thing *enemy=lion_army(t,f,false);
            if (enemy)
            {
                const long d=get_2d_distance(&t->mappos,&enemy->mappos);
                const CrAttackType a=creature_can_have_combat_with_creature(t,enemy,d,1,0);
                if (a!=AttckT_Unset) set_creature_in_combat_to_the_death(t,enemy,a);
                else if (setup_person_move_to_coord(t,&enemy->mappos,NavRtF_Default))
                    t->continue_state=CrSt_CreatureDormant;
            }
        }
        return false;
    }
    const int fps=max(1,turns_per_second), age=++f[LionAge];
    if (stage==LionWaiting && f[LionGuards]==3)
    {
        lion_army(t,f,true);
        lion_enter(t,f,LionHoly);
    }
    else if (stage==LionHoly && age*12>=16*fps) lion_enter(t,f,LionPlate);
    else if (stage==LionBreak && age>=3*fps) lion_enter(t,f,LionTunic);
    else if (stage==LionExhausted && age>=3*fps) lion_enter(t,f,LionDeath);
    else if (stage==LionDeath && age*12>=30*fps)
    {
        const struct SpState *st=&sp_states[eclipse_index];
        int64_t wx,wy;
        world_slab_to_world(subtile_slab(t->mappos.x.stl.num),subtile_slab(t->mappos.y.stl.num),&wx,&wy);
        f[LionWest]=(wx-st->x0)*COORD_PER_SLB+t->mappos.x.val%COORD_PER_SLB;
        f[LionEast]=(wy-st->y0)*COORD_PER_SLB+t->mappos.y.val%COORD_PER_SLB;
        f[LionAge]=get_floor_height_at(&t->mappos);
        f[LionWon]=2;
        lion_bind_rift(st);
        game.lion_scene=game.lion_rift;
        t->flags&=~TAF_ShSealed;
        kill_creature(t,INVALID_THING,-1,CrDed_NoRebirth|CrDed_NoUnconscious|CrDed_NoEffects);
        SYNCLOG("Last Eclipse: Lionheart defeated, victory speech %d",SMsg_LevelWon);
    }
    else lion_pose(t,stage,age);
    return true;
}

static void lion_room(const struct SpState *st)
{
    int32_t *f=st->run->flags[6];
    if (f[LionWon]) { lion_bind_rift(st); return; }
    if (f[LionPlaced]==31 && f[LionWest]==4*f[LionWaves] && f[LionEast]==4*f[LionWaves]) return;
    const long model=get_id(creature_desc,"LIONHEART");
    if (model<=0) return;
    for (int i=0;i<3;++i)
    {
        if (f[LionPlaced] & (1<<i)) continue;
        MapSlabCoord x,y;
        if (!world_engine_slab(st->x0+(i==0 ? 150 : i==1 ? 145 : 155),st->y0+(i ? 38 : 27),&x,&y)) continue;
        struct Coord3d pos=lion_pos(x,y);
        struct Thing *t=create_creature(&pos,i ? get_id(creature_desc,"KNIGHT") : model,PLAYER_GOOD);
        if (!thing_exists(t)) continue;
        init_creature_level(t,world_circles_level_at_slab(x,y,10,NULL)-1);
        struct CreatureControl *cc=creature_control_get_from_thing(t);
        cc->party.objective=CHeroTsk_DefendRooms;
        if (i)
        {
            cc->party.original_objective=SH_LION_KNIGHT+i-1;
            sp_promote_midguard(t,true);
        }
        else
        {
            f[LionCap]=world_boss_prepare_guard(t,0,0,0);
            lion_enter(t,f,LionWaiting);
        }
        f[LionPlaced]|=1<<i;
    }

    static const char *const party[]={"KNIGHT","ARCHER","WIZARD","MONK"};
    for (int side=0;side<2;++side)
    {
        MapSlabCoord x,y;
        if (!world_engine_slab(st->x0+(side ? 165 : 135),st->y0+28,&x,&y)) continue;
        if (!(f[LionPlaced] & (8<<side)))
        {
            struct Coord3d pos=lion_pos(x,y);
            struct Thing *gate=create_object(&pos,get_id(object_desc,"HERO_GATE"),PLAYER_GOOD,-1);
            if (!thing_exists(gate)) continue;
            gate->hero_gate.number=7+side;
            f[LionPlaced]|=8<<side;
        }
        int32_t *sent=&f[LionWest+side];
        while (*sent<f[LionWaves]*4)
        {
            const int n=*sent%4;
            struct Coord3d pos=lion_pos(x+(side ? -1 : 1)*(n%2),y+n/2);
            struct Thing *hero=create_creature(&pos,get_id(creature_desc,party[n]),PLAYER_GOOD);
            if (!thing_exists(hero)) break;
            init_creature_level(hero,world_circles_level_at_slab(x,y,10,NULL)-1);
            struct CreatureControl *cc=creature_control_get_from_thing(hero);
            cc->party.original_objective=cc->party.objective=CHeroTsk_DefendRooms;
            /* Send each party into the fight, even when the attackers are
             * beyond the heroes' normal sight at the side portals. */
            MapSlabCoord cx,cy;
            if (world_engine_slab(st->x0+150,st->y0+28,&cx,&cy))
            {
                struct Coord3d centre=lion_pos(cx,cy);
                if (setup_person_move_to_coord(hero,&centre,NavRtF_Default))
                    hero->continue_state=CrSt_GoodDoingNothing;
            }
            ++*sent;
        }
    }
}

/* Played preview only. Load the real encounter, wait for the owner's first
 * live input packet, then enter the normal death clip once. Never fast-forward
 * the animation, fabricate a rift, or keep moving the player's camera. */
static void lion_death_playtest(void)
{
    static int enabled=-1;
    if (enabled<0) enabled=getenv("KFX_LION_DEATH_PLAY")!=NULL;
    if (!enabled || game.lion_scene || game.lion_rift || game.play_gameturn>600) return;
    const int user=builtin_server_owner_user();
    if (user<0 || !netstate_server_input_seen((NetUserId)user)) return;
    struct UserState *u=get_user_state(user);
    if (user_state_invalid(u) || u->player_id!=PLAYER0) return;
    int64_t x,y;
    if (!world_setpiece_hero_ward_info("Citadel_of_the_Last_Eclipse",&x,&y,NULL,NULL,NULL,NULL)) return;
    int32_t *f=lion_flags();
    if (!f || !(f[LionPlaced]&1)) {
        world_load_chunks_round_world(x+150,y+27,1);
        return;
    }
    if (f[LionWon]) return;
    const struct StructureList *list=get_list_for_thing_class(TCls_Creature);
    for (ThingIndex id=list->index;id;) {
        struct Thing *king=thing_get(id);
        if (thing_is_invalid(king)) break;
        id=king->next_of_class;
        if (world_lion_stage(king)!=LionWaiting) continue;
        if (u->instance_num==PI_HeartZoom || u->instance_num==PI_HeartZoomOut) return;
        const MapSlabCoord sx=subtile_slab(king->mappos.x.stl.num),sy=subtile_slab(king->mappos.y.stl.num);
        reveal_map_area(PLAYER0,slab_subtile(sx-12,0),slab_subtile(sx+12,2),
            slab_subtile(sy-12,0),slab_subtile(sy+12,2));
        u->dungeon_camera.x=king->mappos.x.val;
        u->dungeon_camera.y=king->mappos.y.val-COORD_PER_SLB;
        u->dungeon_camera.yaw[0]=ANGLE_NORTH;
        u->dungeon_camera.zoom[0]=5250;
        user_camera_jump((NetUserId)user,CJmp_Pose);
        lion_enter(king,f,LionDeath);
        SYNCLOG("Lionheart preview: starting death frame %d, owner %d at slab %d,%d",
            (int)king->current_frame,user,(int)sx,(int)sy);
        return;
    }
}
