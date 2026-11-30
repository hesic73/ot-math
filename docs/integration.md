# Integrating otmath into open-typora

open-typora's current interface (`src/render/MathRenderer.h`) is

```cpp
std::shared_ptr<const Formula> math::typeset(const QString &latex, bool display, qreal pixelSize, const QColor &color);
// Formula: width(), ascent(), descent(), draw(QPainter*, origin, scale)
bool math::available();
bool math::isComplete(const QString &latex);
```

It maps directly onto otmath:

| open-typora | otmath |
|---|---|
| `available()` | `FontSet::load(cfg, &err) != nullptr` (load once, keep the `shared_ptr`) |
| `isComplete()` | `otmath::isComplete(latex)` |
| `typeset()` | `otmath::typeset(*fonts, latex, opt)`; multiply em by `pixelSize` |
| `width/ascent/descent` | `list.width/height/depth * pixelSize` |
| errors | `Formula::diagnostics` (+ red error glyphs already in the list) |

Because the display list is in em, a cache keyed by `(latex, display, color)`
can be shared across zoom levels; scale at draw time. Color can also be
applied at draw time if you typeset with a sentinel color and substitute it
(items with explicitly colored content keep their own color).

## Drawing with Qt

```cpp
class OtFormula final : public ot::Formula {
public:
    OtFormula(otmath::Formula f, std::shared_ptr<otmath::FontSet> fonts, qreal px)
        : f_(std::move(f)), fonts_(std::move(fonts)), px_(px) {}
    qreal width() const override { return f_.list.width * px_; }
    qreal ascent() const override { return f_.list.height * px_; }
    qreal descent() const override { return f_.list.depth * px_; }

    void draw(QPainter *p, const QPointF &origin, qreal scale) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->translate(origin);
        p->scale(scale * px_, scale * px_);           // now 1 unit = 1 em
        for (const auto &it : f_.list.items) {
            const QColor c(it.color.r, it.color.g, it.color.b, it.color.a);
            switch (it.type) {
            case otmath::DisplayItem::Type::Glyph: {
                // QRawFont at a fixed reference size, scaled by the painter:
                // keep one QRawFont per (font index) at e.g. 64px and scale by size/64.
                const QRawFont &rf = rawFont(it.font);      // cached, loaded from fonts_->fontPath(it.font)
                QGlyphRun run;
                run.setRawFont(rf);
                run.setGlyphIndexes({quint32(it.glyph)});
                run.setPositions({QPointF(0, 0)});
                p->save();
                p->translate(it.x, it.y);
                p->scale(it.size / kRef, it.size / kRef);   // kRef = rf.pixelSize()
                p->setPen(c);
                p->drawGlyphRun(QPointF(0, 0), run);
                p->restore();
                break;
            }
            case otmath::DisplayItem::Type::Rect:
                p->fillRect(QRectF(it.x, it.y, it.w, it.h), c);
                break;
            case otmath::DisplayItem::Type::Line: {
                QPen pen(c, it.thickness);
                if (it.dashed) pen.setStyle(Qt::DashLine);
                p->setPen(pen);
                p->drawLine(QPointF(it.x, it.y), QPointF(it.x + it.w, it.y + it.h));
                break;
            }
            case otmath::DisplayItem::Type::FrameRect: {
                const qreal t = it.thickness;
                p->setPen(QPen(c, t));
                p->setBrush(Qt::NoBrush);
                p->drawRect(QRectF(it.x + t / 2, it.y + t / 2, it.w - t, it.h - t));
                break;
            }
            }
        }
        p->restore();
    }
    // ...
};
```

Notes:

* Group consecutive glyphs of the same font/size/color into one `QGlyphRun`
  for speed; the list is already in paint order.
* Small text: drawing at a reference size and scaling is fine for
  antialiased output; if hinting matters, create the `QRawFont` at the final
  pixel size instead (`it.size * pixelSize * scale`).
* Load fonts with `QRawFont(path, pixelSize)`. Caveat: fallback fonts found
  by fontconfig can be collections (`.ttc`, e.g. Noto CJK) where the right
  face is not face 0 (`FontSet::faceIndex()`), and `QRawFont` has no
  face-index parameter. Options: register the file with
  `QFontDatabase::addApplicationFont` and use `QRawFont::fromFont`, or make
  `FontSet` prefer non-collection fallbacks. Open question, see TODO.md.
* The font set grows lazily (fontconfig fallbacks); always look up
  `fontPath(i)` for indices you have not seen before.
* Tags: draw `formula.tags[k].box` at the right margin with its baseline at
  `origin.y + tags[k].baseline * px`.

## Threads

`FontSet` is safe to share between threads (internal caches are locked).
Each `typeset()` call uses its own `Layouter`. `MacroTable` is not
thread-safe: use one per document and do not share it between threads.

## Limits

Defaults (`Limits`, `TypesetOptions::maxItems`) are tuned for untrusted
input: 64 KiB source, 10000 macro expansions, nesting depth 200, 20000 array
cells, 200000 AST nodes and display items. A formula exceeding them renders
as a red error message; nothing throws.
