/* Hidden fortress libraries. Work on the rotated, dressed plan. Never
 * displace a corridor, a moat crossing, a gate or an existing objective. */
static TbBool archive_inside(const struct OpPlan *p, int x, int y)
{
    const int cell = sh_at(p,x,y);
    return cell == OpC_Floor || cell == OpC_Hall || cell == OpC_Room;
}

static TbBool archive_fits(const struct OpPlan *p, int cx, int cy)
{
    if (cx < 2 || cy < 2 || cx >= p->n-2 || cy >= p->n-2) return false;
    for (int y=cy-2; y<=cy+2; ++y)
        for (int x=cx-2; x<=cx+2; ++x)
        {
            const int cell = sh_at(p,x,y);
            if (cell != OpC_None && cell != OpC_Wall && cell != OpC_Earth && cell != OpC_Rock) return false;
            if (sh_item_at(p,x,y) || sh_gate_at(p,x,y) || sh_trap_at(p,x,y)) return false;
            for (int i=0; i<p->approach.count; ++i)
                if (x == p->n/2+p->approach.x[i] && y == p->n/2+p->approach.y[i]) return false;
        }
    return true;
}

static void archive_plan(struct OpPlan *p, uint64_t seed)
{
    const int model = get_id(creature_desc,"ARCANALOTH");
    const int number = 1 + (int)(seed & 1);
    if (model <= 0 || p->nitems + number > SH_MAX_ITEMS) return;
    const int cells = p->n*p->n;
    for (int i=0; i<cells; ++i)
    {
        const int k = (i + (int)((seed>>8)%cells)) % cells;
        const int x=k%p->n, y=k/p->n;
        if (sh_at(p,x,y) != OpC_Wall) continue;
        for (int d=0; d<4; ++d)
        {
            const int dx=sh_dx[d], dy=sh_dy[d], cx=x+2*dx, cy=y+2*dy;
            if (!archive_inside(p,x-dx,y-dy) || !archive_fits(p,cx,cy)) continue;
            if (world_circle_at_world(p->x0+cx-dy,p->y0+cy+dx)<6 ||
                world_circle_at_world(p->x0+cx+dy,p->y0+cy-dx)<6) continue;
            int best = 63;
            for (int j=0; j<cells; ++j)
            {
                const int u=j%p->n, v=j/p->n, dist=(x-u)*(x-u)+(y-v)*(y-v);
                if (dist<=best || !archive_inside(p,u,v) || sh_at(p,u,v)==OpC_Room ||
                    sh_gate_at(p,u,v) || sh_trap_at(p,u,v) || sh_item_at(p,u,v) ||
                    (abs(u-p->hx)<=2 && abs(v-p->hy)<=2)) continue;
                best=dist;
                p->ward_x=u;
                p->ward_y=v;
            }
            if (best < 64) continue;
            sh_fill(p,cx-2,cy-2,cx+2,cy+2,OpC_Rock,0);
            sh_fill(p,cx-1,cy-1,cx+1,cy+1,OpC_Room,SlbT_LIBRARY);
            p->archive_x=x;
            p->archive_y=y;
            p->scholars=number;
            for (int j=0; j<number; ++j)
                sh_item(p,cx+(j?dy:-dy),cy+(j?-dx:dx),ShI_Guard,model,1,CHeroTsk_DefendRooms);
            return;
        }
    }
}

/* Record damage immediately, including a lethal hit on the turn before a page freezes. */
void world_archive_hit(const struct Thing *t)
{
    int64_t x,y;
    world_slab_to_world(subtile_slab(t->mappos.x.stl.num),subtile_slab(t->mappos.y.stl.num),&x,&y);
    for (int i=0; i<op_state_count; ++i)
    {
        struct OpState *st=&op_states[i];
        if (!st->defence.archive.enabled || llabs(st->cx-x)>SH_N_MAX/2 || llabs(st->cy-y)>SH_N_MAX/2) continue;
        const struct OpPlan *p=op_plan_of(st);
        if (!p || !p->scholars || p->x0+p->ward_x!=x || p->y0+p->ward_y!=y) continue;
        st->defence.archive.hp=clamp(t->health,0,UD_EYE_HP);
        return;
    }
}

/* The AI target list is rebuilt every turn. Reuse verified handles
 * between the more expensive eight-turn fortress updates. */
static ThingIndex archive_eyes[THINGS_COUNT];
static int archive_eye_count;

static void archive_targets(void)
{
    for (int i=0; i<archive_eye_count; ++i)
    {
        const struct Thing *t=thing_get(archive_eyes[i]);
        if (thing_exists(t) && undead_eye(t) && t->owner==PLAYER_GOOD && t->health>0)
            undead_track_ward(t);
    }
}

static void archive_turn(const struct OpPlan *p, struct OpState *st)
{
    struct ShArchive *a=&st->defence.archive;
    MapSlabCoord sx,sy;
    if (a->hp && world_engine_slab(p->x0+p->ward_x,p->y0+p->ward_y,&sx,&sy))
    {
        const MapSubtlCoord u=slab_subtile_center(sx), v=slab_subtile_center(sy);
        struct Thing *eye=get_object_at_subtile_of_model_and_owned_by(u,v,ObjMdl_ScavangeEye,PLAYER_GOOD);
        if (!thing_exists(eye))
        {
            struct Coord3d pos={0};
            pos.x.val=subtile_coord_center(u);
            pos.y.val=subtile_coord_center(v);
            pos.z.val=get_floor_height_at(&pos);
            eye=create_object(&pos,ObjMdl_ScavangeEye,PLAYER_GOOD,-1);
        }
        if (thing_exists(eye))
        {
            eye->flags |= TAF_Eyestalk;
            eye->health=a->hp;
            eye->solid_size_xy=eye->clipbox_size_xy=176;
            eye->solid_size_z=eye->clipbox_size_z=384;
            if (archive_eye_count<THINGS_COUNT) archive_eyes[archive_eye_count++]=eye->index;
            undead_track_ward(eye);
        }
    }
    if (a->lift>=5 || !world_engine_slab(p->x0+p->archive_x,p->y0+p->archive_y,&sx,&sy)) return;
    struct SlabMap *slb=get_slabmap_block(sx,sy);
    if (slb->kind != SlbT_ROCK) return;
    if (!a->hp) ++a->lift;
    if (a->lift < 5)
    {
        slb->health=ARCHIVE_WALL_HEALTH+a->lift;
        return;
    }
    const MapSubtlCoord u=slab_subtile_center(sx), v=slab_subtile_center(sy);
    place_slab_type_on_map(SlbT_CLAIMED,u,v,PLAYER_GOOD,0);
    update_blocks_in_area(u-2,v-2,u+2,v+2);
    struct Coord3d pos={0};
    pos.x.val=subtile_coord_center(u);
    pos.y.val=subtile_coord_center(v);
    pos.z.val=get_floor_height_at(&pos);
    create_effect(&pos,TngEff_ImpSpangleWhite,PLAYER_GOOD);
}
