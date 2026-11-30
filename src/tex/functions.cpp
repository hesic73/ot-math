// Math-mode commands (everything that is not a plain symbol or a macro).
#include "parser_impl.h"
#include "utf8.h"

#include <cstdlib>

namespace mathset::tex {

namespace {

using Fn = std::unordered_map<std::string, Handler>;

std::unique_ptr<MathListNode> listOf(Parser &p, NodePtr n)
{
    if (n && n->kind == NodeKind::MathList) return std::unique_ptr<MathListNode>(static_cast<MathListNode *>(n.release()));
    auto l = p.make<MathListNode>(n ? n->span : SourceSpan{});
    if (n) l->items.push_back(std::move(n));
    return l;
}

/// Parses an argument with a temporary font setting.
NodePtr argWithFont(Parser &p, const Token &cmd, MathVariant v, bool bold = false)
{
    const MathVariant savedFont = p.font;
    const bool savedBold = p.boldsymbol;
    p.font = v;
    p.boldsymbol = bold;
    NodePtr n = p.parseArg(cmd);
    p.font = savedFont;
    p.boldsymbol = savedBold;
    return n;
}

/// Builds upright text as an Op atom (\sin, \lim, \operatorname{...}).
NodePtr namedOperator(Parser &p, const Token &cmd, std::string_view text, bool limits)
{
    auto op = p.make<AtomNode>(cmd.span);
    op->cls = AtomClass::Op;
    op->displayLimits = limits;
    auto body = p.make<MathListNode>(cmd.span);
    for (size_t i = 0; i < text.size();) {
        char32_t c = utf8::decode(text, i);
        if (c == ' ') {
            auto sp = p.make<SpaceNode>(cmd.span);
            sp->width = Dimen::mu(3);
            body->items.push_back(std::move(sp));
            continue;
        }
        auto s = p.make<SymbolNode>(cmd.span);
        s->cp = c;
        s->cls = AtomClass::Ord;
        s->variant = MathVariant::Normal;
        body->items.push_back(std::move(s));
    }
    op->body = std::move(body);
    return op;
}

void addSymbolAlias(Fn &f, const char *name, char32_t cp, AtomClass cls, MathVariant v = MathVariant::Default)
{
    f[name] = [=](Parser &p, const Token &cmd) -> NodePtr {
        SymbolInfo info{cp, cls};
        info.variant = v;
        return p.makeSymbol(info, cmd, cmd.name);
    };
}

NodePtr space(Parser &p, const Token &cmd, Dimen d)
{
    auto s = p.make<SpaceNode>(cmd.span);
    s->width = d;
    return s;
}

NodePtr fraction(Parser &p, const Token &cmd, std::optional<Dimen> thickness, char32_t l, char32_t r,
                 std::optional<StyleLevel> style)
{
    auto f = p.make<FractionNode>(cmd.span);
    f->num = p.parseArg(cmd);
    f->den = p.parseArg(cmd);
    f->thickness = thickness;
    f->leftDelim = l;
    f->rightDelim = r;
    f->style = style;
    return f;
}

/// Delimiter given as a string argument of \genfrac ("(" or "\langle" or empty).
char32_t delimFromString(const std::string &s)
{
    if (s.empty() || s == ".") return 0;
    if (s[0] == '\\') {
        char32_t d = delimiterFor(s.substr(1), 0, true);
        return d == 0xFFFFFFFF ? 0 : d;
    }
    size_t i = 0;
    char32_t cp = utf8::decode(s, i);
    char32_t d = delimiterFor({}, cp, false);
    return d == 0xFFFFFFFF ? 0 : d;
}

struct AccentDef {
    const char *name;
    char32_t cp;
    bool stretchy;
    bool under;
    bool attach;
};

constexpr AccentDef kAccents[] = {
    {"hat", 0x302, false, false, true}, {"widehat", 0x302, true, false, true},
    {"check", 0x30C, false, false, true}, {"widecheck", 0x30C, true, false, true},
    {"tilde", 0x303, false, false, true}, {"widetilde", 0x303, true, false, true},
    {"acute", 0x301, false, false, true}, {"grave", 0x300, false, false, true},
    {"dot", 0x307, false, false, true}, {"ddot", 0x308, false, false, true},
    {"ddddot", 0x20DC, false, false, true}, {"dddot", 0x20DB, false, false, true}, {"breve", 0x306, false, false, true},
    {"bar", 0x304, false, false, true}, {"vec", 0x20D7, false, false, true},
    {"mathring", 0x30A, false, false, true}, {"widebar", 0x305, true, false, true},
    {"overrightarrow", 0x20D7, true, false, true}, {"overleftarrow", 0x20D6, true, false, true},
    {"overleftrightarrow", 0x20E1, true, false, true}, {"Overrightarrow", 0x21D2, true, false, false},
    {"Overleftarrow", 0x21D0, true, false, false}, {"Overleftrightarrow", 0x21D4, true, false, false},
    {"overrightharpoon", 0x20D1, true, false, true}, {"overleftharpoon", 0x20D0, true, false, true},
    {"underrightarrow", 0x20EF, true, true, true}, {"underleftarrow", 0x20EE, true, true, true},
    {"underleftrightarrow", 0x34D, true, true, true}, {"utilde", 0x330, true, true, true},
    {"overparen", 0x23DC, true, false, false}, {"underparen", 0x23DD, true, true, false},
    {"overgroup", 0x23E0, true, false, false}, {"undergroup", 0x23E1, true, true, false},
    {"overarc", 0x23DC, true, false, false},
};

struct BraceDef {
    const char *name;
    char32_t cp;
    bool under;
};

constexpr BraceDef kBraces[] = {
    {"overbrace", 0x23DE, false}, {"underbrace", 0x23DF, true},
    {"overbracket", 0x23B4, false}, {"underbracket", 0x23B5, true},
};

struct ExtArrowDef {
    const char *name;
    char32_t cp;
    ExtArrowBuild build;
    int padL, padR;  ///< \ext@arrow #3 #4, mu of script style
    int spB, spA;    ///< control spaces wrapped around each label
};

// Pads are the #3/#4 arguments of amsmath's \ext@arrow (the digits in
// `\ext@arrow 0359\rightarrowfill@`). extpfeil overrides \xmapsto and defines
// the twohead arrows; those are what the LuaLaTeX oracle loads last.
constexpr ExtArrowDef kExtArrows[] = {
    {"xleftarrow", 0x2190, ExtArrowBuild::Rel, 9, 5, 0, 0},
    {"xrightarrow", 0x2192, ExtArrowBuild::Rel, 5, 9, 0, 0},
    {"xleftrightarrow", 0x2194, ExtArrowBuild::Both, 9, 5, 0, 0},
    {"xLeftarrow", 0x21D0, ExtArrowBuild::RelDouble, 5, 5, 1, 0},
    {"xRightarrow", 0x21D2, ExtArrowBuild::RelDouble, 5, 5, 0, 1},
    {"xLeftrightarrow", 0x21D4, ExtArrowBuild::BothDouble, 5, 5, 1, 1},
    {"xhookleftarrow", 0x21A9, ExtArrowBuild::HookLeft, 9, 5, 0, 0},
    {"xhookrightarrow", 0x21AA, ExtArrowBuild::HookRight, 9, 5, 0, 0},
    {"xmapsto", 0x21A6, ExtArrowBuild::Mapsto, 9, 9, 0, 0},
    {"xrightharpoondown", 0x21C1, ExtArrowBuild::Rel, 5, 9, 0, 0},
    {"xrightharpoonup", 0x21C0, ExtArrowBuild::Rel, 5, 9, 0, 0},
    {"xleftharpoondown", 0x21BD, ExtArrowBuild::Rel, 9, 5, 0, 0},
    {"xleftharpoonup", 0x21BC, ExtArrowBuild::Rel, 9, 5, 0, 0},
    {"xrightleftharpoons", 0x21CC, ExtArrowBuild::Rel, 5, 9, 0, 0},
    {"xleftrightharpoons", 0x21CB, ExtArrowBuild::Rel, 9, 5, 0, 0},
    {"xtwoheadrightarrow", 0x21A0, ExtArrowBuild::Rel, 40, 0, 0, 0},
    {"xtwoheadleftarrow", 0x219E, ExtArrowBuild::Rel, 0, 40, 0, 0},
    {"xlongequal", '=', ExtArrowBuild::Equals, 9, 9, 0, 0},
    {"xtofrom", 0x21C4, ExtArrowBuild::Rel, 40, 0, 0, 0},
    {"xrightleftarrows", 0x21C4, ExtArrowBuild::Both, 9, 5, 0, 0},
};

/// Splits a token list at top-level '|' characters (for \braket, \Set ...).
std::vector<std::vector<Token>> splitBars(const std::vector<Token> &toks, size_t maxSplits)
{
    std::vector<std::vector<Token>> parts(1);
    int depth = 0;
    for (const Token &t : toks) {
        if (t.isChar(Cat::BeginGroup)) ++depth;
        if (t.isChar(Cat::EndGroup)) --depth;
        if (depth == 0 && (t.isChar('|') || t.isCommand("|")) && parts.size() <= maxSplits) {
            parts.emplace_back();
            continue;
        }
        parts.back().push_back(t);
    }
    return parts;
}

Fn buildFunctions()
{
    Fn f;
    using A = AtomClass;

    // ---- fractions ----
    f["frac"] = [](Parser &p, const Token &c) { return fraction(p, c, std::nullopt, 0, 0, std::nullopt); };
    f["dfrac"] = [](Parser &p, const Token &c) { return fraction(p, c, std::nullopt, 0, 0, StyleLevel::Display); };
    f["tfrac"] = [](Parser &p, const Token &c) { return fraction(p, c, std::nullopt, 0, 0, StyleLevel::Text); };
    f["binom"] = [](Parser &p, const Token &c) { return fraction(p, c, Dimen::em(0), '(', ')', std::nullopt); };
    f["dbinom"] = [](Parser &p, const Token &c) { return fraction(p, c, Dimen::em(0), '(', ')', StyleLevel::Display); };
    f["tbinom"] = [](Parser &p, const Token &c) { return fraction(p, c, Dimen::em(0), '(', ')', StyleLevel::Text); };
    f["cfrac"] = [](Parser &p, const Token &c) -> NodePtr {
        auto pos = p.parseOptStringArg();
        auto fr = p.make<FractionNode>(c.span);
        fr->num = p.parseArg(c);
        fr->den = p.parseArg(c);
        fr->continued = true;
        fr->style = StyleLevel::Display;
        if (pos == "l") fr->numAlign = -1;
        else if (pos == "r") fr->numAlign = 1;
        return fr;
    };
    f["genfrac"] = [](Parser &p, const Token &c) -> NodePtr {
        auto l = p.parseStringArg(c).value_or("");
        auto r = p.parseStringArg(c).value_or("");
        auto th = p.parseStringArg(c).value_or("");
        auto st = p.parseStringArg(c).value_or("");
        auto fr = p.make<FractionNode>(c.span);
        fr->leftDelim = delimFromString(l);
        fr->rightDelim = delimFromString(r);
        if (!th.empty()) {
            // Reuse the dimen parser through a tiny token round trip.
            std::vector<Token> toks = tokenize("{" + th + "}");
            p.ex().pushTokens(toks);
            fr->thickness = p.parseDimenArg(c);
        }
        if (st == "0") fr->style = StyleLevel::Display;
        else if (st == "1") fr->style = StyleLevel::Text;
        else if (st == "2") fr->style = StyleLevel::Script;
        else if (st == "3") fr->style = StyleLevel::ScriptScript;
        fr->num = p.parseArg(c);
        fr->den = p.parseArg(c);
        return fr;
    };

    // ---- radicals ----
    auto takeRootShift = [](Parser &p, RadicalNode &r) {
        r.upRoot = p.radicalUp;
        r.leftRoot = p.radicalLeft;
        p.radicalUp = 0;
        p.radicalLeft = 0;
    };
    f["sqrt"] = [takeRootShift](Parser &p, const Token &c) -> NodePtr {
        auto r = p.make<RadicalNode>(c.span);
        const int savedUp = p.radicalUp, savedLeft = p.radicalLeft;
        p.radicalUp = 0;
        p.radicalLeft = 0;
        r->index = p.parseOptArg();
        takeRootShift(p, *r);
        p.radicalUp = savedUp;
        p.radicalLeft = savedLeft;
        r->radicand = p.parseArg(c);
        return r;
    };
    f["root"] = [takeRootShift](Parser &p, const Token &c) -> NodePtr {
        // \root n \of x
        std::vector<Token> idx;
        while (true) {
            Token t = p.ex().nextRaw();
            if (t.isEnd() || t.isCommand("of")) break;
            idx.push_back(t);
            if (idx.size() > 1000) break;
        }
        auto r = p.make<RadicalNode>(c.span);
        const int savedUp = p.radicalUp, savedLeft = p.radicalLeft;
        p.radicalUp = 0;
        p.radicalLeft = 0;
        r->index = p.parseTokensAsList(idx);
        takeRootShift(p, *r);
        p.radicalUp = savedUp;
        p.radicalLeft = savedLeft;
        r->radicand = p.parseArg(c);
        return r;
    };
    auto rootShift = [](Parser &p, const Token &c, bool up) -> NodePtr {
        int v = 0;
        if (auto s = p.parseStringArg(c)) v = static_cast<int>(std::strtol(s->c_str(), nullptr, 10));
        if (up) p.radicalUp += v;
        else p.radicalLeft += v;
        return nullptr;
    };
    f["uproot"] = [rootShift](Parser &p, const Token &c) { return rootShift(p, c, true); };
    f["leftroot"] = [rootShift](Parser &p, const Token &c) { return rootShift(p, c, false); };

    // ---- accents ----
    for (const AccentDef &a : kAccents) {
        f[a.name] = [a](Parser &p, const Token &c) -> NodePtr {
            auto n = p.make<AccentNode>(c.span);
            n->base = p.parseArg(c);
            n->accent = a.cp;
            n->stretchy = a.stretchy;
            n->under = a.under;
            n->attach = a.attach;
            return n;
        };
    }
    for (const BraceDef &b : kBraces) {
        // TeX: \overbrace = \mathop{\vbox{...}}\limits
        f[b.name] = [b](Parser &p, const Token &c) -> NodePtr {
            auto acc = p.make<AccentNode>(c.span);
            acc->base = p.parseArg(c);
            acc->accent = b.cp;
            acc->stretchy = true;
            acc->under = b.under;
            acc->attach = false;
            auto op = p.make<AtomNode>(c.span);
            op->cls = A::Op;
            op->displayLimits = true;
            op->body = std::move(acc);
            auto s = p.make<ScriptsNode>(c.span);
            s->base = std::move(op);
            s->limits = LimitsMode::Limits;
            // Scripts are attached by the caller; return a scripts node with
            // limits so that ^/_ that follow become limits.
            return s->base ? NodePtr(std::move(s)) : nullptr;
        };
    }
    f["overline"] = [](Parser &p, const Token &c) -> NodePtr {
        auto n = p.make<OverlineNode>(c.span);
        n->body = p.parseArg(c);
        return n;
    };
    f["underline"] = [](Parser &p, const Token &c) -> NodePtr {
        auto n = p.make<OverlineNode>(c.span);
        n->body = p.parseArg(c);
        n->under = true;
        return n;
    };

    // ---- delimiters ----
    f["left"] = [](Parser &p, const Token &c) -> NodePtr {
        auto lr = p.make<LeftRightNode>(c.span);
        lr->left = p.parseDelimiter(c).value_or(0);
        auto body = p.make<MathListNode>(c.span);
        while (true) {
            auto part = p.parseList(StopRight | (p.currentStops() & ~StopRight));
            for (auto &it : part->items) body->items.push_back(std::move(it));
            const Token &t = p.ex().peek();
            if (t.isCommand("middle")) {
                Token m = p.ex().next();
                auto mid = p.make<MiddleNode>(m.span);
                mid->delim = p.parseDelimiter(m).value_or(0);
                body->items.push_back(std::move(mid));
                continue;
            }
            if (t.isCommand("right")) {
                Token r = p.ex().next();
                lr->right = p.parseDelimiter(r).value_or(0);
            } else {
                p.diag(Diagnostic::Severity::Error, "Missing \\right", c.span);
                lr->right = 0;
            }
            break;
        }
        lr->body = std::move(body);
        return lr;
    };
    const std::pair<const char *, std::pair<int, A>> bigs[] = {
        {"big", {1, A::Ord}}, {"Big", {2, A::Ord}}, {"bigg", {3, A::Ord}}, {"Bigg", {4, A::Ord}},
        {"bigl", {1, A::Open}}, {"Bigl", {2, A::Open}}, {"biggl", {3, A::Open}}, {"Biggl", {4, A::Open}},
        {"bigr", {1, A::Close}}, {"Bigr", {2, A::Close}}, {"biggr", {3, A::Close}}, {"Biggr", {4, A::Close}},
        {"bigm", {1, A::Rel}}, {"Bigm", {2, A::Rel}}, {"biggm", {3, A::Rel}}, {"Biggm", {4, A::Rel}},
    };
    for (const auto &[name, sc] : bigs) {
        const int size = sc.first;
        const A cls = sc.second;
        f[name] = [size, cls](Parser &p, const Token &c) -> NodePtr {
            auto d = p.parseDelimiter(c);
            if (!d) return p.error(c, "Missing delimiter for \\" + c.name, "\\" + c.name);
            auto b = p.make<BigDelimNode>(c.span);
            b->delim = *d;
            b->size = size;
            b->cls = cls;
            return b;
        };
    }

    // ---- named operators ----
    const char *nolimitsOps[] = {"arccos", "arcsin", "arctan", "arg", "cos", "cosh", "cot", "coth", "csc",
                                 "deg", "dim", "exp", "hom", "ker", "lg", "ln", "log", "sec", "sin", "sinh",
                                 "tan", "tanh", "arccot", "arcsec", "arccsc", "sech", "csch", "Tr", "tr",
                                 "sgn", "rank", "erf"};
    for (const char *n : nolimitsOps) {
        if (std::string(n) == "Tr" || std::string(n) == "tr" || std::string(n) == "sgn" || std::string(n) == "rank"
            || std::string(n) == "erf" || std::string(n) == "sech" || std::string(n) == "csch"
            || std::string(n) == "arccot" || std::string(n) == "arcsec" || std::string(n) == "arccsc")
            continue;  // not in LaTeX/MathJax: leave undefined so the oracle agrees
        std::string text = n;
        f[n] = [text](Parser &p, const Token &c) { return namedOperator(p, c, text, false); };
    }
    const std::pair<const char *, const char *> limitOps[] = {
        {"det", "det"}, {"gcd", "gcd"}, {"inf", "inf"}, {"lim", "lim"}, {"liminf", "lim inf"},
        {"limsup", "lim sup"}, {"max", "max"}, {"min", "min"}, {"Pr", "Pr"}, {"sup", "sup"},
        {"injlim", "inj lim"}, {"projlim", "proj lim"},
    };
    for (const auto &[n, text] : limitOps) {
        std::string t = text;
        f[n] = [t](Parser &p, const Token &c) { return namedOperator(p, c, t, true); };
    }
    f["operatorname"] = [](Parser &p, const Token &c) -> NodePtr {
        bool star = false;
        if (p.ex().peekRaw().isChar('*')) {
            p.ex().nextRaw();
            star = true;
        }
        auto op = p.make<AtomNode>(c.span);
        op->cls = A::Op;
        op->displayLimits = star;
        op->body = argWithFont(p, c, MathVariant::Normal);
        if (!star) {
            // \operatorname is \mathop{...}\nolimits
            auto s = p.make<ScriptsNode>(c.span);
            s->base = std::move(op);
            s->limits = LimitsMode::NoLimits;
            return s;
        }
        return op;
    };

    // ---- explicit classes ----
    const std::pair<const char *, A> classes[] = {
        {"mathord", A::Ord}, {"mathop", A::Op}, {"mathbin", A::Bin}, {"mathrel", A::Rel},
        {"mathopen", A::Open}, {"mathclose", A::Close}, {"mathpunct", A::Punct}, {"mathinner", A::Inner},
    };
    for (const auto &[n, cls] : classes) {
        const A k = cls;
        f[n] = [k](Parser &p, const Token &c) -> NodePtr {
            auto a = p.make<AtomNode>(c.span);
            a->cls = k;
            a->body = p.parseArg(c);
            a->displayLimits = true;
            return a;
        };
    }

    // ---- fonts ----
    const std::pair<const char *, MathVariant> fonts[] = {
        {"mathrm", MathVariant::Normal}, {"mathup", MathVariant::Normal}, {"mathit", MathVariant::Italic},
        {"mathbf", MathVariant::Bold}, {"mathsf", MathVariant::SansSerif}, {"mathtt", MathVariant::Monospace},
        {"mathcal", MathVariant::Calligraphic}, {"mathscr", MathVariant::Script},
        {"mathfrak", MathVariant::Fraktur}, {"mathbb", MathVariant::DoubleStruck},
        {"mathbbm", MathVariant::DoubleStruck}, {"mathnormal", MathVariant::Default},
        {"mathbfit", MathVariant::BoldItalic}, {"mathsfit", MathVariant::SansSerifItalic},
        {"mathbfsf", MathVariant::SansSerifBold}, {"mathbffrak", MathVariant::BoldFraktur},
        {"mathbfscr", MathVariant::BoldScript}, {"mathbfcal", MathVariant::BoldScript},
    };
    for (const auto &[n, v] : fonts) {
        const MathVariant var = v;
        f[n] = [var](Parser &p, const Token &c) -> NodePtr {
            NodePtr arg = argWithFont(p, c, var);
            // A font command makes an Ord group even around a single symbol in
            // TeX only via braces; keep the argument as is (MathJax behaviour).
            return arg;
        };
    }
    f["boldsymbol"] = [](Parser &p, const Token &c) { return argWithFont(p, c, MathVariant::Default, true); };
    f["bm"] = f["boldsymbol"];
    f["pmb"] = f["boldsymbol"];
    // Old-style switches: affect the rest of the current group.
    const std::pair<const char *, MathVariant> switches[] = {
        {"rm", MathVariant::Normal}, {"bf", MathVariant::Bold}, {"it", MathVariant::Italic},
        {"sf", MathVariant::SansSerif}, {"tt", MathVariant::Monospace}, {"cal", MathVariant::Calligraphic},
        {"mit", MathVariant::Default}, {"frak", MathVariant::Fraktur}, {"Bbb", MathVariant::DoubleStruck},
    };
    for (const auto &[n, v] : switches) {
        if (std::string(n) == "Bbb") continue;  // macro
        const MathVariant var = v;
        f[n] = [var](Parser &p, const Token &c) -> NodePtr {
            p.font = var;
            p.boldsymbol = false;
            (void)c;
            auto l = p.make<MathListNode>(c.span);
            l->transparent = true;
            return l;
        };
    }

    // ---- text ----
    const std::pair<const char *, TextStyle> texts[] = {
        {"text", {}}, {"mbox", {}}, {"textrm", {}}, {"textnormal", {}}, {"textup", {}}, {"textmd", {}},
        {"textbf", {true, false, TextStyle::Family::Roman}}, {"textit", {false, true, TextStyle::Family::Roman}},
        {"textsl", {false, true, TextStyle::Family::Roman}}, {"emph", {false, true, TextStyle::Family::Roman}},
        {"textsf", {false, false, TextStyle::Family::Sans}}, {"texttt", {false, false, TextStyle::Family::Mono}},
        {"fbox", {}},
    };
    for (const auto &[n, st] : texts) {
        if (std::string(n) == "fbox") continue;
        const TextStyle style = st;
        f[n] = [style](Parser &p, const Token &c) { return p.parseTextArg(c, style); };
    }

    // ---- spacing ----
    f[","] = [](Parser &p, const Token &c) { return space(p, c, Dimen::mu(3)); };
    f[":"] = [](Parser &p, const Token &c) { return space(p, c, Dimen::mu(4)); };
    f[">"] = f[":"];
    f[";"] = [](Parser &p, const Token &c) { return space(p, c, Dimen::mu(5)); };
    f["!"] = [](Parser &p, const Token &c) { return space(p, c, Dimen::mu(-3)); };
    f[" "] = [](Parser &p, const Token &c) { return space(p, c, Dimen::em(0.333)); };
    f["quad"] = [](Parser &p, const Token &c) { return space(p, c, Dimen::em(1)); };
    f["qquad"] = [](Parser &p, const Token &c) { return space(p, c, Dimen::em(2)); };
    f["hspace"] = [](Parser &p, const Token &c) -> NodePtr {
        if (p.ex().peekRaw().isChar('*')) p.ex().nextRaw();
        auto d = p.parseDimenArg(c);
        return space(p, c, d.value_or(Dimen::em(0)));
    };
    f["mspace"] = f["hspace"];
    for (const char *n : {"kern", "mkern", "mskip", "hskip"}) {
        f[n] = [](Parser &p, const Token &c) -> NodePtr {
            auto d = p.readInlineDimen();
            if (!d) {
                p.diag(Diagnostic::Severity::Error, "Missing dimension for \\" + c.name, c.span);
                return nullptr;
            }
            if ((c.name == "mkern" || c.name == "mskip") && d->unit != Dimen::Unit::Mu)
                p.diag(Diagnostic::Severity::Warning, "\\" + c.name + " expects mu units", c.span);
            return space(p, c, *d);
        };
    }
    for (const char *n : {"relax", "nobreak", "allowbreak", "nonscript", "hfill", "hfil", "displaybreak",
                          "nolinebreak", "linebreak", "par", "protect", "limits@", "mathstrut@", "notag@",
                          "noindent", "unskip", "penalty@"}) {
        f[n] = [](Parser &p, const Token &c) -> NodePtr {
            if (c.name == "displaybreak" || c.name == "linebreak" || c.name == "nolinebreak") p.ex().readOptionalRaw();
            return nullptr;
        };
    }
    f["begingroup"] = [](Parser &p, const Token &c) -> NodePtr {
        // Semi-simple group: its content splices into the enclosing list.
        auto list = p.make<MathListNode>(c.span);
        unsigned stops = p.currentStops();
        while (true) {
            auto part = p.parseList(stops | StopEnd);
            for (auto &it : part->items) list->items.push_back(std::move(it));
            const Token &t = p.ex().peek();
            if (t.isCommand("endgroup")) {
                p.ex().next();
                break;
            }
            if (t.isCommand("end") && !(stops & StopEnd)) {
                Token e = p.ex().next();
                p.parseStringArg(e);
                p.diag(Diagnostic::Severity::Error, "Extra \\end", e.span);
                continue;
            }
            break;
        }
        list->transparent = true;
        return list;
    };
    f["endgroup"] = [](Parser &p, const Token &c) -> NodePtr {
        p.diag(Diagnostic::Severity::Error, "Extra \\endgroup", c.span);
        return nullptr;
    };

    // ---- styles ----
    const std::pair<const char *, StyleLevel> styles[] = {
        {"displaystyle", StyleLevel::Display}, {"textstyle", StyleLevel::Text},
        {"scriptstyle", StyleLevel::Script}, {"scriptscriptstyle", StyleLevel::ScriptScript},
    };
    for (const auto &[n, s] : styles) {
        const StyleLevel st = s;
        f[n] = [st](Parser &p, const Token &c) -> NodePtr {
            auto n = p.make<StyleChangeNode>(c.span);
            n->style = st;
            return n;
        };
    }
    // LaTeX's 10pt class sizes (MathJax uses the same names; \Tiny is MathJax-only).
    const std::pair<const char *, double> sizes[] = {
        {"tiny", 0.5}, {"Tiny", 0.6}, {"scriptsize", 0.7}, {"footnotesize", 0.8}, {"small", 0.9},
        {"normalsize", 1.0}, {"large", 1.2}, {"Large", 1.44}, {"LARGE", 1.728}, {"huge", 2.074}, {"Huge", 2.488},
    };
    for (const auto &[n, factor] : sizes) {
        const double k = factor;
        f[n] = [k](Parser &p, const Token &c) -> NodePtr {
            auto s = p.make<SizeNode>(c.span);
            s->factor = k;
            s->body = p.parseList(p.currentStops());
            return s;
        };
    }

    // ---- color ----
    f["color"] = [](Parser &p, const Token &c) -> NodePtr {
        auto col = p.parseColorArg(c);
        auto n = p.make<ColorNode>(c.span);
        n->color = col.value_or(Color{});
        n->transparent = true;
        n->body = p.parseList(p.currentStops());
        if (!col) {
            // Unknown color: render the content in the current color.
            n->color = Color{0, 0, 0, 0};
        }
        return n;
    };
    f["textcolor"] = [](Parser &p, const Token &c) -> NodePtr {
        auto col = p.parseColorArg(c);
        auto n = p.make<ColorNode>(c.span);
        n->color = col.value_or(Color{0, 0, 0, 0});
        n->body = listOf(p, p.parseArg(c));
        return n;
    };
    f["colorbox"] = [](Parser &p, const Token &c) -> NodePtr {
        auto col = p.parseColorArg(c);
        auto b = p.make<BoxedNode>(c.span);
        b->background = col;
        b->body = p.parseTextArg(c, {});
        return b;
    };
    f["fcolorbox"] = [](Parser &p, const Token &c) -> NodePtr {
        auto frame = p.parseColorArg(c);
        auto bg = p.parseColorArg(c);
        auto b = p.make<BoxedNode>(c.span);
        b->frame = frame;
        b->background = bg;
        b->body = p.parseTextArg(c, {});
        return b;
    };
    f["boxed"] = [](Parser &p, const Token &c) -> NodePtr {
        auto b = p.make<BoxedNode>(c.span);
        b->frameCurrentColor = true;
        // \boxed{x} = \fbox{$\displaystyle x$}
        auto inner = p.make<MathListNode>(c.span);
        auto st = p.make<StyleChangeNode>(c.span);
        st->style = StyleLevel::Display;
        inner->items.push_back(std::move(st));
        inner->items.push_back(p.parseArg(c));
        b->body = std::move(inner);
        return b;
    };
    f["fbox"] = [](Parser &p, const Token &c) -> NodePtr {
        auto b = p.make<BoxedNode>(c.span);
        b->frameCurrentColor = true;
        b->body = p.parseTextArg(c, {});
        return b;
    };
    f["framebox"] = f["fbox"];

    // ---- phantoms, smash, laps ----
    f["phantom"] = [](Parser &p, const Token &c) -> NodePtr {
        auto n = p.make<PhantomNode>(c.span);
        n->body = p.parseArg(c);
        return n;
    };
    f["hphantom"] = [](Parser &p, const Token &c) -> NodePtr {
        auto n = p.make<PhantomNode>(c.span);
        n->body = p.parseArg(c);
        n->keepHeight = false;
        return n;
    };
    f["vphantom"] = [](Parser &p, const Token &c) -> NodePtr {
        auto n = p.make<PhantomNode>(c.span);
        n->body = p.parseArg(c);
        n->keepWidth = false;
        return n;
    };
    f["smash"] = [](Parser &p, const Token &c) -> NodePtr {
        auto n = p.make<SmashNode>(c.span);
        auto opt = p.parseOptStringArg();
        if (opt == "t") n->bottom = false;
        else if (opt == "b") n->top = false;
        n->body = p.parseArg(c);
        return n;
    };
    const std::pair<const char *, int> laps[] = {
        {"mathllap", -1}, {"mathrlap", 1}, {"mathclap", 0}, {"llap", -1}, {"rlap", 1}, {"clap", 0},
    };
    for (const auto &[n, a] : laps) {
        const int align = a;
        const bool text = n[0] != 'm';
        f[n] = [align, text](Parser &p, const Token &c) -> NodePtr {
            auto l = p.make<LapNode>(c.span);
            l->align = align;
            l->body = text ? p.parseTextArg(c, {}) : p.parseArg(c);
            return l;
        };
    }

    // ---- cancel ----
    const std::pair<const char *, CancelNode::Type> cancels[] = {
        {"cancel", CancelNode::Type::Up}, {"bcancel", CancelNode::Type::Down}, {"xcancel", CancelNode::Type::Cross},
    };
    for (const auto &[n, t] : cancels) {
        const CancelNode::Type type = t;
        f[n] = [type](Parser &p, const Token &c) -> NodePtr {
            auto k = p.make<CancelNode>(c.span);
            k->type = type;
            k->body = p.parseArg(c);
            return k;
        };
    }
    f["cancelto"] = [](Parser &p, const Token &c) -> NodePtr {
        auto k = p.make<CancelNode>(c.span);
        k->type = CancelNode::Type::To;
        k->to = p.parseArg(c);
        k->body = p.parseArg(c);
        return k;
    };

    // mathtools \cramped[style]{math}: the body is the cramped current style
    // (or the style named in the optional argument).
    f["cramped"] = [](Parser &p, const Token &c) -> NodePtr {
        const auto opt = p.parseOptStringArg();
        NodePtr body = p.parseArg(c);
        std::unique_ptr<MathListNode> list;
        if (body && body->kind == NodeKind::MathList) list.reset(static_cast<MathListNode *>(body.release()));
        else {
            list = p.make<MathListNode>(c.span);
            if (body) list->items.push_back(std::move(body));
        }
        list->cramped = true;
        if (opt && !opt->empty()) {
            StyleLevel st = StyleLevel::Text;
            if (*opt == "displaystyle" || *opt == "display") st = StyleLevel::Display;
            else if (*opt == "scriptstyle" || *opt == "script") st = StyleLevel::Script;
            else if (*opt == "scriptscriptstyle") st = StyleLevel::ScriptScript;
            auto sc = p.make<StyleChangeNode>(c.span);
            sc->style = st;
            list->items.insert(list->items.begin(), std::move(sc));
        }
        return list;
    };
    f["mathmakebox"] = [](Parser &p, const Token &c) -> NodePtr {
        auto box = p.make<MakeBoxNode>(c.span);
        if (auto w = p.parseOptStringArg()) {
            std::vector<Token> toks = tokenize("{" + *w + "}");
            p.ex().pushTokens(toks);
            box->width = p.parseDimenArg(c);
            if (auto pos = p.parseOptStringArg(); pos && !pos->empty()) {
                if ((*pos)[0] == 'l') box->align = -1;
                else if ((*pos)[0] == 'r') box->align = 1;
            }
        }
        box->body = p.parseArg(c);
        return box;
    };
    auto split = [](Parser &p, const Token &c, StyleLevel st) -> NodePtr {
        auto fr = p.make<FractionNode>(c.span);
        fr->style = st;
        fr->thickness = Dimen::em(0);
        fr->numAlign = -1;
        fr->denAlign = 1;
        auto num = p.make<MathListNode>(c.span);
        auto den = p.make<MathListNode>(c.span);
        if (st == StyleLevel::Text) {
            // \splitfrac forces \textstyle in both parts (genfrac style 1
            // would otherwise script the numerator).
            auto sn = p.make<StyleChangeNode>(c.span);
            sn->style = StyleLevel::Text;
            auto sd = p.make<StyleChangeNode>(c.span);
            sd->style = StyleLevel::Text;
            num->items.push_back(std::move(sn));
            den->items.push_back(std::move(sd));
        }
        num->items.push_back(p.parseArg(c));
        auto quad = p.make<SpaceNode>(c.span);
        quad->width = Dimen::em(1);
        num->items.push_back(std::move(quad));
        auto quad2 = p.make<SpaceNode>(c.span);
        quad2->width = Dimen::em(1);
        den->items.push_back(std::move(quad2));
        // \mathstrut = \vphantom{(}
        auto ph = p.make<PhantomNode>(c.span);
        auto paren = p.make<SymbolNode>(c.span);
        paren->cp = '(';
        paren->cls = AtomClass::Open;
        ph->body = std::move(paren);
        ph->keepWidth = false;
        den->items.push_back(std::move(ph));
        den->items.push_back(p.parseArg(c));
        fr->num = std::move(num);
        fr->den = std::move(den);
        fr->cls = AtomClass::Inner;
        return fr;
    };
    f["splitfrac"] = [split](Parser &p, const Token &c) { return split(p, c, StyleLevel::Text); };
    f["splitdfrac"] = [split](Parser &p, const Token &c) { return split(p, c, StyleLevel::Display); };
    f["adjustlimits"] = [](Parser &p, const Token &c) -> NodePtr {
        auto n = p.make<AdjustLimitsNode>(c.span);
        p.ex().skipSpaces();
        n->op1 = p.parseNucleus();
        p.ex().skipSpaces();
        if (p.ex().peek().isChar(Cat::Superscript) || p.ex().peek().isChar(Cat::Subscript)) {
            n->sup1 = p.ex().next().isChar(Cat::Superscript);
            n->lim1 = p.parseArg(c);
        }
        // A space here is not an empty nucleus; \lim and \sup are often
        // written with a space between them.
        p.ex().skipSpaces();
        n->op2 = p.parseNucleus();
        p.ex().skipSpaces();
        if (p.ex().peek().isChar(Cat::Superscript) || p.ex().peek().isChar(Cat::Subscript)) {
            n->sup2 = p.ex().next().isChar(Cat::Superscript);
            n->lim2 = p.parseArg(c);
        }
        if (!n->op1 || !n->op2) return p.error(c, "\\adjustlimits needs two operators", "\\adjustlimits");
        return n;
    };

    // ---- rules ----
    f["rule"] = [](Parser &p, const Token &c) -> NodePtr {
        auto r = p.make<RuleNode>(c.span);
        if (auto raise = p.parseOptStringArg()) {
            std::vector<Token> toks = tokenize("{" + *raise + "}");
            p.ex().pushTokens(toks);
            r->raise = p.parseDimenArg(c).value_or(Dimen::em(0));
        }
        r->width = p.parseDimenArg(c).value_or(Dimen::em(0));
        r->height = p.parseDimenArg(c).value_or(Dimen::em(0));
        return r;
    };

    // ---- \not ----
    f["not"] = [](Parser &p, const Token &c) -> NodePtr {
        p.ex().skipSpaces();
        const Token &t = p.ex().peek();
        if (t.isEnd() || t.isChar(Cat::EndGroup)) return p.error(c, "Missing argument for \\not", "\\not");
        NodePtr n = p.parseNucleus();
        if (!n) return p.error(c, "Missing argument for \\not", "\\not");
        if (auto *s = n->as<SymbolNode>()) {
            if (char32_t neg = negatedOf(s->cp)) {
                s->cp = neg;
                return n;
            }
        }
        auto k = p.make<NotNode>(c.span);
        k->body = std::move(n);
        return k;
    };

    // ---- \mathchoice ----
    f["mathchoice"] = [](Parser &p, const Token &c) -> NodePtr {
        auto ch = p.make<ChoiceNode>(c.span);
        ch->display = p.parseArg(c);
        ch->text = p.parseArg(c);
        ch->script = p.parseArg(c);
        ch->scriptScript = p.parseArg(c);
        return ch;
    };

    // ---- stacking ----
    auto stack = [](Parser &p, const Token &c, bool over, bool rel) -> NodePtr {
        NodePtr top = p.parseArg(c);
        NodePtr base = p.parseArg(c);
        auto op = p.make<AtomNode>(c.span);
        // amsmath \binrel@: the result takes the class of the base if it is
        // a Bin or Rel; otherwise Ord (as a \mathop with limits).
        A cls = base->atomClass();
        if (auto *l = base->as<MathListNode>(); l && l->items.size() == 1) cls = l->items[0]->atomClass();
        op->cls = A::Op;
        op->displayLimits = true;
        op->body = std::move(base);
        auto s = p.make<ScriptsNode>(c.span);
        s->limits = LimitsMode::Limits;
        (over ? s->sup : s->sub) = std::move(top);
        if (rel) cls = A::Rel;
        if (cls == A::Bin || cls == A::Rel) {
            s->base = std::move(op);
            auto wrap = p.make<AtomNode>(c.span);
            wrap->cls = cls;
            wrap->body = std::move(s);
            return wrap;
        }
        s->base = std::move(op);
        auto wrap = p.make<AtomNode>(c.span);
        wrap->cls = A::Ord;
        wrap->body = std::move(s);
        return wrap;
    };
    f["overset"] = [stack](Parser &p, const Token &c) { return stack(p, c, true, false); };
    f["underset"] = [stack](Parser &p, const Token &c) { return stack(p, c, false, false); };
    f["stackrel"] = [stack](Parser &p, const Token &c) { return stack(p, c, true, true); };
    f["overunderset"] = [](Parser &p, const Token &c) -> NodePtr {
        NodePtr over = p.parseArg(c);
        NodePtr under = p.parseArg(c);
        NodePtr base = p.parseArg(c);
        auto op = p.make<AtomNode>(c.span);
        op->cls = A::Op;
        op->body = std::move(base);
        auto s = p.make<ScriptsNode>(c.span);
        s->base = std::move(op);
        s->sup = std::move(over);
        s->sub = std::move(under);
        s->limits = LimitsMode::Limits;
        auto wrap = p.make<AtomNode>(c.span);
        wrap->cls = A::Ord;
        wrap->body = std::move(s);
        return wrap;
    };
    f["sideset"] = [](Parser &p, const Token &c) -> NodePtr {
        // \sideset{_a^b}{_c^d}\sum : parse both arguments as script lists.
        auto readScripts = [&](NodePtr &sup, NodePtr &sub) {
            NodeList tmp;
            auto list = p.parseArgList(c);
            for (auto &it : list->items) {
                if (auto *s = it->as<ScriptsNode>(); s && !s->base) {
                    if (s->sup) sup = std::move(s->sup);
                    if (s->sub) sub = std::move(s->sub);
                }
            }
        };
        NodePtr preSup, preSub, sup, sub;
        readScripts(preSup, preSub);
        readScripts(sup, sub);
        NodePtr base = p.parseArg(c);
        auto s = p.make<ScriptsNode>(c.span);
        s->base = std::move(base);
        s->preSup = std::move(preSup);
        s->preSub = std::move(preSub);
        s->sup = std::move(sup);
        s->sub = std::move(sub);
        s->limits = LimitsMode::NoLimits;
        // Scripts that follow (\sideset{}{}\sum_{i}) become limits; the parser
        // attaches them to a new Scripts around this node.
        auto op = p.make<AtomNode>(c.span);
        op->cls = A::Op;
        op->body = std::move(s);
        op->displayLimits = true;
        // amsmath's \sideset begins with an empty Ord box, which gives a thin
        // space before the operator even at the start of a formula. The
        // scripts that follow attach to the operator, so return a transparent
        // pair whose last item is the operator.
        auto pair = p.make<MathListNode>(c.span);
        pair->transparent = true;
        pair->items.push_back(p.make<MathListNode>(c.span));
        pair->items.push_back(std::move(op));
        return pair;
    };
    f["prescript"] = [](Parser &p, const Token &c) -> NodePtr {
        NodePtr sup = p.parseArg(c);
        NodePtr sub = p.parseArg(c);
        NodePtr base = p.parseArg(c);
        auto s = p.make<ScriptsNode>(c.span);
        s->base = std::move(base);
        s->preSup = std::move(sup);
        s->preSub = std::move(sub);
        return s;
    };

    for (const ExtArrowDef &a : kExtArrows) {
        f[a.name] = [a](Parser &p, const Token &c) -> NodePtr {
            auto n = p.make<ExtArrowNode>(c.span);
            n->arrow = a.cp;
            n->build = a.build;
            n->padLeftMu = a.padL;
            n->padRightMu = a.padR;
            n->spacesBefore = a.spB;
            n->spacesAfter = a.spA;
            n->under = p.parseOptArg();
            n->over = p.parseArg(c);
            return n;
        };
    }

    // ---- tags and references ----
    f["tag"] = [](Parser &p, const Token &c) -> NodePtr {
        bool star = false;
        if (p.ex().peekRaw().isChar('*')) {
            p.ex().nextRaw();
            star = true;
        }
        NodePtr body = p.parseTextArg(c, {});
        std::string plain;
        for (const auto &it : body->as<TextNode>()->items)
            if (auto *r = it->as<TextRunNode>()) plain += r->text;
        (p.currentRow ? p.currentRow->tagText : p.topTagText) = plain;
        if (!star) {
            auto *t = body->as<TextNode>();
            auto open = p.make<TextRunNode>(c.span);
            open->text = "(";
            auto close = p.make<TextRunNode>(c.span);
            close->text = ")";
            t->items.insert(t->items.begin(), std::move(open));
            t->items.push_back(std::move(close));
        }
        NodePtr &slot = p.currentRow ? p.currentRow->tag : p.topTag;
        if (slot) p.diag(Diagnostic::Severity::Error, "Multiple \\tag", c.span);
        else slot = std::move(body);
        return nullptr;
    };
    f["label"] = [](Parser &p, const Token &c) -> NodePtr {
        auto name = p.parseStringArg(c);
        if (name) (p.currentRow ? p.currentRow->label : p.topLabel) = *name;
        return nullptr;
    };
    f["notag"] = [](Parser &p, const Token &) -> NodePtr {
        if (p.currentRow) p.currentRow->noTag = true;
        else p.topNoTag = true;
        return nullptr;
    };
    f["nonumber"] = f["notag"];
    auto ref = [](Parser &p, const Token &c, bool paren) -> NodePtr {
        auto name = p.parseStringArg(c);
        auto t = p.make<TextNode>(c.span);
        auto run = p.make<TextRunNode>(c.span);
        // MathJax shows "???" for unknown labels.
        std::optional<std::string> resolved;
        if (name && p.options().resolveLabel) resolved = p.options().resolveLabel(*name);
        if (!resolved) p.diag(Diagnostic::Severity::Warning, "Unresolved reference '" + name.value_or("") + "'", c.span);
        const std::string text = resolved.value_or("???");
        run->text = paren ? "(" + text + ")" : text;
        t->items.push_back(std::move(run));
        return t;
    };
    f["eqref"] = [ref](Parser &p, const Token &c) { return ref(p, c, true); };
    f["ref"] = [ref](Parser &p, const Token &c) { return ref(p, c, false); };

    // ---- environments ----
    f["begin"] = [](Parser &p, const Token &c) -> NodePtr {
        auto name = p.parseStringArg(c);
        if (!name) return p.error(c, "Missing environment name", "\\begin");
        return parseEnvironment(p, c, *name);
    };
    f["substack"] = [](Parser &p, const Token &c) -> NodePtr {
        // \substack{a\\b} = \begin{subarray}{c}a\\b\end{subarray}
        auto raw = p.ex().readArgumentRaw();
        if (!raw) return p.error(c, "Missing argument for \\substack", "\\substack");
        std::vector<Token> toks = tokenize("\\begin{subarray}{c}");
        toks.insert(toks.end(), raw->begin(), raw->end());
        auto tail = tokenize("\\end{subarray}");
        toks.insert(toks.end(), tail.begin(), tail.end());
        for (Token &t : toks) t.span = c.span;
        return p.parseTokensAsList(toks);
    };
    f["hline"] = [](Parser &p, const Token &c) { return p.error(c, "Misplaced \\hline", "\\hline"); };
    f["hdashline"] = [](Parser &p, const Token &c) { return p.error(c, "Misplaced \\hdashline", "\\hdashline"); };

    // ---- dots ----
    f["dots"] = [](Parser &p, const Token &c) -> NodePtr {
        // amsmath: \cdots before binary operators/relations, \ldots otherwise.
        p.ex().skipSpaces();
        const Token &t = p.ex().peek();
        bool centered = false;
        if (t.isChar(Cat::Other) || t.isChar(Cat::Letter)) {
            AtomClass k = mathCharInfo(t.cp).cls;
            centered = k == A::Bin || k == A::Rel;
        } else if (t.isCommand()) {
            if (const SymbolInfo *s = findMathSymbol(t.name)) centered = s->cls == A::Bin || s->cls == A::Rel || s->cls == A::Op;
        }
        SymbolInfo info{static_cast<char32_t>(centered ? 0x22EF : 0x2026), A::Inner};
        return p.makeSymbol(info, c, c.name);
    };

    // ---- misc ----
    f["unicode"] = [](Parser &p, const Token &c) -> NodePtr {
        auto s = p.parseStringArg(c);
        unsigned long v = 0;
        if (s && !s->empty()) {
            const char *str = s->c_str();
            v = (str[0] == 'x' || str[0] == 'X') ? std::strtoul(str + 1, nullptr, 16) : std::strtoul(str, nullptr, 10);
        }
        if (v == 0 || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) return p.error(c, "Bad \\unicode argument", "\\unicode");
        return p.makeSymbol(mathCharInfo(static_cast<char32_t>(v)), c);
    };
    addSymbolAlias(f, "|", 0x2016, A::Ord);
    addSymbolAlias(f, "lbrace", '{', A::Open);
    addSymbolAlias(f, "rbrace", '}', A::Close);

    // ---- braket ----
    auto braket = [](Parser &p, const Token &c, const char *open, const char *close, bool big, size_t splits,
                     const char *barReplacement, const char *pad = "") -> NodePtr {
        auto raw = p.ex().readArgumentRaw();
        if (!raw) return p.error(c, "Missing argument for \\" + c.name, "\\" + c.name);
        auto parts = splitBars(*raw, splits);
        std::string pre = (big ? std::string("\\left") + open : std::string("\\mathopen{") + open + "}") + pad;
        // braket.sty wraps the small forms in \mathinner.
        std::vector<Token> toks = tokenize((big ? std::string("{") : std::string("\\mathinner{")) + pre);
        for (size_t i = 0; i < parts.size(); ++i) {
            if (i > 0) {
                auto bar = tokenize(barReplacement);
                toks.insert(toks.end(), bar.begin(), bar.end());
            }
            toks.insert(toks.end(), parts[i].begin(), parts[i].end());
        }
        auto post = tokenize(std::string(pad) + (big ? std::string("\\right") + close + "}" : std::string("\\mathclose{") + close + "}}"));
        toks.insert(toks.end(), post.begin(), post.end());
        for (Token &t : toks)
            if (t.span.begin == 0 && t.span.end == 0) t.span = c.span;
        p.ex().pushTokens(toks);
        return p.parseNucleus();
    };
    f["bra"] = [braket](Parser &p, const Token &c) { return braket(p, c, "\\langle", "\\vert", false, 0, ""); };
    f["ket"] = [braket](Parser &p, const Token &c) { return braket(p, c, "\\vert", "\\rangle", false, 0, ""); };
    f["braket"] = [braket](Parser &p, const Token &c) { return braket(p, c, "\\langle", "\\rangle", false, 0, ""); };
    f["Bra"] = [braket](Parser &p, const Token &c) { return braket(p, c, "\\langle", "\\vert", true, 0, ""); };
    f["Ket"] = [braket](Parser &p, const Token &c) { return braket(p, c, "\\vert", "\\rangle", true, 0, ""); };
    f["Braket"] = [braket](Parser &p, const Token &c) { return braket(p, c, "\\langle", "\\rangle", true, 100, "\\,\\middle\\vert\\,"); };
    f["set"] = [braket](Parser &p, const Token &c) { return braket(p, c, "\\{\\,", "\\,\\}", false, 1, "\\mid "); };
    f["Set"] = [braket](Parser &p, const Token &c) { return braket(p, c, "\\{", "\\}", true, 1, "\\;\\middle\\vert\\;", "\\:"); };

    // mhchem reaction arrows are 2em \arrowfill constructions, not the long
    // Unicode arrow. \mharrow{->}[below]{above} is what \ce expands to.
    f["mharrow"] = [](Parser &p, const Token &c) -> NodePtr {
        const std::string kind = p.parseStringArg(c).value_or("->");
        auto n = p.make<ExtArrowNode>(c.span);
        n->minWidthEm = 2;
        n->padLeftMu = 5;
        n->padRightMu = 9;
        if (kind == "<-") {
            n->arrow = 0x2190;
            n->padLeftMu = 9;
            n->padRightMu = 5;
        } else if (kind == "<->") {
            n->arrow = 0x2194;
            n->build = ExtArrowBuild::Both;
            n->padLeftMu = 9;
            n->padRightMu = 5;
        } else if (kind == "<=>" || kind == "<=>>") {
            n->arrow = 0x21CC;
            n->build = ExtArrowBuild::Harpoons;
        } else if (kind == "<<=>") {
            n->arrow = 0x21CB;
            n->build = ExtArrowBuild::Harpoons;
            n->padLeftMu = 9;
            n->padRightMu = 5;
        } else {
            n->arrow = 0x2192;
        }
        n->under = p.parseOptArg();
        n->over = p.parseArg(c);
        return n;
    };
    auto chem = [](Parser &p, const Token &c, bool pu) -> NodePtr {
        auto raw = p.ex().readArgumentRaw();
        std::string arg;
        if (raw)
            for (const Token &t : *raw) arg += t.text();
        const std::string tex = mhchemToTex(arg, pu);
        std::vector<Token> toks = tokenize(tex);
        for (Token &t : toks)
            if (t.span.begin == 0 && t.span.end == 0) t.span = c.span;
        p.ex().pushTokens(toks);
        return p.parseNucleus();
    };
    f["ce"] = [chem](Parser &p, const Token &c) { return chem(p, c, false); };
    f["pu"] = [chem](Parser &p, const Token &c) { return chem(p, c, true); };

    return f;
}

}  // namespace

const std::unordered_map<std::string, Handler> &mathFunctions()
{
    static const Fn table = buildFunctions();
    return table;
}

}  // namespace mathset::tex
