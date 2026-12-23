#include "frame_recorder.h"

#include "core/math.h"
#include "diagnostics/log.h"
#include "render/backend/draw/layer_rect.h"

#include <tuple>

namespace creact {
    namespace {
        void warnRootReadOnce() {
            diag::warnOnce("stratus.effect.root-read",
                           "creact stratus: a backdrop-filter or blend mode needs to read the window's pixels, but "
                           "no offscreen root layer was open; it is drawn without the backdrop");
        }

        stratus::Rect toStratusRect(const ScissorRect &r) {
            return {r.x, r.y, static_cast<uint32_t>(r.w), static_cast<uint32_t>(r.h)};
        }
    }

    EffectFrame StratusFrameRecorder::effectFrame() const {
        return EffectFrame{int(frame_.viewport.w), int(frame_.viewport.h),
                           ratioOrOne(frame_.viewport.w, frame_.logical.w),
                           ratioOrOne(frame_.viewport.h, frame_.logical.h), false};
    }

    void StratusFrameRecorder::beginLayer(const DrawCmd &cmd) {
        const LayerRect *rect = entryAt(list_.layerRects(), cmd.layer);
        const stratus::TextureHandle target =
            rect && !rect->empty() ? targets_.acquire(rect->targetW, rect->targetH) : stratus::TextureHandle{};
        layers_.push(target ? StratusSurface{target, *rect} : StratusSurface{}, cmd.clip);
        if (!target) return;

        scissors_.pushBound(effectRegion(cmd.clip, effectFrame()));
        endPass();
        beginCurrentPass(true);
        applyScissor();
    }

    void StratusFrameRecorder::endLayer(const DrawCmd &cmd) {
        const auto closed = layers_.pop();
        if (!closed || !closed->target) return;

        scissors_.popBound();
        const stratus::TextureHandle layer = closed->target.texture;
        if (cmd.effect >= 0 && endLayerWithEffect(cmd, closed->target, closed->bounds)) {
            targets_.giveBack(layer);

            return;
        }

        reopenPass();
        clipUniforms(ClipShapeStack::none());
        DrawCmd composite = cmd;
        composite.instanceCount = 1;
        drawImage(composite, layer, currentFormat(), BlendMode::Normal);
        clipUniforms(clips_.uniforms());
        targets_.giveBack(layer);
    }

    bool StratusFrameRecorder::endLayerWithEffect(const DrawCmd &cmd, const StratusSurface &layer,
                                                  const ClipRect &bounds) {
        const LayerEffect *effect = entryAt(list_.effects(), cmd.effect);
        if (!effect) return false;

        const EffectFrame frame = effectFrame();
        const EffectTarget src = layer.effectTarget();
        const ScissorRect region = effectRegion(bounds, frame);
        const ScissorRect draw = intersect(region, visibleScissor());
        endPass();
        if (draw.empty()) {
            beginCurrentPass();
            applyScissor();

            return true;
        }

        if (effect->shadow.present) drawLayerShadow(*effect, layer, region, draw);

        stratus::TextureHandle blurred;
        if (effectBlurs(*effect, frame)) {
            blurred = blurTexture(localFrame(frame, src), layer.texture,
                                  BlurArea{localRegion(region, src), localRegion(draw, src)}, effect->blur);
        }

        const StratusSurface parent = layers_.current();
        const stratus::TextureHandle backdrop =
            effect->readsBackdrop() ? copyParentBackdrop(parent, src, draw) : stratus::TextureHandle{};
        const bool inShader = static_cast<bool>(backdrop);
        const BlendMode fixed = effect->fixedBlend() ? effect->blend : BlendMode::Normal;
        compositeEffect(draw,
                        compositeUniforms(frame, *effect, src, parent.effectTarget(), inShader, clips_.uniforms()),
                        blurred ? blurred : layer.texture, backdrop, inShader, fixed);
        targets_.giveBack(blurred);
        targets_.giveBack(backdrop);

        return true;
    }

