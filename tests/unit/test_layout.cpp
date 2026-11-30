// Layout tests: need the math font. They are skipped (with a message) when
// no font is available.
#include "check.h"
#include "mini_json.h"
#include "font/fontset_impl.h"
#include "font/ot_font.h"
#include "mathset/engine.h"
#include "mathset/mathset.h"
#include "mathset/outline.h"
#include "mathset/svg.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>

using namespace mathset;

namespace {

std::shared_ptr<FontSet> fonts()
{
    static std::shared_ptr<FontSet> f = [] {
        std::string err;
        auto fs = FontSet::load({}, &err);
        if (!fs) std::cerr << "  [skip] layout tests: " << err << "\n";
        return fs;
    }();
    return f;
}

Formula ts(std::string_view s, bool display = true)
{
    TypesetOptions o;
    o.display = display;
    return typeset(*fonts(), s, o);
}

std::string readFile(const std::string &p)
{
    std::ifstream in(p);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void glyphOutlineBox(const GlyphOutline &o, double s, double &x0, double &x1, double &y0, double &y1, bool &any)
{
    any = false;
    x0 = x1 = y0 = y1 = 0;
    for (size_t i = 0; i + 1 < o.points.size(); i += 2) {
        const double x = o.points[i] * s, y = o.points[i + 1] * s;
        if (!any) {
            x0 = x1 = x;
            y0 = y1 = y;
            any = true;
        } else {
            x0 = std::min(x0, x);
            x1 = std::max(x1, x);
            y0 = std::min(y0, y);
            y1 = std::max(y1, y);
        }
    }
}

/// How far drawn ink sticks out of the formula box, in em, after allowing each
/// glyph its own side bearing (italic V extends ~0.19em past its advance; that
/// is the font, not the layout). `tol` is subtracted, so a positive result is
/// a real overflow. Zero when nothing is drawn.
double unexplainedOverflow(const Formula &f, OutlineCache &outlines, double tol, std::string *why)
{
    const DisplayList &dl = f.list;
    double worst = 0;
    auto note = [&](double o, const std::string &w) {
        if (o > worst) {
            worst = o;
            if (why) *why = w;
        }
    };
    for (const DisplayItem &it : dl.items) {
        if (it.type == DisplayItem::Type::Glyph) {
            auto g = outlines.get(it.font, it.glyph);
            if (!g || g->empty()) continue;
            double x0, x1, y0, y1;
            bool any = false;
            glyphOutlineBox(*g, it.size, x0, x1, y0, y1, any);
            if (!any) continue;
            const font::OtFont &font = fonts()->impl().at(it.font);
            const double adv = font.advance(it.glyph);
            const auto ext = font.extents(it.glyph);
            const double s = it.size;
            const double bearL = std::max(0.0, -ext.left) * s;
            const double bearR = std::max(0.0, ext.right - adv) * s;
            const double inkL = it.x + x0, inkR = it.x + x1;
            const double inkT = it.y + y0, inkB = it.y + y1;
            const double metT = it.y - std::max(0.0, ext.height) * s;
            const double metB = it.y + std::max(0.0, ext.depth) * s;
            const double bearT = std::max(0.0, metT - inkT);
            const double bearB = std::max(0.0, inkB - metB);
            const double oL = std::max(0.0, -inkL - bearL - tol);
            const double oR = std::max(0.0, inkR - dl.width - bearR - tol);
            const double oT = std::max(0.0, -dl.height - inkT - bearT - tol);
            const double oB = std::max(0.0, inkB - dl.depth - bearB - tol);
            const double o = std::max({oL, oR, oT, oB});
            if (o > 0) {
                std::ostringstream w;
                w << "glyph " << it.glyph << " L" << oL << " R" << oR << " T" << oT << " B" << oB;
                note(o, w.str());
            }
        } else if (it.type == DisplayItem::Type::Rect || it.type == DisplayItem::Type::FrameRect) {
            const double oL = std::max(0.0, -static_cast<double>(it.x) - tol);
            const double oR = std::max(0.0, it.x + it.w - dl.width - tol);
            const double oT = std::max(0.0, -dl.height - it.y - tol);
            const double oB = std::max(0.0, it.y + it.h - dl.depth - tol);
            const double o = std::max({oL, oR, oT, oB});
            if (o > 0) note(o, it.type == DisplayItem::Type::Rect ? "rect" : "frame");
        } else if (it.type == DisplayItem::Type::Line) {
            const double t = it.thickness * 0.5;
            const double x0 = std::min(it.x, it.x + it.w) - t;
            const double x1 = std::max(it.x, it.x + it.w) + t;
            const double y0 = std::min(it.y, it.y + it.h) - t;
            const double y1 = std::max(it.y, it.y + it.h) + t;
            const double oL = std::max(0.0, -x0 - tol);
            const double oR = std::max(0.0, x1 - dl.width - tol);
            const double oT = std::max(0.0, -dl.height - y0 - tol);
            const double oB = std::max(0.0, y1 - dl.depth - tol);
            const double o = std::max({oL, oR, oT, oB});
            if (o > 0) note(o, "line");
        }
    }
    return worst;
}

/// Commands whose ink is supposed to leave the box: zero-width laps, \smash,
/// cancel.sty's \hidewidth label, and an explicit negative shift.
bool deliberateOverhang(std::string_view s)
{
    auto has = [&](std::string_view n) { return s.find(n) != std::string_view::npos; };
    if (has("\\mathllap") || has("\\mathrlap") || has("\\mathclap") || has("\\llap") || has("\\rlap") || has("\\clap")
        || has("\\smash") || has("\\cancelto") || has("\\!"))
        return true;
    for (size_t i = 0; (i = s.find("\\kern", i)) != std::string_view::npos;) {
        size_t j = i + 5;
        while (j < s.size() && (s[j] == ' ' || s[j] == '\t')) ++j;
        if (j < s.size() && s[j] == '-') return true;
        i += 5;
    }
    if (has("\\hspace{-") || has("\\hspace{ -")) return true;
    return false;
}

}  // namespace

TEST(layout_basics)
{
    if (!fonts()) return;
    Formula x = ts("x");
    CHECK(x.list.items.size() == 1);
    CHECK(x.list.width > 0.4 && x.list.width < 0.7);
    Formula sup = ts("x^2");
    CHECK(sup.list.height > x.list.height + 0.2);
    Formula frac = ts("\\frac{a}{b}");
    CHECK(frac.list.height > 1.0);
    CHECK(frac.list.depth > 0.6);
    Formula tfrac = ts("\\frac{a}{b}", false);
    CHECK(tfrac.list.height < frac.list.height);
    // Bin spacing: a+b is wider than a, +, b set tight (\mathord{+}).
    CHECK(ts("a+b").list.width > ts("a\\mathord{+}b").list.width + 0.3);
    // Bin at the start becomes Ord (no medium spaces).
    CHECK_NEAR(ts("+b").list.width, ts("\\mathord{+}b").list.width, 1e-9);
    // Thick space around relations; none in scripts.
    CHECK(ts("a=b").list.width > ts("a\\mathord{=}b").list.width + 0.5);
    CHECK_NEAR(ts("x_{a=b}").list.width, ts("x_{a\\mathord{=}b}").list.width, 1e-9);
}

// Per-arrow pads and arrowfill minimum widths, measured with showbox.py
// against LuaLaTeX + unicode-math + extpfeil. Isolated arrows (no surrounding
// atoms) so the box is the arrow itself.
TEST(layout_extensible_arrow_metrics)
{
    if (!fonts()) return;
    struct Case {
        const char *tex;
        double w, h, d;
    };
    const Case cases[] = {
        {"\\xrightarrow{}", 1.000, 0.510, 0.010},
        {"\\xrightarrow{f}", 1.000, 1.346, 0.010},
        {"\\xleftarrow{\\text{long label}}", 3.948, 1.339, 0.010},
        {"\\xleftrightarrow{}", 1.222, 0.510, 0.010},
        {"\\xleftrightarrow{h}", 1.222, 1.203, 0.010},
        {"\\xLeftrightarrow{}", 1.222, 0.720, 0.620},
        {"\\xLeftrightarrow{\\cong}", 1.599, 1.106, 0.620},
        {"\\xLeftarrow{f}", 1.112, 1.356, 0.620},
        {"\\xRightarrow{}", 1.000, 0.720, 0.620},
        {"\\xmapsto{}", 1.500, 0.676, 0.022},
        {"\\xmapsto{f}", 1.500, 1.512, 0.022},
        {"\\xmapsto{\\text{long label}}", 4.103, 1.505, 0.022},
        {"\\xtwoheadrightarrow{}", 1.556, 0.510, 0.010},
        {"\\xtwoheadrightarrow{\\pi}", 2.023, 1.019, 0.010},
        {"\\xtwoheadleftarrow{\\text{long label}}", 4.959, 1.339, 0.010},
        {"\\xhookrightarrow{}", 1.111, 0.510, 0.010},
        {"\\xhookrightarrow{\\iota}", 1.111, 1.026, 0.010},
        {"\\xhookleftarrow{f}", 1.111, 1.346, 0.010},
        {"\\xlongequal{}", 0.778, 0.367, 0.000},
    };
    for (const Case &c : cases) {
        Formula f = ts(c.tex);
        const bool ok = std::abs(f.list.width - c.w) <= 0.05 && std::abs(f.list.height - c.h) <= 0.05 &&
                        std::abs(f.list.depth - c.d) <= 0.05;
        if (!ok)
            std::cerr << "  arrow " << c.tex << " got " << f.list.width << " x " << f.list.height << "+"
                      << f.list.depth << " want " << c.w << " x " << c.h << "+" << c.d << "\n";
        CHECK(ok);
    }
    // \xtofrom's width is the 40mu pad. Its height comes from a stacked pair of
    // short arrows in extpfeil; we stretch U+21C4, so only the width is checked.
    CHECK(std::abs(ts("\\xtofrom{}").list.width - 1.556) <= 0.05);
}

// mhchem subset against the LuaLaTeX oracle (mhchem.sty + unicode-math).
TEST(layout_mhchem)
{
    if (!fonts()) return;
    struct Case {
        const char *tex;
        bool display;
        double w, h, d;
    };
    const Case cases[] = {
        {"\\ce{H2O}", true, 1.982, 0.705, 0.247},
        {"\\ce{CO2 + C -> 2 CO}", true, 8.621, 0.705, 0.247},
        {"\\ce{A + B -> C}", true, 5.958, 0.716, 0.083},
        {"\\ce{A <=> B}", true, 4.014, 0.716, 0.098},
        {"\\ce{A <- B}", true, 4.014, 0.716, 0.010},
        {"\\ce{SO4^2- + Ba^2+ -> BaSO4 v}", true, 12.602, 0.898, 0.247},
        {"\\ce{^{227}_{90}Th+}", true, 3.130, 0.906, 0.261},
        {"\\ce{2H2 + O2 -> 2H2O}", true, 9.530, 0.705, 0.247},
        {"\\ce{Fe(CN)6^3-}", true, 4.717, 0.898, 0.261},
        {"\\ce{CH3-CH2-OH}", true, 6.937, 0.705, 0.261},
        {"\\ce{H+ + OH- <=>> H2O}", true, 9.239, 0.841, 0.247},
        {"\\ce{NaCl(aq) ->[\\Delta] Na+ + Cl-}", true, 11.371, 1.209, 0.248},
        {"\\ce{x Na(NH4)HPO4 ->[\\Delta] (NaPO3)_x + x NH3 ^ + x H2O}", true, 23.083, 1.209, 0.261},
        {"\\ce{H2SO4}", false, 2.993, 0.705, 0.247},
        {"\\ce{Hg^2+ ->[I-] HgI2 ->[I-] [Hg^{II}I4]^2-}", true, 13.701, 1.188, 0.250},
    };
    for (const Case &c : cases) {
        Formula f = ts(c.tex, c.display);
        const double dw = std::abs(f.list.width - c.w);
        const double dh = std::abs(f.list.height - c.h);
        const double dd = std::abs(f.list.depth - c.d);
        if (dw > 0.05 || dh > 0.05 || dd > 0.05 || f.hasErrors()) {
            std::cerr << "  ce " << c.tex << " got " << f.list.width << " x " << f.list.height << "+" << f.list.depth
                      << " want " << c.w << " x " << c.h << "+" << c.d << "\n";
            for (const auto &d : f.diagnostics) std::cerr << "    " << d.message << "\n";
        }
        CHECK(!f.hasErrors());
        CHECK(dw <= 0.05 && dh <= 0.05 && dd <= 0.05);
    }
    // \pu is MathJax-only (mhchem.sty has no \pu). Check it typesets and the
    // number/unit structure has a sensible width.
    Formula pu = ts("\\pu{123 kJ/mol}");
    CHECK(!pu.hasErrors());
    CHECK(pu.list.width > 3.0 && pu.list.width < 6.0);
    Formula pu2 = ts("\\pu{1.2e3 kg m^-3}");
    CHECK(!pu2.hasErrors());
    CHECK(pu2.list.width > 3.0);
}

// mhchem v4 / MathJax 3 place a charge after a subscript as its own
// superscript atom (staggered-flat), not on the subscript's base. Confirmed
// against mhchem.sty's coreFive (layout=staggered-flat) and mhchemParser's
// texify (dType is not 'kv' for SO4^2-): the '2−' starts to the right of
// the '4'. The same-base form is ~0.45em narrower and is what
// \mhchemoptions{layout=stacked} emits, which neither oracle loads.
TEST(layout_mhchem_charge_not_stacked)
{
    if (!fonts()) return;
    struct Case {
        const char *tex;
        double w, h, d;
    };
    const Case cases[] = {
        {"\\ce{SO4^2-}", 2.787, 0.898, 0.247},
        {"\\ce{NH4+}", 2.555, 0.841, 0.247},
        {"\\ce{Fe(CN)6^3-}", 4.717, 0.898, 0.261},
        {"\\ce{PO4^3-}", 2.912, 0.898, 0.247},
    };
    for (const Case &c : cases) {
        Formula f = ts(c.tex);
        const bool ok = !f.hasErrors() && std::abs(f.list.width - c.w) <= 0.02 &&
                        std::abs(f.list.height - c.h) <= 0.05 && std::abs(f.list.depth - c.d) <= 0.02;
        if (!ok)
            std::cerr << "  charge " << c.tex << " got " << f.list.width << " x " << f.list.height << "+"
                      << f.list.depth << " want " << c.w << " x " << c.h << "+" << c.d << "\n";
        CHECK(ok);
    }
    Formula ce = ts("\\ce{SO4^2-}");
    Formula staggered = ts("{\\mathrm{SO}{\\vphantom{A}}_{\\smash[t]{4}}{\\vphantom{A}}^{2-}}");
    Formula stacked = ts("{\\mathrm{SO}{\\vphantom{A}}_{\\smash[t]{4}}^{2-}}");
    CHECK(std::abs(ce.list.width - staggered.list.width) <= 0.01);
    CHECK(ce.list.width > stacked.list.width + 0.3);
}

// Row separation is TeX's interline glue. array.sty zeros \baselineskip and
// \lineskip, so a pmatrix of text-style fractions abuts and matches
// LuaLaTeX. amsmath \openup\jot makes a tall aligned/gathered row take
// \lineskip (4pt) rather than a flat 3pt \jot.
TEST(layout_array_row_glue)
{
    if (!fonts()) return;
    struct Case {
        const char *tex;
        double w, h, d;
    };
    const Case cases[] = {
        {"\\begin{pmatrix}1&\\frac12&\\cdots\\\\\\frac12&\\frac13&\\cdots\\end{pmatrix}", 5.525, 1.469, 0.969},
        {"\\begin{pmatrix}\\frac12\\\\\\frac13\\\\\\frac14\\end{pmatrix}", 2.388, 2.078, 1.578},
        {"\\begin{bmatrix}\\frac{1}{2}&\\frac{\\sqrt{3}}{2}\\\\-\\frac{\\sqrt{3}}{2}&\\frac{1}{2}\\end{bmatrix}", 5.555,
         1.75, 1.25},
        {"\\begin{aligned}a&=b\\\\\\frac12&=\\frac13\\end{aligned}", 2.814, 2.075, 1.576},
        {"\\begin{gathered}\\frac12\\\\\\frac13\\end{gathered}", 0.740, 2.49, 1.99},
        {"\\begin{aligned}a&=b\\\\c&=d\\end{aligned}", 2.383, 1.6, 1.1},
        {"\\begin{gathered}a\\\\b\\\\c\\end{gathered}", 0.529, 2.35, 1.85},
        {"\\begin{dcases}1&x>0\\\\0&x=0\\end{dcases}", 4.928, 1.75, 1.25},
        {"\\begin{dcases}\\frac{1}{x}&x\\neq 0\\\\0&x=0\\end{dcases}", 5.24, 2.07, 1.57},
    };
    for (const Case &c : cases) {
        Formula f = ts(c.tex);
        const bool ok = !f.hasErrors() && std::abs(f.list.width - c.w) <= 0.05 &&
                        std::abs(f.list.height - c.h) <= 0.05 && std::abs(f.list.depth - c.d) <= 0.05;
        if (!ok)
            std::cerr << "  rows " << c.tex << " got " << f.list.width << " x " << f.list.height << "+"
                      << f.list.depth << " want " << c.w << " x " << c.h << "+" << c.d << "\n";
        CHECK(ok);
    }
}

TEST(layout_delimiters_grow)
{
    if (!fonts()) return;
    Formula small = ts("\\left(x\\right)");
    Formula big = ts("\\left(\\frac{\\frac{a}{b}}{\\frac{c}{d}}\\right)");
    CHECK(big.list.height > small.list.height + 0.6);
    // Very tall content uses an assembly: many glyphs, no failure.
    std::string tall = "\\left(\\begin{matrix}";
    for (int i = 0; i < 30; ++i) tall += "x\\\\";
    tall += "\\end{matrix}\\right)";
    Formula t = ts(tall);
    CHECK(t.list.height + t.list.depth > 30);
    CHECK(!t.hasErrors());
}

TEST(layout_tags)
{
    if (!fonts()) return;
    Formula f = ts("x\\tag{1}");
    CHECK_EQ(f.tags.size(), 1u);
    Formula g = ts("\\begin{align}a&=b\\tag{A}\\\\c&=d\\tag{B}\\end{align}");
    CHECK_EQ(g.tags.size(), 2u);
    if (g.tags.size() == 2) CHECK(g.tags[1].baseline > g.tags[0].baseline + 0.5);
}

TEST(layout_errors_render_red)
{
    if (!fonts()) return;
    Formula f = ts("a\\undefinedmacro b");
    CHECK(f.hasErrors());
    bool red = false, flagged = false, plain = false;
    for (const auto &it : f.list.items) {
        if (it.usesErrorColor) {
            flagged = true;
            // Baked colour stays the default red so a renderer that ignores
            // the flag does not change. inheritsColor stays false: errors
            // do not follow the formula text colour.
            if (it.color.r > 150 && it.color.g < 50 && !it.inheritsColor) red = true;
        } else if (it.inheritsColor) {
            plain = true;
        }
    }
    CHECK(red);
    CHECK(flagged);
    CHECK(plain);
    // Paint-time override: the SVG writer recolours flagged items only.
    SvgOptions so;
    so.errorColor = Color{0, 0, 255, 255};
    const std::string svg = toSvg(*fonts(), f, so);
    CHECK(svg.find("#0000ff") != std::string::npos);
    CHECK(svg.find("#cc0000") == std::string::npos);
    // The display list itself is unchanged (no re-typeset).
    bool stillRed = false;
    for (const auto &it : f.list.items)
        if (it.usesErrorColor && it.color.r > 150 && it.color.g < 50) stillRed = true;
    CHECK(stillRed);
    // Default SVG keeps the baked red.
    const std::string def = toSvg(*fonts(), f, {});
    CHECK(def.find("#cc0000") != std::string::npos);
    // A limit message is flagged the same way.
    TypesetOptions lim;
    lim.limits.maxExpansions = 8;
    Formula boom = typeset(*fonts(), "\\def\\a{\\a}\\a", lim);
    bool limitFlag = false;
    for (const auto &it : boom.list.items)
        if (it.usesErrorColor) limitFlag = true;
    CHECK(limitFlag);
}

TEST(layout_colors)
{
    if (!fonts()) return;
    Formula f = ts("\\color{red}{x}y");
    CHECK_EQ(f.list.items.size(), 2u);
    for (const auto &it : f.list.items) CHECK(it.color == (Color{255, 0, 0, 255}));
    TypesetOptions o;
    o.color = Color{10, 20, 30, 255};
    Formula g = typeset(*fonts(), "z", o);
    CHECK(g.list.items.at(0).color == o.color);
}

TEST(layout_text_nested_math)
{
    if (!fonts()) return;
    // Corpus text-020: $\frac$ inside \text in display style is displaystyle.
    Formula nested = ts("\\text{$\\frac{1}{2}$ inline}");
    Formula displayFrac = ts("\\frac{1}{2}");
    CHECK_NEAR(nested.list.height, displayFrac.list.height, 0.02);
    CHECK_NEAR(nested.list.depth, displayFrac.list.depth, 0.02);
    CHECK(nested.list.height > 1.2);
    // Same rule for \mbox and \textrm. Inline keeps text style.
    Formula mbox = ts("\\mbox{$\\frac{1}{2}$}");
    Formula textrm = ts("\\textrm{$\\frac{a}{b}$}");
    Formula ab = ts("\\frac{a}{b}");
    CHECK_NEAR(mbox.list.height, displayFrac.list.height, 0.02);
    CHECK_NEAR(textrm.list.height, ab.list.height, 0.02);
    Formula inl = ts("\\text{$\\frac{1}{2}$ x}", false);
    Formula textFrac = ts("\\frac{1}{2}", false);
    CHECK_NEAR(inl.list.height, textFrac.list.height, 0.02);
    CHECK(inl.list.height < nested.list.height - 0.2);
}

TEST(layout_multline_width)
{
    if (!fonts()) return;
    // No supplied width: the line is the widest row plus \multlinegap on each side.
    Formula natural = ts("\\begin{multline} a \\\\ bbb \\\\ c \\end{multline}");
    Formula wide = ts("bbb");
    CHECK(natural.list.width > wide.list.width + 1.5);
    TypesetOptions o;
    o.displayWidth = 12;
    Formula f = typeset(*fonts(), "\\begin{multline*} a \\\\ bbb \\\\ c \\end{multline*}", o);
    CHECK_NEAR(f.list.width, 12, 0.02);
    // Glyphs of the three rows, grouped by baseline.
    struct G {
        float x, y;
    };
    std::vector<G> gs;
    for (const auto &it : f.list.items)
        if (it.type == DisplayItem::Type::Glyph && it.glyph != 0) gs.push_back({it.x, it.y});
    CHECK(gs.size() >= 3);
    std::sort(gs.begin(), gs.end(), [](G a, G b) { return a.y < b.y; });
    // First row (smallest y, the top line) is flush left: one em of \multlinegap.
    CHECK_NEAR(gs.front().x, 1.0, 0.15);
    // Last row is flush right.
    CHECK(gs.back().x > 8);
}

TEST(layout_cases_star_text)
{
    if (!fonts()) return;
    Formula f = ts("\\begin{cases*} 1 & if $x$ is odd \\\\ 0 & otherwise \\end{cases*}");
    CHECK_NEAR(f.list.width, 7.322, 0.05);
    CHECK_NEAR(f.list.height, 1.75, 0.05);
    // The second column is roman text, so an 'f' glyph comes from a text font.
    bool textFont = false;
    for (const auto &it : f.list.items)
        if (it.type == DisplayItem::Type::Glyph && it.font != 0) textFont = true;
    CHECK(textFont);
}

TEST(layout_cramped_clap_makebox)
{
    if (!fonts()) return;
    Formula cr = ts("\\cramped{x^2}");
    Formula plain = ts("x^2");
    CHECK(cr.list.height < plain.list.height - 0.02);
    CHECK_NEAR(cr.list.width, 1.026, 0.02);
    Formula clap = ts("\\mathclap{abc}");
    CHECK_NEAR(clap.list.width, 0, 0.001);
    Formula llap = ts("\\mathllap{abc}x");
    Formula just = ts("x");
    CHECK_NEAR(llap.list.width, just.list.width, 0.05);
    Formula box = ts("\\mathmakebox[2em][l]{x}");
    CHECK_NEAR(box.list.width, 2, 0.001);
    CHECK_NEAR(box.list.height, just.list.height, 0.02);
}

TEST(layout_moustache_stretches)
{
    if (!fonts()) return;
    Formula bare = ts("\\lmoustache");
    Formula tall = ts("\\left\\lmoustache \\displaystyle\\sum_{i=1}^{n} \\right\\rmoustache");
    CHECK(tall.list.height > bare.list.height + 0.4);
    bool mathGlyph = false;
    for (const auto &it : bare.list.items)
        if (it.type == DisplayItem::Type::Glyph && it.font == 0 && it.glyph != 0) mathGlyph = true;
    CHECK(mathGlyph);
}

TEST(layout_symbol_glyphs)
{
    if (!fonts()) return;
    std::ifstream in(std::string(MATHSET_SOURCE_DIR) + "/tests/corpus/symbols.txt");
    std::string line, missing;
    int checked = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        // Each control word on its own, so a missing glyph is not hidden by its neighbours.
        for (size_t i = 0; i < line.size(); ++i) {
            if (line[i] != '\\') continue;
            size_t j = i + 1;
            if (j < line.size() && line[j] == '\\') continue;
            std::string name;
            if (j < line.size() && std::isalpha(static_cast<unsigned char>(line[j]))) {
                while (j < line.size() && std::isalpha(static_cast<unsigned char>(line[j]))) name += line[j++];
            } else if (j < line.size()) {
                name = line.substr(j, 1);
            }
            if (name.empty()) continue;
            Formula f = ts("\\" + name);
            ++checked;
            if (f.hasErrors()) continue;  // needs an argument, or is not a symbol
            for (const auto &it : f.list.items) {
                if (it.type == DisplayItem::Type::Glyph && it.glyph == 0) missing += " \\" + name;
            }
            i = j - 1;
        }
    }
    if (!missing.empty()) std::cerr << "  missing glyphs:" << missing << "\n";
    CHECK(missing.empty());
    CHECK(checked > 100);
}

