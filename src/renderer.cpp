#include "renderer.h"

#include "assets/asset_names.h"
#include "assets/asset_sources.h"
#include "core/math.h"
#include "diagnostics/log.h"
#include "frame_recorder.h"
#include "render/backend/texture_handle_cache.h"
#include "render/generated_images.h"
#include "texture_cache.h"

#include <stratus/shader_compiler.h>

#include <algorithm>
#include <string_view>

namespace creact {
    namespace {
        const char *orNull(const std::string &value) {
            return value.empty() ? nullptr : value.c_str();
        }

        class StratusRendererBackend final : public IRendererBackend {
        public:
            explicit StratusRendererBackend(RendererOptions opts)
                : opts_(std::move(opts)),
                  config_(creact_stratus::currentConfig()),
                  assets_(opts_.assetsRoot, opts_.assetSource) {}

            ~StratusRendererBackend() override { shutdown(); }

            bool init(std::string *error) override;

            void shutdown() override;

            void invalidateTexture(const std::string &asset) override;

            void resize(int logicalWidth, int logicalHeight, float deviceScale) override;

            void prepare(PrimitiveNode *, int, int) override {}

            bool submit(PrimitiveNode *root, const FrameTarget &target) override;

            void surfaceLost() override;

            bool surfaceRestored(void *nativeWindow, std::string *error) override;

            MeasureGlyphSource *measureGlyphs() override { return glyphs_.hasFonts() ? &glyphs_ : nullptr; }

            void setSystemFontFamilies(const SystemFontFamilies &families) override {
                glyphs_.setSystemFontFamilies(families);
            }

            bool wantsAnotherFrame() const override { return glyphs_.wantsRetryFrame(); }

            const char *entryPointMismatch(const FrameTarget &target, bool adoptedDevice) const override {
                if (adoptedDevice && !target.commandBuffer) {
                    return "creact-stratus: renderFrame() draws nothing on an adopted stratus::Device. Call "
                           "renderInto(commandList, &target, w, h) inside your frame "
                           "(creact_host_render_into from C).";
                }

                return nullptr;
            }

        private:
            bool adopted() const { return opts_.nativeDevice != nullptr; }

            bool createDevice(std::string *error);

            bool createResources(std::string *error);

            void releaseResources();

            void loadFonts();

            void *resolveTexture(std::string_view asset);

            bool recordFrame(PrimitiveNode *root, stratus::CommandList &commands,
                             const creact_stratus::Target &target, Size2 viewport);

            bool present(PrimitiveNode *root, Size2 viewport);

            Size2 viewportFor(const FrameTarget &target) const;

            RendererOptions opts_;
            creact_stratus::Config config_;
            AssetSourceRef assets_;
            std::unique_ptr<stratus::Device> ownedDevice_;
            stratus::Device *device_ = nullptr;
            std::unique_ptr<stratus::ShaderCompiler> compiler_;
            StratusPipelines pipelines_;
            StratusRenderTargets targets_;
            StratusGlyphAtlas glyphs_;
            std::unique_ptr<TextureResolver> decoder_;
            TextureHandleCache<void *> textures_;
            DrawList drawList_;
            DrawList::TextureResolver textureResolver_;
            int w_ = 0;
            int h_ = 0;
            int deviceW_ = 0;
            int deviceH_ = 0;
            float scale_ = 1.0f;
            bool initialized_ = false;
        };

        bool StratusRendererBackend::createDevice(std::string *error) {
            if (adopted()) {
                device_ = static_cast<stratus::Device *>(opts_.nativeDevice);

                return true;
            }

            const auto *window = static_cast<const stratus::NativeWindow *>(opts_.nativeWindow);
            if (!window) {
                if (error) {
                    *error = "stratus: pass a stratus::Device as native_device, or a stratus::NativeWindow as "
                             "native_window";
                }

                return false;
            }

            deviceW_ = std::max(static_cast<int>(float(w_) * scale_), 1);
            deviceH_ = std::max(static_cast<int>(float(h_) * scale_), 1);
            ownedDevice_ = stratus::createDevice({.backend = config_.backend,
                                                  .window = *window,
                                                  .width = static_cast<uint32_t>(deviceW_),
                                                  .height = static_cast<uint32_t>(deviceH_),
                                                  .validation = config_.validation,
                                                  .vsync = config_.vsync});
            device_ = ownedDevice_.get();
            if (!device_ && error) *error = "stratus: device creation failed";

            return device_ != nullptr;
        }

        bool StratusRendererBackend::createResources(std::string *error) {
            if (!compiler_) {
                compiler_ = stratus::createShaderCompiler(
                    {orNull(config_.shaderCacheDirectory), orNull(config_.shippedShaderDirectory)});
            }

            if (!compiler_) {
                if (error) *error = "stratus: no shader compiler";

                return false;
            }

            if (!pipelines_.create(*device_, *compiler_, error)) return false;

            targets_.attach(device_);
            glyphs_.attach(device_);
            decoder_ = makeStratusTextureResolver(*device_, assets_);
            textureResolver_ = [this](std::string_view asset) { return resolveTexture(asset); };

            return true;
        }

