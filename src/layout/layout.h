// The layout engine: math AST -> boxes, following TeXbook Appendix G with
// the parameters of the OpenType MATH table (internal).
#pragma once

#include "box.h"
#include "font/fontset_impl.h"
#include "mathset/mathset.h"

#include <stdexcept>
#include <vector>

namespace mathset::layout {

/// TeX style: level + cramped flag.
struct Style {
    StyleLevel level = StyleLevel::Display;
    bool cramped = false;

    bool isDisplay() const { return level == StyleLevel::Display; }
    bool isScript() const { return level == StyleLevel::Script || level == StyleLevel::ScriptScript; }
    Style sup() const;
    Style sub() const;
    Style fracNum() const;
    Style fracDen() const;
    Style cramp() const { return {level, true}; }
    /// 0 for D/T, 1 for S, 2 for SS (the 'ssty' level).
    int scriptLevel() const;
};

class Layouter {
public:
    Layouter(FontSet::Impl &fonts, const TypesetOptions &options);

    BoxPtr layoutRoot(const MathListNode &root, bool display);
    BoxPtr layoutTag(const Node &tag);

    /// Row tags collected while laying out top-level display environments.
    struct RowTag {
        const Node *tag;
        double baseline;  ///< relative to the array box baseline
    };
    std::vector<RowTag> rowTags;

    // ---- used by the node-specific layout functions ----
    double scale(const Style &s) const;
    double c(hb_ot_math_constant_t k, const Style &s) const { return mf_.constant(k) * scale(s); }
    double axis(const Style &s) const { return c(HB_OT_MATH_CONSTANT_AXIS_HEIGHT, s); }
    double ruleThickness(const Style &s) const { return c(HB_OT_MATH_CONSTANT_FRACTION_RULE_THICKNESS, s); }
    /// 1mu in em for the style.
    double mu(const Style &s) const { return scale(s) / 18.0; }
    double toEm(const Dimen &d, const Style &s) const;

    BoxPtr layoutList(const MathListNode &list, Style style);
    BoxPtr layoutSeq(const std::vector<const Node *> &items, Style style);
    BoxPtr layoutNode(const Node &node, Style style);
    /// Lays out a node that is used as a nucleus/argument (lists are boxed).
    BoxPtr layoutArg(const Node *node, Style style);

    BoxPtr symbol(const SymbolNode &s, Style style, bool asNucleus);
    BoxPtr glyphBox(int fontIndex, uint32_t glyph, double scale);
    /// A math-font glyph for a code point (no variant mapping), with fallback.
    BoxPtr charBox(char32_t cp, Style style, bool useSsty = true);

    BoxPtr scripts(const ScriptsNode &n, Style style);
    BoxPtr fraction(const FractionNode &n, Style style);
    BoxPtr radical(const RadicalNode &n, Style style);
    BoxPtr accent(const AccentNode &n, Style style);
    BoxPtr overline(const OverlineNode &n, Style style);
    BoxPtr leftRight(const LeftRightNode &n, Style style);
    BoxPtr bigDelim(const BigDelimNode &n, Style style);
    BoxPtr extArrow(const ExtArrowNode &n, Style style);
    /// amscd @VVV / @AAA: labels take width and the arrow stays centred.
    BoxPtr cdVerticalArrow(const MathListNode &n, Style style);
    BoxPtr array(const ArrayNode &n, Style style);
    BoxPtr text(const TextNode &n, Style style);
    /// `errorColor` marks the run so renderers can recolour it at paint time.
    BoxPtr textRun(const std::string &utf8, const TextStyle &ts, double size, std::optional<Color> color,
                   bool errorColor = false);
    BoxPtr boxed(const BoxedNode &n, Style style);
    BoxPtr cancel(const CancelNode &n, Style style);
    BoxPtr adjustLimits(const AdjustLimitsNode &n, Style style);
    BoxPtr makeBox(const MakeBoxNode &n, Style style);
    BoxPtr error(const ErrorNode &n, Style style);
    BoxPtr negation(const NotNode &n, Style style);

    /// Vertical delimiter of at least `target` total size (height+depth),
    /// centered on the math axis. cp == 0 gives the null delimiter.
    BoxPtr delimiter(char32_t cp, double target, Style style);
    /// Horizontally stretched glyph of at least `width`.
    BoxPtr horizontalStretch(char32_t cp, double width, Style style);
    /// Vertical stretch without centering (used by radicals).
    BoxPtr verticalStretch(char32_t cp, double target, Style style);
    /// \lmoustache / \rmoustache. Latin Modern Math has no U+23B0/U+23B1,
    /// so these are built from the brace assembly (hook + extenders).
    BoxPtr moustache(char32_t cp, double target, Style style);

    const font::OtFont &mathFont() const { return mf_; }
    FontSet::Impl &fonts() { return fonts_; }
    const TypesetOptions &options() const { return opt_; }

    void checkBudget();

private:
    BoxPtr stretch(uint32_t glyph, double target, bool horizontal, double scale, double *italic = nullptr,
                   bool exact = false);
    BoxPtr assemble(uint32_t glyph, double target, bool horizontal, double scale, double *italic);

    FontSet::Impl &fonts_;
    const font::OtFont &mf_;
    TypesetOptions opt_;
    int depth_ = 0;
    /// Current size factor from \Large etc. (multiplies every scale).
    double sizeFactor_ = 1.0;
    friend struct SizeScope;
    size_t boxBudget_ = 0;
    bool topLevelArrayContext_ = false;
    friend struct DepthScope;
};

struct LayoutLimit : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// Sets the size factor for a scope. In list entries the factor is absolute
/// for that entry (collected per item), in nested layout it is relative.
struct SizeScope {
    Layouter &l;
    double saved;
    SizeScope(Layouter &ll, double factor, bool absolute = true) : l(ll), saved(ll.sizeFactor_)
    {
        if (factor != 1.0 || absolute) l.sizeFactor_ = absolute ? factor : saved * factor;
    }
    ~SizeScope() { l.sizeFactor_ = saved; }
};

struct DepthScope {
    Layouter &l;
    explicit DepthScope(Layouter &ll) : l(ll)
    {
        if (++l.depth_ > 1000) throw LayoutLimit("Formula is nested too deeply");
    }
    ~DepthScope() { --l.depth_; }
};

}  // namespace mathset::layout
