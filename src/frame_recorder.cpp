#include "frame_recorder.h"

#include "core/math.h"
#include "render/backend/draw/layer_rect.h"
#include "render/backend/unit_quad.h"

#include <algorithm>
#include <span>

namespace creact {
    namespace {
        StratusSurface rootSurface(const StratusFrame &frame) {
            return StratusSurface{
                frame.target,
                fullLayerRect(LayerSpace{1.0f, 1.0f, int(frame.viewport.w), int(frame.viewport.h)})
            };
        }

        template<typename Instance>
        stratus::BufferSlice writeInstances(stratus::CommandList &commands, const std::vector<Instance> &instances) {
            if (instances.empty()) return {};

            return commands.writeTransient(std::as_bytes(std::span(instances)), stratus::BufferUsage::Vertex);
        }
    }

    StratusFrameRecorder::StratusFrameRecorder(StratusPipelines &pipelines, StratusRenderTargets &targets,
                                               StratusGlyphAtlas &glyphs, const DrawList &list,
                                               const StratusFrame &frame)
        : pipelines_(pipelines),
          targets_(targets),
          glyphs_(glyphs),
          list_(list),
          frame_(frame),
          commands_(*frame.commands),
          root_(rootSurface(frame)),
          scissors_(int(frame.viewport.w), int(frame.viewport.h),
                    ScissorScale{ratioOrOne(frame.viewport.w, frame.logical.w),
                                 ratioOrOne(frame.viewport.h, frame.logical.h)}),
          clips_(list.clipShapes()),
          layers_(root_),
          dpiScale_(ratioOrOne(frame.viewport.w, frame.logical.w)) {
    }

    void StratusFrameRecorder::record() {
        glyphs_.flushUploads(commands_);
        if (list_.commands().empty()) {
            targets_.endFrame();

            return;
        }

        const std::span<const DrawCmd> cmds = list_.commands();
        const bool hasShadows = std::any_of(cmds.begin(), cmds.end(), [](const DrawCmd &cmd) {
            return cmd.kind == DrawKind::TextShadow || cmd.kind == DrawKind::ImageShadow;
        });
        shadowsReady_ = hasShadows && targets_.ensureShadowTargets(int(frame_.viewport.w), int(frame_.viewport.h));
        uploadInstances();
        const GradientUniforms noGradient{};
        uniform(kGradientSlot, &noGradient, sizeof(noGradient));
        beginCurrentPass();
        for (size_t i = 0; i < cmds.size();) i = drawCommand(i);
        endPass();
        targets_.endFrame();
    }

    void StratusFrameRecorder::uploadInstances() {
        boxes_ = writeInstances(commands_, list_.boxes());
        texts_ = writeInstances(commands_, list_.texts());
        images_ = writeInstances(commands_, list_.images());
    }

    void StratusFrameRecorder::uniform(uint32_t slot, const void *data, size_t bytes) {
        const stratus::BufferSlice slice = commands_.writeTransient(
            std::span(static_cast<const std::byte *>(data), bytes), stratus::BufferUsage::Uniform);
        if (slice) commands_.setUniformBuffer(slot, slice.buffer, slice.offset);
    }

    void StratusFrameRecorder::globals(float width, float height, float originX, float originY) {
        const float values[4] = {width, height, originX, originY};
        uniform(kGlobalsSlot, values, sizeof(values));
    }

    void StratusFrameRecorder::surfaceGlobals(const StratusSurface &surface) {
        const float sx = ratioOrOne(frame_.viewport.w, frame_.logical.w);
        const float sy = ratioOrOne(frame_.viewport.h, frame_.logical.h);
        globals(float(surface.rect.targetW) / sx, float(surface.rect.targetH) / sy, float(surface.rect.x) / sx,
                float(surface.rect.y) / sy);
    }

    void StratusFrameRecorder::openPass(stratus::TextureHandle target, bool clear) {
        commands_.beginRenderPass({.target = target, .clear = clear, .clearColor = {0.0f, 0.0f, 0.0f, 0.0f}});
    }

    void StratusFrameRecorder::endPass() {
        commands_.endRenderPass();
    }

    void StratusFrameRecorder::beginCurrentPass(bool clear) {
        const StratusSurface surface = layers_.current();
        openPass(surface.texture, clear);
        commands_.setViewport(
            {0.0f, 0.0f, float(surface.rect.targetW), float(surface.rect.targetH), 0.0f, 1.0f});
        surfaceGlobals(surface);
        clipUniforms(clips_.uniforms());
    }

    void StratusFrameRecorder::reopenPass() {
        endPass();
        beginCurrentPass();
        applyScissor();
    }

