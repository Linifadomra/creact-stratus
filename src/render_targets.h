#ifndef CREACT_STRATUS_RENDER_TARGETS_H
#define CREACT_STRATUS_RENDER_TARGETS_H

#include "render/backend/layer_pool.h"

#include <stratus/stratus.h>

namespace creact {
    constexpr stratus::TextureFormat kStratusLayerFormat = stratus::TextureFormat::RGBA8;
    constexpr stratus::TextureFormat kStratusShadowFormat = stratus::TextureFormat::RGBA16F;

    class StratusRenderTargets {
    public:
        void attach(stratus::Device *device);

        void destroy();

        stratus::TextureHandle acquire(int width, int height);

        void giveBack(stratus::TextureHandle texture);

        void endFrame();

        bool ensureShadowTargets(int framebufferW, int framebufferH);

        stratus::TextureHandle shadowA() const { return shadowA_; }

        stratus::TextureHandle shadowB() const { return shadowB_; }

        int shadowWidth() const { return shadowW_; }

        int shadowHeight() const { return shadowH_; }

    private:
        stratus::TextureHandle create(stratus::TextureFormat format, int width, int height);

        void destroyShadowTargets();

        stratus::Device *device_ = nullptr;
        LayerPool<uint32_t> pool_;
        stratus::TextureHandle shadowA_;
        stratus::TextureHandle shadowB_;
        int shadowW_ = 0;
        int shadowH_ = 0;
    };
}

#endif
