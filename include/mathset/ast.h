// mathset — math AST.
//
// The parser turns LaTeX into a tree of Nodes. The tree is close to TeX's
// "noad" lists (TeXbook ch. 17 / Appendix G) but shaped for convenience:
//
//  * A math list is a MathList node holding a vector of items.
//  * Every item has an atom class (Ord, Op, Bin, ...) used for inter-atom
//    spacing; see Node::atomClass().
//  * Sub/superscripts are a ScriptsNode wrapping a base (KaTeX style) rather
//    than fields on every noad. The base keeps its own class.
//  * Fonts (\mathbf, ...) are resolved at parse time into a MathVariant on
//    each SymbolNode; the layout engine maps (codepoint, variant) to the
//    Unicode Mathematical Alphanumeric Symbols.
//
// All dimensions in the AST are Dimen (value + unit) and are converted by the
// layout engine, because mu depend on the current style.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mathset {

/// Byte range into the original source string.
struct SourceSpan {
    uint32_t begin = 0;
    uint32_t end = 0;
};

/// TeX atom classes (TeXbook p. 158). They only drive spacing and a few
/// layout rules; "Inner" is used for fractions/\left...\right.
enum class AtomClass : uint8_t { Ord, Op, Bin, Rel, Open, Close, Punct, Inner, None };

/// The eight TeX styles. Cramped-ness is a separate flag on Style.
enum class StyleLevel : uint8_t { Display, Text, Script, ScriptScript };

/// Font variants selected by \mathbf, \mathbb, ... (MathML mathvariant).
enum class MathVariant : uint8_t {
    Default,  ///< italic for Latin/lowercase Greek letters, upright otherwise
    Normal,   ///< \mathrm, \operatorname, \text-like upright
    Italic,   ///< \mathit
    Bold,     ///< \mathbf
    BoldItalic,  ///< \boldsymbol, \bm on letters
    DoubleStruck,  ///< \mathbb, \mathbbm
    Script,   ///< \mathscr
    Calligraphic,  ///< \mathcal
    Fraktur,  ///< \mathfrak
    BoldFraktur,
    BoldScript,
    SansSerif,  ///< \mathsf
    SansSerifBold,
    SansSerifItalic,
    SansSerifBoldItalic,
    Monospace,  ///< \mathtt
};

/// A dimension as written in the source.
struct Dimen {
    enum class Unit : uint8_t { Em, Mu };
    double value = 0;  ///< physical units are converted to em at parse time (1em = 10pt)
    Unit unit = Unit::Em;
    static Dimen em(double v) { return {v, Unit::Em}; }
    static Dimen mu(double v) { return {v, Unit::Mu}; }
};

/// An RGBA color, 8 bits per channel. `inherit` means "use the current color".
struct Color {
    uint8_t r = 0, g = 0, b = 0, a = 255;
    bool operator==(const Color &) const = default;
};

enum class NodeKind : uint8_t {
    MathList,
    Symbol,
    Atom,          ///< explicit class: \mathbin{...}, \mathop{...}, \operatorname
    Scripts,
    Fraction,
    Radical,
    Accent,        ///< also wide/stretchy over/under accents and braces
    Overline,      ///< \overline / \underline (rule based)
    LeftRight,
    Middle,
    BigDelim,      ///< \big( etc.
    ExtArrow,      ///< \xrightarrow and friends
    Array,
    Space,
    StyleChange,
    Color,
    Text,
    TextRun,
    Phantom,
    Smash,
    Lap,
    Boxed,
    Cancel,
    Rule,
    Not,           ///< \not applied to something with no precomposed negation
    Choice,        ///< \mathchoice
    Size,          ///< \Large etc. (switch form, like \color)
    Error,
    MakeBox,       ///< \mathmakebox[width][pos]{...}
    AdjustLimits,  ///< \adjustlimits
};