TEST(layout_cjk_fallback)
{
    if (!fonts()) return;
    Formula f = ts("\\text{中文}");
    CHECK_EQ(f.list.items.size(), 2u);
    bool fallback = false;
    for (const auto &it : f.list.items)
        if (it.font != 0 && it.glyph != 0) fallback = true;
    CHECK(fallback);
}

// Every corpus formula (including errors and adversarial inputs) must lay
// out without throwing and quickly.
TEST(layout_corpus_smoke)
{
    if (!fonts()) return;
    const char *files[] = {"errors", "adversarial", "scripts", "realworld", "matrices", "environments", "mhchem"};
    for (const char *f : files) {
        std::ifstream in(std::string(MATHSET_SOURCE_DIR) + "/tests/corpus/" + f + ".txt");
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            if (line.rfind("@inline ", 0) == 0) line = line.substr(8);
            auto t0 = std::chrono::steady_clock::now();
            Formula r = ts(line);
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            if (ms > 500) std::cerr << "  slow (" << ms << " ms): " << line.substr(0, 60) << "\n";
            CHECK(ms < 2000);
            CHECK(std::isfinite(r.list.width) && std::isfinite(r.list.height));
            CHECK(r.list.items.size() <= TypesetOptions{}.maxItems);
        }
    }
}