    void StratusFrameRecorder::setScissor(const ScissorRect &local) {
        commands_.setScissor(
            {local.x, local.y, static_cast<uint32_t>(std::max(local.w, 0)),
             static_cast<uint32_t>(std::max(local.h, 0))});
    }

    ScissorRect StratusFrameRecorder::visibleScissor() const {
        return intersect(scissors_.top(), layers_.current().valid());
    }

    void StratusFrameRecorder::applyScissor() {
        setScissor(localRegion(visibleScissor(), layers_.current().effectTarget()));
    }

    void StratusFrameRecorder::applyClip() {
        if (clips_.takeChanged()) clipUniforms(clips_.uniforms());
    }

    StratusColorFormat StratusFrameRecorder::currentFormat() const {
        const StratusSurface surface = layers_.current();
        if (!isRoot(surface)) return kStratusLayerFormat;

        if (!surface.texture) return std::nullopt;

        return frame_.targetFormat;
    }

    size_t StratusFrameRecorder::drawCommand(size_t index) {
        const DrawCmd &cmd = list_.commands()[index];
        switch (cmd.kind) {
            case DrawKind::Box: drawBoxes(cmd); break;
            case DrawKind::Text: drawText(cmd, currentFormat()); break;
            case DrawKind::Image:
                drawImage(cmd, stratus::TextureHandle{
                                   static_cast<uint32_t>(reinterpret_cast<uintptr_t>(cmd.texture))},
                          currentFormat(), cmd.blend);
                break;
            case DrawKind::TextShadow:
            case DrawKind::ImageShadow: return drawShadowBatch(index);
            case DrawKind::BeginClip:
                scissors_.push(cmd.clip);
                clips_.push(cmd.shape);
                applyScissor();
                applyClip();
                break;
            case DrawKind::EndClip:
                scissors_.pop();
                clips_.pop();
                applyScissor();
                applyClip();
                break;
            case DrawKind::BeginLayer: beginLayer(cmd); break;
            case DrawKind::EndLayer: endLayer(cmd); break;
            case DrawKind::Backdrop: drawBackdrop(cmd); break;
        }

        return index + 1;
    }

    void StratusFrameRecorder::drawInstances(StratusProgram program, stratus::BufferSlice instances,
                                             StratusColorFormat format, size_t first, size_t count, BlendMode blend) {
        if (!instances || count == 0) return;

        const stratus::PipelineHandle pipeline = pipelines_.get(program, format, true, blend);
        if (!pipeline) return;

        commands_.setPipeline(pipeline);
        commands_.setVertexBuffer(0, pipelines_.quadVertices());
        commands_.setVertexBuffer(1, instances.buffer, instances.offset);
        commands_.setIndexBuffer(pipelines_.quadIndices(), stratus::IndexType::Uint16);
        commands_.drawIndexed(kUnitQuadIndexCount, static_cast<uint32_t>(count), 0, 0, static_cast<uint32_t>(first));
    }

    void StratusFrameRecorder::drawBoxes(const DrawCmd &cmd) {
        if (const GradientUniforms *gradient = entryAt(list_.gradients(), cmd.gradient)) {
            uniform(kGradientSlot, gradient, sizeof(*gradient));
        }

        drawInstances(StratusProgram::Box, boxes_, currentFormat(), cmd.instanceFirst, cmd.instanceCount,
                      BlendMode::Normal);
    }

    void StratusFrameRecorder::drawText(const DrawCmd &cmd, StratusColorFormat format) {
        if (!glyphs_.alpha()) return;

        commands_.setTexture(0, glyphs_.alpha());
        commands_.setTexture(1, glyphs_.colorOrAlpha());
        commands_.setSampler(0, pipelines_.nearest());
        commands_.setSampler(1, pipelines_.linear());
        drawInstances(StratusProgram::Text, texts_, format, cmd.instanceFirst, cmd.instanceCount, BlendMode::Normal);
    }

    void StratusFrameRecorder::drawImage(const DrawCmd &cmd, stratus::TextureHandle texture, StratusColorFormat format,
                                         BlendMode blend) {
        if (!texture) return;

        commands_.setTexture(0, texture);
        commands_.setSampler(0, pipelines_.linear());
        drawInstances(StratusProgram::Image, images_, format, cmd.instanceFirst, cmd.instanceCount, blend);
    }

    void StratusFrameRecorder::fullscreen(StratusProgram program, StratusColorFormat format, bool blended,
                                          BlendMode mode) {
        const stratus::PipelineHandle pipeline = pipelines_.get(program, format, blended, mode);
        if (!pipeline) return;

        commands_.setPipeline(pipeline);
        commands_.draw(3);
    }
}
