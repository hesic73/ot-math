// FontSet internals (internal).
#pragma once

#include "ot_font.h"
#include "mathset/ast.h"
#include "mathset/fonts.h"

#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace mathset {

struct FontSet::Impl {
    struct Entry {
        std::string path;
        int index = 0;
        std::unique_ptr<font::OtFont> font;
    };
    FontConfig config;
    // Entries are only appended; the deque-like vector of unique_ptrs keeps
    // OtFont addresses stable.
    std::vector<std::unique_ptr<Entry>> entries;
    mutable std::mutex mutex;
    std::unordered_map<char32_t, int> fallbackByChar;  // -1 = none
    bool fontconfigReady = false;

    int textRegular = 0, textBold = 0, textItalic = 0, textBoldItalic = 0, textSans = 0, textMono = 0;
    /// Optical-size variants for script (7pt) and scriptscript (5pt) text,
    /// -1 when not available: [level-1][regular, bold, italic].
    int textOptical[2][3] = {{-1, -1, -1}, {-1, -1, -1}};

    const font::OtFont &math() const { return at(0); }
    const font::OtFont &at(size_t i) const;
    size_t count() const;

    int addFont(const std::string &path, int index);
    int textFont(const TextStyle &style, int scriptLevel = 0) const;
    /// Font index that has a glyph for cp, trying `preferred` first, then
    /// text regular, math, then fontconfig. -1 if nothing has it.
    int fontFor(char32_t cp, int preferred);
};

}  // namespace mathset
