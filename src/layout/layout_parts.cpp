// Fractions, radicals, accents, delimiters, stretchy glyphs, arrays, text,
// boxes (Appendix G rules 9-12, 15, 19 with OpenType MATH parameters).
#include "layout.h"

#include "font/unicode_math.h"

#include "tex/utf8.h"

#include <algorithm>
#include <cmath>

namespace mathset::layout {

// ---------------------------------------------------------------------------
// Stretchy glyphs

BoxPtr Layouter::stretch(uint32_t glyph, double target, bool horizontal, double s, double *italicOut, bool exact)
{
    // Horizontal constructions (arrows, braces) behave like LaTeX's \xxxfill:
    // exact width from the assembly when one exists, instead of jumping to
    // the next (possibly much wider) pre-built variant.
    if (exact && horizontal && target > mf_.advance(glyph) * s) {
        double ic = 0;
        auto parts = mf_.assembly(glyph, true, &ic);
        if (!parts.empty()) {
            // Only when the assembly can be that small; otherwise a variant.
            double minSize = 0;
            int count = 0;
            for (const auto &p : parts)
                if (!p.extender) {
                    minSize += p.fullAdvance;
                    ++count;
                }
            minSize = (minSize - std::max(0, count - 1) * mf_.minConnectorOverlap(true)) * s;
            if (target >= minSize) return assemble(glyph, target, true, s, italicOut);
        }
    }
    // 1. Pre-built size variants.
    auto vars = mf_.variants(glyph, horizontal);
    uint32_t best = glyph;
    double bestSize = 0;
    for (const auto &v : vars) {
        best = v.glyph;
        if (horizontal) {
            bestSize = std::max(v.advance, mf_.advance(v.glyph)) * s;
        } else {
            // TeX compares the glyph's height + depth (its ink box), not the
            // MATH table advance; LuaTeX does the same.
            auto e = mf_.extents(v.glyph);
            bestSize = (e.height + e.depth) * s;
        }
        if (bestSize >= target) {
            if (italicOut) *italicOut = mf_.italic(best) * s;
            return glyphBox(0, best, s);
        }
    }
    // 2. Assembly from parts.
    if (!mf_.assembly(glyph, horizontal, nullptr).empty()) return assemble(glyph, target, horizontal, s, italicOut);
    if (italicOut) *italicOut = mf_.italic(best) * s;
    return glyphBox(0, best, s);
}

BoxPtr Layouter::assemble(uint32_t glyph, double target, bool horizontal, double s, double *italicOut)
{
    // TeX/OpenType algorithm: repeat extenders until
    //    the minimal size reaches the target, then spread the overlaps).
    double asmItalic = 0;
    auto parts = mf_.assembly(glyph, horizontal, &asmItalic);
    {
        const double minOverlap = mf_.minConnectorOverlap(horizontal) * s;
        double fixed = 0, ext = 0;
        int nFixed = 0, nExt = 0;
        for (const auto &p : parts) {
            if (p.extender) {
                ext += p.fullAdvance * s;
                ++nExt;
            } else {
                fixed += p.fullAdvance * s;
                ++nFixed;
            }
        }
        int reps = 0;
        if (nExt > 0) {
            for (reps = 0; reps < 1000; ++reps) {
                const int count = nFixed + reps * nExt;
                const double minSize = fixed + reps * ext - (count - 1) * minOverlap;
                if (minSize >= target) break;
            }
        }
        std::vector<const font::OtFont::Part *> seq;
        for (const auto &p : parts) {
            if (p.extender)
                for (int r = 0; r < reps; ++r) seq.push_back(&p);
            else
                seq.push_back(&p);
        }
        if (seq.size() > 2000) seq.resize(2000);
        // Overlap between consecutive parts: as large as needed to hit the
        // target, but at least minOverlap and at most the connector lengths.
        double natural = 0;
        for (auto *p : seq) natural += p->fullAdvance * s;
        const size_t joins = seq.empty() ? 0 : seq.size() - 1;
        double overlap = minOverlap;
        if (joins > 0) {
            overlap = std::max(minOverlap, (natural - target) / joins);
        }
        BoxBuilder bb;
        double pos = 0;
        for (size_t i = 0; i < seq.size(); ++i) {
            const auto *p = seq[i];
            double ov = overlap;
            if (i > 0) {
                const double maxOv = std::min(seq[i - 1]->endConnector, p->startConnector) * s;
                ov = std::min(overlap, std::max(maxOv, minOverlap));
                pos -= ov;
            }
            BoxPtr g = glyphBox(0, p->glyph, s);
            if (horizontal) {
                bb.add(pos, 0, g);
            } else {
                // Parts are listed bottom to top; place each part's baseline
                // so that its bottom (= -depth) sits at the current position.
                bb.add(0, -(pos + g->depth), g);
            }
            pos += p->fullAdvance * s;
        }
        std::shared_ptr<Box> out;
        if (horizontal) {
            out = bb.finish(pos);
        } else {
            double w = 0;
            for (auto *p : seq) w = std::max(w, mf_.advance(p->glyph) * s);
            out = bb.finish(w);
        }
        if (italicOut) *italicOut = asmItalic * s;
        out->italic = asmItalic * s;
        return out;
    }
}

BoxPtr Layouter::verticalStretch(char32_t cp, double target, Style style)
{
    auto g = mf_.glyph(cp);
    if (!g) return charBox(cp, style, false);
    return stretch(*g, target, false, scale(style));
}

BoxPtr Layouter::delimiter(char32_t cp, double target, Style style)
{
    const double s = scale(style);
    if (cp == 0) return makeKern(0.12);  // \nulldelimiterspace = 1.2pt
    if (cp == 0x23B0 || cp == 0x23B1) {
        BoxPtr b = moustache(cp, target, style);
        const double dy = (b->height - b->depth) / 2 - axis(style);
        return shift(b, dy);
    }
    auto g = mf_.glyph(cp);
    if (!g) return charBox(cp, style, false);
    BoxPtr b = stretch(*g, target, false, s);
    // Center on the axis.
    const double dy = (b->height - b->depth) / 2 - axis(style);
    auto out = shift(b, dy);
    return out;
}

BoxPtr Layouter::moustache(char32_t cp, double target, Style style)
{
    // Left: upper hook of `{` with extenders below it. Right: lower hook of
    // `}` with extenders above it. That is the shape of \lmoustache /
    // \rmoustache (the hook is at the top on the left, at the bottom on the right).
    const bool left = cp == 0x23B0;
    const char32_t brace = left ? U'{' : U'}';
    auto bg = mf_.glyph(brace);
    if (!bg) return charBox(cp == 0x23B0 ? U'{' : U'}', style, false);
    double ic = 0;
    auto parts = mf_.assembly(*bg, false, &ic);
    const font::OtFont::Part *hook = nullptr;
    const font::OtFont::Part *ext = nullptr;
    if (!parts.empty()) {
        hook = left ? &parts.back() : &parts.front();
        for (const auto &p : parts)
            if (p.extender) {
                ext = &p;
                break;
            }
    }
    const double s = scale(style);
    if (!hook) return glyphBox(0, *bg, s);
    const double minOverlap = mf_.minConnectorOverlap(false) * s;
    const double hookAdv = hook->fullAdvance * s;
    const double extAdv = ext ? ext->fullAdvance * s : 0;
    int reps = 0;
    if (ext && target > hookAdv) {
        for (reps = 0; reps < 64; ++reps) {
            const double size = hookAdv + reps * extAdv - reps * minOverlap;
            if (size >= target) break;
        }
    }
    std::vector<const font::OtFont::Part *> seq;
    if (left) {
        for (int r = 0; r < reps; ++r) seq.push_back(ext);
        seq.push_back(hook);
    } else {
        seq.push_back(hook);
        for (int r = 0; r < reps; ++r) seq.push_back(ext);
    }
    double natural = 0;
    for (auto *p : seq) natural += p->fullAdvance * s;
    const size_t joins = seq.size() > 1 ? seq.size() - 1 : 0;
    double overlap = minOverlap;
    if (joins > 0 && target > 0) overlap = std::max(minOverlap, (natural - std::max(target, hookAdv)) / static_cast<double>(joins));
    BoxBuilder bb;
    double pos = 0;
    double w = 0;
    for (size_t i = 0; i < seq.size(); ++i) {
        const auto *p = seq[i];
        if (i > 0) {
            const double maxOv = std::min(seq[i - 1]->endConnector, p->startConnector) * s;
            pos -= std::min(overlap, std::max(maxOv, minOverlap));
        }
        BoxPtr g = glyphBox(0, p->glyph, s);
        bb.add(0, -(pos + g->depth), g);
        w = std::max(w, g->width);
        pos += p->fullAdvance * s;
    }
    return bb.finish(w);
}

BoxPtr Layouter::horizontalStretch(char32_t cp, double width, Style style)
{
    auto g = mf_.glyph(cp);
    if (!g) return charBox(cp, style, false);
    return stretch(*g, width, true, scale(style), nullptr, true);
}

// ---------------------------------------------------------------------------
// Fractions (rule 15)

BoxPtr Layouter::fraction(const FractionNode &n, Style style)
{
    DepthScope guard(*this);
    if (n.style) style = Style{*n.style, style.cramped && *n.style == style.level};
    Style numStyle = style.fracNum();
    Style denStyle = style.fracDen();
    if (n.continued) {
        // amsmath: \frac{\strut #2}{\displaystyle #3}
        denStyle = Style{StyleLevel::Display, true};
    }
    BoxPtr num = layoutArg(n.num.get(), numStyle);
    BoxPtr den = layoutArg(n.den.get(), denStyle);
    if (n.continued) {
        // \cfrac puts a \strut in both parts.
        auto nn = std::make_shared<Box>(*num);
        nn->height = std::max(nn->height, 0.84 * scale(numStyle));
        nn->depth = std::max(nn->depth, 0.36 * scale(numStyle));
        num = nn;
    }
    const bool display = style.isDisplay();
    double t = n.thickness ? std::max(0.0, toEm(*n.thickness, style)) : ruleThickness(style);
    const double a = axis(style);
    double up, down;
    if (t > 0) {
        up = display ? c(HB_OT_MATH_CONSTANT_FRACTION_NUMERATOR_DISPLAY_STYLE_SHIFT_UP, style)
                     : c(HB_OT_MATH_CONSTANT_FRACTION_NUMERATOR_SHIFT_UP, style);
        down = display ? c(HB_OT_MATH_CONSTANT_FRACTION_DENOMINATOR_DISPLAY_STYLE_SHIFT_DOWN, style)
                       : c(HB_OT_MATH_CONSTANT_FRACTION_DENOMINATOR_SHIFT_DOWN, style);
        double gapNum = display ? c(HB_OT_MATH_CONSTANT_FRACTION_NUM_DISPLAY_STYLE_GAP_MIN, style)
                                : c(HB_OT_MATH_CONSTANT_FRACTION_NUMERATOR_GAP_MIN, style);
        double gapDen = display ? c(HB_OT_MATH_CONSTANT_FRACTION_DENOM_DISPLAY_STYLE_GAP_MIN, style)
                                : c(HB_OT_MATH_CONSTANT_FRACTION_DENOMINATOR_GAP_MIN, style);
        if (n.thickness) {
            // Explicit bar (\above, \genfrac): TeX rule 15d, clearance 3t in
            // display style and t otherwise.
            gapNum = gapDen = display ? 3 * t : t;
        }
        const double clrNum = (up - num->depth) - (a + t / 2);
        if (clrNum < gapNum) up += gapNum - clrNum;
        const double clrDen = (a - t / 2) - (den->height - down);
        if (clrDen < gapDen) down += gapDen - clrDen;
    } else {
        up = display ? c(HB_OT_MATH_CONSTANT_STACK_TOP_DISPLAY_STYLE_SHIFT_UP, style)
                     : c(HB_OT_MATH_CONSTANT_STACK_TOP_SHIFT_UP, style);
        down = display ? c(HB_OT_MATH_CONSTANT_STACK_BOTTOM_DISPLAY_STYLE_SHIFT_DOWN, style)
                       : c(HB_OT_MATH_CONSTANT_STACK_BOTTOM_SHIFT_DOWN, style);
        const double gap = display ? c(HB_OT_MATH_CONSTANT_STACK_DISPLAY_STYLE_GAP_MIN, style)
                                   : c(HB_OT_MATH_CONSTANT_STACK_GAP_MIN, style);
        const double clr = (up - num->depth) - (den->height - down);
        if (clr < gap) {
            up += (gap - clr) / 2;
            down += (gap - clr) / 2;
        }
    }
    const double w = std::max(num->width, den->width);
    BoxBuilder bb;
    auto placeX = [](int align, double outer, double inner) {
        if (align < 0) return 0.0;
        if (align > 0) return outer - inner;
        return (outer - inner) / 2;
    };
    // \cfrac only shifts the numerator; \splitfrac sets both alignments.
    const int numAlign = n.numAlign;
    const int denAlign = n.denAlign != 0 || !n.continued ? n.denAlign : 0;
    bb.add(placeX(n.continued || n.numAlign != 0 || n.denAlign != 0 ? numAlign : 0, w, num->width), -up, num);
    bb.add(placeX(denAlign, w, den->width), down, den);
    if (t > 0) {
        auto bar = makeRule(w, a + t / 2, -(a - t / 2));
        bb.add(0, 0, bar);
    }
    BoxPtr body = bb.finish(w);

    std::vector<BoxPtr> parts;
    if (n.leftDelim || n.rightDelim) {
        // Delimiters of a generalized fraction: fixed sizes (TeX sigma20/21;
        // LuaTeX's defaults for OpenType fonts).
        const double size = display ? 2.40 : 1.01;  // see docs/decisions.md
        parts.push_back(delimiter(n.leftDelim, size * scale(style), style));
        parts.push_back(body);
        parts.push_back(delimiter(n.rightDelim, size * scale(style), style));
    } else {
        parts.push_back(makeKern(0.12));
        parts.push_back(body);
        parts.push_back(makeKern(0.12));
        // amsmath's \cfrac ends with \kern-\nulldelimiterspace.
        if (n.continued) parts.push_back(makeKern(-0.12));
    }
    return hbox(parts);
}

// ---------------------------------------------------------------------------
// Radicals (rule 11)

BoxPtr Layouter::radical(const RadicalNode &n, Style style)
{
    DepthScope guard(*this);
    BoxPtr body = layoutArg(n.radicand.get(), style.cramp());
    const double t = c(HB_OT_MATH_CONSTANT_RADICAL_RULE_THICKNESS, style);
    double gap = style.isDisplay() ? c(HB_OT_MATH_CONSTANT_RADICAL_DISPLAY_STYLE_VERTICAL_GAP, style)
                                   : c(HB_OT_MATH_CONSTANT_RADICAL_VERTICAL_GAP, style);
    const double extra = c(HB_OT_MATH_CONSTANT_RADICAL_EXTRA_ASCENDER, style);
    const double target = body->height + body->depth + gap + t;
    BoxPtr surd = verticalStretch(0x221A, target, style);
    const double surdTotal = surd->height + surd->depth;
    // Distribute excess clearance evenly (TeX: half of it).
    const double excess = surdTotal - t - (body->height + body->depth + gap);
    if (excess > 0) gap += excess / 2;
    const double ruleTop = body->height + gap + t;
    // Align the top of the surd with the top of the rule.
    const double surdY = surd->height - ruleTop;  // shift down so that top == ruleTop
    BoxBuilder bb;
    double x = 0;
    if (n.index) {
        BoxPtr idx = layoutArg(n.index.get(), Style{StyleLevel::ScriptScript, false});
        const double before = c(HB_OT_MATH_CONSTANT_RADICAL_KERN_BEFORE_DEGREE, style);
        const double after = c(HB_OT_MATH_CONSTANT_RADICAL_KERN_AFTER_DEGREE, style);
        const double raisePct = mf_.percentConstant(HB_OT_MATH_CONSTANT_RADICAL_DEGREE_BOTTOM_RAISE_PERCENT) / 100.0;
        const double surdBottom = -(surdY + surd->depth);  // height of the surd bottom above baseline
        // amsmath \r@@t: raise .6\dimen@, and \uproot adds 1.667mu per unit
        // into that dimen (0.6 * 1.667 = 1). \leftroot is a mu kern on the
        // index and the opposite kern between the index and the surd.
        const double muS = mu(style);
        const double raise = surdBottom + raisePct * surdTotal + n.upRoot * muS;
        const double left = n.leftRoot * muS;
        double idxX = std::max(0.0, before) - left;
        double shift = 0;
        if (idxX < 0) {
            shift = -idxX;
            idxX = 0;
        }
        bb.add(idxX, -(raise + idx->depth), idx);
        x = idxX + idx->width + after + left;
        if (x < shift) x = shift;
        if (shift > 0) {
            // The surd follows; shift was applied by starting idxX at 0.
        }
        (void)shift;
    }
    bb.add(x, surdY, surd);
    x += surd->width;
    bb.add(x, 0, makeRule(body->width, ruleTop, -(ruleTop - t)));
    bb.add(x, 0, body);
    auto out = bb.finish(x + body->width);
    out->height = std::max(out->height, ruleTop + extra);
    return out;
}

// ---------------------------------------------------------------------------
// Accents (rule 12) and over/under constructions

namespace {

/// Ink extent of a box tree: top (positive up) and bottom (positive down)
/// relative to the box baseline, using unclamped glyph extents.
void inkExtent(const Box &b, double y, const FontSet::Impl &fonts, double &top, double &bottom)
{
    if (b.kind == Box::Kind::Glyph) {
        auto e = fonts.at(b.font).extents(b.glyph);
        top = std::max(top, e.height * b.size - y);
        bottom = std::max(bottom, e.depth * b.size + y);
    } else if (b.kind != Box::Kind::Container) {
        top = std::max(top, b.height - y);
        bottom = std::max(bottom, b.depth + y);
    }
    for (const auto &c : b.children) inkExtent(*c.box, y + c.y, fonts, top, bottom);
}

struct Ink {
    double top, bottom;
};

Ink inkOf(const Box &b, const FontSet::Impl &fonts)
{
    double top = -1e9, bottom = -1e9;
    inkExtent(b, 0, fonts, top, bottom);
    if (top < -1e8) top = b.height;
    if (bottom < -1e8) bottom = b.depth;
    return {top, bottom};
}

}  // namespace

BoxPtr Layouter::accent(const AccentNode &n, Style style)
{
    DepthScope guard(*this);
    BoxPtr base;
    const Node *bn = n.base.get();
    // Unwrap single-item lists so that accent attachment uses the glyph.
    while (bn) {
        if (auto *l = bn->as<MathListNode>(); l && l->items.size() == 1) bn = l->items[0].get();
        else break;
    }
    if (bn && bn->kind == NodeKind::Symbol) {
        auto sym = static_cast<const SymbolNode *>(bn);
        if (!n.under && (sym->cp == 'i' || sym->cp == 'j')) {
            // Dotless forms under top accents (the 'dtls' idea).
            const char32_t dotless = sym->cp == 'i' ? 0x131 : 0x237;
            base = charBox(font::applyVariant(dotless, sym->variant), style.cramp());
        } else {
            base = symbol(*sym, style.cramp(), true);
        }
    } else {
        base = layoutArg(bn, style.cramp());
    }
    const double s = scale(style);

    if (!n.attach) {
        // Stretchy arrows/braces/parens over or under: stack with gaps.
        BoxPtr acc = horizontalStretch(n.accent, base->width, style);
        const double w = std::max(base->width, acc->width);
        // Stack on the glyph ink: brace/arrow glyphs are drawn well above
        // or below their own baseline.
        const Ink ink = inkOf(*acc, fonts_);
        // A small fixed gap like LaTeX's \overbrace/\overrightarrow
        // constructions (which use a few points, not the font's stack gaps).
        const double gap = 0.1 * scale(style);
        BoxBuilder bb;
        bb.add((w - base->width) / 2, 0, base);
        if (!n.under) bb.add((w - acc->width) / 2, -(base->height + gap + ink.bottom), acc);
        else bb.add((w - acc->width) / 2, base->depth + gap + ink.top, acc);
        auto out = bb.finish(w);
        // Use ink for the result's extent so that limits sit close.
        if (!n.under) out->height = base->height + gap + ink.bottom + ink.top;
        else out->depth = base->depth + gap + ink.top + ink.bottom;
        return out;
    }

    // Math accent glyph (combining mark); wide accents pick a variant.
    BoxPtr acc;
    auto g = mf_.glyph(n.accent);
    if (!g) return base;
    if (n.stretchy) {
        // Arrow-like combining accents have assemblies: make them exactly as
        // wide as the base; hats/tildes only have size variants.
        double ic = 0;
        const bool hasAssembly = !mf_.assembly(*g, true, &ic).empty();
        acc = stretch(*g, base->width, true, s, nullptr, hasAssembly);
    } else {
        acc = glyphBox(0, *g, s);
    }
    // Horizontal placement: align attachment points.
    const double baseAttach = (base->isChar && base->topAccent) ? *base->topAccent : base->width / 2;
    const double accAttach = acc->topAccent ? *acc->topAccent : acc->width / 2;
    double accX = baseAttach - accAttach;
    if (n.stretchy && acc->kind == Box::Kind::Container) accX = (base->width - acc->width) / 2;  // assembled
    if (n.under) {
        // Combining marks below are drawn under their own baseline already;
        // position by ink so that the mark clears the base's depth.
        const Ink ink = inkOf(*acc, fonts_);
        const double y = base->depth + 0.05 * s + ink.top;
        BoxBuilder bb;
        double minX = std::min(0.0, accX);
        bb.add(-minX, 0, base);
        bb.add(accX - minX, y, acc);
        return bb.finish(std::max(base->width, accX + acc->width) - minX);
    }
    // Vertical: accent glyphs are designed for a base of AccentBaseHeight.
    const double accentBase = c(HB_OT_MATH_CONSTANT_ACCENT_BASE_HEIGHT, style);
    const double delta = std::min(base->height, accentBase);
    const double raise = base->height - delta;
    BoxBuilder bb;
    bb.add(0, 0, base);
    bb.add(accX, -raise, acc);
    // The accented character keeps its italic correction inside the box
    // (LuaTeX: \hat{H} is as wide as H plus its correction).
    auto out = bb.finish(base->width + (base->isChar ? base->italic : 0));
    out->italic = 0;
    out->isChar = false;
    return out;
}

BoxPtr Layouter::overline(const OverlineNode &n, Style style)
{
    DepthScope guard(*this);
    if (!n.under) {
        BoxPtr body = layoutArg(n.body.get(), style.cramp());
        const double gap = c(HB_OT_MATH_CONSTANT_OVERBAR_VERTICAL_GAP, style);
        const double t = c(HB_OT_MATH_CONSTANT_OVERBAR_RULE_THICKNESS, style);
        const double extra = c(HB_OT_MATH_CONSTANT_OVERBAR_EXTRA_ASCENDER, style);
        BoxBuilder bb;
        bb.add(0, 0, body);
        const double bottom = body->height + gap;
        bb.add(0, 0, makeRule(body->width, bottom + t, -bottom));
        auto out = bb.finish(body->width);
        out->height = bottom + t + extra;
        return out;
    }
    BoxPtr body = layoutArg(n.body.get(), style);
    const double gap = c(HB_OT_MATH_CONSTANT_UNDERBAR_VERTICAL_GAP, style);
    const double t = c(HB_OT_MATH_CONSTANT_UNDERBAR_RULE_THICKNESS, style);
    const double extra = c(HB_OT_MATH_CONSTANT_UNDERBAR_EXTRA_DESCENDER, style);
    BoxBuilder bb;
    bb.add(0, 0, body);
    const double top = body->depth + gap;
    bb.add(0, 0, makeRule(body->width, -top, top + t));
    auto out = bb.finish(body->width);
    out->depth = top + t + extra;
    return out;
}

// ---------------------------------------------------------------------------
// Delimiters (rule 19)

BoxPtr Layouter::leftRight(const LeftRightNode &n, Style style)
{
    DepthScope guard(*this);
    // Lay out the body, then size all delimiters (including \middle) to it.
    std::vector<BoxPtr> boxes;
    BoxPtr body = n.body ? layoutList(*n.body, style) : makeEmpty();
    const double a = axis(style);
    const double delta = std::max(body->height - a, body->depth + a);
    const double target = std::max(delta * 2 * 0.901, 2 * delta - 0.5);
    // \middle delimiters are placeholders inside the body; rebuild with
    // properly sized ones if present.
    bool hasMiddle = false;
    if (n.body)
        for (const auto &it : n.body->items)
            if (it && it->kind == NodeKind::Middle) hasMiddle = true;
    if (hasMiddle) {
        // Lay out the body in pieces separated by \middle.
        std::vector<BoxPtr> pieces;
        std::vector<const Node *> tmp;
        auto flush = [&]() {
            if (!tmp.empty()) pieces.push_back(layoutSeq(tmp, style));
            tmp.clear();
        };
        for (const auto &it : n.body->items) {
            if (it && it->kind == NodeKind::Middle) {
                flush();
                pieces.push_back(delimiter(static_cast<const MiddleNode *>(it.get())->delim, target, style));
            } else {
                tmp.push_back(it.get());
            }
        }
        flush();
        body = hbox(pieces);
    }
    boxes.push_back(delimiter(n.left, target, style));
    boxes.push_back(body);
    boxes.push_back(delimiter(n.right, target, style));
    return hbox(boxes);
}

BoxPtr Layouter::bigDelim(const BigDelimNode &n, Style style)
{
    // amsmath: \left d \vcenter to X{} \right. with X = {1, 1.5, 2, 2.5} *
    // \big@size (1.2em at 10pt), sized by rule 19 (delimiterfactor 901,
    // delimitershortfall 5pt).
    static constexpr double factors[] = {0, 1.0, 1.5, 2.0, 2.5};
    const int k = std::clamp(n.size, 1, 4);
    const double x = 1.2 * factors[k] * scale(style);
    const double target = std::max(0.901 * x, x - 0.5 * scale(style));
    return delimiter(n.delim, target, style);
}

BoxPtr Layouter::extArrow(const ExtArrowNode &n, Style style)
{
    DepthScope guard(*this);
    // amsmath \ext@arrow, with the per-arrow pads of amsmath/mathtools/extpfeil.
    // The arrowfill itself is forced to \displaystyle (the macro passes
    // \displaystyle as the style argument), so a subscripted \xrightarrow is
    // still a full-size arrow. Labels are one style smaller.
    const Style arrowStyle{StyleLevel::Display, false};
    const Style labelStyle = style.sup();
    const double s = scale(arrowStyle);
    const double muD = s / 18.0;
    auto adv = [&](char32_t cp) {
        if (auto g = mf_.glyph(cp)) return mf_.advance(*g) * s;
        return s;
    };
    // Natural width of \arrowfill@: left piece + right piece − 14mu, leaders
    // contributing nothing until the arrow is stretched. \relbar is a smashed
    // minus; \Relbar is an equals sign.
    const double relbar = adv(0x2212);
    const double equalsW = adv(U'=');
    const double shrink = 14 * muD;
    double minW = 0;
    switch (n.build) {
    case ExtArrowBuild::Rel: minW = relbar + adv(n.arrow) - shrink; break;
    case ExtArrowBuild::RelDouble: minW = equalsW + adv(n.arrow) - shrink; break;
    case ExtArrowBuild::Both: minW = adv(0x2190) + adv(0x2192) - shrink; break;
    case ExtArrowBuild::BothDouble: minW = adv(0x21D0) + adv(0x21D2) - shrink; break;
    case ExtArrowBuild::Equals: minW = equalsW + equalsW - shrink; break;
    case ExtArrowBuild::Harpoons: break;
    case ExtArrowBuild::HookRight:
    case ExtArrowBuild::HookLeft:
        // \lhook/\rhook are 5mu wide in cmsy and \joinrel is −3mu.
        minW = relbar + adv(n.build == ExtArrowBuild::HookRight ? 0x2192 : 0x2190) + (5 - 3) * muD - shrink;
        break;
    case ExtArrowBuild::CdEquals: minW = 3.0 * s; break;  // 2.5pc
    case ExtArrowBuild::Mapsto:
        // extpfeil: \arrowfill@{\mapstochar\relbar}\relbar\rightarrow.
        // unicode-math leaves \mapstochar as the classic symbols-font slot
        // "37, which is U+0037 in Latin Modern Math. Its advance (not the
        // digit's ink) is what makes \xmapsto 1.5em wide when the label is short.
        minW = adv(U'7') + relbar + adv(0x2192) - shrink;
        break;
    }
    if (n.minWidthEm > 0) minW = std::max(minW, n.minWidthEm * s);

    auto nonEmpty = [](const Node *x) {
        if (!x) return false;
        if (auto *l = x->as<MathListNode>()) return !l->items.empty();
        return true;
    };
    const bool overIn = nonEmpty(n.over.get());
    const bool underIn = nonEmpty(n.under.get());
    BoxPtr over = overIn ? layoutArg(n.over.get(), labelStyle) : nullptr;
    BoxPtr under = underIn ? layoutArg(n.under.get(), labelStyle.cramp()) : nullptr;

    // `\ ` in math mode is the text font's interword space. It does not shrink
    // in script style (measured 3.33pt inside \scriptstyle).
    double spaceW = 0.333 * sizeFactor_;
    if (auto g = fonts_.at(static_cast<size_t>(fonts_.textRegular)).glyph(U' '))
        spaceW = fonts_.at(static_cast<size_t>(fonts_.textRegular)).advance(*g) * sizeFactor_;
    const int spaces = n.spacesBefore + n.spacesAfter;
    auto wrapSpaces = [&](BoxPtr content) -> BoxPtr {
        if (spaces == 0) return content;
        BoxBuilder sb;
        double x = n.spacesBefore * spaceW;
        double h = 0, d = 0;
        if (content) {
            sb.add(x, 0, content);
            x += content->width;
            h = content->height;
            d = content->depth;
        }
        x += n.spacesAfter * spaceW;
        auto box = sb.finishExact(x, h, d);
        return box;
    };
    // Macros that insert spaces do so even when the user argument is empty,
    // and \ext@arrow then builds a limit (this is why \xLeftrightarrow{} has
    // depth). Empty arguments without spaces do not.
    if (spaces > 0 || over) over = wrapSpaces(over);
    if (spaces > 0 || under) under = wrapSpaces(under);

    // Both label lines are measured, including the pad kerns around an empty
    // label. That is the whole width of \xtwoheadrightarrow{} (40mu).
    const double pad = (n.padLeftMu + n.padRightMu) * mu(labelStyle);
    const double overW = (over ? over->width : 0.0) + pad;
    const double underW = (under ? under->width : 0.0) + pad;
    const double target = std::max(minW, std::max(overW, underW));

    BoxPtr arrow;
    if (n.build == ExtArrowBuild::CdEquals) {
        // amscd @= : two rules of \minCDarrowwidth, 2ex apart, centred on the axis.
        const double w = std::max(minW, target);
        const double t = std::max(ruleThickness(style), 0.04 * s);
        const double ex = 0.431 * s;
        const double gap = 2 * ex;
        const double a = this->axis(style);
        BoxBuilder hb;
        hb.add(0, -(a + gap / 2), makeRule(w, t, 0));
        hb.add(0, -(a - gap / 2 - t), makeRule(w, t, 0));
        arrow = hb.finish(w);
    } else if (n.build == ExtArrowBuild::Harpoons) {
        // mhchem <=> : a 2em \rightharpoonup over a \leftharpoondown, each
        // shifted by 0.22ex (0.0948em for Latin Modern's x-height).
        const bool leftOnTop = n.arrow == 0x21CB;
        const char32_t upCp = leftOnTop ? 0x21BC : 0x21C0;
        const char32_t dnCp = leftOnTop ? 0x21C1 : 0x21BD;
        BoxPtr up = horizontalStretch(upCp, target, arrowStyle);
        BoxPtr dn = horizontalStretch(dnCp, target, arrowStyle);
        const double sh = 0.0948 * s;
        const double aw = std::max(target, std::max(up->width, dn->width));
        BoxBuilder hb;
        hb.add((aw - up->width) / 2, -sh, up);
        hb.add((aw - dn->width) / 2, sh, dn);
        arrow = hb.finish(aw);
    } else if (n.build == ExtArrowBuild::Mapsto) {
        // Draw a vertical bar in the mapstochar slot instead of U+0037: the
        // oracle's box has the digit's metrics, a real ↦ should not show a "7".
        BoxPtr slot = charBox(U'7', arrowStyle, false);
        const double t = std::max(ruleThickness(arrowStyle), 0.04 * s);
        BoxBuilder slotB;
        slotB.add(std::max(0.0, slot->width - t), 0, makeRule(t, slot->height, slot->depth));
        auto bar = slotB.finishExact(slot->width, slot->height, slot->depth);
        // The arrow glyph's ink starts a little in from its origin. Overlap by
        // that much so the bar meets the shaft; the box width stays `target`.
        const double overlap = 0.12 * s;
        const double shaftW = std::max(adv(0x2192), target - slot->width + overlap);
        BoxPtr shaft = horizontalStretch(0x2192, shaftW, arrowStyle);
        BoxBuilder ab;
        ab.add(0, 0, bar);
        ab.add(slot->width - overlap, 0, shaft);
        arrow = ab.finish(std::max(target, slot->width - overlap + shaft->width));
    } else {
        arrow = horizontalStretch(n.arrow, target, arrowStyle);
    }
    const double w = std::max(arrow->width, target);
    BoxBuilder bb;
    bb.add((w - arrow->width) / 2, 0, arrow);
    const Ink ink = inkOf(*arrow, fonts_);
    if (over) {
        const double dist = std::max(c(HB_OT_MATH_CONSTANT_UPPER_LIMIT_GAP_MIN, style) + over->depth,
                                     c(HB_OT_MATH_CONSTANT_UPPER_LIMIT_BASELINE_RISE_MIN, style));
        bb.add((w - over->width) / 2, -(ink.top + dist), over);
    }
    if (under) {
        const double dist = std::max(c(HB_OT_MATH_CONSTANT_LOWER_LIMIT_GAP_MIN, style) + under->height,
                                     c(HB_OT_MATH_CONSTANT_LOWER_LIMIT_BASELINE_DROP_MIN, style));
        bb.add((w - under->width) / 2, ink.bottom + dist, under);
    }
    return bb.finish(w);
}

// ---------------------------------------------------------------------------
// Arrays

BoxPtr Layouter::array(const ArrayNode &n, Style style)
{
    DepthScope guard(*this);
    const bool topLevel = topLevelArrayContext_;
    topLevelArrayContext_ = false;
    const Style cellStyle{n.cellStyle, false};
    const size_t nrows = n.rows.size();
    size_t ncols = 0;
    for (const auto &r : n.rows) ncols = std::max(ncols, r.cells.size());
    if (nrows == 0 || ncols == 0) return makeEmpty();

    std::vector<std::vector<BoxPtr>> cells(nrows, std::vector<BoxPtr>(ncols));
    std::vector<double> colW(ncols, 0), rowH(nrows, 0), rowD(nrows, 0);
    // Struts: \arraystretch * (0.7, 0.3) * baselineskip (12pt).
    const double strutH = 0.84 * n.arrayStretch * scale(cellStyle);
    const double strutD = 0.36 * n.arrayStretch * scale(cellStyle);
    for (size_t i = 0; i < nrows; ++i) {
        rowH[i] = n.compactRows ? 0 : strutH;
        rowD[i] = n.compactRows ? 0 : strutD;
        for (size_t j = 0; j < n.rows[i].cells.size(); ++j) {
            const Node *cell = n.rows[i].cells[j].get();
            BoxPtr b;
            if (cell && j < n.columns.size() && n.columns[j].textMode) {
                // cases*: text at the surrounding size, $...$ in text style.
                b = layoutNode(*cell, Style{StyleLevel::Text, false});
            } else if (n.alignPairs && j % 2 == 1 && cell && cell->kind == NodeKind::MathList) {
                // amsmath puts {} at the start of every left-aligned column so
                // that a leading relation gets its spacing.
                static const MathListNode emptyOrd;
                std::vector<const Node *> seq{&emptyOrd};
                for (const auto &it : static_cast<const MathListNode *>(cell)->items) seq.push_back(it.get());
                b = layoutSeq(seq, cellStyle);
            } else {
                b = layoutArg(cell, cellStyle);
            }
            cells[i][j] = b;
            colW[j] = std::max(colW[j], b->width);
            rowH[i] = std::max(rowH[i], b->height);
            rowD[i] = std::max(rowD[i], b->depth);
        }
    }

    auto alignOf = [&](size_t j) {
        if (n.pattern == ArrayNode::ColumnPattern::AlternateRL)
            return j % 2 == 0 ? ColumnSpec::Align::Right : ColumnSpec::Align::Left;
        if (j < n.columns.size()) return n.columns[j].align;
        if (n.pattern == ArrayNode::ColumnPattern::Left) return ColumnSpec::Align::Left;
        if (!n.columns.empty() && n.pattern == ArrayNode::ColumnPattern::Explicit) return n.columns.back().align;
        return ColumnSpec::Align::Center;
    };

    // Column positions.
    const double sep = n.colSep.value_or(1.0);
    const double ruleW = 0.04;  // \arrayrulewidth = 0.4pt
    const double ruleSep = 0.2; // \doublerulesep = 2pt
    std::vector<double> colX(ncols, 0);
    std::vector<std::pair<double, bool>> vrules;  // x, dashed
    double x = 0;
    auto addRules = [&](int count, bool dashed) {
        // array.sty wraps each rule in negative glue: a rule takes no width
        // (it straddles the column boundary); multiple rules are
        // \doublerulesep apart.
        for (int r = 0; r < count; ++r) {
            vrules.push_back({x, dashed});
            if (r + 1 < count) x += ruleSep;
        }
    };
    // @{...} material: (x, box) placed on every row.
    std::vector<std::pair<double, BoxPtr>> material;
    auto replacesSpace = [&](size_t j) {
        if (j < n.columns.size()) return n.columns[j].before && !n.columns[j].beforeKeepsSpace;
        if (j == ncols) return n.afterLast && !n.afterLastKeepsSpace;
        return false;
    };
    auto addMaterial = [&](const std::shared_ptr<const MathListNode> &m) {
        if (!m) return;
        BoxPtr b = layoutList(*m, cellStyle);
        material.push_back({x, b});
        x += b->width;
    };
    for (size_t j = 0; j < ncols; ++j) {
        const ColumnSpec *spec = j < n.columns.size() ? &n.columns[j] : nullptr;
        if (spec) addRules(spec->rulesBefore, spec->dashedBefore);
        if (spec) addMaterial(spec->before);
        if (n.alignPairs) {
            if (j > 0 && j % 2 == 0) x += sep;
        } else {
            if ((j > 0 || n.outerPadding) && !replacesSpace(j)) x += sep / 2;
        }
        colX[j] = x;
        x += colW[j];
        if (!n.alignPairs && (j + 1 < ncols || n.outerPadding) && !replacesSpace(j + 1)) x += sep / 2;
    }
    addRules(n.rulesAfterLast, false);
    addMaterial(n.afterLast);
    double totalW = x;
    // \multlinegap = 10pt. Without a caller-supplied width the line is the
    // widest row plus a gap on each side, which puts a single line in the
    // middle and still flush with both edges.
    const bool multi = n.multline && ncols == 1;
    double multiGap = 0;
    if (multi) {
        multiGap = toEm(Dimen::em(1.0), cellStyle);
        const double supplied = n.frameWidth > 0 ? n.frameWidth * sizeFactor_ : opt_.displayWidth * sizeFactor_;
        if (supplied > 0) {
            totalW = supplied;
        } else if (n.displayEnv) {
            // No caller width: widest row plus a \multlinegap on each side.
            totalW = colW[0] + 2 * multiGap;
        } else {
            // multlined's gap is a kern inside the line, so only an end row
            // grows by one gap. A one-row multlined grows by both.
            double w = 0;
            for (size_t i = 0; i < nrows; ++i) {
                const double lw = cells[i][0] ? cells[i][0]->width : 0;
                const bool end = nrows == 1 || i == 0 || i + 1 == nrows;
                const double extra = nrows == 1 ? 2 * multiGap : end ? multiGap : 0;
                w = std::max(w, lw + extra);
            }
            totalW = w;
        }
    }

    // Row positions (baselines), top to bottom starting at 0.
    std::vector<double> rowY(nrows, 0);
    std::vector<std::pair<double, bool>> hrules;  // y of rule top, dashed
    double y = 0;
    auto addHRules = [&](int count, bool dashed) {
        for (int r = 0; r < count; ++r) {
            hrules.push_back({y, dashed});
            y += ruleW + (r + 1 < count ? ruleSep : 0);
        }
    };
    for (size_t i = 0; i < nrows; ++i) {
        addHRules(n.rows[i].linesAbove, n.rows[i].dashedAbove);
        y += rowH[i];
        rowY[i] = y;
        y += rowD[i];
        if (i + 1 < nrows) {
            if (n.compactRows || n.lineGlue) {
                // TeXbook p. 78: the natural baselineskip glue is used when
                // it is at least \lineskiplimit; otherwise \lineskip. Strict
                // <, so a gap that lands exactly on the limit is kept.
                const double glue = n.baselineSkip - rowD[i] - rowH[i + 1];
                y += glue < n.lineSkipLimit ? n.lineSkip : glue;
            } else {
                y += n.rowGap;
            }
            if (n.rows[i].gap) y += toEm(*n.rows[i].gap, cellStyle);
        }
    }
    addHRules(n.linesBelow, false);
    const double totalH = y;

    // Vertical placement of the whole array.
    double offset;  // y of the array's top relative to the result baseline
    if (n.vAlign == 't') offset = -rowY[0];
    else if (n.vAlign == 'b') offset = -rowY[nrows - 1];
    else offset = -(totalH / 2) - axis(style);

    BoxBuilder bb;
    for (size_t i = 0; i < nrows; ++i) {
        for (size_t j = 0; j < ncols; ++j) {
            const BoxPtr &b = cells[i][j];
            if (!b) continue;
            double cx = colX[j];
            switch (alignOf(j)) {
            case ColumnSpec::Align::Left: break;
            case ColumnSpec::Align::Right: cx += colW[j] - b->width; break;
            case ColumnSpec::Align::Center: cx += (colW[j] - b->width) / 2; break;
            }
            if (multi) {
                // First line flush left, last flush right, middles centred.
                // A single line is both, and with the natural width those
                // agree (gap on each side). A supplied wider line keeps a
                // one-line multline at the left gap, as amsmath's \hfilneg pair
                // does. A tag is drawn in the margin, so the right gap stays
                // \multlinegap (\multlinetaggap is the same 10pt).
                if (i == 0 && i + 1 != nrows) cx = multiGap;
                else if (i + 1 == nrows && i != 0) cx = totalW - multiGap - b->width;
                else if (nrows == 1) cx = multiGap;
                else cx = (totalW - b->width) / 2;
            }
            bb.add(cx, offset + rowY[i], b);
        }
        for (const auto &[mx, mb] : material) bb.add(mx, offset + rowY[i], mb);
        if (topLevel && n.rows[i].tag && !n.rows[i].noTag) rowTags.push_back({n.rows[i].tag.get(), offset + rowY[i]});
    }
    for (auto [rx, dashed] : vrules) {
        auto line = std::make_shared<Box>();
        if (dashed) {
            line->kind = Box::Kind::Line;
            line->dashed = true;
            line->thickness = ruleW;
            line->x2 = 0;
            line->y2 = totalH;
            bb.add(rx, offset, line);
        } else {
            bb.add(rx - ruleW / 2, offset + totalH, makeRule(ruleW, totalH, 0));
        }
    }
    for (auto [ry, dashed] : hrules) {
        if (dashed) {
            auto line = std::make_shared<Box>();
            line->kind = Box::Kind::Line;
            line->dashed = true;
            line->thickness = ruleW;
            line->x2 = totalW;
            line->y2 = 0;
            bb.add(0, offset + ry + ruleW / 2, line);
        } else {
            bb.add(0, offset + ry + ruleW, makeRule(totalW, ruleW, 0));
        }
    }
    auto out = bb.finish(totalW);
    out->height = std::max(0.0, -offset);
    out->depth = std::max(0.0, offset + totalH);
    if (n.thinPadding) return hbox({makeKern(3 * mu(style)), out, makeKern(3 * mu(style))});
    return out;
}

// ---------------------------------------------------------------------------
// Text

BoxPtr Layouter::textRun(const std::string &utf8, const TextStyle &ts, double size, std::optional<Color> color,
                         bool errorColor)
{
    std::u32string text = utf8::toU32(utf8);
    std::vector<BoxPtr> boxes;
    const int level = size < 0.6 ? 2 : size < 0.95 ? 1 : 0;
    const int preferred = fonts_.textFont(ts, level);
    // Split into runs of characters that the same font can render.
    size_t i = 0;
    while (i < text.size()) {
        int fi = fonts_.fontFor(text[i], preferred);
        size_t j = i + 1;
        while (j < text.size()) {
            const char32_t c = text[j];
            // Combining marks stay with their base.
            const bool combining = (c >= 0x300 && c <= 0x36F);
            if (!combining && fonts_.fontFor(c, preferred) != fi) break;
            ++j;
        }
        const int useFont = fi < 0 ? preferred : fi;
        const font::OtFont &f = fonts_.at(static_cast<size_t>(useFont));
        auto shaped = f.shape(std::u32string_view(text).substr(i, j - i));
        double x = 0;
        BoxBuilder bb;
        for (const auto &g : shaped) {
            checkBudget();
            auto gb = std::make_shared<Box>();
            gb->kind = Box::Kind::Glyph;
            gb->font = static_cast<uint16_t>(useFont);
            gb->glyph = g.glyph;
            gb->size = size;
            auto ext = f.extents(g.glyph);
            gb->width = g.xAdvance * size;
            gb->height = std::max(0.0, ext.height * size);
            gb->depth = std::max(0.0, ext.depth * size);
            bb.add(x + g.xOffset * size, -g.yOffset * size, gb);
            x += g.xAdvance * size;
        }
        boxes.push_back(bb.finish(x));
        i = j;
    }
    auto out = hbox(boxes);
    if (color) return errorColor ? withErrorColor(out, *color) : withColor(out, *color);
    return out;
}

BoxPtr Layouter::text(const TextNode &n, Style style)
{
    DepthScope guard(*this);
    std::vector<BoxPtr> boxes;
    const double size = scale(style);
    for (const auto &it : n.items) {
        if (!it) continue;
        if (auto *run = it->as<TextRunNode>()) {
            boxes.push_back(textRun(run->text, run->style, size, run->color));
        } else if (auto *ml = it->as<MathListNode>()) {
            // Inline math in the surrounding style: amsmath's \text sets
            // \everymath to that style, so $\frac{1}{2}$ inside \text in a
            // display is a display fraction. \textrm and the other text-font
            // commands go through \text; \mbox is given the same rule.
            // \displaystyle/\textstyle are uncramped.
            boxes.push_back(layoutList(*ml, Style{style.level, false}));
        } else {
            boxes.push_back(layoutNode(*it, style));
        }
    }
    return hbox(boxes);
}

// ---------------------------------------------------------------------------
// Boxes, cancel, errors, negation

BoxPtr Layouter::boxed(const BoxedNode &n, Style style)
{
    DepthScope guard(*this);
    BoxPtr body = layoutArg(n.body.get(), style);
    const double pad = n.padding;
    const double t = 0.04;  // \fboxrule = 0.4pt
    const bool framed = n.frame.has_value() || n.frameCurrentColor;
    const double inset = pad + (framed ? t : 0);
    const double w = body->width + 2 * inset;
    const double h = body->height + inset;
    const double d = body->depth + inset;
    BoxBuilder bb;
    if (n.background) {
        auto bg = std::make_shared<Box>(*makeRule(w, h, d));
        bg->color = *n.background;
        bb.add(0, 0, bg);
    }
    if (framed) {
        auto frame = std::make_shared<Box>();
        frame->kind = Box::Kind::Frame;
        frame->width = w;
        frame->height = h;
        frame->depth = d;
        frame->thickness = t;
        if (n.frame) frame->color = *n.frame;
        bb.add(0, 0, frame);
    }
    bb.add(inset, 0, body);
    return bb.finishExact(w, h, d);
}

BoxPtr Layouter::cancel(const CancelNode &n, Style style)
{
    DepthScope guard(*this);
    BoxPtr body = layoutArg(n.body.get(), style);
    // cancel.sty (picture mode, \thinlines = 0.4pt). The stroke is a \line
    // whose slope comes from the vcentered body, then the whole \ooalign
    // (\vtop: height = first row) is \raised so the body's top returns to
    // where it was. Width stays the body's: the stroke is \hidewidth.
    // 1em = 10pt, and the pt minima do not shrink in script style.
    const double pt = 0.1 * sizeFactor_;
    const double axis = this->axis(style);
    const double W = body->width, H = body->height, D = body->depth;
    const double TH = H + D;
    const double rowH = TH / 2 + axis;
    const double rowD = std::max(0.0, TH / 2 - axis);
    auto minpt = [&](double x, double k) { return x < k * pt ? k * pt : x; };
    auto slopeBox = [&](bool toArrow) {
        double width = minpt(W, 2);
        double total = minpt(rowH + rowD, toArrow ? 4 : 6);
        double horiz = 0, vert = 0;
        if (total < width) {
            width = minpt(width, toArrow ? 2 : 8);
            const int cse = static_cast<int>(std::floor(total * 5 / width + 1e-9));
            if (!toArrow) {
                width += 2 * pt;
                static const int hx[] = {6, 4, 2, 4, 1};
                static const int hy[] = {1, 1, 1, 3, 1};
                const int i = std::min(cse, 4);
                horiz = width;
                vert = hy[i] * horiz / hx[i];
            } else {
                static const int extra[] = {5, 5, 4, 3, 2};
                width += extra[std::min(cse, 4)] * pt;
                width = minpt(width, 9) + pt;
                static const int hx[] = {5, 5, 5, 4, 3};
                static const int hy[] = {4, 4, 2, 4, 6};
                // 5441, 5441, 5421, 4443, 3611 — (x,y) of the vector.
                const int i = std::min(cse, 4);
                horiz = width;
                vert = hy[i] * horiz / hx[i];
            }
        } else {
            total = minpt(total, 8) + (toArrow ? 3 * pt : 2 * pt);
            const int cse = static_cast<int>(std::floor(minpt(W, 2) * 5 / total + 1e-9));
            if (!toArrow) {
                static const double fr[] = {0.16, 0.25, 0.5, 0.75, 1.0};
                static const int hx[] = {1, 1, 1, 3, 1};
                static const int hy[] = {6, 4, 2, 4, 1};
                const int i = std::min(cse, 4);
                horiz = fr[i] * total;
                vert = hy[i] * horiz / hx[i];
            } else {
                total += 3 * pt;
                static const double fr[] = {0.25, 0.25, 0.5, 0.75, 1.0};
                static const int hx[] = {0, 0, 1, 2, 3};
                static const int hy[] = {8, 8, 8, 7, 6};
                // tall vectors 0814, 0814, 1812, 2734, 3611. A zero x is vertical.
                const int i = std::min(cse, 4);
                horiz = fr[i] * total;
                vert = hx[i] == 0 ? total : hy[i] * horiz / hx[i];
            }
        }
        return std::pair<double, double>{horiz, vert};
    };
    const bool arrow = n.type == CancelNode::Type::To;
    double horiz = 0, vert = 0;
    int labelDx = 0, labelDy = 0;  // canto@vector's #1,#2, in units of 0.5pt
    if (!arrow) {
        std::tie(horiz, vert) = slopeBox(false);
    } else {
        // \@cancelto sizes the picture \vector from the original box (not the
        // vcentered one). The label is a superscript on that vector, raised
        // by #2 * 0.5pt. The line-font arrowhead adds about 0.25em along the
        // vector; without it the box is ~0.1em short of cancel.sty.
        double width = minpt(W, 2);
        double total = minpt(TH, 4);
        std::string code;
        if (total < width) {
            const int cse = static_cast<int>(std::floor(total * 5 / width + 1e-9));
            static const int extra[] = {5, 5, 4, 3, 2};
            static const char *codes[] = {"5441", "5441", "5421", "4443", "3611"};
            width += extra[std::min(cse, 4)] * pt;
            width = minpt(width, 9) + pt;
            code = codes[std::min(cse, 4)];
            horiz = width;
        } else {
            total += 3 * pt;
            const int cse = static_cast<int>(std::floor(minpt(W, 2) * 5 / total + 1e-9));
            total += 3 * pt;
            static const double fr[] = {0.25, 0.25, 0.5, 0.75, 1.0};
            static const char *codes[] = {"0814", "0814", "1812", "2734", "3611"};
            code = codes[std::min(cse, 4)];
            horiz = fr[std::min(cse, 4)] * total;
        }
        labelDx = code[0] - '0';
        labelDy = code[1] - '0';
        const int vx = code[2] - '0', vy = code[3] - '0';
        if (vx == 0) vert = horiz;
        else vert = static_cast<double>(vy) / vx * horiz;
        const double hyp = std::sqrt(static_cast<double>(vx * vx + vy * vy));
        if (hyp > 0) vert += 0.25 * sizeFactor_ * (vy / hyp);
    }
    const double lineH = vert / 2 + axis;
    const double raise = H - rowH;  // positive = up
    double finalH = lineH + raise;
    double finalD = rowD - raise;
    const double t = 0.04 * sizeFactor_;
    // The body's baseline sits `raise` above the box baseline (y grows down).
    const double bodyY = -raise;
    BoxBuilder bb;
    bb.add(0, bodyY, body);
    auto line = [&](double ax, double ay, double bx, double by) {
        auto l = std::make_shared<Box>();
        l->kind = Box::Kind::Line;
        l->thickness = t;
        l->x2 = bx - ax;
        l->y2 = by - ay;
        bb.add(ax, ay, l);
    };
    // Stroke across the metric box. cancel goes up to the right, bcancel down.
    const double yTop = -finalH, yBot = finalD;
    if (n.type == CancelNode::Type::Up || n.type == CancelNode::Type::Cross || arrow) line(0, yBot, W, yTop);
    if (n.type == CancelNode::Type::Down || n.type == CancelNode::Type::Cross) line(0, yTop, W, yBot);
    if (arrow && n.to) {
        // Default option "smaller": textstyle label in display, one step
        // down otherwise. \hidewidth keeps the width equal to the body.
        Style ls{StyleLevel::Text, false};
        if (style.level == StyleLevel::Text) ls = {StyleLevel::Script, false};
        else if (style.level == StyleLevel::Script || style.level == StyleLevel::ScriptScript)
            ls = {StyleLevel::ScriptScript, false};
        BoxPtr to = layoutArg(n.to.get(), ls);
        const double labRaise = labelDy * 0.5 * pt;
        const double labH = to->height + labRaise;
        const double labD = std::max(0.0, to->depth - labRaise);
        const double vH = vert / 2 + axis;
        const double supDrop = c(HB_OT_MATH_CONSTANT_SUPERSCRIPT_BASELINE_DROP_MAX, Style{StyleLevel::Display, false});
        const double supShift = c(HB_OT_MATH_CONSTANT_SUPERSCRIPT_SHIFT_UP, Style{StyleLevel::Display, false});
        const double supBot = c(HB_OT_MATH_CONSTANT_SUPERSCRIPT_BOTTOM_MIN, Style{StyleLevel::Display, false});
        const double uu = std::max(vH - supDrop, std::max(supShift, labD + supBot));
        const double mathH = uu + labH;
        finalH = mathH + raise;
        // Label baseline relative to the box baseline: the vector's baseline
        // is `raise` above the box baseline, and the superscript sits at uu.
        const double ly = -(raise + uu);
        bb.add(std::max(0.0, W - to->width), ly - labRaise, to);
        (void)labelDx;
    }
    return bb.finishExact(W, finalH, finalD);
}

BoxPtr Layouter::makeBox(const MakeBoxNode &n, Style style)
{
    DepthScope guard(*this);
    BoxPtr body = layoutArg(n.body.get(), style);
    if (!n.width) return body;
    const double w = std::max(0.0, toEm(*n.width, style));
    double x = (w - body->width) / 2;
    if (n.align < 0) x = 0;
    else if (n.align > 0) x = w - body->width;
    BoxBuilder bb;
    bb.add(x, 0, body);
    return bb.finishExact(w, body->height, body->depth);
}

BoxPtr Layouter::adjustLimits(const AdjustLimitsNode &n, Style style)
{
    DepthScope guard(*this);
    BoxPtr a = layoutArg(n.op1.get(), style);
    BoxPtr b = layoutArg(n.op2.get(), style);
    const Style s1 = n.sup1 ? style.sup() : style.sub();
    const Style s2 = n.sup2 ? style.sup() : style.sub();
    BoxPtr la = layoutArg(n.lim1.get(), s1);
    BoxPtr lb = layoutArg(n.lim2.get(), s2);
    auto yOf = [&](const BoxPtr &op, const BoxPtr &lim, bool sup) {
        if (sup) {
            const double dist = std::max(c(HB_OT_MATH_CONSTANT_UPPER_LIMIT_GAP_MIN, style) + lim->depth,
                                         c(HB_OT_MATH_CONSTANT_UPPER_LIMIT_BASELINE_RISE_MIN, style));
            return -(op->height + dist);
        }
        const double dist = std::max(c(HB_OT_MATH_CONSTANT_LOWER_LIMIT_GAP_MIN, style) + lim->height,
                                     c(HB_OT_MATH_CONSTANT_LOWER_LIMIT_BASELINE_DROP_MIN, style));
        return op->depth + dist;
    };
    double y1 = yOf(a, la, n.sup1);
    double y2 = yOf(b, lb, n.sup2);
    // Same side (both subscripts, or both superscripts): share a baseline.
    if (n.sup1 == n.sup2) {
        const double y = n.sup1 ? std::min(y1, y2) : std::max(y1, y2);
        y1 = y2 = y;
    }
    const double gap = 3 * mu(style);  // Op next to Op is a thin space
    const double w1 = std::max(a->width, la->width);
    const double w2 = std::max(b->width, lb->width);
    BoxBuilder bb;
    bb.add((w1 - a->width) / 2, 0, a);
    bb.add((w1 - la->width) / 2, y1, la);
    bb.add(w1 + gap + (w2 - b->width) / 2, 0, b);
    bb.add(w1 + gap + (w2 - lb->width) / 2, y2, lb);
    auto out = bb.finish(w1 + gap + w2);
    // The shared limit can hang below either operator's own depth.
    return out;
}

BoxPtr Layouter::error(const ErrorNode &n, Style style)
{
    if (n.source.empty()) {
        // Missing argument: a visible placeholder box, like MathJax/Typora
        // show while typing. Sized like a lowercase letter.
        const double s = scale(style);
        const double w = 0.5 * s, h = 0.62 * s, d = 0.0;
        auto frame = std::make_shared<Box>();
        frame->kind = Box::Kind::Frame;
        frame->width = w;
        frame->height = h;
        frame->depth = d;
        frame->thickness = 0.04 * s;
        frame->color = opt_.placeholderColor;
        return hbox({makeKern(0.05 * s), frame, makeKern(0.05 * s)});
    }
    TextStyle ts;
    return textRun(n.source, ts, scale(style), opt_.errorColor, true);
}

BoxPtr Layouter::negation(const NotNode &n, Style style)
{
    BoxPtr body = layoutArg(n.body.get(), style);
    BoxPtr slash = charBox(0x338, style, false);
    if (slash->glyph == 0 && slash->kind == Box::Kind::Glyph) slash = charBox('/', style, false);
    BoxBuilder bb;
    bb.add(0, 0, body);
    // U+0338 is a zero-width overlay in most math fonts: center it.
    const double sx = (body->width - slash->width) / 2 + (slash->width == 0 ? body->width / 2 : 0);
    bb.add(slash->width == 0 ? body->width / 2 : sx, 0, slash);
    return bb.finish(body->width);
}

// ---------------------------------------------------------------------------

BoxPtr Layouter::layoutRoot(const MathListNode &root, bool display)
{
    Style style{display ? StyleLevel::Display : StyleLevel::Text, false};
    // Arrays directly at the top level may contribute row tags.
    bool hasTopArray = false;
    for (const auto &it : root.items)
        if (it && it->kind == NodeKind::Array) hasTopArray = true;
    if (hasTopArray && root.items.size() == 1) {
        topLevelArrayContext_ = true;
        BoxPtr b = layoutNode(*root.items[0], style);
        topLevelArrayContext_ = false;
        return b;
    }
    return layoutList(root, style);
}

BoxPtr Layouter::layoutTag(const Node &tag)
{
    return layoutNode(tag, Style{StyleLevel::Text, false});
}

}  // namespace mathset::layout
