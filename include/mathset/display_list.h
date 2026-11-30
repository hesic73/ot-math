// mathset — layout output: a flat, paint-ordered display list.
//
// Coordinates are in em of the base font size (multiply by the pixel size to
// get pixels). The origin is the left end of the baseline; x grows to the
// right and y grows DOWN (screen convention), so a glyph sitting on the
// baseline has y == 0 and something raised by 0.5em has y == -0.5.
#pragma once

#include "mathset/ast.h"

#include <cstdint>
#include <vector>

namespace mathset {

struct DisplayItem {
    enum class Type : uint8_t {
        Glyph,  ///< glyph `glyph` of font `font` with its origin at (x, y), scaled to `size` em
        Rect,   ///< filled rectangle; (x, y) is the top-left corner, w/h its size
        Line,   ///< stroked segment (x, y) -> (x2, y2) with `thickness`; dashed if `dashed`
        FrameRect,  ///< stroked rectangle outline (x, y, w, h) with `thickness`
    };
    Type type = Type::Glyph;
    bool dashed = false;
    uint16_t font = 0;   ///< index into FontSet (Glyph only)
    uint32_t glyph = 0;  ///< glyph id in that font (Glyph only)
    float x = 0, y = 0;
    float w = 0, h = 0;      ///< Rect / FrameRect; for Line: x2 = x + w, y2 = y + h
    float size = 1;          ///< Glyph: font size in em; Line/FrameRect: unused
    float thickness = 0;     ///< Line / FrameRect stroke width
    Color color;
    /// True when the color is the formula's default color (TypesetOptions::
    /// color), i.e. not set by \color & co. Renderers may substitute their
    /// own current color for these items, so one layout serves any color.
    bool inheritsColor = false;
    /// True for error nodes (unknown commands, resource-limit messages).
    /// `color` is the typeset-time error colour (default red) so a renderer
    /// that ignores the flag stays correct. Qt and the SVG writer can
    /// substitute a paint-time error colour without laying the formula out
    /// again. Not the same as inheritsColor: errors do not follow the
    /// formula's text colour.
    bool usesErrorColor = false;
};

struct DisplayList {
    double width = 0;
    double height = 0;  ///< extent above the baseline (ascent)
    double depth = 0;   ///< extent below the baseline (descent)
    std::vector<DisplayItem> items;  ///< in paint order
};

/// A tag (\tag{...} or an automatically numbered row) to be drawn at the right
/// margin, with its baseline at `baseline` (same coordinate system as the
/// formula, i.e. y down from the formula's baseline).
struct PlacedTag {
    DisplayList box;
    double baseline = 0;
};

}  // namespace mathset
