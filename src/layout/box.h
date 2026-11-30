// Box model used by the layout engine (internal).
//
// A Box has TeX metrics (width, height above baseline, depth below) and is
// either a leaf (glyph, rule, line, frame) or a container whose children are
// placed at (x, y) offsets of their baselines relative to the container's
// baseline origin. y grows downwards. Boxes are immutable once built and may
// be shared.
#pragma once

#include "mathset/ast.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace mathset::font {
class OtFont;
}

namespace mathset::layout {

struct Box;
using BoxPtr = std::shared_ptr<const Box>;

struct Box {
    enum class Kind : uint8_t { Container, Glyph, Rule, Line, Frame };
    Kind kind = Kind::Container;
    double width = 0, height = 0, depth = 0;

    // Glyph
    uint16_t font = 0;
    uint32_t glyph = 0;
    double size = 1;  ///< em scale of the glyph

    // Line: from (0,0) to (x2,y2) relative to origin; Frame: outline of the box.
    double x2 = 0, y2 = 0, thickness = 0;
    bool dashed = false;

    /// Overrides the inherited color for this subtree. alpha == 0 means
    /// "inherit" (used for unknown colors).
    std::optional<Color> color;
    /// The colour above is the error colour (unknown command, limit
    /// message). Flattening sets DisplayItem::usesErrorColor so a renderer
    /// can replace it at paint time.
    bool usesErrorColor = false;

    struct Child {
        double x = 0, y = 0;
        BoxPtr box;
    };
    std::vector<Child> children;

    // ---- math metadata (not used for painting) ----
    double italic = 0;  ///< italic correction of a single glyph
    std::optional<double> topAccent;  ///< accent attachment x, if a single glyph
    bool isChar = false;  ///< built from a single character (TeX rule 18a)
    const font::OtFont *mathFont = nullptr;  ///< for math kerning of single glyphs
    uint32_t mathGlyph = 0;
    double mathScale = 1;
    bool extendedShape = false;
};

/// Mutable helper to build containers.
class BoxBuilder {
public:
    void add(double x, double y, BoxPtr b);
    /// Recomputes height/depth from children (min 0) and returns the box with
    /// the given width.
    std::shared_ptr<Box> finish(double width);
    std::shared_ptr<Box> finishExact(double width, double height, double depth);

private:
    std::shared_ptr<Box> box_ = std::make_shared<Box>();
};

BoxPtr makeKern(double width);
BoxPtr makeRule(double width, double height, double depth);
BoxPtr makeEmpty(double width = 0, double height = 0, double depth = 0);
/// Horizontal list: boxes placed left to right on a common baseline.
std::shared_ptr<Box> hbox(const std::vector<BoxPtr> &items);
/// Returns a container holding `b` shifted down by `dy` (negative = up).
std::shared_ptr<Box> shift(BoxPtr b, double dy);
std::shared_ptr<Box> withColor(BoxPtr b, Color c);
/// Like withColor, and marks the wrapper as an error colour.
std::shared_ptr<Box> withErrorColor(BoxPtr b, Color c);
/// Copy of `b` with different metrics (phantoms, smash, laps).
std::shared_ptr<Box> resized(BoxPtr b, double width, double height, double depth, double dx = 0);

}  // namespace mathset::layout
