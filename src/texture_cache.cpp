#include "texture_cache.h"

#include "diagnostics/log.h"
#include "render/image_decode.h"

#include <span>

namespace creact {
    namespace {
        class StratusUploader final : public TextureUploader {
        public:
            StratusUploader(stratus::Device &device, const AssetSourceRef &assets)
                : device_(device), assets_(assets) {}

            uintptr_t upload(const std::string &asset) override {
                const DecodedImage image = decodeImageOrWarn(assets_, asset);
                if (!image) return 0;

                const stratus::TextureHandle texture = device_.createTexture(
                    {.format = stratus::TextureFormat::RGBA8,
                     .width = image.width,
                     .height = image.height,
                     .data = std::as_bytes(std::span(image.pixels.get(), image.byteSize()))});
                if (!texture) CREACT_LOG_WARN("creact stratus: could not upload \"%s\"", asset.c_str());

                return texture.id;
            }

            void destroy(uintptr_t handle) override {
                if (handle) device_.destroy(stratus::TextureHandle{static_cast<uint32_t>(handle)});
            }

        private:
            stratus::Device &device_;
            AssetSourceRef assets_;
        };
    }

    std::unique_ptr<TextureResolver> makeStratusTextureResolver(stratus::Device &device, const AssetSourceRef &assets) {
        return std::make_unique<TextureResolver>(std::make_unique<StratusUploader>(device, assets));
    }
}
