#ifndef CREACT_STRATUS_PIPELINES_H
#define CREACT_STRATUS_PIPELINES_H

#include "render/style/blend_mode.h"

#include <stratus/shader_compiler.h>
#include <stratus/stratus.h>

#include <array>
#include <map>
#include <optional>
#include <string>
#include <tuple>

namespace creact {
    enum class StratusProgram {
        Box,
        Text,
        Image,
        Effect,
        Blur,
        Blit,
    };

    constexpr size_t kStratusProgramCount = 6;

    constexpr uint32_t kGlobalsSlot = 0;
    constexpr uint32_t kClipSlot = 1;
    constexpr uint32_t kGradientSlot = 2;
    constexpr uint32_t kEffectSlot = 3;
    constexpr uint32_t kBlitRectSlot = 4;

    using StratusColorFormat = std::optional<stratus::TextureFormat>;

    class StratusPipelines {
    public:
        bool create(stratus::Device &device, stratus::ShaderCompiler &compiler, std::string *error);

        void destroy();

        stratus::PipelineHandle get(StratusProgram program, StratusColorFormat format, bool blended,
                                    BlendMode mode = BlendMode::Normal);

        stratus::BufferHandle quadVertices() const { return quadVertices_; }

        stratus::BufferHandle quadIndices() const { return quadIndices_; }

        stratus::SamplerHandle linear() const { return linear_; }

        stratus::SamplerHandle nearest() const { return nearest_; }

    private:
        struct Shaders {
            stratus::ShaderHandle vertex;
            stratus::ShaderHandle fragment;
        };

        using Key = std::tuple<StratusProgram, int, bool, BlendMode>;

        stratus::PipelineHandle build(StratusProgram program, StratusColorFormat format, bool blended, BlendMode mode);

        stratus::Device *device_ = nullptr;
        std::array<Shaders, kStratusProgramCount> shaders_{};
        std::map<Key, stratus::PipelineHandle> pipelines_;
        stratus::BufferHandle quadVertices_;
        stratus::BufferHandle quadIndices_;
        stratus::SamplerHandle linear_;
        stratus::SamplerHandle nearest_;
    };
}

#endif
