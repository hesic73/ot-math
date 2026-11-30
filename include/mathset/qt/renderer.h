// mathset_qt — draws mathset display lists with QPainter.
//
// Layout is done once in em units (mathset::typeset); drawing scales it to any
// size (pxPerEm) and colour. Glyphs are drawn as filled QPainterPaths built
// from the fonts' outlines (FreeType) and cached per (font, glyph), so the
// result is resolution independent, identical to the SVG output, and works on
// every paint device (raster, PDF, printer).
#pragma once

#include "mathset/display_list.h"
#include "mathset/fonts.h"
#include "mathset/mathset.h"

#include <QColor>
#include <QPainterPath>
#include <QPointF>
#include <QRectF>

#include <memory>

class QPainter;

namespace mathset::qt {

class Renderer {
public:
    /// The FontSet must be the one the display lists were typeset with.
    explicit Renderer(std::shared_ptr<const FontSet> fonts);
    ~Renderer();
    Renderer(const Renderer &) = delete;
    Renderer &operator=(const Renderer &) = delete;

    /// Draws `list` with the left end of its baseline at `origin` (painter
    /// coordinates); one em is `pxPerEm` painter units. Items without an
    /// explicit colour (\color etc.) are drawn in `color`. A valid
    /// `errorColor` replaces the colour of error items (usesErrorColor);
    /// an invalid colour (the default) keeps the colour stored on the item,
    /// which is red unless TypesetOptions::errorColor said otherwise.
    /// Thread-safe: may be called concurrently from several threads with
    /// different painters.
    void draw(QPainter &painter, const DisplayList &list, const QPointF &origin, qreal pxPerEm,
              const QColor &color, const QColor &errorColor = QColor()) const;

    /// Draws a formula and its tags. Tags are placed with their right edge at
    /// `tagRight` (painter x) if given (>= 0), else 1em after the formula.
    /// `errorColor` is the same override as in draw().
    void drawFormula(QPainter &painter, const Formula &formula, const QPointF &origin, qreal pxPerEm,
                     const QColor &color, qreal tagRight = -1, const QColor &errorColor = QColor()) const;

    /// Glyph outline in em units (y down), cached.
    QPainterPath glyphPath(size_t font, uint32_t glyph) const;

    /// The box of a display list in painter coordinates.
    static QRectF boxRect(const DisplayList &list, const QPointF &origin, qreal pxPerEm);

    const FontSet &fonts() const { return *fonts_; }

private:
    struct Impl;
    std::shared_ptr<const FontSet> fonts_;
    std::unique_ptr<Impl> impl_;
};

}  // namespace mathset::qt
