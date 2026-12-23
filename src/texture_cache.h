#ifndef CREACT_STRATUS_TEXTURE_CACHE_H
#define CREACT_STRATUS_TEXTURE_CACHE_H

#include "assets/asset_sources.h"
#include "creact/texture_resolver.hpp"

#include <stratus/stratus.h>

#include <memory>

namespace creact {
    std::unique_ptr<TextureResolver> makeStratusTextureResolver(stratus::Device &device, const AssetSourceRef &assets);
}

#endif
