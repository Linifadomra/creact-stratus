#include "creact_stratus/creact_stratus.h"

#include "render/backend/renderer.h"
#include "render/generated_images.h"
#include "render/node_media.h"
#include "render/primitive_node.h"
#include "render/style/clip_path.h"
#include "render/style/gradient/gradient_parser.h"
#include "render/style/transform_parser.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace {
    using creact::Color;
    using creact::PrimitiveNode;
    using creact::PrimitiveType;

    constexpr int kWidth = 320;
    constexpr int kHeight = 240;
    constexpr size_t kBytes = size_t(kWidth) * kHeight * 4;
    constexpr int kTolerance = 3;
    constexpr double kMaxBadFraction = 0.002;
    constexpr size_t kMinDrawn = 1000;
    constexpr Color kBackground{0.12f, 0.14f, 0.18f, 1.0f};
    const char *const kImage = "creact:test/checker";

    struct Tree {
        std::vector<std::unique_ptr<PrimitiveNode>> nodes;

        PrimitiveNode *make(PrimitiveType type, float x, float y, float w, float h, PrimitiveNode *parent) {
            nodes.push_back(std::make_unique<PrimitiveNode>());
            PrimitiveNode *n = nodes.back().get();
            n->type = type;
            n->layout.x = x;
            n->layout.y = y;
            n->layout.w = w;
            n->layout.h = h;
            if (parent) {
                n->parent = parent;
                parent->children.push_back(n);
            }

            return n;
        }

        PrimitiveNode *box(float x, float y, float w, float h, Color color, PrimitiveNode *parent) {
            PrimitiveNode *n = make(PrimitiveType::Box, x, y, w, h, parent);
            n->paint.background = color;

            return n;
        }

        PrimitiveNode *text(float x, float y, const char *value, float size, PrimitiveNode *parent) {
            PrimitiveNode *n = make(PrimitiveType::Text, x, y, 280, size * 1.5f, parent);
            n->paint.textValue = value;
            n->paint.fontSize = size;
            n->paint.textColor = Color{1.0f, 1.0f, 1.0f, 1.0f};

            return n;
        }
    };

    void stripes(Tree &tree, PrimitiveNode *root) {
        for (int i = 0; i < 8; ++i) {
            tree.box(float(i) * 40.0f, 0, 20, kHeight, Color{0.9f, float(i) / 8.0f, 0.2f, 1.0f}, root);
        }
    }

    struct Scene {
        const char *name;
        std::function<void(Tree &, PrimitiveNode *)> build;
    };

    std::vector<Scene> scenes() {
        return {
            {"boxes",
             [](Tree &t, PrimitiveNode *root) {
                 PrimitiveNode *a = t.box(20, 20, 120, 80, Color{0.2f, 0.6f, 0.9f, 1.0f}, root);
                 a->paint.borderRadius = 16;
                 a->paint.borderWidth = 4;
                 a->paint.borderColor = Color{1.0f, 0.9f, 0.2f, 1.0f};
                 PrimitiveNode *b = t.box(160, 20, 140, 80, Color{}, root);
                 b->paint.editDecor().backgroundGradient =
                     *creact::parseGradient("linear-gradient(120deg, #f06 0%, #4a90e2 50%, #0f8 100%)");
                 PrimitiveNode *c = t.box(40, 130, 100, 70, Color{0.9f, 0.3f, 0.3f, 0.7f}, root);
                 c->paint.transform = *creact::parseTransform("rotate(15deg)");
                 PrimitiveNode *d = t.box(180, 130, 100, 70, Color{0.95f, 0.95f, 0.95f, 1.0f}, root);
                 d->paint.borderRadius = 10;
                 creact::ShadowSpec &shadow = d->paint.editDecor().boxShadow[0];
                 shadow = creact::ShadowSpec{true, false, 6, 8, 14, 0, 0, 0, 0, 0.7f};
             }},
            {"text",
             [](Tree &t, PrimitiveNode *root) {
                 t.text(10, 10, "The quick brown fox jumps over the lazy dog", 13, root);
                 t.text(10, 40, "Courage 0123456789", 28, root);
                 PrimitiveNode *shadowed = t.text(10, 100, "Text shadow", 36, root);
                 shadowed->paint.editTextShadow()[0] = creact::ShadowSpec{true, false, 4, 5, 6, 0, 0, 0, 0, 0.9f};
                 PrimitiveNode *glow = t.text(10, 160, "Glow", 48, root);
                 glow->paint.editTextShadow()[0] = creact::ShadowSpec{true, false, 0, 0, 16, 0, 0.2f, 0.8f, 1.0f, 1};
             }},
            {"images",
             [](Tree &t, PrimitiveNode *root) {
                 PrimitiveNode *a = t.make(PrimitiveType::Image, 20, 20, 128, 128, root);
                 a->editMedia().imageAsset = kImage;
                 PrimitiveNode *b = t.make(PrimitiveType::Image, 170, 40, 96, 96, root);
                 b->editMedia().imageAsset = kImage;
                 b->paint.borderRadius = 48;
                 b->paint.opacity = 0.6f;
             }},
            {"clips",
             [](Tree &t, PrimitiveNode *root) {
                 PrimitiveNode *outer = t.box(30, 30, 160, 160, Color{0.3f, 0.3f, 0.4f, 1.0f}, root);
                 outer->paint.borderRadius = 60;
                 outer->overflow = outer->overflowX = outer->overflowY = creact::OverflowMode::Hidden;
                 t.box(80, -20, 140, 100, Color{0.2f, 0.8f, 0.4f, 1.0f}, outer);
                 t.box(-20, 100, 100, 100, Color{0.9f, 0.5f, 0.1f, 1.0f}, outer);
                 PrimitiveNode *path = t.box(200, 60, 100, 100, Color{0.8f, 0.2f, 0.8f, 1.0f}, root);
                 path->paint.editFilters().clipPath = *creact::parseClipPath("polygon(50% 0%, 100% 100%, 0% 100%)");
             }},
            {"opacity-blend",
             [](Tree &t, PrimitiveNode *root) {
                 stripes(t, root);
                 PrimitiveNode *group = t.box(20, 20, 130, 130, Color{}, root);
                 group->paint.opacity = 0.5f;
                 t.box(0, 0, 90, 90, Color{0.2f, 0.4f, 1.0f, 1.0f}, group);
                 t.box(40, 40, 90, 90, Color{0.2f, 1.0f, 0.4f, 1.0f}, group);
                 const creact::BlendMode modes[] = {creact::BlendMode::Multiply, creact::BlendMode::Screen,
                                                    creact::BlendMode::Overlay, creact::BlendMode::Difference,
                                                    creact::BlendMode::Luminosity};
                 for (int i = 0; i < 5; ++i) {
                     t.box(10.0f + float(i) * 62.0f, 170, 54, 60, Color{0.3f, 0.6f, 0.8f, 1.0f}, root)
                         ->paint.blendMode = modes[i];
                 }
             }},
            {"filters",
             [](Tree &t, PrimitiveNode *root) {
                 PrimitiveNode *small = t.box(30, 30, 80, 80, Color{0.9f, 0.8f, 0.2f, 1.0f}, root);
                 small->paint.editFilters().filter.blur = 3;
                 PrimitiveNode *wide = t.box(160, 30, 100, 80, Color{0.2f, 0.9f, 0.9f, 1.0f}, root);
                 wide->paint.editFilters().filter.blur = 14;
                 PrimitiveNode *drop = t.box(60, 140, 90, 60, Color{0.9f, 0.9f, 0.9f, 1.0f}, root);
                 drop->paint.borderRadius = 20;
                 drop->paint.editDecor().filterDropShadow =
                     creact::ShadowSpec{true, false, 10, 10, 8, 0, 0.9f, 0.1f, 0.3f, 1};
                 drop->paint.editDecor().filtersDropShadow = true;
             }},
            {"backdrop",
             [](Tree &t, PrimitiveNode *root) {
                 stripes(t, root);
                 t.text(10, 100, "Behind the frosted panel", 24, root);
                 PrimitiveNode *panel = t.box(40, 60, 220, 120, Color{1.0f, 1.0f, 1.0f, 0.15f}, root);
                 panel->paint.borderRadius = 18;
                 panel->paint.editFilters().backdrop.blur = 9;
             }},
        };
    }

    std::vector<uint32_t> checker() {
        std::vector<uint32_t> pixels(64 * 64);
        for (int y = 0; y < 64; ++y) {
            for (int x = 0; x < 64; ++x) {
                const bool on = ((x / 8) + (y / 8)) % 2 == 0;
                pixels[size_t(y) * 64 + x] = on ? 0xFF30A0F0u : 0x8040F040u;
            }
        }

        return pixels;
    }

    std::unique_ptr<creact::IRendererBackend> start(std::unique_ptr<creact::IRendererBackend> backend) {
        std::string error;
        if (!backend || !backend->init(&error)) {
            std::fprintf(stderr, "backend init failed: %s\n", error.c_str());
            std::exit(1);
        }

        backend->resize(kWidth, kHeight, 1.0f);

        return backend;
    }

    class Reference {
    public:
        Reference() {
            SDL_Init(SDL_INIT_VIDEO);
            device_ = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan");
            if (!device_) {
                std::fprintf(stderr, "no SDL GPU device: %s\n", SDL_GetError());
                std::exit(1);
            }

            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_2D;
            info.format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
            info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
            info.width = kWidth;
            info.height = kHeight;
            info.layer_count_or_depth = 1;
            info.num_levels = 1;
            target_ = SDL_CreateGPUTexture(device_, &info);
            SDL_GPUTransferBufferCreateInfo buffer{};
            buffer.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
            buffer.size = kBytes;
            download_ = SDL_CreateGPUTransferBuffer(device_, &buffer);

            creact::RendererOptions opts;
            opts.nativeDevice = device_;
            opts.assetsRoot = CREACT_ASSET_ROOT;
            backend_ = start(creact::createRendererSDL3(std::move(opts)));
        }

        ~Reference() {
            backend_.reset();
            SDL_ReleaseGPUTransferBuffer(device_, download_);
            SDL_ReleaseGPUTexture(device_, target_);
            SDL_DestroyGPUDevice(device_);
            SDL_Quit();
        }

        std::vector<uint8_t> render(PrimitiveNode &root) {
            SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device_);
            SDL_GPUColorTargetInfo color{};
            color.texture = target_;
            color.clear_color = {kBackground.r, kBackground.g, kBackground.b, 1.0f};
            color.load_op = SDL_GPU_LOADOP_CLEAR;
            color.store_op = SDL_GPU_STOREOP_STORE;
            SDL_EndGPURenderPass(SDL_BeginGPURenderPass(cmd, &color, 1, nullptr));
            creact::FrameTarget frame{cmd, target_, kWidth, kHeight};
            backend_->prepare(&root, kWidth, kHeight);
            backend_->submit(&root, frame);

            SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
            SDL_GPUTextureRegion region{};
            region.texture = target_;
            region.w = kWidth;
            region.h = kHeight;
            region.d = 1;
            SDL_GPUTextureTransferInfo destination{};
            destination.transfer_buffer = download_;
            SDL_DownloadFromGPUTexture(copy, &region, &destination);
            SDL_EndGPUCopyPass(copy);
            SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
            SDL_WaitForGPUFences(device_, true, &fence, 1);
            SDL_ReleaseGPUFence(device_, fence);

            std::vector<uint8_t> pixels(kBytes);
            std::memcpy(pixels.data(), SDL_MapGPUTransferBuffer(device_, download_, false), kBytes);
            SDL_UnmapGPUTransferBuffer(device_, download_);
            for (size_t i = 0; i < kBytes; i += 4) std::swap(pixels[i], pixels[i + 2]);

            return pixels;
        }

    private:
        SDL_GPUDevice *device_ = nullptr;
        SDL_GPUTexture *target_ = nullptr;
        SDL_GPUTransferBuffer *download_ = nullptr;
        std::unique_ptr<creact::IRendererBackend> backend_;
    };

    class Candidate {
    public:
        explicit Candidate(stratus::Backend api) {
            device_ = stratus::createDevice({.backend = api, .validation = true});
            if (!device_) {
                std::fprintf(stderr, "no Stratus device\n");
                std::exit(1);
            }

            target_.texture = device_->createTexture({.width = kWidth, .height = kHeight, .renderTarget = true});
            creact_stratus_register();
            creact::RendererOptions opts;
            opts.nativeDevice = device_.get();
            opts.assetsRoot = CREACT_ASSET_ROOT;
            backend_ = start(creact::externalRendererBackend()(std::move(opts)));
        }

        ~Candidate() {
            backend_.reset();
            device_->destroy(target_.texture);
        }

        std::vector<uint8_t> render(PrimitiveNode &root) {
            stratus::CommandList *commands = device_->beginFrame();
            commands->beginRenderPass(
                {.target = target_.texture, .clearColor = {kBackground.r, kBackground.g, kBackground.b, 1.0f}});
            commands->endRenderPass();
            creact::FrameTarget frame{commands, &target_, kWidth, kHeight};
            backend_->prepare(&root, kWidth, kHeight);
            backend_->submit(&root, frame);
            device_->endFrame();

            std::vector<uint8_t> pixels(kBytes);
            device_->readTexture(target_.texture, std::as_writable_bytes(std::span(pixels)));

            return pixels;
        }

    private:
        std::unique_ptr<stratus::Device> device_;
        creact_stratus::Target target_;
        std::unique_ptr<creact::IRendererBackend> backend_;
    };

    void writePpm(const std::string &path, const std::vector<uint8_t> &a, const std::vector<uint8_t> &b) {
        std::ofstream file(path, std::ios::binary);
        file << "P6\n" << kWidth * 3 << " " << kHeight << "\n255\n";
        for (int y = 0; y < kHeight; ++y) {
            for (int panel = 0; panel < 3; ++panel) {
                for (int x = 0; x < kWidth; ++x) {
                    const size_t i = (size_t(y) * kWidth + x) * 4;
                    for (int c = 0; c < 3; ++c) {
                        const int diff = std::min(std::abs(int(a[i + c]) - int(b[i + c])) * 16, 255);
                        file.put(char(panel == 0 ? a[i + c] : panel == 1 ? b[i + c] : diff));
                    }
                }
            }
        }
    }
}

