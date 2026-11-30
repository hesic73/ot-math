// SVG writer: glyph outlines via FreeType, deduplicated with <defs>/<use>.
#include "otmath/svg.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

#include <cmath>
#include <cstdio>
#include <map>
#include <sstream>

namespace otmath {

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

struct PathSink {
    std::string d;
};

int moveTo(const FT_Vector *to, void *u)
{
    auto *s = static_cast<PathSink *>(u);
    s->d += "M" + fmt(to->x) + " " + fmt(-to->y);
    return 0;
}
int lineTo(const FT_Vector *to, void *u)
{
    auto *s = static_cast<PathSink *>(u);
    s->d += "L" + fmt(to->x) + " " + fmt(-to->y);
    return 0;
}
int conicTo(const FT_Vector *c, const FT_Vector *to, void *u)
{
    auto *s = static_cast<PathSink *>(u);
    s->d += "Q" + fmt(c->x) + " " + fmt(-c->y) + " " + fmt(to->x) + " " + fmt(-to->y);
    return 0;
}
int cubicTo(const FT_Vector *c1, const FT_Vector *c2, const FT_Vector *to, void *u)
{
    auto *s = static_cast<PathSink *>(u);
    s->d += "C" + fmt(c1->x) + " " + fmt(-c1->y) + " " + fmt(c2->x) + " " + fmt(-c2->y) + " " + fmt(to->x) + " "
          + fmt(-to->y);
    return 0;
}

class Outlines {
public:
    explicit Outlines(const FontSet &fonts) : fonts_(fonts) { FT_Init_FreeType(&lib_); }
    ~Outlines()
    {
        for (auto &[i, f] : faces_)
            if (f) FT_Done_Face(f);
        FT_Done_FreeType(lib_);
    }

    /// Path in font units with y flipped (SVG y down); empty if none.
    std::string path(size_t font, uint32_t glyph)
    {
        FT_Face face = faceFor(font);
        if (!face) return {};
        if (FT_Load_Glyph(face, glyph, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)) return {};
        if (face->glyph->format != FT_GLYPH_FORMAT_OUTLINE) return {};
        FT_Outline_Funcs funcs{moveTo, lineTo, conicTo, cubicTo, 0, 0};
        PathSink sink;
        FT_Outline_Decompose(&face->glyph->outline, &funcs, &sink);
        if (!sink.d.empty()) sink.d += "Z";
        // FreeType emits implicit closes per contour; make each subpath closed.
        std::string out;
        out.reserve(sink.d.size() + 16);
        bool first = true;
        for (char ch : sink.d) {
            if (ch == 'M' && !first) out += 'Z';
            if (ch == 'M') first = false;
            out += ch;
        }
        return out;
    }

    unsigned upem(size_t font)
    {
        FT_Face f = faceFor(font);
        return f && f->units_per_EM ? f->units_per_EM : 1000;
    }

private:
    FT_Face faceFor(size_t font)
    {
        auto it = faces_.find(font);
        if (it != faces_.end()) return it->second;
        FT_Face face = nullptr;
        if (FT_New_Face(lib_, fonts_.fontPath(font).c_str(), fonts_.faceIndex(font), &face)) face = nullptr;
        faces_[font] = face;
        return face;
    }

    const FontSet &fonts_;
    FT_Library lib_ = nullptr;
    std::map<size_t, FT_Face> faces_;
};

void emitList(std::ostringstream &os, Outlines &outlines, std::map<std::pair<size_t, uint32_t>, std::string> &defs,
              const DisplayList &dl, double ox, double oy, double px)
{
    for (const DisplayItem &it : dl.items) {
        const std::string col = colorStr(it.color);
        const std::string op = it.color.a == 255 ? "" : " fill-opacity=\"" + fmt(it.color.a / 255.0) + "\"";
        switch (it.type) {
        case DisplayItem::Type::Glyph: {
            auto key = std::make_pair(static_cast<size_t>(it.font), it.glyph);
            auto d = defs.find(key);
            if (d == defs.end()) {
                std::string p = outlines.path(it.font, it.glyph);
                d = defs.emplace(key, p).first;
            }
            if (d->second.empty()) break;
            const double s = it.size * px / outlines.upem(it.font);
            os << "<use href=\"#g" << it.font << "_" << it.glyph << "\" transform=\"translate("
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
    Outlines outlines(fonts);
    std::map<std::pair<size_t, uint32_t>, std::string> defs;
    const double ox = pad, oy = pad + height;
    emitList(body, outlines, defs, dl, ox, oy, px);
    if (o.drawTags)
        for (const PlacedTag &t : f.tags) emitList(body, outlines, defs, t.box, ox + tagX, oy + t.baseline, px);
    if (o.debugBoxes) {
        body << "<rect x=\"" << fmt(ox * px) << "\" y=\"" << fmt((oy - dl.height) * px) << "\" width=\""
             << fmt(dl.width * px) << "\" height=\"" << fmt((dl.height + dl.depth) * px)
             << "\" fill=\"none\" stroke=\"#3b82f6\" stroke-width=\"0.5\"/>\n";
        body << "<line x1=\"" << fmt(ox * px) << "\" y1=\"" << fmt(oy * px) << "\" x2=\"" << fmt((ox + dl.width) * px)
             << "\" y2=\"" << fmt(oy * px) << "\" stroke=\"#ef4444\" stroke-width=\"0.5\"/>\n";
    }
    std::ostringstream os;
    os << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << fmt(W) << "\" height=\"" << fmt(H)
       << "\" viewBox=\"0 0 " << fmt(W) << " " << fmt(H) << "\" data-width-em=\"" << fmt(dl.width)
       << "\" data-height-em=\"" << fmt(dl.height) << "\" data-depth-em=\"" << fmt(dl.depth) << "\">\n<defs>\n";
    for (const auto &[key, d] : defs)
        if (!d.empty()) os << "<path id=\"g" << key.first << "_" << key.second << "\" d=\"" << d << "\"/>\n";
    os << "</defs>\n" << body.str() << "</svg>\n";
    return os.str();
}

}  // namespace otmath