// Random token soup: must never crash, hang or blow up.
TEST(layout_fuzz)
{
    if (!fonts()) return;
    const char *vocab[] = {"x", "1", "+", "=", "{", "}", "^", "_", "&", "\\\\", "\\frac", "\\sqrt", "[", "]",
                           "\\left(", "\\right)", "\\middle|", "\\begin{matrix}", "\\end{matrix}", "\\begin{align}",
                           "\\end{align}", "\\text{", "$", "\\hat", "\\overbrace", "\\sum", "\\int", "\\limits",
                           "\\color{red}", "\\def\\a#1{#1#1}", "\\a", "\\newcommand{\\b}[1]{\\b{#1}}", "\\b",
                           "\\tag{1}", "\\not", "\\xrightarrow", "\\boxed", "\\cancel", "\\over", "'", "#", "%",
                           "\\hspace{1em}", "\\rule{1em}{1em}", "\\mathbb", "\\operatorname", "\\big(", "\\genfrac",
                           "\\substack", "\\sideset", "\\phantom", "\\mathchoice", "\\unicode{x41}", "~", " "};
    std::mt19937 rng(12345);
    std::uniform_int_distribution<size_t> pick(0, sizeof(vocab) / sizeof(vocab[0]) - 1);
    std::uniform_int_distribution<int> len(1, 40);
    for (int iter = 0; iter < 3000; ++iter) {
        std::string s;
        const int n = len(rng);
        for (int k = 0; k < n; ++k) s += vocab[pick(rng)];
        Formula f = ts(s, iter % 2 == 0);
        CHECK(std::isfinite(f.list.width));
    }
}