struct Node;
using NodePtr = std::unique_ptr<Node>;
using NodeList = std::vector<NodePtr>;

struct Node {
    explicit Node(NodeKind k) : kind(k) {}
    virtual ~Node() = default;
    Node(const Node &) = delete;
    Node &operator=(const Node &) = delete;

    NodeKind kind;
    SourceSpan span;

    /// Class for inter-atom spacing (TeX's noad type after Appendix G rule 5/6
    /// adjustments are applied by layout, not here).
    virtual AtomClass atomClass() const { return AtomClass::Ord; }

    template <class T> T *as() { return kind == T::Kind ? static_cast<T *>(this) : nullptr; }
    template <class T> const T *as() const { return kind == T::Kind ? static_cast<const T *>(this) : nullptr; }
};

/// A braced group / sequence of atoms. As an atom it is Ord (TeX makes a
/// {sub-formula} an Ord atom).
struct MathListNode : Node {
    static constexpr NodeKind Kind = NodeKind::MathList;
    MathListNode() : Node(Kind) {}
    NodeList items;
    /// True for groups that are "transparent" for spacing, e.g. the body of
    /// \begingroup..\endgroup or a user macro that produced several atoms.
    /// Layout splices them into the parent list instead of boxing them.
    bool transparent = false;
    /// \cramped: lay this list out in the cramped variant of the current style.
    bool cramped = false;
    /// amscd vertical arrow. `items` are the left label, the arrow, and the
    /// right label (any may be empty). Layout gives the labels width instead
    /// of \llap/\rlap, and balances the two sides so the arrow stays centred.
    bool cdVArrow = false;
};

/// A single character in math: letter, digit, operator, relation, ...
struct SymbolNode : Node {
    static constexpr NodeKind Kind = NodeKind::Symbol;
    SymbolNode() : Node(Kind) {}
    char32_t cp = 0;
    AtomClass cls = AtomClass::Ord;
    MathVariant variant = MathVariant::Default;
    /// Op only: large operator that grows in display style (\sum, \int).
    bool largeOp = false;
    /// Op only: TeX default for scripts — true: limits in display style (\sum),
    /// false: always nolimits (\int).
    bool displayLimits = true;
    /// Character should be stretched as a delimiter when used with \left etc.
    std::string name;  ///< control sequence that produced it (debug/dump), may be empty
    AtomClass atomClass() const override { return cls; }
};

/// Explicit atom class around a sub-formula: \mathbin, \mathrel, \mathop,
/// \mathpunct, \mathinner, \mathopen, \mathclose, \mathord, \operatorname.
struct AtomNode : Node {
    static constexpr NodeKind Kind = NodeKind::Atom;
    AtomNode() : Node(Kind) {}
    AtomClass cls = AtomClass::Ord;
    NodePtr body;
    /// Op only: whether limits go above/below in display style by default.
    bool displayLimits = true;
    AtomClass atomClass() const override { return cls; }
};

enum class LimitsMode : uint8_t { Default, Limits, NoLimits };

/// base^sup_sub, plus left-side scripts for \sideset / \prescript.
struct ScriptsNode : Node {
    static constexpr NodeKind Kind = NodeKind::Scripts;
    ScriptsNode() : Node(Kind) {}
    NodePtr base;  ///< may be null (e.g. "^2" at the start of a list)
    NodePtr sup, sub;
    NodePtr preSup, preSub;
    LimitsMode limits = LimitsMode::Default;
    AtomClass atomClass() const override { return base ? base->atomClass() : AtomClass::Ord; }
};

