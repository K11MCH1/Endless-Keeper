#ifndef RENDERER_OPENGL_GLCURSORLAYER_H
#define RENDERER_OPENGL_GLCURSORLAYER_H

#include "kfx/renderer/ICursorLayer.h"
#include "kfx/renderer/SpriteHandle.h"
#include <cstdint>
#include <memory>
#include <vector>

class GLUIRenderer;
class GLWorldViewRenderer;


struct GLCursorSnapshot {
    bool has_pointer = false;
    SpriteHandle handle = kInvalidSpriteHandle;
    int32_t x = 0, y = 0;
    int units_per_px = 16;
    /* Endless Keeper: the pointer's true-colour picture instead (PointerPicture.h), at its drawn size, premultiplied;
       the renderer draws it (UI_IMAGE_POINTER) */
    bool has_picture = false;
    std::shared_ptr<const std::vector<uint8_t>> picture;
    int32_t pic_x = 0, pic_y = 0, pic_w = 0, pic_h = 0;
    uint32_t pic_gen = 0;
};

class GLCursorLayer : public ICursorLayer {
public:
    void SetUIRenderer(GLUIRenderer* ui) { m_ui = ui; }
    void SetWorldRenderer(GLWorldViewRenderer* world) { m_world = world; }

    void SubmitPointerSprite(const struct TbSprite* spr, int32_t x, int32_t y, int units_per_px) override;
    void SubmitKeeperHandSprite(short x, short y, unsigned short kspr_base,
                               short angle, unsigned char sprgroup,
                               int32_t scale, TbDrawFlagsMask draw_flags) override;
    void Draw() override;
    void Clear() override;
    const char* GetName() const override { return "GL-Cursor"; }

    GLCursorSnapshot Snapshot() const;
    void DrawSnapshot(const GLCursorSnapshot& s);

private:
    GLUIRenderer* m_ui = nullptr;
    GLWorldViewRenderer* m_world = nullptr;
    bool m_has_pointer = false;
    SpriteHandle m_pointer_handle = kInvalidSpriteHandle;
    int32_t m_pointer_x = 0, m_pointer_y = 0;
    int m_pointer_units_per_px = 16;
    /* the pointer's picture (PointerPicture.h), made again only when it or its drawn size changes */
    bool m_has_picture = false;
    std::shared_ptr<const std::vector<uint8_t>> m_picture;
    int32_t m_picture_x = 0, m_picture_y = 0, m_picture_w = 0, m_picture_h = 0;
    uint32_t m_picture_src_gen = 0, m_picture_gen = 0;
};

#endif // RENDERER_OPENGL_GLCURSORLAYER_H