// Golden metrics against LuaLaTeX (unicode-math + Latin Modern Math). The
// floor guards against regressions; raise it when layout improves.
TEST(layout_golden_lualatex)
{
    if (!fonts()) return;
    if (fonts()->fontPath(0).find("latinmodern-math") == std::string::npos) {
        std::cerr << "  [skip] golden metrics need Latin Modern Math\n";
        return;
    }
    auto entries = minijson::parseArrayOfObjects(readFile(std::string(MATHSET_SOURCE_DIR) + "/tests/golden/lualatex-metrics.json"));
    int total = 0, within = 0;
    const double tol = 0.05;
    for (auto &e : entries) {
        if (!e["ok"].b || e["width"].type != minijson::Value::Type::Number) continue;
        Formula f = ts(e["tex"].s, e["display"].b);
        ++total;
        const double dw = std::abs(f.list.width - e["width"].n);
        const double dh = std::abs(f.list.height - e["height"].n);
        const double dd = std::abs(f.list.depth - e["depth"].n);
        if (dw <= tol && dh <= tol && dd <= tol) ++within;
    }
    std::cerr << "  golden (lualatex): " << within << "/" << total << " within " << tol << "em\n";
    constexpr int kFloor = 699;
    CHECK(within >= kFloor);
}

#include <atomic>
#include <thread>