/// \frac, \over, \binom, \genfrac, \cfrac, ...
struct FractionNode : Node {
    static constexpr NodeKind Kind = NodeKind::Fraction;
    FractionNode() : Node(Kind) {}
    NodePtr num, den;
    /// Bar thickness; nullopt = default rule thickness from the font.
    std::optional<Dimen> thickness;
    char32_t leftDelim = 0, rightDelim = 0;  ///< 0 = none
    /// Forced style (\dfrac => Display, \tfrac => Text), applies to the whole fraction.
    std::optional<StyleLevel> style;
    /// \cfrac: numerator alignment -1 left, 0 center, 1 right; also uses display style
    /// in both parts and a strut. \splitfrac uses both alignments (num left,
    /// den right) with a zero-thickness bar.
    bool continued = false;
    int numAlign = 0;
    int denAlign = 0;
    AtomClass cls = AtomClass::Ord;  ///< Inner for bare \over/\atop/\above
    AtomClass atomClass() const override { return cls; }
};

struct RadicalNode : Node {
    static constexpr NodeKind Kind = NodeKind::Radical;
    RadicalNode() : Node(Kind) {}
    NodePtr radicand;
    NodePtr index;  ///< optional
    /// amsmath \uproot / \leftroot, in mu of the radical's style. Positive
    /// \uproot raises the index; positive \leftroot moves it left.
    int upRoot = 0;
    int leftRoot = 0;
};

/// \hat, \widehat, \vec, \overrightarrow, \overbrace, \underbrace, \utilde, ...
struct AccentNode : Node {
    static constexpr NodeKind Kind = NodeKind::Accent;
    AccentNode() : Node(Kind) {}
    NodePtr base;
    char32_t accent = 0;
    bool under = false;
    /// Wide/stretchy accent: may grow horizontally to cover the base.
    bool stretchy = false;
    /// Non-combining "math accent" positioned at the base's top-accent point.
    /// (\overrightarrow etc. are stretchy but not attached to an accent point.)
    bool attach = true;
};

/// \overline / \underline.
struct OverlineNode : Node {
    static constexpr NodeKind Kind = NodeKind::Overline;
    OverlineNode() : Node(Kind) {}
    NodePtr body;
    bool under = false;
};

/// \left d1 ... \middle d2 ... \right d3. Middle nodes appear inside body.
struct LeftRightNode : Node {
    static constexpr NodeKind Kind = NodeKind::LeftRight;
    LeftRightNode() : Node(Kind) {}
    char32_t left = 0, right = 0;  ///< 0 = null delimiter "."
    std::unique_ptr<MathListNode> body;
    AtomClass atomClass() const override { return AtomClass::Inner; }
};

struct MiddleNode : Node {
    static constexpr NodeKind Kind = NodeKind::Middle;
    MiddleNode() : Node(Kind) {}
    char32_t delim = 0;
    // e-TeX treats \middle like a \right followed by a \left (Close then
    // Open), which yields no space next to ordinary atoms; Ord is the closest
    // single class.
    AtomClass atomClass() const override { return AtomClass::Ord; }
};

/// \big, \Bigl, \biggr, \Biggm, ...
struct BigDelimNode : Node {
    static constexpr NodeKind Kind = NodeKind::BigDelim;
    BigDelimNode() : Node(Kind) {}
    char32_t delim = 0;
    int size = 1;  ///< 1..4 for big, Big, bigg, Bigg
    AtomClass cls = AtomClass::Ord;
    AtomClass atomClass() const override { return cls; }
};

/// How an extensible arrow's shaft is built. amsmath's \arrowfill@ has a
/// different minimum width for each family; the stretched Unicode glyph alone
/// is too narrow for ↔, ↦ and the hook arrows.
enum class ExtArrowBuild : uint8_t {
    Rel = 0,     ///< \relbar + head − 14mu (\xrightarrow, harpoons, twohead)
    RelDouble,   ///< \Relbar + head − 14mu (\xLeftarrow, \xRightarrow)
    Both,        ///< left head + right head − 14mu (\xleftrightarrow)
    BothDouble,  ///< same with double heads (\xLeftrightarrow)
    Mapsto,      ///< mapstochar slot + \relbar + \rightarrow − 14mu
    HookRight,   ///< \xhookrightarrow
    HookLeft,    ///< \xhookleftarrow
    Equals,      ///< \xlongequal
    Harpoons,    ///< stacked \rightleftharpoons, each stretched (mhchem <=>)
    CdEquals,    ///< amscd @= : two rules, \minCDarrowwidth apart vertically
};

