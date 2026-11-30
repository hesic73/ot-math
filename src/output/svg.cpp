// SVG writer: glyph outlines via FreeType, deduplicated with <defs>/<use>.
#include "mathset/svg.h"

#include "mathset/outline.h"


#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <sstream>

namespace mathset {

namespace {

std::string fmt(double v)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.3f", v);
    std::string s = buf;
    // trim trailing zeros
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    if (s == "-0") s = "0";
    return s;
}

std::string colorStr(const Color &c)
{
    char buf[16];
    std::snprintf(buf, sizeof buf, "#%02x%02x%02x", c.r, c.g, c.b);
    return buf;
}

std::string fmt4(double v)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.4f", v);
    std::string s = buf;
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    if (s == "-0") s = "0";
    return s;
}

std::string pathData(const GlyphOutline &o)
{
    std::string d;
    size_t k = 0;
    auto pt = [&]() {
        std::string r = fmt4(o.points[k]) + " " + fmt4(o.points[k + 1]);
        k += 2;
        return r;
    };
    for (auto op : o.ops) {
        switch (op) {
        case GlyphOutline::Op::Move: d += "M" + pt(); break;
        case GlyphOutline::Op::Line: d += "L" + pt(); break;
        case GlyphOutline::Op::Quad: d += "Q" + pt(); d += " " + pt(); break;
        case GlyphOutline::Op::Cubic: d += "C" + pt(); d += " " + pt(); d += " " + pt(); break;
        case GlyphOutline::Op::Close: d += "Z"; break;
        }
    }
    return d;
}

void emitList(std::ostringstream &os, const OutlineCache &outlines, std::map<std::pair<size_t, uint32_t>, std::string> &defs,
              const DisplayList &dl, double ox, double oy, double px, const std::optional<Color> &errorColor)
{
    for (const DisplayItem &it : dl.items) {
        const Color paint = (it.usesErrorColor && errorColor) ? *errorColor : it.color;
        const std::string col = colorStr(paint);
        const std::string op = paint.a == 255 ? "" : " fill-opacity=\"" + fmt(paint.a / 255.0) + "\"";
        switch (it.type) {
        case DisplayItem::Type::Glyph: {
            auto key = std::make_pair(static_cast<size_t>(it.font), it.glyph);
            auto d = defs.find(key);
            if (d == defs.end()) {
                std::string p = pathData(*outlines.get(it.font, it.glyph));
                d = defs.emplace(key, p).first;
            }
            if (d->second.empty()) break;
            const double s = it.size * px;
            os << "<use xlink:href=\"#g" << it.font << "_" << it.glyph << "\" transform=\"translate("
               << fmt((ox + it.x) * px) << " " << fmt((oy + it.y) * px) << ") scale(" << fmt(s) << ")\" fill=\"" << col
               << "\"" << op << "/>\n";
            break;
        }
        case DisplayItem::Type::Rect:
            os << "<rect x=\"" << fmt((ox + it.x) * px) << "\" y=\"" << fmt((oy + it.y) * px) << "\" width=\""
               << fmt(it.w * px) << "\" height=\"" << fmt(it.h * px) << "\" fill=\"" << col << "\"" << op << "/>\n";
            break;
        case DisplayItem::Type::Line:
            os << "<line x1=\"" << fmt((ox + it.x) * px) << "\" y1=\"" << fmt((oy + it.y) * px) << "\" x2=\""
               << fmt((ox + it.x + it.w) * px) << "\" y2=\"" << fmt((oy + it.y + it.h) * px) << "\" stroke=\"" << col
               << "\" stroke-width=\"" << fmt(it.thickness * px) << "\""
               << (it.dashed ? " stroke-dasharray=\"" + fmt(0.3 * px) + " " + fmt(0.2 * px) + "\"" : "") << "/>\n";
            break;
        case DisplayItem::Type::FrameRect: {
            const double t = it.thickness;
            os << "<rect x=\"" << fmt((ox + it.x + t / 2) * px) << "\" y=\"" << fmt((oy + it.y + t / 2) * px)
               << "\" width=\"" << fmt((it.w - t) * px) << "\" height=\"" << fmt((it.h - t) * px)
               << "\" fill=\"none\" stroke=\"" << col << "\" stroke-width=\"" << fmt(t * px) << "\"/>\n";
            break;
        }
        }
    }
}

}  // namespace

std::string toSvg(const FontSet &fonts, const Formula &f, const SvgOptions &o)
{
    const double px = o.pixelsPerEm;
    const DisplayList &dl = f.list;
    double width = dl.width, height = dl.height, depth = dl.depth;
    double tagX = dl.width + 1.0;
    if (o.drawTags) {
        for (const PlacedTag &t : f.tags) {
            width = std::max(width, tagX + t.box.width);
            height = std::max(height, t.box.height - t.baseline);
            depth = std::max(depth, t.box.depth + t.baseline);
        }
    }
    const double pad = o.padding;
    const double W = (width + 2 * pad) * px, H = (height + depth + 2 * pad) * px;
    std::ostringstream body;
    OutlineCache outlines(fonts);
    std::map<std::pair<size_t, uint32_t>, std::string> defs;
    const double ox = pad, oy = pad + height;
    emitList(body, outlines, defs, dl, ox, oy, px, o.errorColor);
    if (o.drawTags)
        for (const PlacedTag &t : f.tags)
            emitList(body, outlines, defs, t.box, ox + tagX, oy + t.baseline, px, o.errorColor);
    if (o.debugBoxes) {
        body << "<rect x=\"" << fmt(ox * px) << "\" y=\"" << fmt((oy - dl.height) * px) << "\" width=\""
             << fmt(dl.width * px) << "\" height=\"" << fmt((dl.height + dl.depth) * px)
             << "\" fill=\"none\" stroke=\"#3b82f6\" stroke-width=\"0.5\"/>\n";
        body << "<line x1=\"" << fmt(ox * px) << "\" y1=\"" << fmt(oy * px) << "\" x2=\"" << fmt((ox + dl.width) * px)
             << "\" y2=\"" << fmt(oy * px) << "\" stroke=\"#ef4444\" stroke-width=\"0.5\"/>\n";
    }
    std::ostringstream os;
    os << "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"" << fmt(W) << "\" height=\"" << fmt(H)
       << "\" viewBox=\"0 0 " << fmt(W) << " " << fmt(H) << "\" data-width-em=\"" << fmt(dl.width)
       << "\" data-height-em=\"" << fmt(dl.height) << "\" data-depth-em=\"" << fmt(dl.depth) << "\">\n<defs>\n";
    for (const auto &[key, d] : defs)
        if (!d.empty()) os << "<path id=\"g" << key.first << "_" << key.second << "\" d=\"" << d << "\"/>\n";
    os << "</defs>\n" << body.str() << "</svg>\n";
    return os.str();
}

}  // namespace mathset