TEST(layout_equation_numbers)
{
    if (!fonts()) return;
    TypesetOptions o;
    o.equationNumber = 7;
    Formula eq = typeset(*fonts(), "\\begin{equation} a=b \\label{e} \\end{equation}", o);
    CHECK(eq.equationsUsed == 1);
    CHECK(eq.tags.size() == 1);
    CHECK(!eq.labels.empty() && eq.labels[0].tag == "7");
    Formula star = typeset(*fonts(), "\\begin{equation*} a=b \\end{equation*}", o);
    CHECK(star.equationsUsed == 0);
    CHECK(star.tags.empty());
    // Different numbers must not share an Engine cache entry.
    std::string err;
    auto engine = Engine::create(&err);
    if (!engine) return;
    TypesetOptions a = o;
    TypesetOptions b = o;
    b.equationNumber = 8;
    auto fa = engine->typeset("\\begin{equation} x \\end{equation}", a);
    auto fb = engine->typeset("\\begin{equation} x \\end{equation}", b);
    CHECK(fa.get() != fb.get());
    CHECK(fa->equationsUsed == 1 && fb->equationsUsed == 1);
}

TEST(engine_cache_and_threads)
{
    std::string err;
    auto engine = Engine::create(&err);
    if (!engine) return;
    auto a = engine->typeset("\\frac{a}{b}");
    auto b = engine->typeset("\\frac{a}{b}");
    CHECK(a.get() == b.get());
    TypesetOptions inl;
    inl.display = false;
    CHECK(engine->typeset("\\frac{a}{b}", inl).get() != a.get());
    // Label resolver bypasses the cache unless a context is given.
    TypesetOptions lo;
    lo.resolveLabel = [](std::string_view) -> std::optional<std::string> { return "7"; };
    CHECK(engine->typeset("\\eqref{x}", lo).get() != engine->typeset("\\eqref{x}", lo).get());
    CHECK(engine->typeset("\\eqref{x}", lo, 1).get() == engine->typeset("\\eqref{x}", lo, 1).get());
    // Concurrent use.
    std::vector<std::thread> threads;
    std::atomic<int> ok{0};
    for (int t = 0; t < 8; ++t)
        threads.emplace_back([&, t] {
            for (int i = 0; i < 50; ++i) {
                auto f = engine->typeset("x_{" + std::to_string((i + t) % 13) + "}+\\text{中" + std::to_string(i % 5) + "}");
                if (f && f->list.width > 0) ++ok;
            }
        });
    for (auto &th : threads) th.join();
    CHECK_EQ(ok.load(), 400);
}

