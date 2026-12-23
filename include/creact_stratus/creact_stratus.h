#ifndef CREACT_STRATUS_CREACT_STRATUS_H
#define CREACT_STRATUS_CREACT_STRATUS_H

#include <stratus/stratus.h>

#include <string>

namespace creact_stratus {
    struct Target {
        stratus::TextureHandle texture;
        stratus::TextureFormat format = stratus::TextureFormat::RGBA8;
    };

    struct Config {
        std::string shaderCacheDirectory;
        std::string shippedShaderDirectory;
        stratus::Backend backend = stratus::Backend::Vulkan;
        bool vsync = true;
        bool validation = false;
    };

    void configure(const Config &config);

    void *textureToken(stratus::TextureHandle texture);
}

extern "C" void creact_stratus_register(void);

#endif
