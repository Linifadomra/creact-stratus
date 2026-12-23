#include "frame_recorder.h"

#include "render/backend/draw/instance_bounds.h"

#include <algorithm>
#include <span>

namespace creact {
    namespace {
        struct BlurUniforms {
            float texel[2];
            float dir[2];
            float stepPx;
            float pad[3];
        };

        template<typename Instance>
        bool unionOfInstances(std::span<const DrawCmd> cmds, size_t first, size_t end,
                              const std::vector<Instance> &instances, BlurBox &box) {
            bool any = false;
            for (size_t c = first; c < end; ++c) {
                const size_t last = std::min(cmds[c].instanceFirst + cmds[c].instanceCount, instances.size());
                for (size_t i = cmds[c].instanceFirst; i < last; ++i) {
                    const Instance &inst = instances[i];
                    const AffineBounds b = transformedBounds(instanceTransform(inst), inst.x, inst.y, inst.w, inst.h);
                    growToInclude(box, any, b.x0, b.y0, b.x1 - b.x0, b.y1 - b.y0);
                }
            }

            return any;
        }

        bool sameBatch(const DrawCmd &a, const DrawCmd &b) {
            return a.kind == b.kind && a.shadowBlur == b.shadowBlur && a.texture == b.texture;
        }
    }

    Size2 StratusFrameRecorder::shadowSize() const {
        return Size2{float(targets_.shadowWidth()), float(targets_.shadowHeight())};
    }

    void StratusFrameRecorder::beginShadowPass(stratus::TextureHandle target, const ScissorRect &scissor) {
        openPass(target, true);
        const Size2 size = shadowSize();
        commands_.setViewport({0.0f, 0.0f, size.w, size.h, 0.0f, 1.0f});
        setScissor(scissor);
        globals(frame_.logical.w, frame_.logical.h, 0.0f, 0.0f);
        clipUniforms(ClipShapeStack::none());
    }

    StratusFrameRecorder::ShadowBatch StratusFrameRecorder::shadowBatchAt(size_t index) const {
        const std::span<const DrawCmd> cmds = list_.commands();
        size_t end = index + 1;
        while (end < cmds.size() && sameBatch(cmds[index], cmds[end])) ++end;

        return ShadowBatch{
            cmds[index].kind, index, end, cmds[index].shadowBlur * dpiScale_,
            stratus::TextureHandle{static_cast<uint32_t>(reinterpret_cast<uintptr_t>(cmds[index].texture))}
        };
    }

    size_t StratusFrameRecorder::drawShadowBatch(size_t index) {
        const ShadowBatch batch = shadowBatchAt(index);
        if (!shadowsReady_) return batch.end;

        BlurBox box;
        if (!batch.hasSilhouettes() || !shadowBounds(batch, box)) return batch.end;

        const ScissorRect seed = renderTargetScissor(box, shadowSize());
        if (seed.empty()) return batch.end;

        endPass();
        renderShadowSilhouettes(batch, seed);
        compositeShadow(blurSilhouettes(batch.blurPx, box), box);

        return batch.end;
    }

    bool StratusFrameRecorder::shadowBounds(const ShadowBatch &batch, BlurBox &box) const {
        const std::span<const DrawCmd> cmds = list_.commands();
        const bool any = batch.kind == DrawKind::TextShadow
                             ? unionOfInstances(cmds, batch.first, batch.end, list_.texts(), box)
                             : unionOfInstances(cmds, batch.first, batch.end, list_.images(), box);
        if (!any) return false;

        box = toRenderTarget(box, frame_.logical, shadowSize());

        return true;
    }

    void StratusFrameRecorder::renderShadowSilhouettes(const ShadowBatch &batch, const ScissorRect &scissor) {
        beginShadowPass(targets_.shadowA(), scissor);
        const std::span<const DrawCmd> cmds = list_.commands();
        for (size_t c = batch.first; c < batch.end; ++c) {
            if (batch.kind == DrawKind::TextShadow) drawText(cmds[c], kStratusShadowFormat);
            else drawImage(cmds[c], batch.texture, kStratusShadowFormat, BlendMode::Normal);
        }

        endPass();
    }

    stratus::TextureHandle StratusFrameRecorder::blurSilhouettes(float blurPx, BlurBox &box) {
        const stratus::TextureHandle targets[2] = {targets_.shadowA(), targets_.shadowB()};
        const Size2 size = shadowSize();
        const BlurSchedule schedule = blurSchedule(blurPx);
        int src = 0;
        for (int iteration = 0; iteration < schedule.iterations * 2; ++iteration) {
            const bool horizontal = iteration % 2 == 0;
            if (horizontal) {
                box.x0 -= schedule.reach;
                box.x1 += schedule.reach;
            } else {
                box.y0 -= schedule.reach;
                box.y1 += schedule.reach;
            }

            beginShadowPass(targets[1 - src], renderTargetScissor(box, size));
            const BlurUniforms u{{1.0f / std::max(size.w, 1.0f), 1.0f / std::max(size.h, 1.0f)},
                                 {horizontal ? 1.0f : 0.0f, horizontal ? 0.0f : 1.0f},
                                 schedule.stepPx,
                                 {}};
            uniform(kEffectSlot, &u, sizeof(u));
            commands_.setTexture(0, targets[src]);
            commands_.setSampler(0, pipelines_.linear());
            fullscreen(StratusProgram::Blur, kStratusShadowFormat, false, BlendMode::Normal);
            endPass();
            src = 1 - src;
        }

        return targets[src];
    }

    void StratusFrameRecorder::compositeShadow(stratus::TextureHandle blurred, const BlurBox &box) {
        beginCurrentPass();
        const ScissorRect area = blitScissor(box, shadowSize(), frame_.viewport, visibleScissor());
        if (!area.empty()) {
            const EffectTarget space = layers_.current().effectTarget();
            const float uvRect[4] = {float(space.x) / frame_.viewport.w, float(space.y) / frame_.viewport.h,
                                     float(space.width) / frame_.viewport.w,
                                     float(space.height) / frame_.viewport.h};
            setScissor(localRegion(area, space));
            uniform(kBlitRectSlot, uvRect, sizeof(uvRect));
            commands_.setTexture(0, blurred);
            commands_.setSampler(0, pipelines_.linear());
            fullscreen(StratusProgram::Blit, currentFormat(), true, BlendMode::Normal);
        }

        applyScissor();
    }
}
