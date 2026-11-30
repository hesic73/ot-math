// Mapping (character, MathVariant) -> Unicode Mathematical Alphanumeric
// Symbols (internal).
#pragma once

#include "mathset/ast.h"

namespace mathset::font {

/// Applies the math variant to a character. Default means TeX's default:
/// italic Latin letters and lowercase Greek, upright everything else.
/// Characters without a styled form are returned unchanged.
char32_t applyVariant(char32_t cp, MathVariant v);

}  // namespace mathset::font
