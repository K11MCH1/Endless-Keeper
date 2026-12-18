/******************************************************************************/
// Endless Keeper - 3D creature models
/******************************************************************************/
/** @file CreatureModel.cpp
 *     Loads the creature model files (see CreatureModel.h).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kfx/renderer/CreatureModel.h"

#include "bflib_basics.h"
#include "config.h"
#include "config_creature.h"

#include <cctype>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <zlib.h>
#include "post_inc.h"

namespace {

std::unordered_map<int, std::unique_ptr<CreatureModel>> g_models;   // by creature kind; null = it has none

uint32_t rd32(const unsigned char* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
float rdf(const unsigned char* p) { uint32_t u = rd32(p); float f; memcpy(&f, &u, 4); return f; }

std::unordered_map<std::string, std::unique_ptr<CreatureModel>> g_named;   // object models by file stem

std::unique_ptr<CreatureModel> load_file(const char* stem, int crmodel);

std::unique_ptr<CreatureModel> load(int crmodel)
{
    const char* code = creature_code_name((ThingModel)crmodel);
    if ((code == nullptr) || (code[0] == '\0'))
        return nullptr;
    return load_file(code, crmodel);
}

/* fxdata/model_<stem in lower case>.dat */
std::unique_ptr<CreatureModel> load_file(const char* stem, int crmodel)
{
    char name[64];
    snprintf(name, sizeof(name), "model_%s.dat", stem);
    for (char* c = name; *c; c++)
        *c = (char)tolower((unsigned char)*c);
    const char* fname = prepare_file_path(FGrp_FxData, name);
    FILE* f = (fname != nullptr) ? fopen(fname, "rb") : nullptr;
    if (f == nullptr)
        return nullptr;
    std::vector<unsigned char> file;
    unsigned char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        file.insert(file.end(), buf, buf + n);
    fclose(f);
    if ((file.size() < 16) || (memcmp(file.data(), "EKMD", 4) != 0) || (rd32(&file[4]) != 1))
    {
        ERRORLOG("Creature models: %s is not a model file", fname);
        return nullptr;
    }
    const uint32_t usize = rd32(&file[8]), zsize = rd32(&file[12]);
    if ((usize < 32) || (usize > (64u << 20)) || (16 + (size_t)zsize > file.size()))
    {
        ERRORLOG("Creature models: %s is damaged", fname);
        return nullptr;
    }
    std::vector<unsigned char> body(usize);
    uLongf out_len = (uLongf)usize;
    if ((uncompress(body.data(), &out_len, &file[16], zsize) != Z_OK) || (out_len != usize))
    {
        ERRORLOG("Creature models: %s does not unpack", fname);
        return nullptr;
    }
    std::unique_ptr<CreatureModel> m(new CreatureModel());
    m->kind = crmodel;
    const unsigned char* p = body.data();
    m->vertex_count = rd32(p); m->index_count = rd32(p + 4); m->bone_count = rd32(p + 8);
    const uint32_t clip_count = rd32(p + 12);
    m->tex_w = rd32(p + 16); m->tex_h = rd32(p + 20);
    m->height = rdf(p + 24); m->radius = rdf(p + 28);
    size_t at = 32;
    const size_t vbytes = (size_t)m->vertex_count * 40, ibytes = (size_t)m->index_count * 2;
    if ((m->vertex_count == 0) || (m->vertex_count > 65535) || (m->index_count % 3 != 0) || (m->bone_count == 0) ||
        (m->bone_count > 255) || (clip_count == 0) || (clip_count > 64) || (m->tex_w == 0) || (m->tex_h == 0) ||
        (m->tex_w > 4096) || (m->tex_h > 4096) || !(m->height > 0.0f) || (at + vbytes + ibytes > body.size()))
    {
        ERRORLOG("Creature models: %s is damaged", fname);
        return nullptr;
    }
    m->vertices.assign(body.begin() + at, body.begin() + at + vbytes);
    at += vbytes;
    m->indices.resize(m->index_count);
    memcpy(m->indices.data(), &body[at], ibytes);
    at += ibytes;
    for (uint32_t i = 0; i < m->index_count; i++)
        if (m->indices[i] >= m->vertex_count)
        {
            ERRORLOG("Creature models: %s is damaged", fname);
            return nullptr;
        }
    for (uint32_t i = 0; i < m->vertex_count; i++)
        for (int j = 0; j < 4; j++)
            if (m->vertices[(size_t)i * 40 + 32 + j] >= m->bone_count)
                m->vertices[(size_t)i * 40 + 32 + j] = 0;
    const size_t row_floats = (size_t)m->bone_count * 12;
    for (uint32_t c = 0; c < clip_count; c++)
    {
        if (at + 24 > body.size())
            break;
        CreatureModel::Clip clip;
        memcpy(clip.name, &body[at], 16);
        clip.name[15] = '\0';
        clip.frames = (int)rd32(&body[at + 16]);
        clip.fps = rdf(&body[at + 20]);
        at += 24;
        if ((clip.frames <= 0) || (clip.frames > 4096) || (at + (size_t)clip.frames * row_floats * 4 > body.size()))
            break;
        clip.first_row = (int)m->row_count;
        const size_t old = m->bones.size();
        m->bones.resize(old + (size_t)clip.frames * row_floats);
        memcpy(&m->bones[old], &body[at], (size_t)clip.frames * row_floats * 4);
        at += (size_t)clip.frames * row_floats * 4;
        m->row_count += (uint32_t)clip.frames;
        if (!(clip.fps > 0.0f))
            clip.fps = 24.0f;
        m->clips.push_back(clip);
    }
    const size_t tbytes = (size_t)m->tex_w * m->tex_h * 4;
    if ((m->clips.size() != clip_count) || (at + tbytes != body.size()))
    {
        ERRORLOG("Creature models: %s is damaged", fname);
        return nullptr;
    }
    m->texture.assign(body.begin() + at, body.end());
    /* stray pieces: a model may carry loose triangles away from its body (Meshy's Imp has a sparse 80-triangle piece
       spread round it down to the ground plane, which made its "feet at 0" lie one body height under the real feet).
       The body is the piece with the most triangles; a small piece (under 2% of the triangles) that reaches more than
       35% of the body's size outside the body's box is left out (eyes, ears, the sack's knot, a tool in the hand stay
       near it). The model is then moved so the kept pieces' lowest rest-pose point is at 0. */
    std::vector<uint32_t> parent(m->vertex_count);
    for (uint32_t i = 0; i < m->vertex_count; i++)
        parent[i] = i;
    auto find = [&parent](uint32_t a) { while (parent[a] != a) { parent[a] = parent[parent[a]]; a = parent[a]; } return a; };
    {
        /* the file splits a point where its normal or texture place changes: points at the same place are one */
        std::unordered_map<uint64_t, uint32_t> at_place;
        for (uint32_t i = 0; i < m->vertex_count; i++)
        {
            uint64_t key = 1469598103934665603ull;
            for (int k = 0; k < 3; k++)
            {
                const long q = lroundf(rdf(&m->vertices[(size_t)i * 40 + (size_t)k * 4]) * 10000.0f);
                key = (key ^ (uint64_t)(uint32_t)q) * 1099511628211ull;
            }
            auto it = at_place.emplace(key, i).first;
            if (it->second != i)
                parent[find(i)] = find(it->second);
        }
    }
    for (uint32_t t = 0; t + 2 < m->index_count; t += 3)
    {
        const uint32_t a = find(m->indices[t]), b = find(m->indices[t + 1]), c = find(m->indices[t + 2]);
        parent[b] = a;
        parent[find(c)] = a;
    }
    struct Piece { uint32_t tris = 0; float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f }; };
    std::unordered_map<uint32_t, Piece> pieces;
    for (uint32_t t = 0; t + 2 < m->index_count; t += 3)
    {
        Piece& pc = pieces[find(m->indices[t])];
        pc.tris++;
        for (int k = 0; k < 3; k++)
            for (int ax = 0; ax < 3; ax++)
            {
                const float v = rdf(&m->vertices[(size_t)m->indices[t + k] * 40 + (size_t)ax * 4]);
                pc.lo[ax] = std::min(pc.lo[ax], v);
                pc.hi[ax] = std::max(pc.hi[ax], v);
            }
    }
    const Piece* main_piece = nullptr;
    for (const auto& kv : pieces)
        if ((main_piece == nullptr) || (kv.second.tris > main_piece->tris))
            main_piece = &kv.second;
    const uint32_t min_tris = (m->index_count / 3) / 50;
    auto stray = [&](uint32_t root) {
        const Piece& pc = pieces[root];
        if ((main_piece == nullptr) || (&pc == main_piece) || (pc.tris >= min_tris))
            return false;
        for (int ax = 0; ax < 3; ax++)
        {
            const float pad = 0.35f * (main_piece->hi[ax] - main_piece->lo[ax]);
            if ((pc.lo[ax] < main_piece->lo[ax] - pad) || (pc.hi[ax] > main_piece->hi[ax] + pad))
                return true;
        }
        return false;
    };
    std::vector<uint16_t> kept;
    kept.reserve(m->index_count);
    std::vector<uint8_t> used(m->vertex_count, 0);
    for (uint32_t t = 0; t + 2 < m->index_count; t += 3)
    {
        if (std::strncmp(stem,"forest_",7) != 0 && stray(find(m->indices[t])))
            continue;
        for (int k = 0; k < 3; k++)
        {
            kept.push_back(m->indices[t + k]);
            used[m->indices[t + k]] = 1;
        }
    }
    const uint32_t dropped = (m->index_count - (uint32_t)kept.size()) / 3;
    if (!kept.empty())
    {
        m->indices.swap(kept);
        m->index_count = (uint32_t)m->indices.size();
    }
    auto vpos = [&m](uint32_t i, int k) { return rdf(&m->vertices[(size_t)i * 40 + (size_t)k * 4]); };
    float ground = 1e30f, top = -1e30f, reach = 0.0f;
    for (uint32_t i = 0; i < m->vertex_count; i++)
        if (used[i])
        {
            ground = std::min(ground, vpos(i, 2));
            top = std::max(top, vpos(i, 2));
            reach = std::max(reach, sqrtf(vpos(i, 0) * vpos(i, 0) + vpos(i, 1) * vpos(i, 1)));
        }
    if (!(top > ground))
    {
        ground = 0.0f;
        top = m->height;
        reach = m->radius;
    }
    /* move every point down by `ground`: the vertices, and each bone matrix B as T(-g) B T(g) so the posed mesh
       moves with them */
    for (uint32_t i = 0; i < m->vertex_count; i++)
    {
        float z = vpos(i, 2) - ground;
        memcpy(&m->vertices[(size_t)i * 40 + 8], &z, 4);
    }
    for (size_t mi = 0; mi + 12 <= m->bones.size(); mi += 12)
    {
        float* b = &m->bones[mi];
        for (int r = 0; r < 3; r++)
            b[r * 4 + 3] += b[r * 4 + 2] * ground;
        b[2 * 4 + 3] -= ground;
    }
    m->height = top - ground;
    m->radius = reach;
    /* each clip's lowest point on its first frame (the Hand fits the "held" pose by it) */
    for (CreatureModel::Clip& c : m->clips)
    {
        const float* rows = &m->bones[(size_t)c.first_row * row_floats];
        float low = 1e30f;
        for (uint32_t i = 0; i < m->vertex_count; i++)
        {
            if (!used[i])
                continue;
            const uint8_t* v = &m->vertices[(size_t)i * 40];
            const float px = vpos(i, 0), py = vpos(i, 1), pz = vpos(i, 2);
            float z = 0.0f;
            for (int k = 0; k < 4; k++)
            {
                const float w = v[36 + k] / 255.0f;
                if (w <= 0.0f)
                    continue;
                const float* b = &rows[(size_t)v[32 + k] * 12];
                z += w * (b[8] * px + b[9] * py + b[10] * pz + b[11]);
            }
            low = std::min(low, z);
        }
        c.low = (low < 1e29f) ? low : 0.0f;
    }
    /* a frame pair is a jump when the halfway mix of some bone's matrices is more than 5% off a rotation (its axes'
       lengths): the shader mixes matrices linearly */
    m->row_jumps.assign(m->row_count, 0);
    int jumps = 0;
    for (const CreatureModel::Clip& c : m->clips)
        for (int fr = 0; fr < c.frames; fr++)
        {
            const float* a = &m->bones[(size_t)(c.first_row + fr) * row_floats];
            const float* b = &m->bones[(size_t)(c.first_row + (fr + 1) % c.frames) * row_floats];
            float worst = 0.0f;
            for (uint32_t bn = 0; bn < m->bone_count; bn++)
                for (int col = 0; col < 3; col++)
                {
                    float len2 = 0.0f;
                    for (int r = 0; r < 3; r++)
                    {
                        const float v = 0.5f * (a[bn * 12 + r * 4 + col] + b[bn * 12 + r * 4 + col]);
                        len2 += v * v;
                    }
                    const float off = fabsf(sqrtf(len2) - 1.0f);
                    if (off > worst)
                        worst = off;
                }
            if (worst > 0.05f)
            {
                m->row_jumps[(size_t)(c.first_row + fr)] = 1;
                jumps++;
            }
        }
    SYNCLOG("Creature models: %s, %u triangles (%u stray dropped), %u bones, %u clips, %d frame jumps, feet raised "
            "from %.2f, height %.2f", name, m->index_count / 3, dropped, m->bone_count, clip_count, jumps, ground,
            m->height);
    return m;
}

} // namespace

