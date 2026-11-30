// HarfBuzz wrapper giving em-based access to glyph metrics and the
// OpenType MATH table (internal).
#pragma once

#include <hb-ot.h>
#include <hb.h>

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace mathset::font {

class OtFont {
public:
    static std::unique_ptr<OtFont> open(const std::string &path, int index, std::string *error);
    ~OtFont();
    OtFont(const OtFont &) = delete;
    OtFont &operator=(const OtFont &) = delete;

    bool hasMath() const { return hasMath_; }
    unsigned upem() const { return upem_; }
    double em(hb_position_t v) const { return static_cast<double>(v) / upem_; }
    hb_position_t units(double emv) const { return static_cast<hb_position_t>(emv * upem_); }

    std::optional<uint32_t> glyph(char32_t cp) const;
    bool hasGlyph(char32_t cp) const { return glyph(cp).has_value(); }
    double advance(uint32_t g) const;

    struct Extents {
        double left = 0, right = 0;  ///< ink x range
        double height = 0, depth = 0;  ///< ink above / below baseline (may be negative)
    };
    Extents extents(uint32_t g) const;

    // --- MATH table ---
    double constant(hb_ot_math_constant_t c) const;  ///< em, or raw value for percentages
    int percentConstant(hb_ot_math_constant_t c) const;
    double italic(uint32_t g) const;
    std::optional<double> topAccent(uint32_t g) const;
    bool isExtended(uint32_t g) const;
    /// Math kern at `corner` for the given correction height (em).
    double kern(uint32_t g, hb_ot_math_kern_t corner, double height) const;
    bool hasKern(uint32_t g, hb_ot_math_kern_t corner) const;

    struct Variant {
        uint32_t glyph;
        double advance;  ///< em along the stretch direction
    };
    std::vector<Variant> variants(uint32_t g, bool horizontal) const;

    struct Part {
        uint32_t glyph;
        double startConnector, endConnector, fullAdvance;
        bool extender;
    };
    std::vector<Part> assembly(uint32_t g, bool horizontal, double *italic) const;
    double minConnectorOverlap(bool horizontal) const;

    /// Glyph for `cp` after applying the 'ssty' feature at `level` (1 or 2).
    uint32_t scriptGlyph(char32_t cp, uint32_t base, int level) const;

    struct Shaped {
        uint32_t glyph;
        double xAdvance, xOffset, yOffset;
        uint32_t cluster;
    };
    /// Shapes UTF-32 text (left to right). Missing glyphs come back as glyph 0.
    std::vector<Shaped> shape(std::u32string_view text) const;

    hb_font_t *hb() const { return font_; }
    hb_face_t *face() const { return face_; }

private:
    OtFont() = default;
    hb_blob_t *blob_ = nullptr;
    hb_face_t *face_ = nullptr;
    hb_font_t *font_ = nullptr;
    unsigned upem_ = 1000;
    bool hasMath_ = false;
    mutable std::mutex mutex_;
    mutable std::unordered_map<uint64_t, uint32_t> sstyCache_;
};

}  // namespace mathset::font
