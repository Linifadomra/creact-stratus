#ifndef CREACT_STRATUS_FRAME_RECORDER_H
#define CREACT_STRATUS_FRAME_RECORDER_H

#include "glyph_atlas.h"
#include "pipelines.h"
#include "render_targets.h"
#include "render/backend/clip_shape_stack.h"
#include "render/backend/draw/draw_list.h"
#include "render/backend/effect_uniforms.h"
#include "render/backend/layer_stack.h"
#include "render/backend/scissor_stack.h"
#include "render/backend/shadow_geometry.h"

namespace creact {
    struct StratusFrame {
        stratus::CommandList *commands = nullptr;
        stratus::TextureHandle target;
        stratus::TextureFormat targetFormat = stratus::TextureFormat::RGBA8;
        Size2 viewport;
        Size2 logical;
    };

    struct StratusSurface {
        stratus::TextureHandle texture;
        LayerRect rect;

        explicit operator bool() const { return static_cast<bool>(texture); }

        EffectTarget effectTarget() const { return EffectTarget{rect.x, rect.y, rect.targetW, rect.targetH}; }

        ScissorRect valid() const { return ScissorRect{rect.x, rect.y, rect.w, rect.h}; }
    };

    class StratusFrameRecorder {
    public:
        StratusFrameRecorder(StratusPipelines &pipelines, StratusRenderTargets &targets, StratusGlyphAtlas &glyphs,
                             const DrawList &list, const StratusFrame &frame);

        void record();

    private:
        struct ShadowBatch {
            DrawKind kind;
            size_t first;
            size_t end;
            float blurPx;
            stratus::TextureHandle texture;

            bool hasSilhouettes() const { return kind == DrawKind::TextShadow || texture; }
        };

        struct BlurArea {
            ScissorRect region;
            ScissorRect draw;
        };

        void uploadInstances();

        void uniform(uint32_t slot, const void *data, size_t bytes);

        void clipUniforms(const ClipUniforms &uniforms) { uniform(kClipSlot, &uniforms, sizeof(uniforms)); }

        void globals(float width, float height, float originX, float originY);

        void surfaceGlobals(const StratusSurface &surface);

        void openPass(stratus::TextureHandle target, bool clear);

        void endPass();

        void beginCurrentPass(bool clear = false);

        void reopenPass();

        void setScissor(const ScissorRect &local);

        ScissorRect visibleScissor() const;

        void applyScissor();

        void applyClip();

        StratusColorFormat currentFormat() const;

        bool isRoot(const StratusSurface &surface) const { return surface.texture.id == root_.texture.id; }

        size_t drawCommand(size_t index);

        void drawInstances(StratusProgram program, stratus::BufferSlice instances, StratusColorFormat format,
                           size_t first, size_t count, BlendMode blend);

        void drawBoxes(const DrawCmd &cmd);

        void drawText(const DrawCmd &cmd, StratusColorFormat format);

        void drawImage(const DrawCmd &cmd, stratus::TextureHandle texture, StratusColorFormat format, BlendMode blend);

        void fullscreen(StratusProgram program, StratusColorFormat format, bool blended, BlendMode mode);

        EffectFrame effectFrame() const;

        void beginLayer(const DrawCmd &cmd);

        void endLayer(const DrawCmd &cmd);

        bool endLayerWithEffect(const DrawCmd &cmd, const StratusSurface &layer, const ClipRect &bounds);

        void drawLayerShadow(const LayerEffect &effect, const StratusSurface &layer, const ScissorRect &region,
                             const ScissorRect &draw);

        void effectDraw(const EffectUniforms &u, stratus::TextureHandle source, stratus::TextureHandle backdrop,
                        StratusColorFormat format, bool blended, BlendMode mode);

        void compositeEffect(const ScissorRect &draw, const EffectUniforms &u, stratus::TextureHandle source,
                             stratus::TextureHandle backdrop, bool opaque, BlendMode fixedBlend);

        stratus::TextureHandle blurTexture(const EffectFrame &local, stratus::TextureHandle source,
                                           const BlurArea &area, float sigma);

        stratus::TextureHandle blurAtFullSize(const EffectFrame &local, stratus::TextureHandle source,
                                              const BlurArea &area, float sigma);

        stratus::TextureHandle blurDownsampled(const EffectFrame &local, stratus::TextureHandle source,
                                               const BlurArea &area, float sigma, int levels);

        void blurPasses(const EffectFrame &local, stratus::TextureHandle source, stratus::TextureHandle via,
                        stratus::TextureHandle into, const BlurArea &area, float sigma);

        void blit(stratus::TextureHandle from, const ScissorRect &fromRect, stratus::TextureHandle to,
                  const ScissorRect &toRect, stratus::Filter filter);

        bool copyRegion(stratus::TextureHandle from, const ScissorRect &fromRect, stratus::TextureHandle to,
                        const ScissorRect &toRect);

        stratus::TextureHandle copyParentBackdrop(const StratusSurface &parent, const EffectTarget &src,
                                                  const ScissorRect &draw);

        stratus::TextureHandle copyForBackdrop(const StratusSurface &source, const ScissorRect &needed,
                                               const EffectTarget &space);

        void drawBackdrop(const DrawCmd &cmd);

        Size2 shadowSize() const;

        void beginShadowPass(stratus::TextureHandle target, const ScissorRect &scissor);

        ShadowBatch shadowBatchAt(size_t index) const;

        size_t drawShadowBatch(size_t index);

        bool shadowBounds(const ShadowBatch &batch, BlurBox &box) const;

        void renderShadowSilhouettes(const ShadowBatch &batch, const ScissorRect &scissor);

        stratus::TextureHandle blurSilhouettes(float blurPx, BlurBox &box);

        void compositeShadow(stratus::TextureHandle blurred, const BlurBox &box);

        StratusPipelines &pipelines_;
        StratusRenderTargets &targets_;
        StratusGlyphAtlas &glyphs_;
        const DrawList &list_;
        StratusFrame frame_;
        stratus::CommandList &commands_;
        StratusSurface root_;
        ScissorStack scissors_;
        ClipShapeStack clips_;
        LayerStack<StratusSurface> layers_;
        stratus::BufferSlice boxes_;
        stratus::BufferSlice texts_;
        stratus::BufferSlice images_;
        float dpiScale_ = 1.0f;
        bool shadowsReady_ = false;
    };
}

#endif
