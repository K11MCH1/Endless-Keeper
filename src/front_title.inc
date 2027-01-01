/* Main-menu title rasterizer. The decoded image stays read-only until
 * both synchronous passes have finished. See tests/rendering/title.c. */
/** One pixel of the title at (fx, fy) in its own pixels, smoothly (premultiplied). */
static void fm_title_sample(float fx, float fy, float out[4])
{
    const int sw = fm_title_w, sh = fm_title_h;
    fx = fminf(fmaxf(fx, 0.0f), (float)(sw - 1));
    fy = fminf(fmaxf(fy, 0.0f), (float)(sh - 1));
    const int ix = (int)fx, iy = (int)fy;
    const int jx = min(ix + 1, sw - 1), jy = min(iy + 1, sh - 1);
    const float ax = fx - (float)ix, ay = fy - (float)iy;
    const unsigned char *p00 = fm_title_px + ((size_t)iy * sw + ix) * 4, *p10 = fm_title_px + ((size_t)iy * sw + jx) * 4;
    const unsigned char *p01 = fm_title_px + ((size_t)jy * sw + ix) * 4, *p11 = fm_title_px + ((size_t)jy * sw + jx) * 4;
    for (int k = 0; k < 4; k++)
    {
        const float top = (float)p00[k] + ((float)p10[k] - (float)p00[k]) * ax;
        const float bot = (float)p01[k] + ((float)p11[k] - (float)p01[k]) * ax;
        out[k] = top + (bot - top) * ay;
    }
}

struct FmTitleRows {
    struct UiCanvas *c;
    int tw, th, dx, dy, radius;
    float *alpha, *shadow;
};

/* The title canvas starts clear. Each job writes just its own rows, keeping
 * the unrounded alpha until the shadow has been composited. */
static void fm_title_rows(uint32_t first, uint32_t end, uint32_t thread, void *args)
{
    (void)thread;
    const struct FmTitleRows *job = args;
    const int tw = job->tw, cw = job->c->w;
    const float sx = (float)fm_title_w / tw, sy = (float)fm_title_h / job->th;
    const int kx = max(1, (int)ceilf(sx)), ky = max(1, (int)ceilf(sy));
    const float inv = 1.0f / (float)(kx * ky);
    for (uint32_t y = first; y < end; ++y)
    {
        unsigned char *dst = job->c->px + (size_t)y * cw * 4;
        for (int x = 0; x < tw; ++x)
        {
            float acc[4] = {0}, smp[4];
            for (int j = 0; j < ky; ++j)
                for (int i = 0; i < kx; ++i)
                {
                    fm_title_sample(((float)x + ((float)i + 0.5f) / (float)kx) * sx - 0.5f,
                        ((float)y + ((float)j + 0.5f) / (float)ky) * sy - 0.5f, smp);
                    for (int k = 0; k < 4; ++k)
                        acc[k] += smp[k];
                }
            for (int k = 0; k < 3; ++k)
                dst[x * 4 + k] = (unsigned char)fminf(255.0f, acc[k] * inv + 0.5f);
            if (job->alpha)
                job->alpha[(size_t)y * tw + x] = acc[3] * inv;
            else
                dst[x * 4 + 3] = (unsigned char)fminf(255.0f, acc[3] * inv + 0.5f);
        }
        if (!job->alpha) continue;
        const int r = job->radius;
        for (int x = 0; x < cw; ++x)
        {
            const int left = max(0, x - job->dx - r);
            const int right = min(tw - 1, x - job->dx + r);
            float sum = 0.0f;
            for (int xx = left; xx <= right; ++xx)
                sum += job->alpha[(size_t)y * tw + xx] / 255.0f;
            job->shadow[(size_t)y * cw + x] = sum / (float)(2 * r + 1);
        }
    }
}

/* All horizontal rows are ready. The black shadow affects only alpha in
 * premultiplied RGBA. Keep the colour channels from the sampling pass. */
static void fm_shadow_rows(uint32_t first, uint32_t end, uint32_t thread, void *args)
{
    (void)thread;
    const struct FmTitleRows *job = args;
    const int tw = job->tw, cw = job->c->w, r = job->radius;
    for (int y = (int)first; y < (int)end; ++y)
    {
        const int top = max(0, y - job->dy - r);
        const int bottom = min(job->th - 1, y - job->dy + r);
        unsigned char *dst = job->c->px + (size_t)y * cw * 4;
        for (int x = 0; x < cw; ++x)
        {
            float sum = 0.0f;
            for (int yy = top; yy <= bottom; ++yy)
                sum += job->shadow[(size_t)yy * cw + x];
            const float sa = sum / (float)(2 * r + 1) * 0.62f * 255.0f;
            const float a = x < tw && y < job->th ? job->alpha[(size_t)y * tw + x] : 0.0f;
            const float out = a + sa * (1.0f - a / 255.0f);
            dst[x * 4 + 3] = (unsigned char)fminf(255.0f, out + 0.5f);
        }
    }
}

static void fm_render_title(struct UiCanvas *c, int tw, int th, int dx, int dy, int r, TbBool flat)
{
    float *alpha = flat ? NULL : malloc((size_t)tw * th * sizeof(float));
    float *shadow = alpha ? malloc((size_t)c->w * th * sizeof(float)) : NULL;
    struct FmTitleRows job = {c, tw, th, dx, dy, r, shadow ? alpha : NULL, shadow};
    if (c->parallel_for && th >= 16)
        c->parallel_for(th, 4, fm_title_rows, &job);
    else
        fm_title_rows(0, th, 0, &job);
    if (shadow)
    {
        if (c->parallel_for && th >= 16)
            c->parallel_for(c->h, 4, fm_shadow_rows, &job);
        else
            fm_shadow_rows(0, c->h, 0, &job);
    }
    free(alpha);
    free(shadow);
}
