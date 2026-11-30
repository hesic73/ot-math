// \begin{...} environments: array, matrices, cases, AMS alignments.
#include "parser_impl.h"

#include <cstdlib>

namespace mathset::tex {

struct EnvSpec {
    enum class Kind : uint8_t { Array, Matrix, Cases, Align, Gather, Multline, Equation, Subarray, Eqnarray, Cd };
    Kind kind;
    char32_t left = 0, right = 0;
    StyleLevel style = StyleLevel::Text;
    bool display = false;      ///< top-level display environment (can carry row tags)
    bool optionalAlign = false;  ///< matrix*-style [l|c|r] argument
    bool takesPos = false;     ///< [t|c|b] argument
    bool takesCount = false;   ///< alignedat{n}
};

namespace {

using K = EnvSpec::Kind;
using S = StyleLevel;

const std::unordered_map<std::string, EnvSpec> &envTable()
{
    static const std::unordered_map<std::string, EnvSpec> t = [] {
        std::unordered_map<std::string, EnvSpec> m;
        m["array"] = {K::Array, 0, 0, S::Text, false, false, true};
        m["darray"] = {K::Array, 0, 0, S::Display, false, false, true};
        m["subarray"] = {K::Subarray, 0, 0, S::Script};
        m["matrix"] = {K::Matrix};
        m["pmatrix"] = {K::Matrix, '(', ')'};
        m["bmatrix"] = {K::Matrix, '[', ']'};
        m["Bmatrix"] = {K::Matrix, '{', '}'};
        m["vmatrix"] = {K::Matrix, '|', '|'};
        m["Vmatrix"] = {K::Matrix, 0x2016, 0x2016};
        for (const char *n : {"matrix*", "pmatrix*", "bmatrix*", "Bmatrix*", "vmatrix*", "Vmatrix*"}) {
            std::string base(n);
            base.pop_back();
            EnvSpec e = m[base];
            e.optionalAlign = true;
            m[n] = e;
        }
        m["smallmatrix"] = {K::Matrix, 0, 0, S::Script};
        m["psmallmatrix"] = {K::Matrix, '(', ')', S::Script};
        m["bsmallmatrix"] = {K::Matrix, '[', ']', S::Script};
        m["cases"] = {K::Cases, '{', 0, S::Text};
        m["dcases"] = {K::Cases, '{', 0, S::Display};
        m["rcases"] = {K::Cases, 0, '}', S::Text};
        m["drcases"] = {K::Cases, 0, '}', S::Display};
        m["cases*"] = {K::Cases, '{', 0, S::Text};
        m["dcases*"] = {K::Cases, '{', 0, S::Display};
        m["rcases*"] = {K::Cases, 0, '}', S::Text};
        m["drcases*"] = {K::Cases, 0, '}', S::Display};
        m["aligned"] = {K::Align, 0, 0, S::Display, false, false, true};
        m["alignedat"] = {K::Align, 0, 0, S::Display, false, false, true, true};
        m["split"] = {K::Align, 0, 0, S::Display};
        m["gathered"] = {K::Gather, 0, 0, S::Display, false, false, true};
        for (const char *n : {"align", "align*", "flalign", "flalign*", "xalignat", "xalignat*"})
            m[n] = {K::Align, 0, 0, S::Display, true};
        m["alignat"] = {K::Align, 0, 0, S::Display, true, false, false, true};
        m["alignat*"] = m["alignat"];
        m["gather"] = {K::Gather, 0, 0, S::Display, true};
        m["gather*"] = m["gather"];
        m["multline"] = {K::Multline, 0, 0, S::Display, true};
        m["multline*"] = m["multline"];
        // Inner multline. Optional [t|c|b] and [width] are read below.
        m["multlined"] = {K::Multline, 0, 0, S::Display, false, false, true};
        m["equation"] = {K::Equation, 0, 0, S::Display, true};
        m["equation*"] = m["equation"];
        m["eqnarray"] = {K::Eqnarray, 0, 0, S::Display, true};
        m["eqnarray*"] = m["eqnarray"];
        m["CD"] = {K::Cd, 0, 0, S::Display};
        return m;
    }();
    return t;
}

/// array.sty sets \baselineskip and \lineskip to 0 inside \@array, so rows
/// abut. The \arraystretch strut is the only vertical padding. A text-style
/// fraction is taller than the strut and the rows still touch; that is what
/// LuaLaTeX measures (a 1pt \lineskip would make the matrix ~0.1em too tall).
void arrayZeroSkip(ArrayNode &arr)
{
    arr.lineGlue = true;
    arr.baselineSkip = 0;
    arr.lineSkip = 0;
    arr.lineSkipLimit = 0;
}

/// amsmath \spread@equation is \openup\jot. In a 10pt document that is
/// \baselineskip 15pt, \lineskip 4pt, \lineskiplimit 3pt. Short rows keep a
/// 3pt gap (the baselineskip remainder). Rows taller than that take
/// \lineskip, so a display fraction is 1pt further from the row above than
/// a flat \jot would put it.
void openupJot(ArrayNode &arr)
{
    arr.lineGlue = true;
    arr.baselineSkip = 1.5;
    arr.lineSkip = 0.4;
    arr.lineSkipLimit = 0.3;
}

NodePtr parenTag(Parser &p, const std::string &num, SourceSpan span)
{
    auto t = p.make<TextNode>(span);
    auto run = p.make<TextRunNode>(span);
    run->text = "(" + num + ")";
    t->items.push_back(std::move(run));
    return t;
}

/// Assigns one automatic number to a row that has neither \tag nor \notag.
void numberRow(Parser &p, ArrayRow &row, SourceSpan span)
{
    if (row.noTag || row.tag) return;
    const int n = p.takeEquationNumber();
    if (n <= 0) return;
    row.tagText = std::to_string(n);
    row.tag = parenTag(p, row.tagText, span);
}

bool parseColumnSpec(Parser &p, const Token &cmd, const std::vector<Token> &toks, ArrayNode &arr)
{
    int pendingRules = 0;
    bool pendingDashed = false;
    std::shared_ptr<const MathListNode> pendingMaterial;
    bool pendingKeep = false;
    size_t guard = 0;
    std::vector<Token> work(toks.rbegin(), toks.rend());  // stack
    auto popGroup = [&]() -> std::vector<Token> {
        std::vector<Token> g;
        while (!work.empty() && work.back().isChar(Cat::Space)) work.pop_back();
        if (work.empty()) return g;
        Token t = work.back();
        work.pop_back();
        if (!t.isChar(Cat::BeginGroup)) return {t};
        int depth = 1;
        while (!work.empty()) {
            Token x = work.back();
            work.pop_back();
            if (x.isChar(Cat::BeginGroup)) ++depth;
            if (x.isChar(Cat::EndGroup) && --depth == 0) break;
            g.push_back(x);
        }
        return g;
    };
    while (!work.empty()) {
        if (++guard > 5000 || arr.columns.size() > 1000) {
            p.diag(Diagnostic::Severity::Error, "Column specification is too long", cmd.span);
            return false;
        }
        Token t = work.back();
        work.pop_back();
        if (t.isChar(Cat::Space)) continue;
        if (t.type == Token::Type::Char && (t.cp == 'l' || t.cp == 'c' || t.cp == 'r' || t.cp == 'p' || t.cp == 'm'
                                            || t.cp == 'b' || t.cp == 'X')) {
            ColumnSpec col;
            col.align = t.cp == 'c' ? ColumnSpec::Align::Center
                      : t.cp == 'r' ? ColumnSpec::Align::Right
                                    : ColumnSpec::Align::Left;
            if (t.cp == 'p' || t.cp == 'm' || t.cp == 'b') popGroup();
            col.rulesBefore = pendingRules;
            col.dashedBefore = pendingDashed;
            col.before = std::move(pendingMaterial);
            col.beforeKeepsSpace = pendingKeep;
            pendingMaterial.reset();
            pendingKeep = false;
            pendingRules = 0;
            pendingDashed = false;
            arr.columns.push_back(col);
            continue;
        }
        if (t.isChar('|')) {
            ++pendingRules;
            continue;
        }
        if (t.isChar(':')) {
            ++pendingRules;
            pendingDashed = true;
            continue;
        }
        if (t.isChar('@') || t.isChar('!')) {
            auto material = popGroup();
            std::shared_ptr<MathListNode> list(p.parseTokensAsList(material).release());
            if (pendingMaterial) {
                // Two consecutive @{}: concatenate.
                auto merged = std::make_shared<MathListNode>();
                merged->transparent = false;
                // Keep both by wrapping (nodes are immutable here).
                auto a = std::const_pointer_cast<MathListNode>(pendingMaterial);
                for (auto &it : a->items) merged->items.push_back(std::move(it));
                for (auto &it : list->items) merged->items.push_back(std::move(it));
                list = merged;
            }
            pendingMaterial = list;
            pendingKeep = t.isChar('!');
            continue;
        }
        if (t.isChar('>') || t.isChar('<')) {
            popGroup();
            continue;
        }
        if (t.isChar('*')) {
            auto countToks = popGroup();
            auto body = popGroup();
            std::string n;
            for (const Token &c : countToks) n += c.text();
            long count = std::strtol(n.c_str(), nullptr, 10);
            if (count < 0 || count > 200) {
                p.diag(Diagnostic::Severity::Error, "Bad repeat count in column specification", cmd.span);
                return false;
            }
            for (long i = 0; i < count; ++i)
                for (auto it = body.rbegin(); it != body.rend(); ++it) work.push_back(*it);
            if (work.size() > 20000) {
                p.diag(Diagnostic::Severity::Error, "Column specification is too long", cmd.span);
                return false;
            }
            continue;
        }
        p.diag(Diagnostic::Severity::Error, "Illegal character '" + t.text() + "' in column specification", t.span);
    }
    arr.rulesAfterLast = pendingRules;
    arr.afterLast = std::move(pendingMaterial);
    arr.afterLastKeepsSpace = pendingKeep;
    return true;
}

}  // namespace

const EnvSpec *findEnvironment(const std::string &name)
{
    auto it = envTable().find(name);
    return it == envTable().end() ? nullptr : &it->second;
}

static void consumeHlines(Parser &p, ArrayRow &row)
{
    while (true) {
        p.ex().skipSpaces();
        const Token &t = p.ex().peek();
        if (t.isCommand("hline")) {
            p.ex().next();
            ++row.linesAbove;
            continue;
        }
        if (t.isCommand("hdashline")) {
            p.ex().next();
            ++row.linesAbove;
            row.dashedAbove = true;
            continue;
        }
        if (t.isCommand("cline") || t.isCommand("cmidrule")) {
            Token c = p.ex().next();
            p.parseOptStringArg();
            p.parseStringArg(c);
            continue;
        }
        if (t.isCommand("toprule") || t.isCommand("midrule") || t.isCommand("bottomrule")) {
            p.ex().next();
            ++row.linesAbove;
            continue;
        }
        break;
    }
}

static bool isCdDirection(char32_t cp)
{
    switch (cp) {
    case '>': case '<': case 'V': case 'A': case '=': case '|': case '.': case '(': case ')': return true;
    default: return false;
    }
}

static std::vector<Token> readCdLabel(Parser &p, char32_t dir)
{
    std::vector<Token> toks;
    int depth = 0;
    while (true) {
        const Token &t = p.ex().peek();
        if (t.isEnd()) break;
        if (depth == 0 && t.isChar(dir)) {
            p.ex().next();
            break;
        }
        Token x = p.ex().next();
        if (x.isChar(Cat::BeginGroup)) ++depth;
        if (x.isChar(Cat::EndGroup) && depth > 0) --depth;
        toks.push_back(std::move(x));
        if (toks.size() > 4000) break;
    }
    return toks;
}

static NodePtr cdScriptLabel(Parser &p, std::vector<Token> toks, SourceSpan span)
{
    if (toks.empty()) return nullptr;
    auto list = p.parseTokensAsList(toks);
    auto sc = p.make<StyleChangeNode>(span);
    sc->style = StyleLevel::Script;
    list->items.insert(list->items.begin(), std::move(sc));
    return list;
}

static NodePtr cdHArrow(Parser &p, char32_t dir, NodePtr above, NodePtr below, SourceSpan span)
{
    auto list = p.make<MathListNode>(span);
    auto gap = [&] {
        auto s = p.make<SpaceNode>(span);
        s->width = Dimen::em(0.5);  // \enskip
        return s;
    };
    list->items.push_back(gap());
    auto n = p.make<ExtArrowNode>(span);
    n->minWidthEm = 3;  // \minCDarrowwidth = 2.5pc
    if (dir == '=') {
        n->build = ExtArrowBuild::CdEquals;
    } else {
        n->arrow = dir == '<' ? 0x2190 : 0x2192;
        // amscd measures $\scriptstyle\;{#1}\;\;$ (15mu) around the label.
        n->padLeftMu = dir == '<' ? 10 : 5;
        n->padRightMu = dir == '<' ? 5 : 10;
        n->over = std::move(above);
        n->under = std::move(below);
    }
    list->items.push_back(std::move(n));
    list->items.push_back(gap());
    return list;
}

static NodePtr cdVArrow(Parser &p, char32_t dir, NodePtr leftLab, NodePtr rightLab, SourceSpan span)
{
    // Left label, arrow, right label. Layout (not \llap/\rlap) gives the
    // labels width; see Layouter::cdVerticalArrow.
    auto list = p.make<MathListNode>(span);
    list->cdVArrow = true;
    auto slot = [&](NodePtr n) {
        if (!n) n = p.make<MathListNode>(span);
        list->items.push_back(std::move(n));
    };
    slot(std::move(leftLab));
    if (dir != '.') {
        auto b = p.make<BigDelimNode>(span);
        b->size = 2;  // \Big
        if (dir == '|') {
            b->delim = 0x2016;
            b->cls = AtomClass::Ord;
        } else {
            b->delim = dir == 'A' ? 0x2191 : 0x2193;
            b->cls = AtomClass::Rel;
        }
        list->items.push_back(std::move(b));
    } else {
        list->items.push_back(p.make<MathListNode>(span));
    }
    slot(std::move(rightLab));
    return list;
}

/// amscd commutative diagram. @>>> / @<<< / @VVV / @AAA / @= / @| and labels.
static void parseCdInto(Parser &p, ArrayNode &arr)
{
    arr.pattern = ArrayNode::ColumnPattern::Center;
    arr.colSep = 0;
    arr.compactRows = true;
    arr.lineGlue = true;
    // At 10pt amsmath's \ex@ is 1pt, so \baselineskip20\ex@ is 2em and
    // \lineskip3\ex@ is 0.3em (amsgen's \compute@ex@).
    arr.baselineSkip = 2.0;
    arr.lineSkip = 0.3;
    arr.lineSkipLimit = 0.3;
    bool ended = false;
    while (!ended) {
        ArrayRow row;
        std::vector<NodePtr> cells;
        auto math = p.make<MathListNode>();
        auto flushMath = [&] {
            cells.push_back(std::move(math));
            math = p.make<MathListNode>();
        };
        size_t guard = 0;
        while (true) {
            if (++guard > 5000) break;
            p.ex().skipSpaces();
            const Token &t = p.ex().peek();
            if (t.isEnd() || t.isCommand("end")) {
                flushMath();
                ended = true;
                break;
            }
            if (t.isCommand("\\")) {
                p.ex().next();
                if (p.ex().peekRaw().isChar('*')) p.ex().nextRaw();
                p.parseOptStringArg();
                flushMath();
                break;
            }
            if (t.isChar(Cat::AlignTab)) {
                p.ex().next();
                flushMath();
                continue;
            }
            if (t.isChar('@')) {
                Token at = p.ex().next();
                const Token &n = p.ex().peek();
                const bool vertCmd = n.isCommand("vert") || n.isCommand("|");
                const bool arrow = vertCmd || (n.type == Token::Type::Char && isCdDirection(n.cp));
                if (!arrow) {
                    p.ex().pushBack(std::move(at));
                    p.parseAtomInto(math->items, StopRow | StopEnd);
                    continue;
                }
                char32_t dir = vertCmd ? '|' : n.cp;
                p.ex().next();
                if (dir == ')') dir = '>';
                else if (dir == '(') dir = '<';
                if (dir == '>' || dir == '<' || dir == '=') {
                    NodePtr above, below;
                    if (dir != '=') {
                        above = cdScriptLabel(p, readCdLabel(p, dir), at.span);
                        below = cdScriptLabel(p, readCdLabel(p, dir), at.span);
                    }
                    flushMath();
                    cells.push_back(cdHArrow(p, dir, std::move(above), std::move(below), at.span));
                    continue;
                }
                NodePtr left, right;
                if (dir == 'V' || dir == 'A') {
                    left = cdScriptLabel(p, readCdLabel(p, dir), at.span);
                    right = cdScriptLabel(p, readCdLabel(p, dir), at.span);
                }
                math->items.push_back(cdVArrow(p, dir, std::move(left), std::move(right), at.span));
                flushMath();
                cells.push_back(p.make<MathListNode>());  // && skips the arrow column
                continue;
            }
            p.parseAtomInto(math->items, StopRow | StopEnd);
        }
        while (cells.size() > 1) {
            auto *l = cells.back()->as<MathListNode>();
            if (l && l->items.empty()) cells.pop_back();
            else break;
        }
        if (cells.empty()) cells.push_back(p.make<MathListNode>());
        row.cells = std::move(cells);
        arr.rows.push_back(std::move(row));
    }
}

NodePtr parseEnvironment(Parser &p, const Token &beginTok, const std::string &name)
{
    const EnvSpec *spec = findEnvironment(name);
    NodePtr unknownError;
    EnvSpec fallback{K::Gather, 0, 0, S::Text};
    if (!spec) {
        auto e = p.make<ErrorNode>(beginTok.span);
        e->message = "Unknown environment '" + name + "'";
        e->source = "\\begin{" + name + "}";
        p.diag(Diagnostic::Severity::Error, e->message, beginTok.span);
        unknownError = std::move(e);
        spec = &fallback;
    }

    auto arr = p.make<ArrayNode>(beginTok.span);
    arr->env = name;
    arr->cellStyle = spec->style;
    arr->displayEnv = spec->display;

    switch (spec->kind) {
    case K::Array:
        if (spec->takesPos) {
            if (auto pos = p.parseOptStringArg(); pos && !pos->empty()) arr->vAlign = (*pos)[0];
        }
        if (auto raw = p.ex().readArgumentRaw()) parseColumnSpec(p, beginTok, *raw, *arr);
        else p.diag(Diagnostic::Severity::Error, "Missing column specification for array", beginTok.span);
        arr->colSep = 1.0;  // 2 * \arraycolsep (5pt)
        arr->outerPadding = true;
        arrayZeroSkip(*arr);
        break;
    case K::Subarray:
        if (auto raw = p.ex().readArgumentRaw()) parseColumnSpec(p, beginTok, *raw, *arr);
        arr->colSep = 0;
        // amsmath subarray: \baselineskip = \fontdimen10\scriptfont3,
        // \lineskiplimit 0 (values measured with LuaLaTeX + LM Math).
        arr->compactRows = true;
        arr->baselineSkip = 0.5523;
        arr->lineSkip = 0.084;
        arr->lineSkipLimit = 0.084;
        break;
    case K::Matrix: {
        arr->pattern = ArrayNode::ColumnPattern::Center;
        if (spec->optionalAlign) {
            if (auto a = p.parseOptStringArg(); a && !a->empty()) {
                arr->pattern = (*a)[0] == 'l' ? ArrayNode::ColumnPattern::Left
                             : (*a)[0] == 'r' ? ArrayNode::ColumnPattern::Explicit
                                              : ArrayNode::ColumnPattern::Center;
                if ((*a)[0] == 'r') {
                    // Explicit right alignment for every column: filled on demand below.
                    arr->columns.assign(64, ColumnSpec{ColumnSpec::Align::Right});
                }
            }
        }
        if (spec->style == S::Script) {
            // amsmath smallmatrix: \baselineskip 6\ex@, \lineskip 1.5\ex@ =
            // \lineskiplimit, columns \thickspace apart, \, on both sides.
            arr->colSep = 5.0 / 18;  // \thickspace
            arr->compactRows = true;
            arr->baselineSkip = 0.6;
            arr->lineSkip = 0.15;
            arr->lineSkipLimit = 0.15;
            arr->thinPadding = true;
        } else {
            arr->colSep = 1.0;
            arrayZeroSkip(*arr);
        }
        break;
    }
    case K::Cases:
        arr->columns = {ColumnSpec{ColumnSpec::Align::Left}, ColumnSpec{ColumnSpec::Align::Left}};
        arr->pattern = ArrayNode::ColumnPattern::Left;
        arr->colSep = 1.0;  // \quad
        arr->arrayStretch = 1.2;
        // cases is an array (skips zeroed, strut stretched by 1.2).
        // dcases/drcases are mathtools \newcases: a plain \strut@ plus
        // \spread@equation, not arraystretch.
        if (name == "dcases" || name == "drcases") {
            arr->arrayStretch = 1.0;
            openupJot(*arr);
        } else {
            arrayZeroSkip(*arr);
        }
        // mathtools starred cases: the second column is text, not math.
        if (!name.empty() && name.back() == '*' && arr->columns.size() > 1) arr->columns[1].textMode = true;
        break;
    case K::Align:
        if (spec->takesPos) {
            if (auto pos = p.parseOptStringArg(); pos && !pos->empty()) arr->vAlign = (*pos)[0];
        }
        if (spec->takesCount) p.parseStringArg(beginTok);
        arr->pattern = ArrayNode::ColumnPattern::AlternateRL;
        arr->alignPairs = true;
        // Space between column pairs: none for alignat; amsmath's
        // \minalignsep (10pt) for the inner aligned/split; 2em for the
        // display-level align (LaTeX spreads pairs across the line width,
        // which we do not know).
        if (name.starts_with("alignat") || name.starts_with("alignedat")) arr->colSep = 0.0;
        else if (spec->display) arr->colSep = 2.0;
        else arr->colSep = 1.0;
        openupJot(*arr);
        break;
    case K::Gather:
        if (spec->takesPos) {
            if (auto pos = p.parseOptStringArg(); pos && !pos->empty()) arr->vAlign = (*pos)[0];
        }
        arr->pattern = ArrayNode::ColumnPattern::Center;
        arr->colSep = 1.0;
        openupJot(*arr);
        break;
    case K::Multline: {
        arr->pattern = ArrayNode::ColumnPattern::Center;
        arr->multline = true;
        openupJot(*arr);
        if (name == "multlined") {
            // [pos][width], [width], or [pos]. pos is t, c or b; anything
            // else is a dimension (mathtools tests the first optional).
            auto first = p.parseOptStringArg();
            auto second = p.parseOptStringArg();
            auto isPos = [](const std::optional<std::string> &s) {
                return s && (*s == "t" || *s == "c" || *s == "b");
            };
            std::optional<std::string> pos, width;
            if (isPos(first)) {
                pos = first;
                width = second;
            } else {
                width = first;
                if (isPos(second)) pos = second;
                else if (second && !second->empty()) width = second;
            }
            if (pos && !pos->empty()) arr->vAlign = (*pos)[0];
            if (width && !width->empty()) {
                std::vector<Token> toks = tokenize("{" + *width + "}");
                p.ex().pushTokens(toks);
                if (auto d = p.parseDimenArg(beginTok)) arr->frameWidth = d->value;
            }
        }
        break;
    }
    case K::Cd:
        // Parsed below; the generic cell loop does not understand @>>>.
        break;
    case K::Eqnarray:
        arr->columns = {ColumnSpec{ColumnSpec::Align::Right}, ColumnSpec{ColumnSpec::Align::Center},
                        ColumnSpec{ColumnSpec::Align::Left}};
        arr->colSep = 1.0;
        openupJot(*arr);
        break;
    case K::Equation: {
        // A plain display: parse the body as a list. \tag/\notag land on the
        // formula, not on a row (currentRow is null).
        auto saved = p.currentRow;
        const bool savedNoTag = p.topNoTag;
        p.currentRow = nullptr;
        p.topNoTag = false;
        auto body = p.parseList(StopEnd);
        p.currentRow = saved;
        if (!name.empty() && name.back() != '*' && !p.topNoTag && !p.topTag) {
            const int n = p.takeEquationNumber();
            if (n > 0) {
                p.topTagText = std::to_string(n);
                p.topTag = parenTag(p, p.topTagText, beginTok.span);
            }
        }
        p.topNoTag = savedNoTag;
        if (p.ex().peek().isCommand("end")) {
            Token e = p.ex().next();
            auto endName = p.parseStringArg(e);
            if (endName != name)
                p.diag(Diagnostic::Severity::Error, "\\begin{" + name + "} ended by \\end{" + endName.value_or("") + "}", e.span);
        } else {
            p.diag(Diagnostic::Severity::Error, "Missing \\end{" + name + "}", beginTok.span);
        }
        body->transparent = false;
        return body;
    }
    }

    ArrayRow *savedRow = p.currentRow;
    size_t cells = 0;
    bool ended = false;
    if (spec->kind == K::Cd) parseCdInto(p, *arr);
    while (!ended && spec->kind != K::Cd) {
        ArrayRow row;
        consumeHlines(p, row);
        p.currentRow = spec->display ? &row : nullptr;
        if (!spec->display) p.currentRow = nullptr;
        size_t col = 0;
        while (true) {
            NodePtr cell;
            if (col < arr->columns.size() && arr->columns[col].textMode) {
                // The space after & is not part of the text (the alignment
                // template ignores it). A space before \\ is kept.
                p.ex().skipSpaces();
                auto text = p.make<TextNode>();
                p.parseTextInto(*text, {}, std::nullopt, StopAmp | StopRow | StopEnd);
                cell = std::move(text);
            } else {
                cell = p.parseList(StopAmp | StopRow | StopEnd);
            }
            ++col;
            row.cells.push_back(std::move(cell));
            if (++cells > p.options().limits.maxArrayCells) {
                p.currentRow = savedRow;
                throw FatalError("Too many cells in " + name, beginTok.span);
            }
            const Token &t = p.ex().peek();
            if (t.isChar(Cat::AlignTab)) {
                p.ex().next();
                continue;
            }
            if (t.isCommand("\\")) {
                p.ex().next();
                if (p.ex().peekRaw().isChar('*')) p.ex().nextRaw();
                if (auto gap = p.parseOptStringArg()) {
                    std::vector<Token> toks = tokenize("{" + *gap + "}");
                    p.ex().pushTokens(toks);
                    row.gap = p.parseDimenArg(Token::command("\\", t.span));
                }
                break;
            }
            if (t.isCommand("end")) {
                ended = true;
                break;
            }
            // End of input.
            p.diag(Diagnostic::Severity::Error, "Missing \\end{" + name + "}", beginTok.span);
            ended = true;
            break;
        }
        p.currentRow = savedRow;
        arr->rows.push_back(std::move(row));
    }
    p.currentRow = savedRow;

    if (p.ex().peek().isCommand("end")) {
        Token e = p.ex().next();
        auto endName = p.parseStringArg(e);
        if (endName != name)
            p.diag(Diagnostic::Severity::Error, "\\begin{" + name + "} ended by \\end{" + endName.value_or("") + "}", e.span);
    }

    // A trailing \\ leaves an empty last row: drop it, keeping its \hline.
    if (arr->rows.size() > 1) {
        ArrayRow &last = arr->rows.back();
        if (last.cells.size() == 1 && last.cells[0]->as<MathListNode>()->items.empty() && !last.tag &&
            last.label.empty()) {
            arr->linesBelow = last.linesAbove;
            arr->rows.pop_back();
        }
    }

    // Automatic numbers, then labels, so \label records the number just assigned.
    const bool starred = !name.empty() && name.back() == '*';
    if (spec->display && !p.currentRow && !starred) {
        const bool perRow = spec->kind == K::Align || spec->kind == K::Gather || spec->kind == K::Eqnarray;
        if (perRow) {
            for (ArrayRow &row : arr->rows) numberRow(p, row, beginTok.span);
        } else if (spec->kind == K::Multline && !arr->rows.empty()) {
            // amsmath puts the single multline number on the last line.
            numberRow(p, arr->rows.back(), beginTok.span);
        }
    }
    if (spec->display && !p.currentRow) {
        for (size_t i = 0; i < arr->rows.size(); ++i)
            if (!arr->rows[i].label.empty())
                p.labels.push_back(LabelInfo{arr->rows[i].label, arr->rows[i].tagText, static_cast<int>(i)});
    }

    NodePtr result = std::move(arr);
    if (spec->left || spec->right) {
        auto lr = p.make<LeftRightNode>(beginTok.span);
        lr->left = spec->left;
        lr->right = spec->right;
        lr->body = p.make<MathListNode>(beginTok.span);
        lr->body->items.push_back(std::move(result));
        result = std::move(lr);
    }
    if (unknownError) {
        auto list = p.make<MathListNode>(beginTok.span);
        list->items.push_back(std::move(unknownError));
        list->items.push_back(std::move(result));
        list->transparent = true;
        return list;
    }
    return result;
}

}  // namespace mathset::tex