TEST(layout_placeholders)
{
    if (!fonts()) return;
    // Empty groups are valid TeX ({}_a), so only missing arguments get a box.
    for (const char *s : {"\\frac{a}", "x^", "\\sqrt", "a_{}"}) {
        Formula f = ts(s);
        int frames = 0;
        for (const auto &it : f.list.items)
            if (it.type == DisplayItem::Type::FrameRect) ++frames;
        if (std::string(s) == "a_{}") CHECK_EQ(frames, 0);  // empty group is valid TeX
        else CHECK(frames >= 1);
    }
}

TEST(layout_sizes_and_array_material)
{
    if (!fonts()) return;
    const double normal = ts("x^2").list.width;
    CHECK_NEAR(ts("\\Large x^2").list.width, normal * 1.44, 1e-6);
    CHECK_NEAR(ts("{\\tiny x^2}").list.width, normal * 0.5, 1e-6);
    // The size switch ends with the group.
    CHECK_NEAR(ts("{\\Huge x}x").list.width, ts("x").list.width * 3.488 - 0, 0.2);
    const double padded = ts("\\begin{array}{c}x\\end{array}").list.width;
    const double tight = ts("\\begin{array}{@{}c@{}}x\\end{array}").list.width;
    CHECK_NEAR(padded - tight, 1.0, 1e-6);
    const double withDot = ts("\\begin{array}{r@{.}l}3&14\\end{array}").list.width;
    CHECK_NEAR(withDot, ts("3.14").list.width + 1.0, 1e-6);  // outer \\arraycolsep stays
}