extern "C" const struct CreatureModel* creature_model_for(int crmodel)
{
    auto it = g_models.find(crmodel);
    if (it == g_models.end())
        it = g_models.emplace(crmodel, load(crmodel)).first;
    return it->second.get();
}

extern "C" const struct CreatureModel* object_model_named(const char* stem)
{
    if ((stem == nullptr) || (stem[0] == '\0'))
        return nullptr;
    auto it = g_named.find(stem);
    if (it == g_named.end())
        it = g_named.emplace(stem, load_file(stem, -1)).first;
    return it->second.get();
}

extern "C" int creature_model_clip(const struct CreatureModel* m, const char* name, int* first_row, int* frames,
                                   float* fps)
{
    if (m == nullptr)
        return 0;
    for (const CreatureModel::Clip& c : m->clips)
        if (strcmp(c.name, name) == 0)
        {
            *first_row = c.first_row;
            *frames = c.frames;
            *fps = c.fps;
            return 1;
        }
    return 0;
}

extern "C" int creature_model_row_jumps(const struct CreatureModel* m, int row)
{
    if ((m == nullptr) || (row < 0) || ((size_t)row >= m->row_jumps.size()))
        return 0;
    return m->row_jumps[(size_t)row];
}

extern "C" float creature_model_clip_low(const struct CreatureModel* m, const char* name)
{
    if (m == nullptr)
        return 0.0f;
    for (const CreatureModel::Clip& c : m->clips)
        if (strcmp(c.name, name) == 0)
            return c.low;
    return 0.0f;
}

extern "C" float creature_model_height(const struct CreatureModel* m)
{
    return (m != nullptr) ? m->height : 1.0f;
}

extern "C" float creature_model_radius(const struct CreatureModel* m)
{
    return (m != nullptr) ? m->radius : 0.5f;
}
