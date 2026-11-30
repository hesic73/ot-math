// mathset — font configuration.
#pragma once

#include <memory>
#include <string>
#include <vector>

namespace mathset {

struct FontConfig {
    /// OpenType font with a MATH table (required). Empty = built-in default
    /// (bundled fonts/latinmodern-math.otf or TeX Live's copy).
    std::string mathFont;
    /// Text fonts for \text{...}. Empty entries are derived from the math
    /// font's directory (Latin Modern Roman next to Latin Modern Math), and
    /// finally fall back to the math font itself.
    std::string textRegular, textBold, textItalic, textBoldItalic, textSans, textMono;
    /// Look up fonts for characters no configured font has (e.g. CJK in
    /// \text) via fontconfig.
    bool fontconfigFallback = true;
};

/// Loaded fonts. Thread-safe for concurrent typesetting (internal caches are
/// locked). Index 0 is always the math font; fallback fonts are appended
/// lazily, and indices never change once assigned.
class FontSet {
public:
    /// Returns null and sets `error` if the math font cannot be loaded or has
    /// no MATH table.
    static std::shared_ptr<FontSet> load(const FontConfig &config = {}, std::string *error = nullptr);
    ~FontSet();

    size_t fontCount() const;
    const std::string &fontPath(size_t index) const;
    int faceIndex(size_t index) const;  ///< for .ttc collections
    unsigned unitsPerEm(size_t index) const;

    struct Impl;
    Impl &impl() const { return *impl_; }

private:
    explicit FontSet(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

/// The default math font path compiled into the library ("" if none found at build time).
std::string defaultMathFontPath();

}  // namespace mathset