/// Extensible arrows with material above/below: \xrightarrow[below]{above}.
struct ExtArrowNode : Node {
    static constexpr NodeKind Kind = NodeKind::ExtArrow;
    ExtArrowNode() : Node(Kind) {}
    char32_t arrow = 0;
    NodePtr over, under;
    ExtArrowBuild build = ExtArrowBuild::Rel;
    /// \ext@arrow's #3/#4: mu of script style added on each side of the label
    /// when the arrow's width is measured. The kerns count even if the label
    /// is empty (\xtwoheadrightarrow is 40mu on the left).
    int padLeftMu = 5;
    int padRightMu = 9;
    /// `\ ` tokens the defining macro inserts around the user's label
    /// (\xLeftarrow, \xRightarrow, \xLeftrightarrow). They are present even
    /// when the user argument is empty, which forces a limit box.
    int spacesBefore = 0;
    int spacesAfter = 0;
    /// Extra minimum width in em of the display font (0 = arrowfill only).
    /// mhchem reaction arrows are 2em even when the label is empty.
    double minWidthEm = 0;
    AtomClass atomClass() const override { return AtomClass::Rel; }
};

/// Column specification of an array-like environment.
struct ColumnSpec {
    enum class Align : uint8_t { Left, Center, Right };
    ColumnSpec() = default;
    /// Positional `ColumnSpec{Align::Right}` would leave `before` out and
    /// trip -Wmissing-field-initializers (the field is a shared_ptr).
    explicit ColumnSpec(Align a) : align(a) {}
    Align align = Align::Center;
    int rulesBefore = 0;  ///< number of '|' before this column (only first column uses it fully)
    bool dashedBefore = false;
    /// @{...} / !{...} material before this column. With @ it replaces the
    /// inter-column space on this side; with ! the space is kept.
    std::shared_ptr<const MathListNode> before;
    bool beforeKeepsSpace = false;
    /// cases* / dcases*: this column is text mode (second column).
    bool textMode = false;
};

struct ArrayRow {
    NodeList cells;           ///< each cell is a MathListNode
    std::optional<Dimen> gap; ///< \\[gap]
    int linesAbove = 0;       ///< \hline count before this row
    bool dashedAbove = false; ///< \hdashline
    NodePtr tag;              ///< \tag{...} contents (TextNode), or null
    std::string tagText;      ///< plain text of the tag (without parentheses)
    bool noTag = false;       ///< \notag / \nonumber
    std::string label;
};

