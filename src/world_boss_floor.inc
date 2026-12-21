/* The Quakemaster breaks up the dirt material itself. Only the floor
 * triangles carry local coordinates. Never draw over sprites or walls.
 * All local state here belongs to the display, never the simulation. */
static struct {
    struct Coord3d center;
    int radius;
    /* Shatters may overlap one another. Keep the local origins separately
     * and reuse the same fractured-clay material on each affected tile. */
    struct { struct Coord3d center; int angle, reach; } fan[32];
    int fans;
    TbBool boss;
    float params[4]; /* radius in map units, exposed radius, reserved, opacity */
} wb_ground;

static TbBool wb_hit_flash(const struct Thing *t)
{
    const GameTurn now = get_gameturn();
    if (t->last_turn_damaged == now)
        return true;
    return game.world_boss_phase == WBP_Fight && game.world_boss_kind == 1 &&
        t->class_id == TCls_Creature && t->creature.health_bar_turns > 8 &&
        (GameTurn)(now - t->last_turn_damaged) < 3 && world_apart_thing(t);
}

static void wb_floor_begin(void)
{
    wb_ground.params[0] = wb_ground.radius = 0;
    int age;
    const int slabs = world_boss_fracture(&wb_ground.center,&age);
    wb_ground.boss = slabs > 0;
    wb_ground.fans = 0;
    const int mark = get_id(effectelem_desc,"EFFECTELEMENT_SHATTER_FISSURE");
    int tail_age = SHATTER_FADE;
    if (mark > 0)
    {
        long guard = 0;
        for (ThingIndex i=get_list_for_thing_class(TCls_EffectElem)->index;
            i && ++guard <= THINGS_COUNT && wb_ground.fans < (int)(sizeof(wb_ground.fan)/sizeof(wb_ground.fan[0])); )
        {
            const struct Thing *e = thing_get(i);
            if (thing_is_invalid(e))
                break;
            i = e->next_of_class;
            if (e->model != mark)
                continue;
            const int elapsed = game.play_gameturn - e->creation_turn;
            if (elapsed < 0 || elapsed >= SHATTER_FADE)
                continue;
            const int k = wb_ground.fans++;
            wb_ground.fan[k].center = e->mappos;
            wb_ground.fan[k].angle = e->move_angle_xy;
            wb_ground.fan[k].reach = min(SHATTER_TRAVEL,elapsed+1)*SHATTER_SLABS*COORD_PER_SLB/SHATTER_TRAVEL;
            tail_age = min(tail_age,elapsed);
        }
    }
    if (!slabs)
    {
        if (wb_ground.fans)
        {
            wb_ground.radius = SHATTER_SLABS * COORD_PER_SLB;
            wb_ground.params[0] = (float)wb_ground.radius;
            wb_ground.params[1] = 1.1f;
            wb_ground.params[3] = min(1.f,(SHATTER_FADE-tail_age)/12.f);
        }
        return;
    }
    wb_ground.radius = slabs*COORD_PER_SLB;
    wb_ground.params[0] = (float)wb_ground.radius;
    const float turns = (slabs == 2) ? 24.f : 10.f;
    wb_ground.params[1] = min(1.1f,(age+1)/turns);
    const float tail = min(1.f,(100-age)/30.f);
    wb_ground.params[3] = tail*tail*(3.f-2.f*tail);
}

static void wb_floor_tile(MapSubtlCoord x, MapSubtlCoord y)
{
    int dx = subtile_coord(x,0) - wb_ground.center.x.val;
    int dy = subtile_coord(y,0) - wb_ground.center.y.val;
    const int r = wb_ground.radius;
    if (wb_ground.boss && dx <= r && dy <= r && dx >= -r-COORD_PER_STL && dy >= -r-COORD_PER_STL)
    {
        const struct SlabMap *sl = get_slabmap_block(subtile_slab(x),subtile_slab(y));
        if (slabmap_block_invalid(sl) || (sl->kind != SlbT_PATH && sl->kind != SlbT_CLAIMED))
            return;
    }
    else
    {
        int k;
        struct Coord3d tile = {0};
        tile.x.val = subtile_coord_center(x);
        tile.y.val = subtile_coord_center(y);
        for (k=0; k<wb_ground.fans; k++)
        {
            const struct Coord3d *from = &wb_ground.fan[k].center;
            const int reach = wb_ground.fan[k].reach;
            if (get_chessboard_distance(from,&tile)>reach ||
                get_2d_distance_squared(from,&tile)>reach*reach ||
                get_angle_difference(wb_ground.fan[k].angle,get_angle_xy_to(from,&tile))>DEGREES_30)
                continue;
            dx = subtile_coord(x,0)-from->x.val;
            dy = subtile_coord(y,0)-from->y.val;
            break;
        }
        if (k == wb_ground.fans)
            return;
    }
    poly_ground = WB_BROKEN_FLOOR;
    poly_gx = dx;
    poly_gy = dy;
}

static unsigned wb_grain(unsigned n)
{
    n = (n ^ (n >> 16)) * 0x7feb352du;
    n = (n ^ (n >> 15)) * 0x846ca68bu;
    return n ^ (n >> 16);
}

static float wb_sat(float x)
{
    return x < 0.f ? 0.f : (x > 1.f ? 1.f : x);
}

/* Build one reusable relief mask. Uneven clay plates have a dark broken
 * side, a lighter lifted side and small loose clumps between them. Warp
 * the cell boundaries at several scales so they cleave in short steps. */