        bool StratusRendererBackend::init(std::string *error) {
            if (!createDevice(error) || !createResources(error)) {
                CREACT_LOG_ERROR("creact stratus: initialisation failed");

                return false;
            }

            loadFonts();
            initialized_ = true;

            return true;
        }

        void StratusRendererBackend::loadFonts() {
            glyphs_.setSystemFontFamilies(opts_.systemFonts);
            if (glyphs_.loadFonts(assets_)) return;

            CREACT_LOG_ERROR("creact stratus: no font could be loaded, so every glyph will be invisible. Searched "
                             "\"%s\" and the system font paths.",
                             joinAssetPath(opts_.assetsRoot, asset_names::kFontsDir).c_str());
        }

        void *StratusRendererBackend::resolveTexture(std::string_view asset) {
            return textures_.get(asset, [this](const std::string &name) -> void * {
                if (opts_.resolveTexture && !isGeneratedImage(name)) {
                    if (void *host = opts_.resolveTexture(name)) return host;
                }

                return decoder_ ? reinterpret_cast<void *>(decoder_->resolve(name)) : nullptr;
            });
        }

        void StratusRendererBackend::invalidateTexture(const std::string &asset) {
            if (asset.empty()) {
                if (decoder_) decoder_->invalidateAll();
                textures_.clear();

                return;
            }

            if (decoder_) decoder_->invalidate(asset);
            textures_.forget(asset);
        }

        void StratusRendererBackend::releaseResources() {
            invalidateTexture({});
            decoder_.reset();
            glyphs_.detach();
            targets_.destroy();
            pipelines_.destroy();
        }

        void StratusRendererBackend::shutdown() {
            if (device_) releaseResources();

            ownedDevice_.reset();
            device_ = nullptr;
            initialized_ = false;
        }

        void StratusRendererBackend::surfaceLost() {
            if (!initialized_ || adopted()) return;

            shutdown();
        }

        bool StratusRendererBackend::surfaceRestored(void *nativeWindow, std::string *error) {
            if (nativeWindow) opts_.nativeWindow = nativeWindow;
            if (initialized_) return true;

            return init(error);
        }

        void StratusRendererBackend::resize(int logicalWidth, int logicalHeight, float deviceScale) {
            w_ = logicalWidth;
            h_ = logicalHeight;
            scale_ = positiveOrOne(deviceScale);
        }

        Size2 StratusRendererBackend::viewportFor(const FrameTarget &target) const {
            return Size2{target.width > 0 ? float(target.width) : float(w_) * scale_,
                         target.height > 0 ? float(target.height) : float(h_) * scale_};
        }

        bool StratusRendererBackend::recordFrame(PrimitiveNode *root, stratus::CommandList &commands,
                                                 const creact_stratus::Target &target, Size2 viewport) {
            const Size2 logical{float(w_), float(h_)};
            GlyphSource *glyphSource = glyphs_.hasFonts() ? &glyphs_ : nullptr;
            drawList_.setViewport(logical.w, logical.h);
            drawList_.build(root, textureResolver_, glyphSource, viewport.w / logical.w, viewport.h / logical.h);
            StratusFrameRecorder recorder(
                pipelines_, targets_, glyphs_, drawList_,
                StratusFrame{&commands, target.texture, target.format, viewport, logical});
            recorder.record();

            return true;
        }

        bool StratusRendererBackend::present(PrimitiveNode *root, Size2 viewport) {
            const int width = static_cast<int>(viewport.w);
            const int height = static_cast<int>(viewport.h);
            if (width != deviceW_ || height != deviceH_) {
                device_->resize(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
                deviceW_ = width;
                deviceH_ = height;
            }

            stratus::CommandList *commands = device_->beginFrame();
            if (!commands) return false;

            commands->beginRenderPass({.clearColor = {0.0f, 0.0f, 0.0f, 1.0f}});
            commands->endRenderPass();
            recordFrame(root, *commands, creact_stratus::Target{}, viewport);
            device_->endFrame();

            return true;
        }

        bool StratusRendererBackend::submit(PrimitiveNode *root, const FrameTarget &target) {
            if (!initialized_ || !root || w_ <= 0 || h_ <= 0) return false;

            const Size2 viewport = viewportFor(target);
            if (viewport.w < 1.0f || viewport.h < 1.0f) return false;

            if (!adopted()) return present(root, viewport);

            auto *commands = static_cast<stratus::CommandList *>(target.commandBuffer);
            if (!commands) return false;

            const auto *color = static_cast<const creact_stratus::Target *>(target.colorTarget);

            return recordFrame(root, *commands, color ? *color : creact_stratus::Target{}, viewport);
        }
    }

    std::unique_ptr<IRendererBackend> createRendererStratus(RendererOptions opts) {
        return std::make_unique<StratusRendererBackend>(std::move(opts));
    }
}
