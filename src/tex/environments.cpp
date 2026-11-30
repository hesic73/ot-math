// \begin{...} environments: array, matrices, cases, AMS alignments.
#include "parser_impl.h"

#include <cstdlib>

namespace mathset::tex {

struct EnvSpec {
    enum class Kind : uint8_t { Array, Matrix, Cases, Align, Gather, Multline, Equation, Subarray, Eqnarray };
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
        m["equation"] = {K::Equation, 0, 0, S::Display, true};
        m["equation*"] = m["equation"];
        m["eqnarray"] = {K::Eqnarray, 0, 0, S::Display, true};
        m["eqnarray*"] = m["eqnarray"];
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
    case K::Multline:
        arr->pattern = ArrayNode::ColumnPattern::Center;
        openupJot(*arr);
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
    while (!ended) {
        ArrayRow row;
        consumeHlines(p, row);
        p.currentRow = spec->display ? &row : nullptr;
        if (!spec->display) p.currentRow = nullptr;
        while (true) {
            auto cell = p.parseList(StopAmp | StopRow | StopEnd);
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
