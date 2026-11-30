#include "mathset/outline.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

#include <map>
#include <mutex>

namespace mathset {

struct OutlineCache::Impl {
    const FontSet &fonts;
    mutable std::mutex mutex;
    FT_Library lib = nullptr;
    std::map<size_t, FT_Face> faces;
    std::map<std::pair<size_t, uint32_t>, std::shared_ptr<const GlyphOutline>> cache;

    explicit Impl(const FontSet &f) : fonts(f) { FT_Init_FreeType(&lib); }
    ~Impl()
    {
        for (auto &[i, face] : faces)
            if (face) FT_Done_Face(face);
        if (lib) FT_Done_FreeType(lib);
    }

    FT_Face face(size_t font)
    {
        auto it = faces.find(font);
        if (it != faces.end()) return it->second;
        FT_Face f = nullptr;
        if (!lib || FT_New_Face(lib, fonts.fontPath(font).c_str(), fonts.faceIndex(font), &f)) f = nullptr;
        faces[font] = f;
        return f;
    }
};

namespace {

struct Sink {
    GlyphOutline *out;
    double scale;
    bool open = false;
    void pt(const FT_Vector *v)
    {
        out->points.push_back(static_cast<float>(v->x * scale));
        out->points.push_back(static_cast<float>(-v->y * scale));
    }
};

int moveTo(const FT_Vector *to, void *u)
{
    auto *s = static_cast<Sink *>(u);
    if (s->open) s->out->ops.push_back(GlyphOutline::Op::Close);
    s->out->ops.push_back(GlyphOutline::Op::Move);
    s->pt(to);
    s->open = true;
    return 0;
}
int lineTo(const FT_Vector *to, void *u)
{
    auto *s = static_cast<Sink *>(u);
    s->out->ops.push_back(GlyphOutline::Op::Line);
    s->pt(to);
    return 0;
}
int conicTo(const FT_Vector *c, const FT_Vector *to, void *u)
{
    auto *s = static_cast<Sink *>(u);
    s->out->ops.push_back(GlyphOutline::Op::Quad);
    s->pt(c);
    s->pt(to);
    return 0;
}
int cubicTo(const FT_Vector *c1, const FT_Vector *c2, const FT_Vector *to, void *u)
{
    auto *s = static_cast<Sink *>(u);
    s->out->ops.push_back(GlyphOutline::Op::Cubic);
    s->pt(c1);
    s->pt(c2);
    s->pt(to);
    return 0;
}

}  // namespace

OutlineCache::OutlineCache(const FontSet &fonts) : impl_(std::make_unique<Impl>(fonts)) {}
OutlineCache::~OutlineCache() = default;

std::shared_ptr<const GlyphOutline> OutlineCache::get(size_t font, uint32_t glyph) const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    auto key = std::make_pair(font, glyph);
    if (auto it = impl_->cache.find(key); it != impl_->cache.end()) return it->second;
    auto out = std::make_shared<GlyphOutline>();
    FT_Face f = font < impl_->fonts.fontCount() ? impl_->face(font) : nullptr;
    if (f && !FT_Load_Glyph(f, glyph, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)
        && f->glyph->format == FT_GLYPH_FORMAT_OUTLINE) {
        FT_Outline_Funcs funcs{moveTo, lineTo, conicTo, cubicTo, 0, 0};
        Sink sink{out.get(), 1.0 / (f->units_per_EM ? f->units_per_EM : 1000)};
        FT_Outline_Decompose(&f->glyph->outline, &funcs, &sink);
        if (sink.open) out->ops.push_back(GlyphOutline::Op::Close);
    }
    impl_->cache.emplace(key, out);
    return out;
}

}  // namespace mathset
