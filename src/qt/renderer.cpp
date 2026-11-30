#include "mathset/qt/renderer.h"

#include "mathset/outline.h"

#include <QHash>
#include <QPainter>
#include <QPen>

#include <mutex>

namespace mathset::qt {

struct Renderer::Impl {
    explicit Impl(const FontSet &f) : outlines(f) {}
    OutlineCache outlines;
    mutable std::mutex mutex;
    mutable QHash<quint64, QPainterPath> paths;
};

Renderer::Renderer(std::shared_ptr<const FontSet> fonts)
    : fonts_(std::move(fonts)), impl_(std::make_unique<Impl>(*fonts_))
{
}

Renderer::~Renderer() = default;

QPainterPath Renderer::glyphPath(size_t font, uint32_t glyph) const
{
    const quint64 key = (static_cast<quint64>(font) << 32) | glyph;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        auto it = impl_->paths.constFind(key);
        if (it != impl_->paths.constEnd()) return *it;
    }
    auto outline = impl_->outlines.get(font, glyph);
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    const auto &pts = outline->points;
    size_t k = 0;
    auto pt = [&]() {
        QPointF p(pts[k], pts[k + 1]);
        k += 2;
        return p;
    };
    for (auto op : outline->ops) {
        switch (op) {
        case GlyphOutline::Op::Move: path.moveTo(pt()); break;
        case GlyphOutline::Op::Line: path.lineTo(pt()); break;
        case GlyphOutline::Op::Quad: {
            QPointF c = pt();
            path.quadTo(c, pt());
            break;
        }
        case GlyphOutline::Op::Cubic: {
            QPointF c1 = pt();
            QPointF c2 = pt();
            path.cubicTo(c1, c2, pt());
            break;
        }
        case GlyphOutline::Op::Close: path.closeSubpath(); break;
        }
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->paths.insert(key, path);
    return path;
}

QRectF Renderer::boxRect(const DisplayList &list, const QPointF &origin, qreal px)
{
    return QRectF(origin.x(), origin.y() - list.height * px, list.width * px, (list.height + list.depth) * px);
}

void Renderer::draw(QPainter &p, const DisplayList &list, const QPointF &origin, qreal px, const QColor &color,
                    const QColor &errorColor) const
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    const QTransform base = p.worldTransform();
    // Work in em units: x' = origin + px * x.
    const QTransform em = QTransform(px, 0, 0, px, origin.x(), origin.y()) * base;
    p.setWorldTransform(em);
    p.setPen(Qt::NoPen);
    auto colorOf = [&](const DisplayItem &it) {
        // A valid paint-time error colour wins. Invalid means "use the
        // colour stored at typeset time" (default red).
        if (it.usesErrorColor && errorColor.isValid()) return errorColor;
        if (it.inheritsColor) return color;
        return QColor(it.color.r, it.color.g, it.color.b, it.color.a);
    };
    for (const DisplayItem &it : list.items) {
        const QColor c = colorOf(it);
        switch (it.type) {
        case DisplayItem::Type::Glyph: {
            const QPainterPath path = glyphPath(it.font, it.glyph);
            if (path.isEmpty()) break;
            p.setWorldTransform(QTransform(it.size, 0, 0, it.size, it.x, it.y) * em);
            p.fillPath(path, c);
            p.setWorldTransform(em);
            break;
        }
        case DisplayItem::Type::Rect:
            p.fillRect(QRectF(it.x, it.y, it.w, it.h), c);
            break;
        case DisplayItem::Type::Line: {
            QPen pen(c, it.thickness, it.dashed ? Qt::DashLine : Qt::SolidLine, Qt::FlatCap);
            p.setPen(pen);
            p.drawLine(QPointF(it.x, it.y), QPointF(it.x + it.w, it.y + it.h));
            p.setPen(Qt::NoPen);
            break;
        }
        case DisplayItem::Type::FrameRect: {
            const qreal t = it.thickness;
            p.setPen(QPen(c, t, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(it.x + t / 2, it.y + t / 2, it.w - t, it.h - t));
            p.setPen(Qt::NoPen);
            break;
        }
        }
    }
    p.restore();
}

void Renderer::drawFormula(QPainter &p, const Formula &f, const QPointF &origin, qreal px, const QColor &color,
                           qreal tagRight, const QColor &errorColor) const
{
    draw(p, f.list, origin, px, color, errorColor);
    for (const PlacedTag &t : f.tags) {
        const qreal x = tagRight >= 0 ? tagRight - t.box.width * px : origin.x() + (f.list.width + 1.0) * px;
        draw(p, t.box, QPointF(x, origin.y() + t.baseline * px), px, color, errorColor);
    }
}

}  // namespace mathset::qt