/// All array-like environments: array, matrix family, cases, align, gather, ...
struct ArrayNode : Node {
    static constexpr NodeKind Kind = NodeKind::Array;
    ArrayNode() : Node(Kind) {}
    std::string env;  ///< environment name, for diagnostics/dumps
    std::vector<ColumnSpec> columns;  ///< may be shorter than the widest row; missing => defaultAlign/alternating
    int rulesAfterLast = 0;           ///< '|' after the last column
    std::shared_ptr<const MathListNode> afterLast;  ///< @{...} after the last column
    bool afterLastKeepsSpace = false;
    std::vector<ArrayRow> rows;
    int linesBelow = 0;  ///< \hline after the last row
    /// Pattern for columns past `columns`: Center (matrix) or AlternateRL (align: r,l,r,l...)
    enum class ColumnPattern : uint8_t { Explicit, Center, Left, AlternateRL } pattern = ColumnPattern::Explicit;
    /// Space between columns in em; nullopt = environment default (2*arraycolsep).
    std::optional<double> colSep;
    /// Whether leading/trailing column padding (arraycolsep) is added (array: yes, matrix/aligned: no).
    bool outerPadding = false;
    /// align-like: no inter-column space between r/l pairs; pairs separated by colSep.
    bool alignPairs = false;
    /// Style of cells: Display for align/gather/cases-dcases, Text for matrix/array/cases,
    /// Script for smallmatrix/subarray/substack.
    StyleLevel cellStyle = StyleLevel::Text;
    double arrayStretch = 1.0;
    /// Extra vertical space between rows in em (\jot for align = 3pt).
    double rowGap = 0;
    /// True when the environment is display-level (align, gather, multline):
    /// rows may carry tags and the block is centered/aligned as a whole.
    bool displayEnv = false;
    /// Vertical alignment: 'c' center on math axis (default), 't' top row baseline, 'b' bottom.
    char vAlign = 'c';
    /// Rows without struts, stacked TeX-style with \baselineskip /
    /// \lineskip / \lineskiplimit (em): smallmatrix, subarray.
    bool compactRows = false;
    /// Same interline glue as compactRows, but the \arraystretch strut is
    /// kept. array.sty zeros all three skips; amsmath \openup\jot does not.
    bool lineGlue = false;
    double baselineSkip = 0, lineSkip = 0, lineSkipLimit = 0;
    /// Thin space on both sides (amsmath smallmatrix: \null\,\vcenter{..}\,).
    bool thinPadding = false;
    /// multline / multlined: first line flush left, last flush right, by
    /// \multlinegap, inside `frameWidth` or TypesetOptions::displayWidth.
    bool multline = false;
    /// Explicit line width in em (multlined's optional width). 0 = not set.
    double frameWidth = 0;
};

/// Explicit space: \, \quad \hspace{..} \kern \mkern \mskip, ~, \ .
struct SpaceNode : Node {
    static constexpr NodeKind Kind = NodeKind::Space;
    SpaceNode() : Node(Kind) {}
    Dimen width;
    AtomClass atomClass() const override { return AtomClass::None; }
};

/// \displaystyle etc.: changes the style for the rest of the enclosing list.
struct StyleChangeNode : Node {
    static constexpr NodeKind Kind = NodeKind::StyleChange;
    StyleChangeNode() : Node(Kind) {}
    StyleLevel style = StyleLevel::Text;
    AtomClass atomClass() const override { return AtomClass::None; }
};

/// \color{c}{body}, \textcolor, and \color{c} rest-of-group (body = the rest).
struct ColorNode : Node {
    static constexpr NodeKind Kind = NodeKind::Color;
    ColorNode() : Node(Kind) {}
    Color color;
    std::unique_ptr<MathListNode> body;
    /// Switch form (\color{red} xyz): spacing-transparent, spliced into the parent list.
    bool transparent = false;
};

/// Text style for \text runs.
struct TextStyle {
    bool bold = false;
    bool italic = false;
    enum class Family : uint8_t { Roman, Sans, Mono } family = Family::Roman;
    bool operator==(const TextStyle &) const = default;
};

/// \text{...}, \mbox, \textrm, ... Contains TextRun nodes and nested math (MathListNode).
struct TextNode : Node {
    static constexpr NodeKind Kind = NodeKind::Text;
    TextNode() : Node(Kind) {}
    NodeList items;
};

/// A run of text characters in one style (UTF-8).
struct TextRunNode : Node {
    static constexpr NodeKind Kind = NodeKind::TextRun;
    TextRunNode() : Node(Kind) {}
    std::string text;
    TextStyle style;
    std::optional<Color> color;
};

/// \phantom, \hphantom, \vphantom.
struct PhantomNode : Node {
    static constexpr NodeKind Kind = NodeKind::Phantom;
    PhantomNode() : Node(Kind) {}
    NodePtr body;
    bool keepWidth = true, keepHeight = true;
};