TEST(layout_cd_vertical_labels_inside)
{
    if (!fonts()) return;
    // Labels used to be \llap/\rlap, so g was drawn at a negative x and h
    // past the width. They now take width inside the column.
    const char *samples[] = {
        "\\begin{CD} A @>f>> B \\\\ @VgVV @VVhV \\\\ C @>>k> D \\end{CD}",
        "\\begin{CD} A @>f>> B \\\\ @V{g}V{x}V \\\\ C @>>k> D \\end{CD}",
        "\\begin{CD} X @>>> Y \\\\ @A{long}A{label}A \\\\ Z @>>> W \\end{CD}",
    };
    OutlineCache outlines(*fonts());
    for (const char *s : samples) {
        Formula f = ts(s);
        CHECK(!f.hasErrors());
        std::string why;
        const double over = unexplainedOverflow(f, outlines, 0.10, &why);
        if (over > 0) std::cerr << "  CD overflow " << over << " " << why << " in " << s << "\n";
        CHECK(over == 0);
        double minX = 1e9, maxSlot = -1e9;
        for (const auto &it : f.list.items) {
            if (it.type != DisplayItem::Type::Glyph || it.glyph == 0) continue;
            minX = std::min(minX, static_cast<double>(it.x));
            const double adv = fonts()->impl().at(it.font).advance(it.glyph) * it.size;
            maxSlot = std::max(maxSlot, it.x + adv);
        }
        CHECK(minX >= -0.02);
        CHECK(maxSlot <= f.list.width + 0.02);
    }
    // A one-sided label widens the entry: the arrow stays centred, so the
    // empty side takes the same width as the label.
    Formula bare = ts("\\begin{CD} A @>f>> B \\\\ @VVV @VVV \\\\ C @>>k> D \\end{CD}");
    Formula labeled = ts(samples[0]);
    CHECK(labeled.list.width > bare.list.width + 0.3);
    // g sits against the arrow, and A is centred on that arrow (amscd's
    // \hfill centres the arrow in the column; the label must not move it).
    struct G {
        double x, y, adv, c;
    };
    std::vector<G> gs;
    for (const auto &it : labeled.list.items) {
        if (it.type != DisplayItem::Type::Glyph || it.glyph == 0) continue;
        const double adv = fonts()->impl().at(it.font).advance(it.glyph) * it.size;
        gs.push_back({it.x, it.y, adv, it.x + adv / 2});
    }
    const G label = *std::min_element(gs.begin(), gs.end(), [](G a, G b) { return a.x < b.x; });
    bool abuts = false;
    double arrowC = 0;
    for (const G &p : gs) {
        if (std::abs(p.x - (label.x + label.adv)) < 0.02 && p.adv > label.adv) {
            abuts = true;
            arrowC = p.c;
        }
    }
    CHECK(abuts);
    bool centered = false;
    for (const G &p : gs)
        if (p.y < label.y - 0.5 && p.adv > 0.6 && std::abs(p.c - arrowC) < 0.02) centered = true;
    CHECK(centered);
}