    void StratusFrameRecorder::drawLayerShadow(const LayerEffect &effect, const StratusSurface &layer,
                                               const ScissorRect &region, const ScissorRect &draw) {
        const EffectFrame frame = effectFrame();
        const EffectTarget src = layer.effectTarget();
        stratus::TextureHandle blurred;
        if (shadowBlurs(effect, frame)) {
            const ScissorRect source = shadowSource(draw, region, frame, effect.shadow);
            if (source.empty()) return;

            blurred = blurTexture(localFrame(frame, src), layer.texture,
                                  BlurArea{localRegion(region, src), localRegion(source, src)}, effect.shadow.sigma);
        }

        const BlendMode fixed = effect.fixedBlend() ? effect.blend : BlendMode::Normal;
        const EffectTarget dest = layers_.current().effectTarget();
        compositeEffect(draw, shadowUniforms(frame, effect, src, dest, region, clips_.uniforms()),
                        blurred ? blurred : layer.texture, {}, false, fixed);
        endPass();
        targets_.giveBack(blurred);
    }

    void StratusFrameRecorder::effectDraw(const EffectUniforms &u, stratus::TextureHandle source,
                                          stratus::TextureHandle backdrop, StratusColorFormat format, bool blended,
                                          BlendMode mode) {
        if (!source) return;

        uniform(kEffectSlot, &u, sizeof(u));
        commands_.setTexture(0, source);
        commands_.setTexture(1, backdrop ? backdrop : source);
        commands_.setSampler(0, pipelines_.linear());
        commands_.setSampler(1, pipelines_.linear());
        fullscreen(StratusProgram::Effect, format, blended, mode);
    }

    void StratusFrameRecorder::compositeEffect(const ScissorRect &draw, const EffectUniforms &u,
                                               stratus::TextureHandle source, stratus::TextureHandle backdrop,
                                               bool opaque, BlendMode fixedBlend) {
        beginCurrentPass();
        setScissor(localRegion(draw, layers_.current().effectTarget()));
        effectDraw(u, source, backdrop, currentFormat(), !opaque, opaque ? BlendMode::Normal : fixedBlend);
        applyScissor();
    }

    stratus::TextureHandle StratusFrameRecorder::blurTexture(const EffectFrame &local, stratus::TextureHandle source,
                                                             const BlurArea &area, float sigma) {
        const int levels = blurDownsampleLevels(local, sigma);
        if (levels == 0) return blurAtFullSize(local, source, area, sigma);

        return blurDownsampled(local, source, area, sigma, levels);
    }

    stratus::TextureHandle StratusFrameRecorder::blurAtFullSize(const EffectFrame &local,
                                                                stratus::TextureHandle source, const BlurArea &area,
                                                                float sigma) {
        const stratus::TextureHandle via = targets_.acquire(local.width, local.height);
        const stratus::TextureHandle into =
            via ? targets_.acquire(local.width, local.height) : stratus::TextureHandle{};
        if (into) blurPasses(local, source, via, into, area, sigma);

        targets_.giveBack(via);

        return into;
    }

    stratus::TextureHandle StratusFrameRecorder::blurDownsampled(const EffectFrame &local,
                                                                 stratus::TextureHandle source, const BlurArea &area,
                                                                 float sigma, int levels) {
        const DownsampledBlur plan = planDownsampledBlur(local, area.region, area.draw, sigma, levels);
        const stratus::TextureHandle out = targets_.acquire(local.width, local.height);
        const stratus::TextureHandle a =
            out ? targets_.acquire(plan.reduced.width, plan.reduced.height) : stratus::TextureHandle{};
        const stratus::TextureHandle b =
            a ? targets_.acquire(plan.reduced.width, plan.reduced.height) : stratus::TextureHandle{};
        if (!b) {
            targets_.giveBack(out);
            targets_.giveBack(a);

            return {};
        }

        stratus::TextureHandle level = source;
        ScissorRect fromRect = plan.work;
        for (int step = 1; step <= levels; ++step) {
            const stratus::TextureHandle into = step % 2 == 1 ? a : b;
            const ScissorRect intoRect = downsampledRegion(plan.work, step);
            blit(level, fromRect, into, intoRect, stratus::Filter::Linear);
            level = into;
            fromRect = intoRect;
        }

        const stratus::TextureHandle other = level.id == a.id ? b : a;
        blurPasses(plan.reduced, level, other, level, BlurArea{plan.region, plan.draw}, sigma);
        blit(level, plan.visible, out, upsampledRegion(plan.visible, levels), stratus::Filter::Linear);
        targets_.giveBack(a);
        targets_.giveBack(b);

        return out;
    }

