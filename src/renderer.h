#ifndef CREACT_STRATUS_RENDERER_H
#define CREACT_STRATUS_RENDERER_H

#include "creact_stratus/creact_stratus.h"
#include "render/backend/renderer.h"

#include <memory>

namespace creact_stratus {
    Config currentConfig();
}

namespace creact {
    std::unique_ptr<IRendererBackend> createRendererStratus(RendererOptions opts);
}

#endif
