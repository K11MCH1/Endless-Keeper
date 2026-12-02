/******************************************************************************/
// Dungeon Keeper - Renderer Abstraction Layer
/******************************************************************************/
/** @file RenderScale.h
 *     Endless Keeper: a screen rectangle at the 3D view's supersampling scale (OpenGL and Vulkan).
 * @par Purpose:
 *     While the 3D view is drawn into the bigger supersampling target (keeperfx.cfg SUPERSAMPLING, 2026-12-02), its
 *     viewports and clip rectangles, given in screen pixels, are scaled by the same factors; edges are rounded on
 *     their own so neighbouring rectangles still meet.
 */
/******************************************************************************/
#pragma once

#include <cmath>

inline void ek_scale_rect(float sx, float sy, int& x, int& y, int& w, int& h)
{
    if ((sx == 1.0f) && (sy == 1.0f))
        return;
    const int x0 = (int)lroundf((float)x * sx), x1 = (int)lroundf((float)(x + w) * sx);
    const int y0 = (int)lroundf((float)y * sy), y1 = (int)lroundf((float)(y + h) * sy);
    x = x0;
    y = y0;
    w = x1 - x0;
    h = y1 - y0;
}
