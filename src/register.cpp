#include "creact_stratus/creact_stratus.h"

#include "renderer.h"

#include <mutex>

namespace creact_stratus {
    namespace {
        std::mutex gConfigMutex;
        Config gConfig;
    }

    void configure(const Config &config) {
        std::lock_guard<std::mutex> lock(gConfigMutex);
        gConfig = config;
    }

    Config currentConfig() {
        std::lock_guard<std::mutex> lock(gConfigMutex);

        return gConfig;
    }

    void *textureToken(stratus::TextureHandle texture) {
        return reinterpret_cast<void *>(static_cast<uintptr_t>(texture.id));
    }
}

void creact_stratus_register(void) {
    creact::registerExternalRendererBackend(creact::createRendererStratus);
}
