// otmath — SVG output for tests and the CLI.
#pragma once

#include "otmath/display_list.h"
#include "otmath/fonts.h"
#include "otmath/otmath.h"

#include <string>

namespace otmath {

struct SvgOptions {
    double pixelsPerEm = 40;
    double padding = 0.1;    ///< em around the formula
    bool drawTags = true;    ///< place tags 1em right of the formula
    bool debugBoxes = false; ///< outline the overall box and baseline
};

/// Renders glyph outlines as SVG paths (via FreeType), so the output does not
/// depend on fonts installed on the viewing machine.
std::string toSvg(const FontSet &fonts, const Formula &formula, const SvgOptions &options = {});

}  // namespace otmath