    void StratusFrameRecorder::blurPasses(const EffectFrame &local, stratus::TextureHandle source,
                                          stratus::TextureHandle via, stratus::TextureHandle into,
                                          const BlurArea &area, float sigma) {
        const ScissorRect rows = blurRows(local, area.region, area.draw, sigma);
        stratus::TextureHandle from = source;
        for (const auto &[to, axis, scissor]:
             {std::tuple{via, BlurAxis::Horizontal, rows}, std::tuple{into, BlurAxis::Vertical, area.draw}}) {
            openPass(to, false);
            commands_.setViewport({0.0f, 0.0f, float(local.width), float(local.height), 0.0f, 1.0f});
            setScissor(scissor);
            effectDraw(blurPassUniforms(local, area.region, axis, sigma), from, {}, kStratusLayerFormat, false,
                       BlendMode::Normal);
            endPass();
            from = to;
        }
    }

    void StratusFrameRecorder::blit(stratus::TextureHandle from, const ScissorRect &fromRect,
                                    stratus::TextureHandle to, const ScissorRect &toRect, stratus::Filter filter) {
        if (fromRect.empty() || toRect.empty()) return;

        commands_.blit({.source = from,
                        .target = to,
                        .sourceArea = toStratusRect(fromRect),
                        .targetArea = toStratusRect(toRect),
                        .filter = filter});
    }

    bool StratusFrameRecorder::copyRegion(stratus::TextureHandle from, const ScissorRect &fromRect,
                                          stratus::TextureHandle to, const ScissorRect &toRect) {
        if (fromRect.empty() || fromRect.w != toRect.w || fromRect.h != toRect.h) return false;

        blit(from, fromRect, to, toRect, stratus::Filter::Nearest);

        return true;
    }

    stratus::TextureHandle StratusFrameRecorder::copyParentBackdrop(const StratusSurface &parent,
                                                                    const EffectTarget &src, const ScissorRect &draw) {
        if (isRoot(parent)) {
            warnRootReadOnce();

            return {};
        }

        const stratus::TextureHandle backdrop = targets_.acquire(src.width, src.height);
        if (!backdrop) return {};

        if (copyRegion(parent.texture, localRegion(draw, parent.effectTarget()), backdrop, localRegion(draw, src))) {
            return backdrop;
        }

        targets_.giveBack(backdrop);

        return {};
    }

    stratus::TextureHandle StratusFrameRecorder::copyForBackdrop(const StratusSurface &source,
                                                                 const ScissorRect &needed,
                                                                 const EffectTarget &space) {
        const stratus::TextureHandle copy = targets_.acquire(space.width, space.height);
        if (!copy) return {};

        openPass(copy, true);
        endPass();
        const ScissorRect visible = intersect(needed, source.valid());
        if (!visible.empty()) {
            copyRegion(source.texture, localRegion(visible, source.effectTarget()), copy, localRegion(visible, space));
        }

        return copy;
    }

    void StratusFrameRecorder::drawBackdrop(const DrawCmd &cmd) {
        const LayerEffect *effect = entryAt(list_.effects(), cmd.effect);
        if (!effect) return;

        const StratusSurface source = layers_.below(effect->fromParent ? 1 : 0);
        if (isRoot(source)) {
            warnRootReadOnce();

            return;
        }

        const EffectFrame frame = effectFrame();
        const ScissorRect region = effectRegion(cmd.clip, frame);
        const ScissorRect draw = intersect(region, visibleScissor());
        if (draw.empty()) return;

        endPass();
        const StratusSurface current = layers_.current();
        const bool blurs = effectBlurs(*effect, frame);
        const ScissorRect needed = blurs ? blurReachable(frame, region, draw, effect->blur) : draw;
        const bool inPlace =
            contains(source.valid(), needed) && (blurs || source.texture.id != current.texture.id);
        const EffectTarget space = inPlace ? source.effectTarget() : backdropSpace(region, frame);
        const stratus::TextureHandle copy =
            inPlace ? stratus::TextureHandle{} : copyForBackdrop(source, needed, space);
        stratus::TextureHandle input = inPlace ? source.texture : copy;
        stratus::TextureHandle blurred;
        if (input && blurs) {
            blurred = blurTexture(localFrame(frame, space), input,
                                  BlurArea{localRegion(region, space), localRegion(draw, space)}, effect->blur);
            input = blurred;
        }

        if (input) {
            compositeEffect(draw,
                            compositeUniforms(frame, *effect, space, current.effectTarget(), false, clips_.uniforms()),
                            input, {}, false, BlendMode::Normal);
        } else {
            beginCurrentPass();
            applyScissor();
        }

        targets_.giveBack(blurred);
        targets_.giveBack(copy);
    }
}