// Every corpus formula's drawn ink stays inside the reported box, apart from
// constructs that overhang on purpose and a glyph's own side bearing.
TEST(layout_ink_inside_box)
{
    if (!fonts()) return;
    OutlineCache outlines(*fonts());
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(MATHSET_SOURCE_DIR) / "tests" / "corpus";
    int checked = 0, allowed = 0;
    std::string failures;
    for (const auto &ent : fs::directory_iterator(dir)) {
        if (ent.path().extension() != ".txt") continue;
        std::ifstream in(ent.path());
        std::string line;
        int n = 0;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            bool display = true;
            std::string src = line;
            if (src.rfind("@inline ", 0) == 0) {
                display = false;
                src = src.substr(8);
            }
            ++n;
            Formula f = ts(src, display);
            ++checked;
            std::string why;
            const double over = unexplainedOverflow(f, outlines, 0.10, &why);
            if (over <= 0) continue;
            char id[96];
            std::snprintf(id, sizeof id, "%s-%03d", ent.path().stem().c_str(), n);
            if (deliberateOverhang(src)) {
                ++allowed;
                continue;
            }
            failures += std::string(id) + " +" + std::to_string(over) + "em (" + why + ") " + src.substr(0, 80) + "\n";
        }
    }
    if (!failures.empty()) std::cerr << failures;
    std::cerr << "  ink-inside: " << checked << " formulas, " << allowed << " deliberate overhangs\n";
    CHECK(failures.empty());
    CHECK(checked > 800);
    CHECK(allowed > 0);
}
