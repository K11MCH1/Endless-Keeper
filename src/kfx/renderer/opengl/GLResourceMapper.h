#ifndef RENDERER_OPENGL_GLRESOURCEMAPPER_H
#define RENDERER_OPENGL_GLRESOURCEMAPPER_H

#include "kfx/renderer/IGpuResourceMapper.h"
#include "kfx/renderer/opengl/GLResourceTypes.h"
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>
#include <unordered_set>
#include <unordered_map>

class GLResourceMapper : public IGpuResourceMapper
{
public:
    GpuResourceHandle RequestCreateTexture(const GpuTextureDesc& desc) override;
    GpuResourceHandle RequestCreateRenderTarget(const GpuRenderTargetDesc& desc) override;
    GpuResourceHandle RequestCreateProgram(const GpuProgramDesc& desc) override;
    GpuResourceHandle RequestCreateGeometryBuffer(const GpuGeometryBufferDesc& desc) override;
    void RequestRelease(GpuResourceHandle handle) override;
    GpuResourceHandle RequestReloadTexture(GpuResourceHandle handle, const GpuTextureDesc& new_desc) override;
    GpuResourceHandle RequestReloadRenderTarget(GpuResourceHandle handle, const GpuRenderTargetDesc& new_desc) override;
    GpuResourceHandle RequestReloadProgram(GpuResourceHandle handle, const GpuProgramDesc& new_desc) override;
    GpuResourceHandle RequestReloadGeometryBuffer(GpuResourceHandle handle, const GpuGeometryBufferDesc& new_desc) override;
    const GLTexture* ResolveTexture(GpuResourceHandle handle) override;
    const GLRenderTarget* ResolveRenderTarget(GpuResourceHandle handle) override;
    const GLProgram* ResolveProgram(GpuResourceHandle handle) override;
    const GLGeometryBuffer* ResolveGeometryBuffer(GpuResourceHandle handle) override;
    void ProcessDeferredDestroys(uint64_t frame_being_rendered) override;

    /// @brief Destroys every realized object unconditionally. Render thread only, at shutdown.
    void ShutdownAll();

    /// @brief The framebuffer passes treat as the screen. Render thread only.
    void SetScreenFramebuffer(GLuint fbo) { m_screen_fbo = fbo; }
    GLuint GetScreenFramebuffer() const { return m_screen_fbo; }

    /// Endless Keeper (2026-12-03): what the game holds in video memory, worked out from the realized objects
    /// themselves (so it can't drift from what is really there). Any thread.
    struct MemoryReport
    {
        uint64_t texture_bytes = 0;  ///< textures (atlases, caches, palettes, pictures)
        uint64_t target_bytes  = 0;  ///< render targets (screen-sized as a rule)
        uint64_t pending_bytes = 0;  ///< released or replaced, freed once the GPU is past the frames using them
        int textures = 0, targets = 0;
        struct Item { const char* name; uint64_t bytes; int count; };
        std::vector<Item> by_name;   ///< summed by debug name, biggest first
    };
    void Report(MemoryReport& out);
    // Render thread. A streaming upload replaces the store even when the buffer name stays the same.
    void BufferData(GLuint id, GLenum target, GLsizeiptr size, const void* data, GLenum usage);
    void DeleteBuffer(GLuint id);
    uint64_t BufferBytes() const;
    /// @brief Logs the report as one "Video memory" line; `extra` is the backend's own part (may be empty). Any thread.
    void LogReport(const char* backend, const char* when, const std::string& extra);
    static uint64_t TextureBytes(GpuTextureFormat format, int32_t w, int32_t h, int32_t layers);
    /// Bytes per texel of a format (shared by the backends; was the Vulkan mapper's).
    static uint32_t BytesPerPixel(GpuTextureFormat f);
    /// @brief A texture's storage was remade at another size outside the mapper (glTexImage2D on its id). Render thread.
    void NoteTextureResized(GpuResourceHandle handle, int32_t w, int32_t h);

private:
    std::unordered_map<GLuint, uint64_t> m_buffer_sizes;
protected:
    enum class SlotState : uint8_t { Free, Pending, Realized, Failed };

    template <typename Desc, typename Realized>
    struct Slot
    {
        SlotState state      = SlotState::Free;
        uint32_t generation  = 0;
        Desc desc            = {};
        Realized realized    = {};
    };

    std::vector<Slot<GpuTextureDesc, GLTexture>> m_textures;
    std::vector<Slot<GpuRenderTargetDesc, GLRenderTarget>> m_render_targets;
    std::vector<Slot<GpuProgramDesc, GLProgram>> m_programs;
    std::vector<Slot<GpuGeometryBufferDesc, GLGeometryBuffer>> m_geometry_buffers;

    struct PendingDestroy
    {
        GpuResourceHandle handle;
        uint64_t destroy_after_frame;

        bool is_release = false;
        bool had_realized = false;
        GLTexture         realized_texture;
        GLRenderTarget    realized_render_target;
        GLProgram         realized_program;
        GLGeometryBuffer  realized_geometry_buffer;
    };
    std::vector<PendingDestroy> m_pending_destroys;
    GLuint m_screen_fbo = 0;

    std::mutex m_mutex;
    std::unordered_set<GpuResourceHandle> m_warned_stale;

    /// @brief Issues the gl* calls to bring a texture into existence.
    /// @param desc Description to realize.
    /// @param out Receives the realized object.
    /// @return False on failure.
    virtual bool RealizeTexture(const GpuTextureDesc& desc, GLTexture& out);

    /// @brief Issues the gl* calls to bring a render target into existence.
    /// @param desc Description to realize.
    /// @param out Receives the realized object.
    /// @return False on failure.
    virtual bool RealizeRenderTarget(const GpuRenderTargetDesc& desc, GLRenderTarget& out);

    /// @brief Compiles and links a program.
    /// @param desc Description to realize.
    /// @param out Receives the realized object.
    /// @return False on failure.
    virtual bool RealizeProgram(const GpuProgramDesc& desc, GLProgram& out);

    /// @brief Issues the gl* calls to bring a geometry buffer into existence.
    /// @param desc Description to realize.
    /// @param out Receives the realized object.
    /// @return False on failure.
    virtual bool RealizeGeometryBuffer(const GpuGeometryBufferDesc& desc, GLGeometryBuffer& out);

    /// @brief Deletes a realized texture.
    /// @param texture Object to delete.
    virtual void DestroyTexture(GLTexture& texture);

    /// @brief Deletes a realized render target and its attachments.
    /// @param target Object to delete.
    virtual void DestroyRenderTarget(GLRenderTarget& target);

    /// @brief Deletes a realized program.
    /// @param program Object to delete.
    virtual void DestroyProgram(GLProgram& program);

    /// @brief Deletes a realized geometry buffer.
    /// @param buffer Object to delete.
    virtual void DestroyGeometryBuffer(GLGeometryBuffer& buffer);
};

#endif // RENDERER_OPENGL_GLRESOURCEMAPPER_H
