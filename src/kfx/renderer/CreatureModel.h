/******************************************************************************/
// Endless Keeper - 3D creature models
/******************************************************************************/
/** @file CreatureModel.h
 *     Creatures drawn as rigged 3D models in the dungeon view (keeperfx.cfg CREATURE_MODELS; OpenGL and Vulkan).
 * @par Purpose:
 *     A model file (fxdata/model_<creature name>.dat, made by tools/creature-models/export_model.py from a rigged,
 *     animated GLB) holds the mesh, its bones' matrices for every frame of its clips (baked), and a true-colour
 *     texture. The engine (engine_render.c) works out, per creature drawn, one affine map from model space to the
 *     view's pixels and depth bucket - the dungeon view's projection is affine - and hands it with the clip's frame to
 *     the renderer, which skins the mesh on the GPU. Loaded on the game thread on first use, never freed while the
 *     game runs (the renderer keeps pointers).
 */
/******************************************************************************/
#ifndef KFX_RENDERER_CREATUREMODEL_H
#define KFX_RENDERER_CREATUREMODEL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct CreatureModel;

/** Game thread: the model of creature kind `crmodel` (fxdata/model_<code name in lower case>.dat), loaded once;
 *  NULL when it has none. */
const struct CreatureModel* creature_model_for(int crmodel);
/** Game thread: a model that belongs to no creature kind (fxdata/model_<stem in lower case>.dat; the Keepsakes
 *  diamonds), loaded once; NULL when there is no such file. */
const struct CreatureModel* object_model_named(const char* stem);
/** The clip called `name`: its first row in the bone table, its frame count and frames per second; 0 when none. */
int creature_model_clip(const struct CreatureModel* m, const char* name, int* first_row, int* frames, float* fps);
/** The lowest point of the clip's first frame (model units; 0 = the rest pose's feet; below 0 for a pose that reaches
 *  lower, e.g. the "held" clip's dangling feet); 0 when the model has no such clip. */
float creature_model_clip_low(const struct CreatureModel* m, const char* name);
/** Rest-pose height in model units (metres). */
float creature_model_height(const struct CreatureModel* m);
/** Rest-pose reach: the largest x/y distance from the origin (model units). */
float creature_model_radius(const struct CreatureModel* m);
/** 1 when bone-table row `row` and the next frame of its clip (the first one after the last) are too far apart to be
 *  mixed: mixing two bone matrices that turn a lot between frames shrinks or stretches the mesh (a hand swung far in
 *  one frame, the jump from a non-looping clip's end back to its start). Such a pair is shown frame by frame. */
int creature_model_row_jumps(const struct CreatureModel* m, int row);

/** One creature drawn as its model (game thread -> renderer). A model point p = (x, y, z, 1) lands on view pixel
 *  (xf row 0 . p, xf row 1 . p) / (w . p), at depth bucket xf row 2 . p: w is (0, 0, 0, 1) in the dungeon view (affine)
 *  and the view depth in Possession (perspective). */
struct CreatureMeshDraw {
    const struct CreatureModel* model;
    float xf[12];      /* model -> view pixel x, view pixel y, depth bucket: three rows of (x, y, z, 1) */
    float w[4];        /* the divisor's row (see above) */
    float nrm[9];      /* model -> screen-space normal (x right, y down, z toward the viewer): three rows */
    float light[4];    /* screen-space direction toward the light (unit), how much it counts (0..1) */
    float frames[3];   /* the two bone-table rows and the mix between them */
    float mist_pose[6]; /* local root xyz, scaled cosine and sine, vertical scale (subtiles) */
    float shade;       /* brightness: 1 = fully lit */
    float flash[4];    /* rgb, amount: the hit and the Hand's blink */
    float shine[4];    /* gem shine (the Keepsakes diamonds): sparkle, fire, rim, on (1); creatures: all 0 */
};

#ifdef __cplusplus
}

#include <vector>

/** The file's contents (renderer side). */
struct CreatureModel {
    int kind = 0;
    uint32_t vertex_count = 0, index_count = 0, bone_count = 0, tex_w = 0, tex_h = 0, row_count = 0;
    float height = 0.0f, radius = 0.0f;
    std::vector<uint8_t> vertices;   // 40 bytes each: f32 pos[3], f32 normal[3], f32 uv[2], u8 joints[4], u8 weights[4]
    std::vector<uint16_t> indices;   // triangles
    std::vector<float> bones;        // row_count rows of bone_count x 3x4 matrices (RGBA32F, bone_count*3 texels a row)
    std::vector<uint8_t> row_jumps;  // per row: 1 when it must not be mixed with its clip's next frame
    std::vector<uint8_t> texture;    // RGBA8, first row = v 0
    struct Clip { char name[16]; int first_row; int frames; float fps; float low; };
    std::vector<Clip> clips;
};
#endif

#endif // KFX_RENDERER_CREATUREMODEL_H
