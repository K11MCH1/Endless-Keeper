/******************************************************************************/
/** @file world_forest.h
 *     Endless world Dark Forest path network, protected slab mask, structure
 *     entrance access paths, and post-generation accessibility validation.
 * @par Purpose:
 *     Pure deterministic world-coordinate planner (no engine globals), shared
 *     by world_stream.c and standalone generator verification tests.
 *
 *     Logical generation priority (generator version >= WG_FOREST_ROADS_VERSION):
 *       1. Base terrain and biome boundaries (world_gen.c).
 *       2. Structure locations, footprints and entrances (strongholds, vaults,
 *          reward caves, portals, keepers, set pieces).
 *       3. Main path network (organic, irregular, 3-5 slabs wide, loops/forks).
 *       4. Entrance access paths (2-3 slabs wide, entrance plazas, multi-route
 *          for larger fortresses, preserving doors/traps/moats/bridges).
 *       5. Protected slab mask (paths, entrances, courtyards, bridge approaches).
 *       6. Dark Forest Tall Grass on eligible, unprotected slabs only.
 *       7. Accessibility validation (end-to-end BFS connectivity & auto-repair).
 */
/******************************************************************************/
#ifndef WORLD_FOREST_H
#define WORLD_FOREST_H

#include <stdint.h>
#include "world_gen.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Bit 5 of slab_ext / slab_ext_initial: Dark Forest slab cleared of Tall Grass
 *  (claimable Dark Forest dirt path, entrance, courtyard, or protected floor). */
#define SLAB_EXT_FOREST_PATH 0x20u

#define WF_MAX_ENTRANCES 4
#define WF_MAX_SITES     96
#define WF_HUB_CELL      36

enum WfSiteKind {
    WfS_Fortress = 0,
    WfS_Outpost,
    WfS_Vault,
    WfS_Reward,
    WfS_Portal,
    WfS_Keeper,
    WfS_SetPiece
};

/** One exterior structure entrance threshold to connect to the path network. */
struct WfEntrance {
    int64_t x, y;      /**< Exterior threshold slab (just outside door or outer moat shore). */
    int8_t dx, dy;     /**< Outward unit direction away from the structure. */
    uint8_t width;     /**< Unobstructed entrance width in slabs (typically 2-3). */
    uint8_t plaza;     /**< 1: add open staging space immediately outside entrance. */
    uint8_t bridged;   /**< 1: intentional moat/bridge crossing behind threshold. */
};

/** One structure footprint and its entrances in world slab coordinates. */
struct WfSite {
    int kind;
    int64_t x1, y1, x2, y2; /**< Inclusive world slab bounding box. */
    int64_t cx, cy;         /**< Site centre in world slabs. */
    int tier;               /**< Stronghold tier (0..4) or 0. */
    uint8_t multi_route;    /**< 1: larger fortress that should get a second access branch. */
    int nentrances;
    struct WfEntrance ent[WF_MAX_ENTRANCES];
    /** Optional per-cell footprint mask covering [x1..x2] x [y1..y2]:
     *    0 = natural terrain outside the structure
     *    1 = solid / defended structure interior (walls, rooms, doors, moats, islands)
     *    2 = walkable structure approach / courtyard / vestibule / gallery to protect. */
    int mask_w, mask_h;
    uint8_t *mask;          /**< Owned by caller/collector if non-NULL. */
};

/** Optional callback to append engine-level sites (Hero Fortresses, Hero Outposts,
 *  Set Pieces) whose bounding box intersects [x1..x2] x [y1..y2].
 *  Must be deterministic and independent of chunk discovery order. */
typedef int (*WfSiteQueryFn)(void *ctx, int64_t x1, int64_t y1, int64_t x2, int64_t y2,
    struct WfSite *out, int max_out);

/** Per-slab output flags for a single 16x16 chunk (index ly * WG_CHUNK + lx). */
enum WfChunkFlags {
    WF_CHUNK_PROTECTED = 0x01, /**< Protected from Tall Grass (SLAB_EXT_FOREST_PATH). */
    WF_CHUNK_MAIN_ROAD = 0x02, /**< Part of the main Dark Forest path network. */
    WF_CHUNK_ACCESS    = 0x04, /**< Part of a structure entrance access path or plaza. */
    WF_CHUNK_CARVE     = 0x08, /**< Earth neck carved to SlbT_PATH to keep route continuous. */
    WF_CHUNK_REPAIRED  = 0x10  /**< Cleared during Stage 7 accessibility validation. */
};

struct WfChunkPlan {
    uint8_t flags[WG_CHUNK_CELLS];
    int entrances_checked;
    int entrances_connected;
    int repairs_made;
};

/** Generates and validates the Dark Forest path network, structure entrance access
 *  paths, protected slab mask, and accessibility repairs for world chunk (cx, cy).
 *  Pure function of (w, cx, cy, extra_sites): deterministic and order-independent.
 *  Returns 0 on success (even if the chunk has no Dark Forest slabs), -1 on error. */
int wf_plan_chunk(struct WgWorld *w, int32_t cx, int32_t cy,
    WfSiteQueryFn extra_sites, void *extra_ctx, struct WfChunkPlan *out);

/** Deterministic natural grass cover (1 = short grass, 2 = tall grass) for an
 *  unprotected Dark Forest slab at world slab (wx, wy) in generator v15+. */
int wf_grass_cover_world(uint64_t seed, int64_t wx, int64_t wy);

/** Query the same sites used by the road planner. Release with wf_free_sites. */
int wf_query_sites(struct WgWorld *w, int64_t x1, int64_t y1, int64_t x2, int64_t y2,
    WfSiteQueryFn extra_sites, void *extra_ctx, struct WfSite *sites, int max_sites);
void wf_preview_roads(struct WgWorld *w, struct WgChunk *ch);

/** Frees any dynamically allocated masks inside sites[0..count-1]. */
void wf_free_sites(struct WfSite *sites, int count);

/** Populates a Special Cave (Vault) WfSite from a WgStructRef (ref->vault != 0). */
void wf_build_vault_site(const struct WgStructRef *ref, struct WfSite *out);

#ifdef __cplusplus
}
#endif

#endif /* WORLD_FOREST_H */