static void wb_make_crust(unsigned char *out)
{
    const int n = WB_FLOOR_MAP_SIZE;
    for (int y=0; y<n; ++y)
        for (int x=0; x<n; ++x,out+=4)
        {
            const float a = x+0.5f-n/2, b = y+0.5f-n/2;
            const float r = sqrtf(a*a+b*b)/(n/2);
            if (r > 1.f)
                continue;
            const unsigned grain = wb_grain(y*n+x);
            const float grit = (grain & 255)/255.f;
            const float u = a + 8*sinf(b*.072f+a*.023f) + 3*sinf((b-a)*.19f) +
                1.2f*sinf(b*.44f) + (grit-.5f)*2.2f;
            const float v = b + 7*sinf(a*.057f-b*.041f) + 3*sinf((b+a)*.21f) +
                1.4f*sinf(a*.53f) + ((grain>>8)&3)*.67f;
            /* Stretch the outer cells radially, leaving room for longer cracks. */
            const float scale = 1.f/(39.f+34.f*r+28.f*wb_sat(r-.52f));
            const float px = 10+u*scale, py = 10+v*scale;
            struct ClaySite { float dist2, x, y; unsigned id; };
            struct ClaySite first = {9.f,0.f,0.f,0}, second = first;
            for (int j=(int)py-1; j<=(int)py+1; ++j)
                for (int i=(int)px-1; i<=(int)px+1; ++i)
                {
                    const unsigned h = wb_grain(57*j+i+41);
                    const float du = px-i-.12f-(h&255)*.003f;
                    const float dv = py-j-.12f-((h>>8)&255)*.003f;
                    const struct ClaySite site = {du*du+dv*dv,du,dv,h};
                    if (site.dist2 < first.dist2)
                    {
                        second = first;
                        first = site;
                    }
                    else if (site.dist2 < second.dist2)
                        second = site;
                }
            const float face = first.x+first.y*.65f;
            const float edge = (sqrtf(second.dist2)-sqrtf(first.dist2))/scale;
            const float depth = wb_sat(1.26f-r+grit*.22f);
            const float rim = sqrtf(u*u+v*v)/(n/2);
            const float basin = wb_sat((.165f-rim)*18);
            /* Both banks of a crack share one length. Shorten crosswise seams
             * (normal aligned with the radius) to leave the outer forks open. */
            const float nx = first.x-second.x, ny = first.y-second.y;
            const float dot = a*nx+b*ny;
            const float crosswise = dot*dot/((a*a+b*b)*(nx*nx+ny*ny)+.001f);
            const float reach = (wb_grain(first.id ^ second.id ^ 13u) & 255)/255.f;
            const float end = fminf(1.f,.62f+.48f*reach-.21f*crosswise);
            const float tip = wb_sat((fmaxf(.55f,end)-r)*7.f);
            const float width = (3.6f+grit*2.4f)*depth*(.25f+.75f*tip);
            const float split = wb_sat((width-edge)*.92f);
            const float lip = wb_sat(1.f-fabsf(edge-width-2.5f)*.29f)*(1.f-split);
            const float bevel = wb_sat(.5f+face*1.6f);
            const float erosion = wb_sat(tip*1.55f-grit*.4f);
            const float dark = split*.95f + lip*(1.f-bevel)*.56f + basin*.48f;
            const float raised = lip*bevel + wb_sat(1.f-fabsf(rim-.16f)*44.f)*.68f;
            out[0] = (unsigned char)(255*erosion*wb_sat(dark));
            out[1] = (unsigned char)(255*erosion*depth*wb_sat(raised)*(.42f+grit*.58f));
            out[3] = (unsigned char)(255*r);
        }
}

const unsigned char *wb_floor_mask(float params[4])
{
    static unsigned char mask[WB_FLOOR_MAP_SIZE*WB_FLOOR_MAP_SIZE*4];
    static TbBool made;
    memcpy(params,wb_ground.params,sizeof(wb_ground.params));
    if (!wb_ground.radius)
        return NULL;
    if (!made)
    {
        wb_make_crust(mask);
        made = true;
    }
    return mask;
}

/* The software rasteriser samples a 32x32 tile with 256-byte pitch.
 * Copy only this face, retaining its real soil texture and illumination. */
static unsigned char *wb_floor_texture(unsigned char *src, int dx, int dy)
{
    static unsigned char tile[256*256];
    float p[4];
    const unsigned char *mask = wb_floor_mask(p);
    if (!mask)
        return src;
    const int n = WB_FLOOR_MAP_SIZE;
    for (int y=0; y<32; ++y)
        for (int x=0; x<32; ++x)
        {
            const int k = y*256+x;
            tile[k] = src[k];
            const int i = (int)((dx+8*x+4+p[0])*n/(2*p[0]));
            const int j = (int)((dy+8*y+4+p[0])*n/(2*p[0]));
            if (i<0 || j<0 || i>=n || j>=n)
                continue;
            const unsigned char *m = mask+4*(j*n+i);
            if (!(m[0] | m[1]))
                continue;
            const float r = m[3]/255.f;
            const float opacity = p[3]*wb_sat((p[1]-r)*12);
            const float shade = (m[1]*29.f-m[0]*28.f)/255.f;
            const int row = max(0,min(62,32+(int)(opacity*shade)));
            if (row != 32)
                tile[k] = pixmap.fade_tables[row*256+src[k]];
        }
    return tile;
}
