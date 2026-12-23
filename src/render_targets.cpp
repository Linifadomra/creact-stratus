#include "render_targets.h"

#include "diagnostics/log.h"
#include "render/backend/shadow_geometry.h"

namespace creact {
    void StratusRenderTargets::attach(stratus::Device *device) {
        destroy();
        device_ = device;
    }

    void StratusRenderTargets::destroy() {
        pool_.clear([this](uint32_t id, int, int) {
            if (device_) device_->destroy(stratus::TextureHandle{id});
        });
        destroyShadowTargets();
        device_ = nullptr;
    }

    stratus::TextureHandle StratusRenderTargets::create(stratus::TextureFormat format, int width, int height) {
        if (!device_) return {};

        const stratus::TextureHandle texture = device_->createTexture({.format = format,
                                                                       .width = static_cast<uint32_t>(width),
                                                                       .height = static_cast<uint32_t>(height),
                                                                       .renderTarget = true});
        if (!texture) CREACT_LOG_ERROR("creact stratus: offscreen target %dx%d was not created", width, height);

        return texture;
    }

    stratus::TextureHandle StratusRenderTargets::acquire(int width, int height) {
        return {pool_.acquire(width, height, [this](int w, int h) { return create(kStratusLayerFormat, w, h).id; })};
    }

    void StratusRenderTargets::giveBack(stratus::TextureHandle texture) {
        if (texture) pool_.release(texture.id);
    }

    void StratusRenderTargets::endFrame() {
        pool_.endFrame([this](uint32_t id, int, int) { device_->destroy(stratus::TextureHandle{id}); });
    }

    void StratusRenderTargets::destroyShadowTargets() {
        if (device_) {
            device_->destroy(shadowA_);
            device_->destroy(shadowB_);
        }

        shadowA_ = {};
        shadowB_ = {};
        shadowW_ = 0;
        shadowH_ = 0;
    }

    bool StratusRenderTargets::ensureShadowTargets(int framebufferW, int framebufferH) {
        const int width = shadowTargetExtent(framebufferW);
        const int height = shadowTargetExtent(framebufferH);
        if (width == shadowW_ && height == shadowH_ && shadowA_ && shadowB_) return true;

        destroyShadowTargets();
        shadowA_ = create(kStratusShadowFormat, width, height);
        shadowB_ = create(kStratusShadowFormat, width, height);
        if (!shadowA_ || !shadowB_) {
            destroyShadowTargets();

            return false;
        }

        shadowW_ = width;
        shadowH_ = height;

        return true;
    }
}
