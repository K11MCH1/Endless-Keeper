/******************************************************************************/
// Endless Keeper - a true-colour picture drawn in place of a pointer sprite
/******************************************************************************/
/** @file PointerPicture.h
 *     The picture RendererSetPointerPicture sets (RendererManager.h; 2026-12-07, the user: the main menu's cursor in
 *     high resolution). GLCursorLayer (OpenGL and Vulkan) asks for it when the pointer sprite is handed over, makes
 *     it at the size the sprite would be drawn and puts it in the cursor's snapshot; the renderer draws it with the
 *     cursor, in the true-colour pictures' last slot (UIImage.h, UI_IMAGE_POINTER). The software renderer draws the
 *     sprite.
 */
/******************************************************************************/
#pragma once

#include <cstdint>

struct TbSprite;

struct PointerPicture {
    const struct TbSprite* spr = nullptr;
    int spr_w = 0, spr_h = 0;            /* the sprite's size when it was set (only that sprite, not another at its address) */
    const unsigned char* rgba = nullptr; /* premultiplied, w x h, top row first; the caller's */
    int w = 0, h = 0;
    int hot_x = 0, hot_y = 0;            /* the picture's pixel on the spot where the sprite's top-left corner is drawn */
    int draw_w = 0;                      /* drawn this many sprite units wide (scaled as the sprite) */
    uint32_t gen = 0;                    /* new with each picture set */
};

/** Game thread: the picture set for this sprite, or nullptr. */
const PointerPicture* RendererPointerPictureFor(const struct TbSprite* spr);
