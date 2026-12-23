#include "pipelines.h"

#include "creact_stratus_shaders.h"
#include "diagnostics/log.h"
#include "render/backend/draw/draw_instances.h"
#include "render/backend/unit_quad.h"

#include <span>
#include <vector>

namespace creact {
    namespace {
        struct ProgramSource {
            std::string_view vertex;
            std::string_view fragment;
        };

        ProgramSource sourceOf(StratusProgram program) {
            using namespace stratus_shaders;
            switch (program) {
                case StratusProgram::Box: return {box_vert, box_frag};
                case StratusProgram::Text: return {text_vert, text_frag};
                case StratusProgram::Image: return {image_vert, image_frag};
                case StratusProgram::Effect: return {effect_vert, effect_frag};
                case StratusProgram::Blur: return {blur_vert, blur_frag};
                case StratusProgram::Blit: break;
            }

            return {blit_vert, blit_frag};
        }

        uint32_t instanceSizeOf(StratusProgram program) {
            switch (program) {
                case StratusProgram::Box: return sizeof(BoxInstance);
                case StratusProgram::Text: return sizeof(TextInstance);
                case StratusProgram::Image: return sizeof(ImageInstance);
                case StratusProgram::Effect:
                case StratusProgram::Blur:
                case StratusProgram::Blit: break;
            }

            return 0;
        }

        stratus::BlendFactor stratusBlendFactor(BlendFactor factor) {
            switch (factor) {
                case BlendFactor::One: return stratus::BlendFactor::One;
                case BlendFactor::OneMinusSrcColor: return stratus::BlendFactor::InvSrcColor;
                case BlendFactor::DstColor: return stratus::BlendFactor::DstColor;
                case BlendFactor::OneMinusSrcAlpha: break;
            }

            return stratus::BlendFactor::InvSrcAlpha;
        }

        stratus::ShaderHandle compileShader(stratus::Device &device, stratus::ShaderCompiler &compiler,
                                            stratus::ShaderStage stage, std::string_view code) {
            const std::vector<std::byte> spirv = compiler.compile({stage, code, "main"});
            if (spirv.empty()) return {};

            return device.createShader({stage, spirv, "main"});
        }
    }

    bool StratusPipelines::create(stratus::Device &device, stratus::ShaderCompiler &compiler, std::string *error) {
        destroy();
        device_ = &device;
        for (size_t i = 0; i < kStratusProgramCount; ++i) {
            const ProgramSource source = sourceOf(static_cast<StratusProgram>(i));
            shaders_[i].vertex = compileShader(device, compiler, stratus::ShaderStage::Vertex, source.vertex);
            shaders_[i].fragment = compileShader(device, compiler, stratus::ShaderStage::Fragment, source.fragment);
            if (!shaders_[i].vertex || !shaders_[i].fragment) {
                if (error) *error = "stratus: shader program " + std::to_string(i) + " did not compile";
                destroy();

                return false;
            }
        }

        quadVertices_ = device.createBuffer(
            {std::as_bytes(std::span(kUnitQuadVertices)), stratus::BufferUsage::Vertex});
        quadIndices_ = device.createBuffer(
            {std::as_bytes(std::span(kUnitQuadIndices)), stratus::BufferUsage::Index});
        linear_ = device.createSampler({.filter = stratus::Filter::Linear,
                                        .address = stratus::AddressMode::ClampToEdge,
                                        .mipFilter = stratus::Filter::Nearest});
        nearest_ = device.createSampler({.filter = stratus::Filter::Nearest,
                                         .address = stratus::AddressMode::ClampToEdge,
                                         .mipFilter = stratus::Filter::Nearest});
        if (!quadVertices_ || !quadIndices_ || !linear_ || !nearest_) {
            if (error) *error = "stratus: could not create the quad buffers or samplers";
            destroy();

            return false;
        }

        return true;
    }

    void StratusPipelines::destroy() {
        if (!device_) return;

        for (const auto &entry: pipelines_) device_->destroy(entry.second);
        pipelines_.clear();
        for (Shaders &shaders: shaders_) {
            device_->destroy(shaders.vertex);
            device_->destroy(shaders.fragment);
            shaders = Shaders{};
        }

        device_->destroy(quadVertices_);
        device_->destroy(quadIndices_);
        device_->destroy(linear_);
        device_->destroy(nearest_);
        quadVertices_ = {};
        quadIndices_ = {};
        linear_ = {};
        nearest_ = {};
        device_ = nullptr;
    }

    stratus::PipelineHandle StratusPipelines::get(StratusProgram program, StratusColorFormat format, bool blended,
                                                  BlendMode mode) {
        if (!device_) return {};

        const Key key{program, format ? static_cast<int>(*format) : -1, blended, mode};
        const auto it = pipelines_.find(key);
        if (it != pipelines_.end()) return it->second;

        const stratus::PipelineHandle pipeline = build(program, format, blended, mode);
        pipelines_.emplace(key, pipeline);

        return pipeline;
    }

    stratus::PipelineHandle StratusPipelines::build(StratusProgram program, StratusColorFormat format, bool blended,
                                                    BlendMode mode) {
        const Shaders &shaders = shaders_[static_cast<size_t>(program)];
        const BlendEquation eq = blendEquation(mode);
        stratus::PipelineDesc desc;
        desc.vertex = shaders.vertex;
        desc.fragment = shaders.fragment;
        desc.colorFormat = format;
        desc.blend.enabled = blended;
        desc.blend.srcColor = stratusBlendFactor(eq.srcColor);
        desc.blend.dstColor = stratusBlendFactor(eq.dstColor);
        desc.blend.srcAlpha = stratusBlendFactor(eq.srcAlpha);
        desc.blend.dstAlpha = stratusBlendFactor(eq.dstAlpha);

        const uint32_t instanceSize = instanceSizeOf(program);
        std::vector<stratus::VertexBufferLayout> buffers;
        std::vector<stratus::VertexAttribute> attributes;
        if (instanceSize) {
            buffers = {{sizeof(UnitQuadVertex), false}, {instanceSize, true}};
            attributes.push_back({0, 0, stratus::VertexFormat::Float2, 0});
            for (uint32_t i = 0; i < instanceSize / kInstanceAttributeBytes; ++i) {
                attributes.push_back(
                    {i + 1, 1, stratus::VertexFormat::Float4, static_cast<uint32_t>(attributeOffset(i))});
            }
        }

        desc.vertexBuffers = buffers;
        desc.attributes = attributes;
        const stratus::PipelineHandle pipeline = device_->createPipeline(desc);
        if (!pipeline) CREACT_LOG_ERROR("creact stratus: pipeline %d was not created", static_cast<int>(program));

        return pipeline;
    }
}