int main(int argc, char **argv) {
    const std::string api = argc > 1 ? argv[1] : "vulkan";
    if (argc > 2) {
        const std::filesystem::path fonts = std::filesystem::path(CREACT_ASSET_ROOT) / "fonts";
        std::filesystem::create_directories(fonts);
        std::filesystem::copy_file(argv[2], fonts / "Default-Regular.ttf",
                                   std::filesystem::copy_options::overwrite_existing);
    }

    creact::publishGeneratedImage(kImage, 64, 64, checker());
    Reference reference;
    Candidate candidate(api == "opengl" ? stratus::Backend::OpenGL : stratus::Backend::Vulkan);

    int failures = 0;
    for (const Scene &scene: scenes()) {
        Tree tree;
        PrimitiveNode *root = tree.box(0, 0, kWidth, kHeight, Color{}, nullptr);
        scene.build(tree, root);
        std::vector<uint8_t> expected = reference.render(*root);
        std::vector<uint8_t> actual = candidate.render(*root);
        expected = reference.render(*root);
        actual = candidate.render(*root);

        size_t drawn = 0;
        size_t bad = 0;
        int worst = 0;
        for (size_t i = 0; i < kBytes; i += 4) {
            int diff = 0;
            for (int c = 0; c < 3; ++c) diff = std::max(diff, std::abs(int(expected[i + c]) - int(actual[i + c])));
            worst = std::max(worst, diff);
            bad += diff > kTolerance;
            drawn += std::abs(int(expected[i]) - int(expected[0])) > kTolerance ||
                     std::abs(int(expected[i + 1]) - int(expected[1])) > kTolerance;
        }

        const bool ok = double(bad) <= kMaxBadFraction * kWidth * kHeight && drawn >= kMinDrawn;
        failures += !ok;
        std::printf("%-14s %s  drawn=%zu differing=%zu worst=%d\n", scene.name, ok ? "ok  " : "FAIL", drawn, bad,
                    worst);
        writePpm(std::string(api) + "-" + scene.name + ".ppm", expected, actual);
    }

    return failures ? 1 : 0;
}
