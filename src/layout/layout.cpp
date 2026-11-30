// Math lists, symbols, inter-atom spacing and scripts (Appendix G rules
// 5, 6, 13, 13a, 14, 17, 18, 20).
#include "layout.h"

#include "font/unicode_math.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>

namespace mathset::layout {

// ---------------------------------------------------------------------------
// Styles

Style Style::sup() const
{
    switch (level) {
    case StyleLevel::Display: case StyleLevel::Text: return {StyleLevel::Script, cramped};
    default: return {StyleLevel::ScriptScript, cramped};
    }
}

Style Style::sub() const { return {sup().level, true}; }

Style Style::fracNum() const
{
    switch (level) {
    case StyleLevel::Display: return {StyleLevel::Text, cramped};
    case StyleLevel::Text: return {StyleLevel::Script, cramped};
    default: return {StyleLevel::ScriptScript, cramped};
    }
}

Style Style::fracDen() const { return {fracNum().level, true}; }

int Style::scriptLevel() const
{
    switch (level) {
    case StyleLevel::Script: return 1;
    case StyleLevel::ScriptScript: return 2;
    default: return 0;
    }
}

// ---------------------------------------------------------------------------

Layouter::Layouter(FontSet::Impl &fonts, const TypesetOptions &options)
    : fonts_(fonts), mf_(fonts.math()), opt_(options)
{
}

void Layouter::checkBudget()
{
    if (++boxBudget_ > opt_.maxItems) throw LayoutLimit("Formula is too large to lay out");
}

double Layouter::scale(const Style &s) const
{
    switch (s.level) {
    case StyleLevel::Script:
        return sizeFactor_ * mf_.percentConstant(HB_OT_MATH_CONSTANT_SCRIPT_PERCENT_SCALE_DOWN) / 100.0;
    case StyleLevel::ScriptScript:
        return sizeFactor_ * mf_.percentConstant(HB_OT_MATH_CONSTANT_SCRIPT_SCRIPT_PERCENT_SCALE_DOWN) / 100.0;
    default: return sizeFactor_;
    }
}

double Layouter::toEm(const Dimen &d, const Style &s) const
{
    // mu scale with the style; other units are absolute (TeX semantics: an
    // \hspace{1em} in a subscript is still a full text em).
    // Size commands (\Large) do scale em units: they change the font size.
    return d.unit == Dimen::Unit::Mu ? d.value * mu(s) : d.value * sizeFactor_;
}

// ---------------------------------------------------------------------------
// Spacing (TeXbook p. 170)

namespace {

int classIndex(AtomClass c)
{
    switch (c) {
    case AtomClass::Ord: return 0;
    case AtomClass::Op: return 1;
    case AtomClass::Bin: return 2;
    case AtomClass::Rel: return 3;
    case AtomClass::Open: return 4;
    case AtomClass::Close: return 5;
    case AtomClass::Punct: return 6;
    case AtomClass::Inner: return 7;
    case AtomClass::None: return 0;
    }
    return 0;
}

// 0 none, 1 thin, 2 medium, 3 thick; negative = only in display/text style.
constexpr int kSpacing[8][8] = {
    // Ord Op  Bin Rel Open Close Punct Inner
    {0, 1, -2, -3, 0, 0, 0, -1},       // Ord
    {1, 1, 0, -3, 0, 0, 0, -1},        // Op
    {-2, -2, 0, 0, -2, 0, 0, -2},      // Bin
    {-3, -3, 0, 0, -3, 0, 0, -3},      // Rel
    {0, 0, 0, 0, 0, 0, 0, 0},          // Open
    {0, 1, -2, -3, 0, 0, 0, -1},       // Close
    {-1, -1, 0, -1, -1, -1, -1, -1},   // Punct
    {-1, 1, -2, -3, -1, 0, -1, -1},    // Inner
};

}  // namespace

// ---------------------------------------------------------------------------
// Lists

namespace {

struct Entry {
    const Node *node = nullptr;
    Style style;
    std::optional<Color> color;
    double size = 1;
    AtomClass cls = AtomClass::None;
    BoxPtr box;
};

void collect(const std::vector<const Node *> &items, Style &style, std::optional<Color> color, double size,
             std::vector<Entry> &out);

std::vector<const Node *> pointers(const MathListNode &list)
{
    std::vector<const Node *> v;
    v.reserve(list.items.size());
    for (const auto &it : list.items) v.push_back(it.get());
    return v;
}

void collect(const std::vector<const Node *> &items, Style &style, std::optional<Color> color, double size,
             std::vector<Entry> &out)
{
    for (const Node *item : items) {
        if (!item) continue;
        if (auto *sc = item->as<StyleChangeNode>()) {
            style = Style{sc->style, false};
            continue;
        }
        if (auto *ml = item->as<MathListNode>(); ml && ml->transparent) {
            collect(pointers(*ml), style, color, size, out);
            continue;
        }
        if (auto *cn = item->as<ColorNode>(); cn && cn->transparent) {
            std::optional<Color> c = cn->color.a == 0 ? color : std::optional<Color>(cn->color);
            if (cn->body) collect(pointers(*cn->body), style, c, size, out);
            continue;
        }
        if (auto *sz = item->as<SizeNode>()) {
            if (sz->body) collect(pointers(*sz->body), style, color, size * sz->factor, out);
            continue;
        }
        Entry e;
        e.node = item;
        e.size = size;
        e.style = style;
        e.color = color;
        e.cls = item->atomClass();
        out.push_back(e);
    }
}

}  // namespace

BoxPtr Layouter::layoutList(const MathListNode &list, Style style) { return layoutSeq(pointers(list), style); }

BoxPtr Layouter::layoutSeq(const std::vector<const Node *> &items, Style style)
{
    DepthScope guard(*this);
    std::vector<Entry> entries;
    collect(items, style, std::nullopt, 1.0, entries);

    // Rules 5 and 6: Bin atoms in non-binary positions become Ord.
    int prev = -1;
    for (size_t i = 0; i < entries.size(); ++i) {
        AtomClass &c = entries[i].cls;
        if (c == AtomClass::None) continue;
        if (c == AtomClass::Bin) {
            if (prev < 0) c = AtomClass::Ord;
            else {
                AtomClass p = entries[prev].cls;
                if (p == AtomClass::Bin || p == AtomClass::Op || p == AtomClass::Rel || p == AtomClass::Open
                    || p == AtomClass::Punct)
                    c = AtomClass::Ord;
            }
        } else if ((c == AtomClass::Rel || c == AtomClass::Close || c == AtomClass::Punct) && prev >= 0
                   && entries[prev].cls == AtomClass::Bin) {
            entries[prev].cls = AtomClass::Ord;
        }
        prev = static_cast<int>(i);
    }
    if (prev >= 0 && entries[prev].cls == AtomClass::Bin) entries[prev].cls = AtomClass::Ord;

    const double baseSize = sizeFactor_;
    std::vector<BoxPtr> boxes;
    boxes.reserve(entries.size() * 2);
    int lastAtom = -1;
    // A character nucleus (for the italic-correction rule below).
    auto isCharNoad = [](const Node *n) {
        if (!n) return false;
        if (n->kind == NodeKind::Symbol) return true;
        if (auto *s = n->as<ScriptsNode>()) return s->base && s->base->kind == NodeKind::Symbol;
        return false;
    };
    // Letters and digits in \mathrm/\operatorname (Normal) or \mathit
    // (Italic) come from the text font as a shaped word, as in LaTeX.
    auto textRunnable = [](const Entry &e) -> const SymbolNode * {
        auto *s = e.node->as<SymbolNode>();
        if (!s || s->cls != AtomClass::Ord) return nullptr;
        if (s->variant != MathVariant::Normal && s->variant != MathVariant::Italic) return nullptr;
        const char32_t c = s->cp;
        const bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        return alnum ? s : nullptr;
    };
    for (size_t i = 0; i < entries.size(); ++i) {
        Entry &e = entries[i];
        SizeScope sizeScope(*this, baseSize * e.size);
        BoxPtr b;
        if (const SymbolNode *first = textRunnable(e)) {
            std::string word;
            size_t j = i;
            while (j < entries.size()) {
                const SymbolNode *s = textRunnable(entries[j]);
                if (!s || s->variant != first->variant || entries[j].size != e.size
                    || entries[j].style.level != e.style.level || entries[j].color != e.color)
                    break;
                word += static_cast<char>(s->cp);
                ++j;
            }
            TextStyle ts;
            ts.italic = first->variant == MathVariant::Italic;
            b = textRun(word, ts, scale(e.style), std::nullopt);
            i = j - 1;  // the word is one Ord atom
        } else if (auto *sym = e.node->as<SymbolNode>()) {
            b = symbol(*sym, e.style, true);
            // LuaTeX inserts the italic correction only between a character
            // and a following character noad (not at the end of a list, not
            // before boxes such as \left...\right or fractions).
            if (b->italic > 0 && !sym->largeOp && i + 1 < entries.size() && isCharNoad(entries[i + 1].node)) {
                b = hbox({b, makeKern(b->italic)});
            }
        } else {
            b = layoutNode(*e.node, e.style);
        }
        if (!b) continue;
        if (e.color) b = withColor(b, *e.color);
        if (e.cls != AtomClass::None) {
            if (lastAtom >= 0) {
                int s = kSpacing[classIndex(entries[lastAtom].cls)][classIndex(e.cls)];
                if (s < 0) s = e.style.isScript() ? 0 : -s;
                if (s > 0) {
                    static constexpr double muFor[] = {0, 3, 4, 5};
                    boxes.push_back(makeKern(muFor[s] * mu(e.style)));
                }
            }
            lastAtom = static_cast<int>(i);
        }
        boxes.push_back(std::move(b));
    }
    return hbox(boxes);
}

BoxPtr Layouter::layoutArg(const Node *node, Style style)
{
    if (!node) return makeEmpty();
    if (auto *l = node->as<MathListNode>()) {
        if (l->cdVArrow) return cdVerticalArrow(*l, style);
        return layoutList(*l, l->cramped ? style.cramp() : style);
    }
    if (auto *s = node->as<SymbolNode>()) return symbol(*s, style, true);
    return layoutNode(*node, style);
}

BoxPtr Layouter::cdVerticalArrow(const MathListNode &n, Style style)
{
    // amscd.sty builds @VgVV as \llap{label}\Big\downarrow\rlap{label}. The
    // laps have no width, so a label wider than the slack in the column is
    // painted outside the alignment (showbox of the sample puts g at about
    // -3.6pt). Renderers that clip to the formula box then cut it off.
    // The labels are real boxes here. The shorter side is padded to the
    // longer one so the arrow stays in the centre of the entry, which is
    // what amscd's \hfill column does to the (zero-width-label) arrow.
    auto piece = [&](size_t i) -> BoxPtr {
        if (i >= n.items.size() || !n.items[i]) return makeEmpty();
        BoxPtr b = layoutArg(n.items[i].get(), style);
        return b ? b : makeEmpty();
    };
    BoxPtr left = piece(0);
    BoxPtr arrow = piece(1);
    BoxPtr right = piece(2);
    auto onAxis = [&](BoxPtr b) -> BoxPtr {
        // \vcenter: the label's centre sits on the math axis, like the arrow.
        if (b->width == 0 && b->height == 0 && b->depth == 0) return b;
        const double dy = (b->height - b->depth) / 2 - axis(style);
        return shift(std::move(b), dy);
    };
    left = onAxis(std::move(left));
    right = onAxis(std::move(right));
    const double side = std::max(left->width, right->width);
    BoxBuilder bb;
    bb.add(side - left->width, 0, left);
    bb.add(side, 0, arrow);
    bb.add(side + arrow->width, 0, right);
    return bb.finish(side + arrow->width + side);
}

BoxPtr Layouter::layoutNode(const Node &node, Style style)
{
    DepthScope guard(*this);
    checkBudget();
    switch (node.kind) {
    case NodeKind::MathList: {
        auto &m = static_cast<const MathListNode &>(node);
        if (m.cdVArrow) return cdVerticalArrow(m, style);
        return layoutList(m, m.cramped ? style.cramp() : style);
    }
    case NodeKind::Symbol: return symbol(static_cast<const SymbolNode &>(node), style, true);
    case NodeKind::Atom: {
        auto &a = static_cast<const AtomNode &>(node);
        BoxPtr b = layoutArg(a.body.get(), style);
        // A \mathop around a single large operator symbol behaves like it.
        return b;
    }
    case NodeKind::Scripts: return scripts(static_cast<const ScriptsNode &>(node), style);
    case NodeKind::Fraction: return fraction(static_cast<const FractionNode &>(node), style);
    case NodeKind::Radical: return radical(static_cast<const RadicalNode &>(node), style);
    case NodeKind::Accent: return accent(static_cast<const AccentNode &>(node), style);
    case NodeKind::Overline: return overline(static_cast<const OverlineNode &>(node), style);
    case NodeKind::LeftRight: return leftRight(static_cast<const LeftRightNode &>(node), style);
    case NodeKind::Middle: {
        // A \middle outside \left...\right (should not happen): normal size.
        auto &m = static_cast<const MiddleNode &>(node);
        return delimiter(m.delim, 0, style);
    }
    case NodeKind::BigDelim: return bigDelim(static_cast<const BigDelimNode &>(node), style);
    case NodeKind::ExtArrow: return extArrow(static_cast<const ExtArrowNode &>(node), style);
    case NodeKind::Array: return array(static_cast<const ArrayNode &>(node), style);
    case NodeKind::Space: return makeKern(toEm(static_cast<const SpaceNode &>(node).width, style));
    case NodeKind::StyleChange: return nullptr;
    case NodeKind::Color: {
        auto &cn = static_cast<const ColorNode &>(node);
        BoxPtr b = cn.body ? layoutList(*cn.body, style) : makeEmpty();
        return cn.color.a == 0 ? b : withColor(b, cn.color);
    }
    case NodeKind::Text: return text(static_cast<const TextNode &>(node), style);
    case NodeKind::TextRun: {
        auto &r = static_cast<const TextRunNode &>(node);
        return textRun(r.text, r.style, scale(style), r.color);
    }
    case NodeKind::Phantom: {
        auto &p = static_cast<const PhantomNode &>(node);
        BoxPtr b = layoutArg(p.body.get(), style);
        return makeEmpty(p.keepWidth ? b->width : 0, p.keepHeight ? b->height : 0, p.keepHeight ? b->depth : 0);
    }
    case NodeKind::Smash: {
        auto &s = static_cast<const SmashNode &>(node);
        BoxPtr b = layoutArg(s.body.get(), style);
        return resized(b, b->width, s.top ? 0 : b->height, s.bottom ? 0 : b->depth);
    }
    case NodeKind::Lap: {
        auto &l = static_cast<const LapNode &>(node);
        BoxPtr b = layoutArg(l.body.get(), style);
        // Zero width on purpose: \llap/\rlap/\clap ink hangs out of the box.
        const double dx = l.align < 0 ? -b->width : l.align == 0 ? -b->width / 2 : 0;
        return resized(b, 0, b->height, b->depth, dx);
    }
    case NodeKind::Boxed: return boxed(static_cast<const BoxedNode &>(node), style);
    case NodeKind::Cancel: return cancel(static_cast<const CancelNode &>(node), style);
    case NodeKind::MakeBox: return makeBox(static_cast<const MakeBoxNode &>(node), style);
    case NodeKind::AdjustLimits: return adjustLimits(static_cast<const AdjustLimitsNode &>(node), style);
    case NodeKind::Rule: {
        auto &r = static_cast<const RuleNode &>(node);
        const double w = std::max(0.0, toEm(r.width, style));
        const double h = toEm(r.height, style);
        const double raise = toEm(r.raise, style);
        // \rule[raise]{w}{h}: from raise to raise+h above the baseline.
        double top = raise + h, bottom = raise;
        auto rule = std::make_shared<Box>();
        rule->kind = Box::Kind::Rule;
        rule->width = w;
        rule->height = std::max(0.0, h);
        rule->depth = 0;
        BoxBuilder bb;
        bb.add(0, -bottom, rule);
        auto out = bb.finish(w);
        out->height = std::max(0.0, top);
        out->depth = std::max(0.0, -bottom);
        return out;
    }
    case NodeKind::Not: return negation(static_cast<const NotNode &>(node), style);
    case NodeKind::Choice: {
        auto &c = static_cast<const ChoiceNode &>(node);
        const Node *pick = style.level == StyleLevel::Display ? c.display.get()
                         : style.level == StyleLevel::Text    ? c.text.get()
                         : style.level == StyleLevel::Script  ? c.script.get()
                                                              : c.scriptScript.get();
        return layoutArg(pick, style);
    }
    case NodeKind::Size: {
        auto &z = static_cast<const SizeNode &>(node);
        SizeScope scope(*this, sizeFactor_ * z.factor, true);
        return z.body ? layoutList(*z.body, style) : makeEmpty();
    }
    case NodeKind::Error: return error(static_cast<const ErrorNode &>(node), style);
    }
    return makeEmpty();
}

// ---------------------------------------------------------------------------
// Symbols

BoxPtr Layouter::glyphBox(int fontIndex, uint32_t glyph, double s)
{
    checkBudget();
    const font::OtFont &f = fonts_.at(static_cast<size_t>(fontIndex));
    auto b = std::make_shared<Box>();
    b->kind = Box::Kind::Glyph;
    b->font = static_cast<uint16_t>(fontIndex);
    b->glyph = glyph;
    b->size = s;
    b->width = f.advance(glyph) * s;
    auto ext = f.extents(glyph);
    b->height = std::max(0.0, ext.height * s);
    b->depth = std::max(0.0, ext.depth * s);
    b->isChar = true;
    if (fontIndex == 0) {
        b->italic = f.italic(glyph) * s;
        b->topAccent = f.topAccent(glyph).value_or(b->width / s / 2) * s;
        b->mathFont = &f;
        b->mathGlyph = glyph;
        b->mathScale = s;
        b->extendedShape = f.isExtended(glyph);
    } else {
        b->topAccent = b->width / 2;
    }
    return b;
}

BoxPtr Layouter::charBox(char32_t cp, Style style, bool useSsty)
{
    // U+23B0/U+23B1 are absent from Latin Modern Math. Draw the brace pieces
    // instead of a fontconfig fallback (which cannot grow with \left).
    if (cp == 0x23B0 || cp == 0x23B1) return moustache(cp, 0, style);
    const double s = scale(style);
    if (auto g = mf_.glyph(cp)) {
        uint32_t glyph = *g;
        if (useSsty && style.scriptLevel() > 0) glyph = mf_.scriptGlyph(cp, glyph, style.scriptLevel());
        return glyphBox(0, glyph, s);
    }
    // Not in the math font: fall back to a text font (e.g. CJK typed in math).
    int fi = fonts_.fontFor(cp, fonts_.textRegular);
    if (fi >= 0) {
        if (auto g = fonts_.at(static_cast<size_t>(fi)).glyph(cp)) return glyphBox(fi, *g, s);
    }
    return glyphBox(0, 0, s);  // .notdef
}

BoxPtr Layouter::symbol(const SymbolNode &sym, Style style, bool asNucleus)
{
    checkBudget();
    const char32_t cp = font::applyVariant(sym.cp, sym.variant);
    const double s = scale(style);
    if (sym.cls == AtomClass::Op && sym.largeOp) {
        auto g = mf_.glyph(cp);
        if (!g) return charBox(cp, style);
        uint32_t glyph = *g;
        double italic = mf_.italic(glyph);
        if (style.isDisplay()) {
            const double minH = mf_.constant(HB_OT_MATH_CONSTANT_DISPLAY_OPERATOR_MIN_HEIGHT);
            auto vars = mf_.variants(glyph, false);
            for (const auto &v : vars) {
                glyph = v.glyph;
                if (v.advance >= minH) break;
            }
            italic = mf_.italic(glyph);
        }
        auto b = std::const_pointer_cast<Box>(glyphBox(0, glyph, s));
        b->italic = italic * s;
        // Rule 13: center large operators on the axis.
        const double dy = (b->height - b->depth) / 2 - axis(style);
        auto out = shift(b, dy);
        // After rule 13 the nucleus is a box, not a character: scripts use
        // the box rules (18a), but keep the italic correction for placement.
        out->isChar = false;
        out->italic = b->italic;
        out->mathFont = b->mathFont;
        out->mathGlyph = b->mathGlyph;
        out->mathScale = b->mathScale;
        out->topAccent = b->topAccent;
        return out;
    }
    BoxPtr b = charBox(cp, style);
    (void)s;
    // The italic correction is not added here: layoutSeq inserts it only
    // before a following character, as LuaTeX does.
    (void)asNucleus;
    return b;
}

// ---------------------------------------------------------------------------
// Scripts

namespace {

bool isOpBase(const Node *base)
{
    return base && base->atomClass() == AtomClass::Op;
}

bool baseDisplayLimits(const Node *base)
{
    if (!base) return false;
    if (auto *s = base->as<SymbolNode>()) return s->displayLimits;
    if (auto *a = base->as<AtomNode>()) return a->displayLimits;
    if (auto *sc = base->as<ScriptsNode>()) return baseDisplayLimits(sc->base.get());
    return true;
}

/// Math kern of a single-glyph box at a corner and height (em, box coords).
double cornerKern(const Box &b, hb_ot_math_kern_t corner, double height)
{
    if (!b.mathFont || !b.isChar) return 0;
    return b.mathFont->kern(b.mathGlyph, corner, height / b.mathScale) * b.mathScale;
}

}  // namespace

BoxPtr Layouter::scripts(const ScriptsNode &n, Style style)
{
    DepthScope guard(*this);
    const Node *base = n.base.get();
    const bool op = isOpBase(base);
    bool limits = false;
    if (op) {
        if (n.limits == LimitsMode::Limits) limits = true;
        else if (n.limits == LimitsMode::NoLimits) limits = false;
        else limits = style.isDisplay() && baseDisplayLimits(base);
    }

    BoxPtr baseBox;
    if (!base) baseBox = makeEmpty();
    else if (auto *sym = base->as<SymbolNode>()) baseBox = symbol(*sym, style, true);
    else baseBox = layoutNode(*base, style);
    if (!baseBox) baseBox = makeEmpty();

    const Style supStyle = style.sup();
    const Style subStyle = style.sub();
    BoxPtr supBox = n.sup ? layoutArg(n.sup.get(), supStyle) : nullptr;
    BoxPtr subBox = n.sub ? layoutArg(n.sub.get(), subStyle) : nullptr;

    if (limits && (supBox || subBox)) {
        const double delta = baseBox->italic;
        double w = baseBox->width;
        if (supBox) w = std::max(w, supBox->width);
        if (subBox) w = std::max(w, subBox->width);
        BoxBuilder bb;
        bb.add((w - baseBox->width) / 2, 0, baseBox);
        if (supBox) {
            const double dist = std::max(c(HB_OT_MATH_CONSTANT_UPPER_LIMIT_GAP_MIN, style) + supBox->depth,
                                         c(HB_OT_MATH_CONSTANT_UPPER_LIMIT_BASELINE_RISE_MIN, style));
            bb.add((w - supBox->width) / 2 + delta / 2, -(baseBox->height + dist), supBox);
        }
        if (subBox) {
            const double dist = std::max(c(HB_OT_MATH_CONSTANT_LOWER_LIMIT_GAP_MIN, style) + subBox->height,
                                         c(HB_OT_MATH_CONSTANT_LOWER_LIMIT_BASELINE_DROP_MIN, style));
            bb.add((w - subBox->width) / 2 - delta / 2, baseBox->depth + dist, subBox);
        }
        auto out = bb.finish(w);
        return out;
    }

    BoxPtr preSupBox = n.preSup ? layoutArg(n.preSup.get(), supStyle) : nullptr;
    BoxPtr preSubBox = n.preSub ? layoutArg(n.preSub.get(), subStyle) : nullptr;
    if (!supBox && !subBox && !preSupBox && !preSubBox) return baseBox;

    // Rule 18 with OpenType parameters.
    const bool isChar = baseBox->isChar;
    double u = 0, v = 0;
    if (!isChar) {
        // TeX takes these from the script fonts; LuaTeX (the reference for
        // OpenType math) uses the current style's values.
        u = baseBox->height - c(HB_OT_MATH_CONSTANT_SUPERSCRIPT_BASELINE_DROP_MAX, style);
        v = baseBox->depth + c(HB_OT_MATH_CONSTANT_SUBSCRIPT_BASELINE_DROP_MIN, style);
    }
    const double supShift = style.cramped ? c(HB_OT_MATH_CONSTANT_SUPERSCRIPT_SHIFT_UP_CRAMPED, style)
                                          : c(HB_OT_MATH_CONSTANT_SUPERSCRIPT_SHIFT_UP, style);
    auto place = [&](const BoxPtr &sup, const BoxPtr &sub, double &uu, double &vv) {
        if (sup) uu = std::max({uu, supShift, sup->depth + c(HB_OT_MATH_CONSTANT_SUPERSCRIPT_BOTTOM_MIN, style)});
        if (sub && !sup)
            vv = std::max({vv, c(HB_OT_MATH_CONSTANT_SUBSCRIPT_SHIFT_DOWN, style),
                           sub->height - c(HB_OT_MATH_CONSTANT_SUBSCRIPT_TOP_MAX, style)});
        if (sub && sup) {
            vv = std::max(vv, c(HB_OT_MATH_CONSTANT_SUBSCRIPT_SHIFT_DOWN, style));
            const double gap = (uu - sup->depth) - (sub->height - vv);
            const double minGap = c(HB_OT_MATH_CONSTANT_SUB_SUPERSCRIPT_GAP_MIN, style);
            if (gap < minGap) {
                vv += minGap - gap;
                const double psi = c(HB_OT_MATH_CONSTANT_SUPERSCRIPT_BOTTOM_MAX_WITH_SUBSCRIPT, style) - (uu - sup->depth);
                if (psi > 0) {
                    uu += psi;
                    vv -= psi;
                }
            }
        }
    };
    double u1 = u, v1 = v;
    place(supBox, subBox, u1, v1);
    double u0 = u, v0 = v;
    if (preSupBox || preSubBox) place(preSupBox, preSubBox, u0, v0);
    // Align pre- and post-scripts on common shifts for a tidy tensor look.
    if (preSupBox && supBox) u0 = u1 = std::max(u0, u1);
    if (preSubBox && subBox) v0 = v1 = std::max(v0, v1);

    const double spaceAfter = c(HB_OT_MATH_CONSTANT_SPACE_AFTER_SCRIPT, style);
    BoxBuilder bb;
    double x = 0;
    if (preSupBox || preSubBox) {
        const double pw = std::max(preSupBox ? preSupBox->width : 0.0, preSubBox ? preSubBox->width : 0.0);
        if (preSupBox) bb.add(pw - preSupBox->width, -u0, preSupBox);
        if (preSubBox) bb.add(pw - preSubBox->width, v0, preSubBox);
        x = pw;  // no \scriptspace after pre-scripts (mathtools \prescript)
    }
    bb.add(x, 0, baseBox);
    const double w = baseBox->width;
    double end = x + w;
    const double italic = baseBox->italic;
    double supEndX = 0, subEndX = 0;
    if (supBox) {
        double k = 0;
        if (isChar && supBox->isChar) {
            const double supBottom = u1 - supBox->depth;
            const double baseTop = baseBox->height;
            const double k1 = cornerKern(*baseBox, HB_OT_MATH_KERN_TOP_RIGHT, supBottom)
                            + cornerKern(*supBox, HB_OT_MATH_KERN_BOTTOM_LEFT, supBottom - u1);
            const double k2 = cornerKern(*baseBox, HB_OT_MATH_KERN_TOP_RIGHT, baseTop)
                            + cornerKern(*supBox, HB_OT_MATH_KERN_BOTTOM_LEFT, baseTop - u1);
            k = std::max(k1, k2);
        }
        // Characters: the superscript goes after the italic correction.
        // Large operators (nolimits): the advance already covers the slant;
        // the subscript is pulled left by the italic correction instead.
        const double sx = x + w + (op ? 0 : italic) + k;
        bb.add(sx, -u1, supBox);
        end = std::max(end, sx + supBox->width);
        supEndX = sx + supBox->width;
    }
    if (subBox) {
        double k = 0;
        if (isChar && subBox->isChar) {
            const double subTop = subBox->height - v1;
            const double baseBottom = -baseBox->depth;
            const double k1 = cornerKern(*baseBox, HB_OT_MATH_KERN_BOTTOM_RIGHT, subTop)
                            + cornerKern(*subBox, HB_OT_MATH_KERN_TOP_LEFT, subTop + v1);
            const double k2 = cornerKern(*baseBox, HB_OT_MATH_KERN_BOTTOM_RIGHT, baseBottom)
                            + cornerKern(*subBox, HB_OT_MATH_KERN_TOP_LEFT, baseBottom + v1);
            k = std::max(k1, k2);
        }
        // Large operators without limits: the subscript tucks under by the
        // italic correction (the superscript gets it added instead).
        const double sx = x + w + (op ? -italic : 0) + k;
        bb.add(sx, v1, subBox);
        end = std::max(end, sx + subBox->width);
        subEndX = sx + subBox->width;
    }
    // TeX packs nucleus, (negative) kern and the scripts box: the width is
    // where the scripts end, which can be left of the nucleus' right edge
    // for slanted operators (\iiint_V).
    double scriptsEnd = 0;
    if (supBox) scriptsEnd = std::max(scriptsEnd, supEndX);
    if (subBox) scriptsEnd = std::max(scriptsEnd, subEndX);
    if (!supBox && !subBox) scriptsEnd = end;
    return bb.finish(scriptsEnd + spaceAfter);
}

}  // namespace mathset::layout
