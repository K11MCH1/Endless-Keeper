/* Bloody Pool. Use the terrain projector and painter buckets, including in
 * possession where a single overhead sprite cannot intersect a pillar. */
// Gold uses the same opaque shading as stone, with a different atlas tile.
enum { FOUNTAIN_GOLD = FOUNTAIN_FLOW + 1 };
#include "blood_fountain_mesh.inc"

struct FountainPoint {
    struct XYZ eye;
    struct PolyPoint screen;
    unsigned short clip;
};

static struct FountainPoint fountain_intersect(const struct FountainPoint *a, const struct FountainPoint *b)
{
    struct FountainPoint p = {0};
    const double t = (32.0 - a->eye.z) / (b->eye.z - a->eye.z);
    p.eye.x = a->eye.x + t * (b->eye.x - a->eye.x);
    p.eye.y = a->eye.y + t * (b->eye.y - a->eye.y);
    p.eye.z = 32;
    p.screen.U = a->screen.U + t * (b->screen.U - a->screen.U);
    p.screen.V = a->screen.V + t * (b->screen.V - a->screen.V);
    p.screen.S = a->screen.S + t * (b->screen.S - a->screen.S);
    perspective(&p.eye, &p.screen);
    return p;
}

static void fountain_triangle(const struct FountainPoint *a, const struct FountainPoint *b,
    const struct FountainPoint *c, int material, int shade, TbBool perspective_view)
{
    const int64_t area = (int64_t)(b->screen.X-a->screen.X)*(c->screen.Y-a->screen.Y)
                       - (int64_t)(c->screen.X-a->screen.X)*(b->screen.Y-a->screen.Y);
    if (!area) return;
    if (area < 0) {
        const struct FountainPoint *swap = b;
        b = c;
        c = swap;
    }
    const long depth = (a->eye.z+b->eye.z+c->eye.z)/3;
    const int bucket = depth/16;
    if (bucket < 0 || bucket >= BUCKETS_COUNT || poly_pool_end-getpoly < (long)sizeof(struct BucketKindPolygonNearFP)) return;
    struct BucketKindPolygonNearFP *tri = (struct BucketKindPolygonNearFP *)getpoly;
    getpoly += sizeof(*tri);
    tri->b.kind = QK_PolygonNearFP;
    tri->b.next = buckets[bucket];
    buckets[bucket] = bucket_link(&tri->b);
    tri->subtype = 0;
    tri->ground = material == FOUNTAIN_GOLD ? FOUNTAIN_STONE : material;
    tri->gx = tri->gy = 0;
    tri->block = material == FOUNTAIN_STONE ? 27 :
        BLOODY_POOL_SET*TEXTURE_BLOCKS_COUNT + (material == FOUNTAIN_GOLD ? 519 : 545);
    tri->vertex_first = a->screen;
    tri->vertex_second = b->screen;
    tri->vertex_third = c->screen;
    tri->coordinate_first = a->eye;
    tri->coordinate_second = b->eye;
    tri->coordinate_third = c->eye;
    // Parallel projection has no perspective divide. Near triangles with
    // zero camera depth use affine UVs in both GPU submission paths.
    if (!perspective_view)
        tri->coordinate_first.z = tri->coordinate_second.z = tri->coordinate_third.z = 0;
    // Masonry has a constant shade per course. The statues carry baked
    // light at each vertex, including vertices created by near clipping.
    if (shade)
        tri->vertex_first.S = tri->vertex_second.S = tri->vertex_third.S = shade * 65536;
    if (perspective_view && depth > fade_min && fade_max > fade_min) {
        const long scale = max(0,fade_max-depth)*256/(fade_max-fade_min);
        tri->vertex_first.S = tri->vertex_first.S * scale / 256;
        tri->vertex_second.S = tri->vertex_second.S * scale / 256;
        tri->vertex_third.S = tri->vertex_third.S * scale / 256;
    }
}

static struct EngineCoord fountain_project(struct Camera *cam, const struct Coord3d *pt, int dx, int dy, int dz)
{
    struct EngineCoord ec = {0};
    if (cam->view_mode == PVM_FrontView) {
        struct Coord3d pos = *pt;
        pos.x.val += dx;
        pos.y.val += dy;
        pos.z.val += dz;
        int32_t x, y, z;
        convert_world_coord_to_front_view_screen_coord(&pos,cam,&x,&y,&z);
        ec.view_width = x/pixel_size;
        ec.view_height = y/pixel_size;
        // Raised courses sort ahead of the floor at the same depth.
        ec.z = (z-4)*16 - (int64_t)dz*camera_zoom/65536;
        if (x < 0) ec.clip_flags |= 8;
        if (x >= local_state.engine_window_width) ec.clip_flags |= 16;
        if (y < 0) ec.clip_flags |= 32;
        if (y >= local_state.engine_window_height) ec.clip_flags |= 64;
    } else {
        ec.x = pt->x.val-map_x_pos + dx;
        ec.y = dz-map_z_pos;
        ec.z = map_y_pos-pt->y.val - dy;
        rotpers(&ec,&camera_matrix);
    }
    return ec;
}