/// \smash, \smash[t], \smash[b].
struct SmashNode : Node {
    static constexpr NodeKind Kind = NodeKind::Smash;
    SmashNode() : Node(Kind) {}
    NodePtr body;
    bool top = true, bottom = true;
};

/// \mathllap / \mathrlap / \mathclap (and \llap/\rlap/\clap).
struct LapNode : Node {
    static constexpr NodeKind Kind = NodeKind::Lap;
    LapNode() : Node(Kind) {}
    NodePtr body;
    int align = 0;  ///< -1 llap, 0 clap, 1 rlap
};

/// \boxed, \fbox, \colorbox, \fcolorbox.
struct BoxedNode : Node {
    static constexpr NodeKind Kind = NodeKind::Boxed;
    BoxedNode() : Node(Kind) {}
    NodePtr body;
    std::optional<Color> background;
    std::optional<Color> frame;  ///< nullopt = no frame; frame with current color if frameCurrent
    bool frameCurrentColor = false;
    double padding = 0.3;  ///< em (fboxsep = 3pt)
};

/// \cancel, \bcancel, \xcancel, \cancelto.
struct CancelNode : Node {
    static constexpr NodeKind Kind = NodeKind::Cancel;
    CancelNode() : Node(Kind) {}
    NodePtr body;
    enum class Type : uint8_t { Up, Down, Cross, To } type = Type::Up;
    NodePtr to;  ///< \cancelto target
};

/// \rule[raise]{width}{height}, also \mathstrut-like struts use Phantom.
struct RuleNode : Node {
    static constexpr NodeKind Kind = NodeKind::Rule;
    RuleNode() : Node(Kind) {}
    Dimen width, height, raise;
};

/// \not X where X has no precomposed negated form: overlay a slash.
struct NotNode : Node {
    static constexpr NodeKind Kind = NodeKind::Not;
    NotNode() : Node(Kind) {}
    NodePtr body;
    AtomClass atomClass() const override { return body ? body->atomClass() : AtomClass::Rel; }
};

/// \mathchoice{D}{T}{S}{SS}.
struct ChoiceNode : Node {
    static constexpr NodeKind Kind = NodeKind::Choice;
    ChoiceNode() : Node(Kind) {}
    NodePtr display, text, script, scriptScript;
};

/// \tiny ... \Huge: scales everything in the rest of the group.
struct SizeNode : Node {
    static constexpr NodeKind Kind = NodeKind::Size;
    SizeNode() : Node(Kind) {}
    double factor = 1;  ///< relative to \normalsize (LaTeX 10pt sizes)
    std::unique_ptr<MathListNode> body;
    AtomClass atomClass() const override { return AtomClass::None; }
};

/// \mathmakebox[width][pos]{body}. Width nullopt = natural width of the body.
struct MakeBoxNode : Node {
    static constexpr NodeKind Kind = NodeKind::MakeBox;
    MakeBoxNode() : Node(Kind) {}
    NodePtr body;
    std::optional<Dimen> width;
    int align = 0;  ///< -1 left, 0 centre, 1 right
};

/// \adjustlimits\op_{lim}\op_{lim}: the two limits share a baseline.
struct AdjustLimitsNode : Node {
    static constexpr NodeKind Kind = NodeKind::AdjustLimits;
    AdjustLimitsNode() : Node(Kind) {}
    NodePtr op1, lim1, op2, lim2;
    bool sup1 = false, sup2 = false;
    AtomClass atomClass() const override { return AtomClass::Op; }
};

/// Something that could not be parsed. Rendered as the offending source in red
/// (like MathJax's noundefined/noerrors behaviour).
struct ErrorNode : Node {
    static constexpr NodeKind Kind = NodeKind::Error;
    ErrorNode() : Node(Kind) {}
    std::string message;
    std::string source;  ///< text shown in the output
};

/// Renders a tree as an S-expression for tests and debugging.
std::string dump(const Node &node);

const char *atomClassName(AtomClass c);

}  // namespace mathset
