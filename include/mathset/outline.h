// mathset — glyph outlines (via FreeType), for renderers that draw paths.
#pragma once

#include "mathset/fonts.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace mathset {

/// A glyph outline in em units of the font (1.0 = one em at size 1), with the
/// y axis pointing down like the display list. Draw a DisplayItem glyph by
/// transforming with translate(item.x, item.y) * scale(item.size).
struct GlyphOutline {
    enum class Op : uint8_t { Move, Line, Quad, Cubic, Close };
    std::vector<Op> ops;
    /// Points: Move/Line 1 point, Quad 2 (control, end), Cubic 3, Close 0;
    /// stored as x, y pairs.
    std::vector<float> points;
    bool empty() const { return ops.empty(); }
};

/// Thread-safe cache of glyph outlines for one FontSet (which must outlive it).
class OutlineCache {
public:
    explicit OutlineCache(const FontSet &fonts);
    ~OutlineCache();
    OutlineCache(const OutlineCache &) = delete;
    OutlineCache &operator=(const OutlineCache &) = delete;

    /// Never null; an empty outline for unknown glyphs or bitmap-only fonts.
    std::shared_ptr<const GlyphOutline> get(size_t font, uint32_t glyph) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace mathset
