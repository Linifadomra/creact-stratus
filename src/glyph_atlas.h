#ifndef CREACT_STRATUS_GLYPH_ATLAS_H
#define CREACT_STRATUS_GLYPH_ATLAS_H

#include "render/backend/text/font_atlas.h"

#include <stratus/stratus.h>

#include <array>

namespace creact {
    class StratusGlyphAtlas final : public FontAtlas {
    public:
        ~StratusGlyphAtlas() override;

        void attach(stratus::Device *device) { device_ = device; }

        void detach();

        void flushUploads(stratus::CommandList &commands);

        stratus::TextureHandle alpha() const { return pages_[size_t(AtlasPageKind::Alpha)]; }

        stratus::TextureHandle colorOrAlpha() const;

    protected:
        bool ensureAtlasStorage(AtlasPageKind kind, const AtlasPage &page) override;

        bool uploadAtlas(const AtlasUpload &upload) override;

        void releasePageStorage(AtlasPageKind kind) override;

    private:
        stratus::Device *device_ = nullptr;
        stratus::CommandList *commands_ = nullptr;
        std::array<stratus::TextureHandle, 2> pages_{};
    };
}

#endif
