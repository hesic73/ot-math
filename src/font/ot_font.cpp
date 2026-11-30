#include "ot_font.h"

namespace mathset::font {

std::unique_ptr<OtFont> OtFont::open(const std::string &path, int index, std::string *error)
{
    hb_blob_t *blob = hb_blob_create_from_file_or_fail(path.c_str());
    if (!blob) {
        if (error) *error = "cannot read font file " + path;
        return nullptr;
    }
    std::unique_ptr<OtFont> f(new OtFont);
    f->blob_ = blob;
    f->face_ = hb_face_create(blob, static_cast<unsigned>(index));
    f->upem_ = hb_face_get_upem(f->face_);
    if (f->upem_ == 0 || hb_face_get_glyph_count(f->face_) == 0) {
        if (error) *error = "not a usable font: " + path;
        return nullptr;
    }
    f->font_ = hb_font_create(f->face_);
    hb_font_set_scale(f->font_, static_cast<int>(f->upem_), static_cast<int>(f->upem_));
    hb_font_make_immutable(f->font_);
    f->hasMath_ = hb_ot_math_has_data(f->face_);
    return f;
}

OtFont::~OtFont()
{
    if (font_) hb_font_destroy(font_);
    if (face_) hb_face_destroy(face_);
    if (blob_) hb_blob_destroy(blob_);
}

std::optional<uint32_t> OtFont::glyph(char32_t cp) const
{
    hb_codepoint_t g = 0;
    if (hb_font_get_nominal_glyph(font_, cp, &g) && g != 0) return g;
    return std::nullopt;
}

double OtFont::advance(uint32_t g) const { return em(hb_font_get_glyph_h_advance(font_, g)); }

OtFont::Extents OtFont::extents(uint32_t g) const
{
    hb_glyph_extents_t e{};
    Extents out;
    if (!hb_font_get_glyph_extents(font_, g, &e)) return out;
    out.left = em(e.x_bearing);
    out.right = em(e.x_bearing + e.width);
    out.height = em(e.y_bearing);
    out.depth = -em(e.y_bearing + e.height);
    return out;
}

double OtFont::constant(hb_ot_math_constant_t c) const { return em(hb_ot_math_get_constant(font_, c)); }
int OtFont::percentConstant(hb_ot_math_constant_t c) const { return hb_ot_math_get_constant(font_, c); }

double OtFont::italic(uint32_t g) const { return em(hb_ot_math_get_glyph_italics_correction(font_, g)); }

std::optional<double> OtFont::topAccent(uint32_t g) const
{
    // HarfBuzz returns half the advance when there is no entry; detect the
    // absence by checking the table coverage indirectly: an explicit value
    // equal to advance/2 is indistinguishable and equally fine to use.
    const hb_position_t v = hb_ot_math_get_glyph_top_accent_attachment(font_, g);
    return em(v);
}

bool OtFont::isExtended(uint32_t g) const { return hb_ot_math_is_glyph_extended_shape(face_, g); }

double OtFont::kern(uint32_t g, hb_ot_math_kern_t corner, double height) const
{
    return em(hb_ot_math_get_glyph_kerning(font_, g, corner, units(height)));
}

bool OtFont::hasKern(uint32_t g, hb_ot_math_kern_t corner) const
{
    unsigned count = 0;
    return hb_ot_math_get_glyph_kernings(font_, g, corner, 0, &count, nullptr) > 0;
}

std::vector<OtFont::Variant> OtFont::variants(uint32_t g, bool horizontal) const
{
    const hb_direction_t dir = horizontal ? HB_DIRECTION_LTR : HB_DIRECTION_BTT;
    std::vector<Variant> out;
    hb_ot_math_glyph_variant_t buf[32];
    unsigned offset = 0;
    while (true) {
        unsigned count = 32;
        const unsigned total = hb_ot_math_get_glyph_variants(font_, g, dir, offset, &count, buf);
        for (unsigned i = 0; i < count; ++i) out.push_back({buf[i].glyph, em(buf[i].advance)});
        offset += count;
        if (count == 0 || offset >= total || out.size() > 256) break;
    }
    return out;
}

std::vector<OtFont::Part> OtFont::assembly(uint32_t g, bool horizontal, double *italic) const
{
    const hb_direction_t dir = horizontal ? HB_DIRECTION_LTR : HB_DIRECTION_BTT;
    std::vector<Part> out;
    hb_ot_math_glyph_part_t buf[16];
    unsigned count = 16;
    hb_position_t ic = 0;
    hb_ot_math_get_glyph_assembly(font_, g, dir, 0, &count, buf, &ic);
    if (italic) *italic = em(ic);
    for (unsigned i = 0; i < count; ++i)
        out.push_back({buf[i].glyph, em(buf[i].start_connector_length), em(buf[i].end_connector_length),
                       em(buf[i].full_advance), (buf[i].flags & HB_OT_MATH_GLYPH_PART_FLAG_EXTENDER) != 0});
    return out;
}

double OtFont::minConnectorOverlap(bool horizontal) const
{
    return em(hb_ot_math_get_min_connector_overlap(font_, horizontal ? HB_DIRECTION_LTR : HB_DIRECTION_BTT));
}

uint32_t OtFont::scriptGlyph(char32_t cp, uint32_t base, int level) const
{
    if (level <= 0) return base;
    const uint64_t key = (static_cast<uint64_t>(cp) << 8) | static_cast<uint64_t>(level);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (auto it = sstyCache_.find(key); it != sstyCache_.end()) return it->second;
    }
    hb_buffer_t *buf = hb_buffer_create();
    hb_buffer_add_codepoints(buf, reinterpret_cast<const hb_codepoint_t *>(&cp), 1, 0, 1);
    hb_buffer_set_direction(buf, HB_DIRECTION_LTR);
    hb_buffer_set_language(buf, hb_language_from_string("en", -1));
    hb_feature_t feat{HB_TAG('s', 's', 't', 'y'), static_cast<uint32_t>(level), 0, static_cast<unsigned>(-1)};
    // The 'math' script selects the font's math GSUB lookups.
    hb_buffer_set_script(buf, HB_SCRIPT_MATH);
    hb_shape(font_, buf, &feat, 1);
    unsigned n = 0;
    hb_glyph_info_t *info = hb_buffer_get_glyph_infos(buf, &n);
    uint32_t result = (n == 1 && info[0].codepoint != 0) ? info[0].codepoint : base;
    hb_buffer_destroy(buf);
    std::lock_guard<std::mutex> lock(mutex_);
    sstyCache_[key] = result;
    return result;
}

std::vector<OtFont::Shaped> OtFont::shape(std::u32string_view text) const
{
    std::vector<Shaped> out;
    if (text.empty()) return out;
    hb_buffer_t *buf = hb_buffer_create();
    hb_buffer_add_utf32(buf, reinterpret_cast<const uint32_t *>(text.data()), static_cast<int>(text.size()), 0,
                        static_cast<int>(text.size()));
    hb_buffer_guess_segment_properties(buf);
    hb_buffer_set_direction(buf, HB_DIRECTION_LTR);
    hb_shape(font_, buf, nullptr, 0);
    unsigned n = 0;
    hb_glyph_info_t *info = hb_buffer_get_glyph_infos(buf, &n);
    hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(buf, &n);
    out.reserve(n);
    for (unsigned i = 0; i < n; ++i)
        out.push_back({info[i].codepoint, em(pos[i].x_advance), em(pos[i].x_offset), em(pos[i].y_offset), info[i].cluster});
    hb_buffer_destroy(buf);
    return out;
}

}  // namespace mathset::font
