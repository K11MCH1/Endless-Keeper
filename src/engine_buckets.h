/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file engine_buckets.h
 *     Depth-bucket draw-list item types, shared between engine_render.c's
 *     own bucket walk (display_drawlist()/display_fast_drawlist()) and any
 *     renderer backend that needs to walk the same list itself 
 *     from these same bucket kinds instead of rasterizing them immediately.
 * @par Comment:
 *     engine_render should be the only producer of these items, shoot me if it's not.
 */
/******************************************************************************/
#ifndef DK_ENGNBUCKETS_H
#define DK_ENGNBUCKETS_H

#include "engine_render.h"  // BUCKETS_COUNT, struct PolyPoint, struct XYZ, struct Coord3d

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/

struct Thing;

typedef unsigned char QKind;

enum QKinds {
    QK_PolygonStandard = 0,
    QK_PolygonNearFP,
    QK_JontySprite,
    QK_CreatureShadow,
    QK_SlabSelector,
    QK_CreatureStatus,
    QK_TextureQuad,
    QK_FloatingGoldText,
    QK_RoomFlagBottomPole,
    QK_JontyISOSprite,
    QK_RoomFlagStatusBox,
    QK_BloodFountain,
    QK_TileTop,
    QK_ListEnd,
};

// Trial for Win64 MinGW. All items belong to the same fixed, 128 MiB
// frame pool. Keep offsets one-based so a zeroed bucket is still empty.
// Keep the original 8-byte record alignment, including for sprite pointers.
#if defined(ENDLESS_COMPACT_BUCKETS) && defined(_WIN64) && defined(__GNUC__)
#if POLY_POOL_SIZE > 0xFFFFFFFFu
#error The frame pool no longer fits in a 32-bit link
#endif
typedef uint32_t BucketLink;
struct __attribute__((aligned(8))) BasicQ {
  BucketLink next;
  QKind kind;
};
static inline BucketLink bucket_link(struct BasicQ *p)
{
    // Only called on freshly allocated records. Null links are copied directly.
    return 1u + (uint32_t)((unsigned char *)p - poly_pool);
}
static inline struct BasicQ *bucket_item(BucketLink link)
{
    return link ? (struct BasicQ *)(poly_pool + (link - 1u)) : NULL;
}
#else
typedef struct BasicQ *BucketLink;
struct BasicQ {
  BucketLink next;
  QKind kind;
};
static inline BucketLink bucket_link(struct BasicQ *p) { return p; }
static inline struct BasicQ *bucket_item(BucketLink link) { return link; }
#endif

struct BucketKindPolygonStandard {
    struct BasicQ b;
    unsigned short block;
    struct PolyPoint vertex_first;
    struct PolyPoint vertex_second;
    struct PolyPoint vertex_third;
    /* Endless Keeper (depth effects, 2026-12-04): each vertex's place in the world (map units: x and y from the
       camera's subtile, h up from the floor's foot), when world_known; set by the dungeon view's columns */
    int32_t world[3][3];
    unsigned char world_known;
    unsigned char ground;   /* Endless (ICE_SHADER edges): 1 a floor-level top (one cube high), of subtile gx, gy */
    int32_t gx, gy;
};

// Two immutable, unit-size world triangles. Store the anchor once per
// instance. Screen projection and lighting are sampled anew every frame.
struct TileTop {
    struct BasicQ b;
    uint16_t block;
    uint8_t ground, lower;
    int32_t gx, gy;
    int32_t x, y, height;
    int16_t screen[3][2];
    uint16_t shade[3];
};

static inline void tile_top_expand(const struct TileTop *t, struct BucketKindPolygonStandard *p)
{
    static const uint8_t corner[2][3][2] = {
        {{0,0},{1,0},{1,1}}, {{1,1},{0,1},{0,0}}
    };
    struct PolyPoint *v[3] = {&p->vertex_first, &p->vertex_second, &p->vertex_third};
    p->b.next = t->b.next;
    p->b.kind = QK_PolygonStandard;
    p->block = t->block;
    p->ground = t->ground;
    p->gx = t->gx;
    p->gy = t->gy;
    p->world_known = 1;
    for (int k = 0; k < 3; ++k)
    {
        const int dx = corner[t->lower][k][0], dy = corner[t->lower][k][1];
        v[k]->X = t->screen[k][0];
        v[k]->Y = t->screen[k][1];
        v[k]->U = dx * 0x1FFFFF;
        v[k]->V = dy * 0x1FFFFF;
        v[k]->S = (long)t->shade[k] << 8;
        p->world[k][0] = t->x + dx * COORD_PER_STL;
        p->world[k][1] = t->y + dy * COORD_PER_STL;
        p->world[k][2] = t->height;
    }
}

struct BucketKindPolygonNearFP {
    struct BasicQ b;
    unsigned char subtype;
    unsigned short block;
    struct PolyPoint vertex_first;
    struct PolyPoint vertex_second;
    struct PolyPoint vertex_third;
    unsigned char ground;   /* Endless (ICE_SHADER edges): as BucketKindPolygonStandard */
    int32_t gx, gy;
    struct XYZ coordinate_first;
    struct XYZ coordinate_second;
    struct XYZ coordinate_third;
};

struct BucketKindJontySprite {
    struct BasicQ b;
    struct Thing *thing;
    long scr_x;
    long scr_y;
    long depth_fade;
    long bucket_idx;
};

struct BucketKindCreatureShadow {
    struct BasicQ b;
    unsigned short color_value;
    struct PolyPoint vertex_first;
    struct PolyPoint vertex_second;
    struct PolyPoint vertex_third;
    struct PolyPoint vertex_fourth;
    long angle;
    unsigned short anim_sprite;
    unsigned char current_frame;
    long bucket_idx;
};

struct BucketKindSlabSelector {
    struct BasicQ b;
    unsigned short color_value;
    struct PolyPoint p;
};

struct BucketKindCreatureStatus { // sizeof = 24
    struct BasicQ b;
    unsigned char padding[3];
    struct Thing *thing;
    long x;
    long y;
    long z;
};

#define SHADOW_SOURCES_MAX_COUNT 4
struct NearestLights {
    struct Coord3d coord[SHADOW_SOURCES_MAX_COUNT];
};

struct BucketKindTexturedQuad { // sizeof = 54
    struct BasicQ b;
    unsigned char orient;
    long texture_idx;
    long texture_x;
    long texture_y;
    struct Coord2d texture_scroll;
    long zoom_x;
    long zoom_y;
    long shade_intensity0;
    long shade_intensity1;
    long shade_intensity2;
    long shade_intensity3;
    long marked_mode;
};

struct BucketKindFloatingGoldText { // BasicQ type 16
    struct BasicQ b;
    long x;
    long y;
    long lvl;
};

struct BucketKindRoomFlag { // BasicQ type 17,19
    struct BasicQ b;
    unsigned short lvl;
    long x;
    long y;
};

extern BucketLink buckets[BUCKETS_COUNT];

/******************************************************************************/
#ifdef __cplusplus
}
#endif
#endif // DK_ENGNBUCKETS_H