static void fountain_part(const struct Coord3d *pt, struct Camera *cam, TbBool perspective_view,
    int q, int first_vertex, int end_vertex, int first_face, int end_face)
{
    static struct FountainPoint points[fountain_end_vertex];
    const int cosine = (q==0) - (q==2), sine = (q==1) - (q==3);
    for (int i=first_vertex; i<end_vertex; i++) {
        const short *v = fountain_vertices[i];
        const struct EngineCoord ec = fountain_project(cam,pt,cosine*v[0]-sine*v[1],sine*v[0]+cosine*v[1],v[2]);
        struct FountainPoint *p = &points[i];
        p->clip = ec.clip_flags;
        p->eye.x = ec.x;
        p->eye.y = ec.y;
        p->eye.z = ec.z;
        p->screen.X = ec.view_width;
        p->screen.Y = ec.view_height;
        p->screen.S = v[5]*65536;
        p->screen.U = v[3]*65536;
        p->screen.V = v[4]*65536;
    }
    for (int i=first_face; i<end_face; i++) {
        const unsigned short *f = fountain_faces[i];
        const struct FountainPoint *v[] = {points+f[0], points+f[1], points+f[2]};
        if (v[0]->clip & v[1]->clip & v[2]->clip & 0x1f8) continue;
        if (!perspective_view || (v[0]->eye.z>=32 && v[1]->eye.z>=32 && v[2]->eye.z>=32)) {
            fountain_triangle(v[0],v[1],v[2],f[4],f[3],perspective_view);
            continue;
        }
        /* Cut faces crossing the eye plane before the perspective divide. */
        struct FountainPoint cut[4];
        int n = 0;
        for (int j=0; j<3; j++) {
            const struct FountainPoint *a=v[j], *b=v[(j+1)%3];
            if (a->eye.z>=32) cut[n++]=*a;
            if ((a->eye.z>=32) != (b->eye.z>=32)) cut[n++]=fountain_intersect(a,b);
        }
        for (int j=2; j<n; j++) fountain_triangle(&cut[0],&cut[j-1],&cut[j],f[4],f[3],perspective_view);
    }
}

static void queue_pool_model(const struct Coord3d *pt, struct Camera *cam)
{
    const TbBool perspective_view = cam->view_mode != PVM_FrontView && lens_mode != 0;
    // Reject an entire off-screen room before transforming the sculpture.
    // Near the eye, don't use the projected sides of behind-eye corners.
    unsigned int outside = 0x1f8;
    for (int i=0; i<8 && outside; i++) {
        const struct EngineCoord c = fountain_project(cam,pt,(i&1)?512:-512,(i&2)?512:-512,(i&4)?1200:0);
        outside &= perspective_view && c.z < 32 ? 0x100 : c.clip_flags;
    }
    if (outside) return;
    if (!texture_set_ensure(BLOODY_POOL_SET)) return;
    // Select by apparent height, keeping the four guardians at the same
    // detail level. Reserve space for terrain in crowded, zoomed-out views.
    const struct EngineCoord base = fountain_project(cam,pt,0,0,0);
    const struct EngineCoord top = fountain_project(cam,pt,0,0,1192);
    // Near clipping may split a triangle in two.
    const size_t budget = 2 * sizeof(struct BucketKindPolygonNearFP) *
        (fountain_guardian_near_face - fountain_lord_near_face +
         4 * (fountain_end_face - fountain_guardian_near_face));
    const TbBool close = (abs(top.view_height-base.view_height) > 230 ||
        (perspective_view && base.z < 12*COORD_PER_STL)) &&
        poly_pool_end-getpoly > (ptrdiff_t)budget;
    if (close)
        fountain_part(pt,cam,perspective_view,0,fountain_lord_near_vertex,fountain_guardian_near_vertex,
            fountain_lord_near_face,fountain_guardian_near_face);
    else
        fountain_part(pt,cam,perspective_view,0,fountain_lord_far_vertex,fountain_guardian_far_vertex,
            fountain_lord_far_face,fountain_guardian_far_face);
    for (int q=0; q<4; q++) {
        if (close)
            fountain_part(pt,cam,perspective_view,q,fountain_guardian_near_vertex,fountain_basin_vertex,
                fountain_guardian_near_face,fountain_basin_face);
        else
            fountain_part(pt,cam,perspective_view,q,fountain_guardian_far_vertex,fountain_lord_near_vertex,
                fountain_guardian_far_face,fountain_lord_near_face);
        fountain_part(pt,cam,perspective_view,q,fountain_basin_vertex,fountain_end_vertex,
            fountain_basin_face,fountain_end_face);
    }
}
