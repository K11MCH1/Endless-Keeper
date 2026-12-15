#include "pre_inc.h"
#include "kfx/renderer/opengl/GLCursorLayer.h"
#include "kfx/renderer/opengl/GLUIRenderer.h"
#include "kfx/renderer/opengl/GLWorldViewRenderer.h"
#include "bflib_sprite.h"
#include "bflib_vidraw.h" // lbSpriteReMapPtr
#include "engine_render.h"  // resolve_keepersprite_cursor_geometry()
#include "kfx/renderer/SpriteScale.h"
#include "kfx/renderer/PointerPicture.h"
#include <algorithm>
#include "post_inc.h"

namespace {

/* Endless Keeper: making the pointer's picture at its drawn size. One axis: for each of dn new pixels, the old pixels
   it takes and their weights - the area each covers when smaller (every old pixel counted), a smooth sample between
   two when bigger. */
struct AxisTap { int i; float w; };

std::vector<std::vector<AxisTap>> axis_taps(int sn, int dn)
{
    std::vector<std::vector<AxisTap>> taps((size_t)dn);
    const double scale = (double)sn / (double)dn;
    for (int o = 0; o < dn; o++)
    {
        std::vector<AxisTap>& t = taps[(size_t)o];
        if (dn <= sn)
        {
            const double a = o * scale, b = (o + 1) * scale;
            for (int i = (int)a; (i < sn) && ((double)i < b); i++)
            {
                const double w = std::min(b, (double)(i + 1)) - std::max(a, (double)i);
                if (w > 0.0)
                    t.push_back({i, (float)(w / scale)});
            }
        }
        else
        {
            const double c = std::max(0.0, (o + 0.5) * scale - 0.5);
            const int i0 = std::min((int)c, sn - 1), i1 = std::min(i0 + 1, sn - 1);
            const float f = (i1 == i0) ? 0.0f : (float)(c - (double)i0);
            t.push_back({i0, 1.0f - f});
            if (f > 0.0f)
                t.push_back({i1, f});
        }
    }
    return taps;
}

/* The picture (premultiplied, sw x sh) at dw x dh, premultiplied */
std::shared_ptr<const std::vector<uint8_t>> scale_picture(const unsigned char* src, int sw, int sh, int dw, int dh)
{
    const std::vector<std::vector<AxisTap>> tx = axis_taps(sw, dw), ty = axis_taps(sh, dh);
    std::vector<float> rows((size_t)dw * (size_t)sh * 4); // each old row at the new width
    for (int y = 0; y < sh; y++)
        for (int x = 0; x < dw; x++)
        {
            float* d = &rows[((size_t)y * dw + x) * 4];
            for (const AxisTap& t : tx[(size_t)x])
            {
                const unsigned char* p = src + ((size_t)y * sw + t.i) * 4;
                for (int k = 0; k < 4; k++)
                    d[k] += (float)p[k] * t.w;
            }
        }
    std::shared_ptr<std::vector<uint8_t>> out = std::make_shared<std::vector<uint8_t>>((size_t)dw * (size_t)dh * 4);
    for (int y = 0; y < dh; y++)
        for (int x = 0; x < dw; x++)
        {
            float acc[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            for (const AxisTap& t : ty[(size_t)y])
            {
                const float* p = &rows[((size_t)t.i * dw + x) * 4];
                for (int k = 0; k < 4; k++)
                    acc[k] += p[k] * t.w;
            }
            uint8_t* d = out->data() + ((size_t)y * dw + x) * 4;
            const int a = std::min(255, std::max(0, (int)(acc[3] + 0.5f)));
            d[3] = (uint8_t)a;
            for (int k = 0; k < 3; k++)
                d[k] = (uint8_t)std::min(a, std::max(0, (int)(acc[k] + 0.5f))); // (premultiplied: never above alpha)
        }
    return out;
}

} // namespace

void GLCursorLayer::SubmitPointerSprite(const struct TbSprite* spr, int32_t x, int32_t y, int units_per_px)
{
    m_has_picture = false;
    // reject unpackable sprite.
    if (!m_ui || !spr || spr->SWidth == 0 || spr->SHeight == 0) { m_has_pointer = false; return; }
    /* Endless Keeper: a sprite with a true-colour picture (PointerPicture.h: the menus' pointer) is drawn as that,
       made here at the size the sprite would be drawn */
    const PointerPicture* pic = RendererPointerPictureFor(spr);
    if (pic != nullptr)
    {
        const int dw = (pic->draw_w * units_per_px + 8) / 16;
        const int dh = (int)(((int64_t)dw * pic->h + pic->w / 2) / pic->w);
        if ((dw > 0) && (dh > 0) && (dw <= 4096) && (dh <= 4096))
        {
            if (!m_picture || (pic->gen != m_picture_src_gen) || (dw != m_picture_w) || (dh != m_picture_h))
            {
                m_picture = scale_picture(pic->rgba, pic->w, pic->h, dw, dh);
                m_picture_src_gen = pic->gen;
                m_picture_w = dw;
                m_picture_h = dh;
                m_picture_gen++;
            }
            m_picture_x = x - (int32_t)(((int64_t)pic->hot_x * dw + pic->w / 2) / pic->w);
            m_picture_y = y - (int32_t)(((int64_t)pic->hot_y * dh + pic->h / 2) / pic->h);
            m_has_picture = true;
            m_has_pointer = false;
            return;
        }
    }
    m_pointer_handle = m_ui->ResolveSprite(spr);
    m_pointer_x = x;
    m_pointer_y = y;
    m_pointer_units_per_px = units_per_px;
    m_has_pointer = (m_pointer_handle != kInvalidSpriteHandle);
}

void GLCursorLayer::SubmitKeeperHandSprite(short x, short y, unsigned short kspr_base,
                                          short angle, unsigned char sprgroup,
                                          int32_t scale, TbDrawFlagsMask draw_flags)
{
    int32_t draw_idx = -1;
    const unsigned char* data = nullptr;
    int src_w = 0, src_h = 0;
    struct SpriteScale sprite_scale;
    if (!resolve_keepersprite_cursor_geometry(x, y, kspr_base, angle, sprgroup, (long)scale,
            &sprite_scale, &draw_idx, &data, &src_w, &src_h))
    {
        return;
    }
    if (!m_world)
        return;

    m_world->BeginCursorCapture();
    m_world->SubmitKeeperSprite(&sprite_scale, data, src_w, src_h, src_h,
                                (unsigned int)draw_flags, (draw_flags & Lb_SPRITE_REMAP) ? lbSpriteReMapPtr : nullptr,
                                draw_idx); /* (endless: a held creature's colour remap, the Sahuagin's skin) */
    m_world->EndCursorCapture();
}

void GLCursorLayer::Draw()
{
    DrawSnapshot(Snapshot());
}

void GLCursorLayer::Clear()
{
    m_has_pointer = false;
    m_pointer_handle = kInvalidSpriteHandle;
    m_has_picture = false;
}

GLCursorSnapshot GLCursorLayer::Snapshot() const
{
    GLCursorSnapshot s;
    s.has_pointer = m_has_pointer;
    s.handle = m_pointer_handle;
    s.x = m_pointer_x;
    s.y = m_pointer_y;
    s.units_per_px = m_pointer_units_per_px;
    s.has_picture = m_has_picture;
    if (m_has_picture)
    {
        s.picture = m_picture;
        s.pic_x = m_picture_x;
        s.pic_y = m_picture_y;
        s.pic_w = m_picture_w;
        s.pic_h = m_picture_h;
        s.pic_gen = m_picture_gen;
    }
    return s;
}

void GLCursorLayer::DrawSnapshot(const GLCursorSnapshot& s)
{
    if (s.has_pointer && m_ui)
        m_ui->DrawGlyphQuad(s.handle, (float)s.x, (float)s.y,
                            s.units_per_px, 1.0f, 1.0f, 1.0f, 1.0f);
}
