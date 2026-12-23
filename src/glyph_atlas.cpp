#include "glyph_atlas.h"

#include <cstring>
#include <span>
#include <vector>

namespace creact {
    StratusGlyphAtlas::~StratusGlyphAtlas() {
        detach();
    }

    void StratusGlyphAtlas::detach() {
        unloadFonts();
        releasePageStorage(AtlasPageKind::Alpha);
        releasePageStorage(AtlasPageKind::Color);
        device_ = nullptr;
    }

    void StratusGlyphAtlas::flushUploads(stratus::CommandList &commands) {
        commands_ = &commands;
        flush();
        commands_ = nullptr;
    }

    stratus::TextureHandle StratusGlyphAtlas::colorOrAlpha() const {
        const stratus::TextureHandle color = pages_[size_t(AtlasPageKind::Color)];

        return color ? color : alpha();
    }

    bool StratusGlyphAtlas::ensureAtlasStorage(AtlasPageKind kind, const AtlasPage &page) {
        if (!device_) return false;

        releasePageStorage(kind);
        const auto side = static_cast<uint32_t>(page.size);
        pages_[size_t(kind)] = device_->createTexture(
            {.format = kind == AtlasPageKind::Color ? stratus::TextureFormat::RGBA8 : stratus::TextureFormat::R8,
             .width = side,
             .height = side});

        return static_cast<bool>(pages_[size_t(kind)]);
    }

    bool StratusGlyphAtlas::uploadAtlas(const AtlasUpload &upload) {
        const stratus::TextureHandle texture = pages_[size_t(upload.kind)];
        if (!texture || !commands_ || !upload.pixels) return false;

        const auto pixel = static_cast<size_t>(upload.page.bytesPerPixel);
        const size_t stride = static_cast<size_t>(upload.page.size) * pixel;
        std::vector<uint8_t> packed;
        for (const AtlasRect &r: *upload.rects) {
            const size_t row = static_cast<size_t>(r.w) * pixel;
            packed.resize(row * static_cast<size_t>(r.h));
            for (int y = 0; y < r.h; ++y) {
                std::memcpy(packed.data() + static_cast<size_t>(y) * row,
                            upload.pixels + static_cast<size_t>(r.y + y) * stride + static_cast<size_t>(r.x) * pixel,
                            row);
            }

            const stratus::TextureRegion region{.x = static_cast<uint32_t>(r.x),
                                                .y = static_cast<uint32_t>(r.y),
                                                .width = static_cast<uint32_t>(r.w),
                                                .height = static_cast<uint32_t>(r.h)};
            if (!commands_->updateTexture(texture, region, std::as_bytes(std::span(packed)))) return false;
        }

        return true;
    }

    void StratusGlyphAtlas::releasePageStorage(AtlasPageKind kind) {
        stratus::TextureHandle &page = pages_[size_t(kind)];
        if (device_ && page) device_->destroy(page);

        page = {};
    }
}
