#include "parser_impl.h"
#include "utf8.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace mathset::tex {

Parser::Parser(std::string_view source, const ParseOptions &options, MacroTable::Impl &macros,
               std::vector<Diagnostic> &diags)
    : options_(options), ex_(source, macros, options.limits, diags)
{
}

void Parser::enter(const Token &at)
{
    if (++depth_ > options_.limits.maxDepth) throw FatalError("Maximum nesting depth exceeded", at.span);
}

NodePtr Parser::error(const Token &at, std::string message, std::string shown)
{
    auto e = make<ErrorNode>(at.span);
    e->source = shown.empty() ? at.text() : std::move(shown);
    diag(Diagnostic::Severity::Error, message, at.span);
    e->message = std::move(message);
    return e;
}

// ---------------------------------------------------------------------------
// Lists and atoms

static bool isStop(const Token &t, unsigned stops)
{
    if (t.isEnd()) return true;
    if ((stops & StopBrace) && t.isChar(Cat::EndGroup)) return true;
    if ((stops & StopAmp) && t.isChar(Cat::AlignTab)) return true;
    if ((stops & StopRow) && t.isCommand("\\")) return true;
    if ((stops & StopEnd) && t.isCommand("end")) return true;
    if ((stops & StopRight) && (t.isCommand("right") || t.isCommand("middle"))) return true;
    if ((stops & StopDollar) && (t.isChar(Cat::MathShift) || t.isCommand(")"))) return true;
    if ((stops & StopArg) && t.isCommand(kEndArg)) return true;
    return false;
}

std::unique_ptr<MathListNode> Parser::parseList(unsigned stops)
{
    const unsigned savedStops = stops_;
    stops_ = stops;
    const MathVariant savedFont = font;
    const bool savedBold = boldsymbol;
    infixStack_.emplace_back();
    auto list = make<MathListNode>(ex_.peek().span);

    while (true) {
        const Token &t = ex_.peek();
        if (isStop(t, stops)) break;
        if (t.isChar(Cat::Space)) {
            ex_.next();
            continue;
        }
        if (t.isChar(Cat::EndGroup)) {
            Token x = ex_.next();
            diag(Diagnostic::Severity::Error, "Extra close brace or missing open brace", x.span);
            continue;
        }
        if (t.isChar(Cat::AlignTab)) {
            Token x = ex_.next();
            list->items.push_back(error(x, "Misplaced &", "&"));
            continue;
        }
        if (t.isCommand("\\")) {
            Token x = ex_.next();
            // A line break outside of an environment: MathJax ignores it in
            // display math. Skip an optional [dimen].
            ex_.readOptionalRaw();
            diag(Diagnostic::Severity::Warning, "Line break outside of an environment ignored", x.span);
            continue;
        }
        if (t.isCommand("right") || t.isCommand("middle")) {
            Token x = ex_.next();
            auto d = parseDelimiter(x);
            (void)d;
            list->items.push_back(error(x, "Extra \\" + x.name, "\\" + x.name));
            continue;
        }
        if (t.isCommand("end")) {
            Token x = ex_.next();
            auto name = parseStringArg(x);
            list->items.push_back(error(x, "Extra \\end{" + name.value_or("") + "}", "\\end{" + name.value_or("") + "}"));
            continue;
        }
        if (t.isChar(Cat::MathShift) || t.isCommand(")") || t.isCommand("(")) {
            Token x = ex_.next();
            diag(Diagnostic::Severity::Warning, "Math shift ignored inside math", x.span);
            continue;
        }
        if (t.isCommand(kEndArg)) {
            ex_.next();  // stray sentinel (should not happen)
            continue;
        }
        if (t.isCommand("over") || t.isCommand("atop") || t.isCommand("above") || t.isCommand("choose")
            || t.isCommand("brace") || t.isCommand("brack") || t.isCommand("overwithdelims")
            || t.isCommand("atopwithdelims") || t.isCommand("abovewithdelims")) {
            Token x = ex_.next();
            if (infixStack_.back()) {
                diag(Diagnostic::Severity::Error, "Ambiguous use of \\" + x.name, x.span);
                continue;
            }
            Infix inf;
            inf.name = x.name;
            inf.position = list->items.size();
            inf.span = x.span;
            if (x.name == "choose") { inf.left = '('; inf.right = ')'; inf.thickness = Dimen::em(0); }
            else if (x.name == "brace") { inf.left = '{'; inf.right = '}'; inf.thickness = Dimen::em(0); }
            else if (x.name == "brack") { inf.left = '['; inf.right = ']'; inf.thickness = Dimen::em(0); }
            else if (x.name == "atop") inf.thickness = Dimen::em(0);
            if (x.name.ends_with("withdelims")) {
                auto l = parseDelimiter(x);
                auto r = parseDelimiter(x);
                inf.left = l.value_or(0);
                inf.right = r.value_or(0);
                if (x.name == "atopwithdelims") inf.thickness = Dimen::em(0);
            }
            if (x.name == "above" || x.name == "abovewithdelims") {
                auto d = readInlineDimen();
                if (!d) diag(Diagnostic::Severity::Error, "Missing dimension for \\" + x.name, x.span);
                inf.thickness = d.value_or(Dimen::em(0.04));
            }
            infixStack_.back() = inf;
            continue;
        }
        parseAtomInto(list->items, stops);
    }

    finishInfix(*list);
    infixStack_.pop_back();
    font = savedFont;
    boldsymbol = savedBold;
    stops_ = savedStops;
    return list;
}

void Parser::finishInfix(MathListNode &list)
{
    auto &inf = infixStack_.back();
    if (!inf) return;
    auto frac = make<FractionNode>(inf->span);
    auto num = make<MathListNode>();
    auto den = make<MathListNode>();
    for (size_t i = 0; i < list.items.size(); ++i)
        (i < inf->position ? num : den)->items.push_back(std::move(list.items[i]));
    list.items.clear();
    frac->num = std::move(num);
    frac->den = std::move(den);
    frac->thickness = inf->thickness;
    frac->leftDelim = inf->left;
    frac->rightDelim = inf->right;
    frac->cls = AtomClass::Inner;
    list.items.push_back(std::move(frac));
}

void Parser::parseAtomInto(NodeList &out, unsigned stops)
{
    const Token &t = ex_.peek();
    NodePtr base;
    if (!t.isChar(Cat::Superscript) && !t.isChar(Cat::Subscript) && !t.isChar('\'')) {
        base = parseNucleus();
        if (!base) return;
        // Style changes, colors in switch form etc. take no scripts.
        if (base->kind == NodeKind::StyleChange || base->kind == NodeKind::Space) {
            const Token &n = ex_.peek();
            if (!(n.isChar(Cat::Superscript) || n.isChar(Cat::Subscript))) {
                out.push_back(std::move(base));
                return;
            }
        }
        if (auto *c = base->as<ColorNode>(); c && c->transparent) {
            out.push_back(std::move(base));
            return;
        }
        if (auto *m = base->as<MathListNode>(); m && m->transparent) {
            // Scripts after a transparent group (e.g. \sideset's output or a
            // macro expanding to several atoms) attach to its last atom.
            const Token &n = ex_.peek();
            const bool scriptsFollow = n.isChar(Cat::Superscript) || n.isChar(Cat::Subscript) || n.isChar('\'')
                                    || n.isCommand("limits") || n.isCommand("nolimits");
            if (!scriptsFollow || m->items.empty()) {
                out.push_back(std::move(base));
                return;
            }
            NodePtr last = std::move(m->items.back());
            m->items.pop_back();
            out.push_back(std::move(base));
            parseScripts(out, std::move(last), stops);
            return;
        }
    }
    parseScripts(out, std::move(base), stops);
}

static NodePtr makePrimes(Parser &p, int count, SourceSpan span)
{
    // Use the precomposed multiple primes like MathJax.
    static constexpr char32_t primes[] = {0x2032, 0x2033, 0x2034, 0x2057};
    auto list = p.make<MathListNode>(span);
    while (count > 0) {
        const int n = count > 4 ? 4 : count;
        auto s = p.make<SymbolNode>(span);
        s->cp = primes[n - 1];
        s->cls = AtomClass::Ord;
        s->variant = MathVariant::Normal;
        s->name = "prime";
        list->items.push_back(std::move(s));
        count -= n;
    }
    return list;
}

void Parser::parseScripts(NodeList &out, NodePtr base, unsigned stops)
{
    (void)stops;
    ScriptsNode *scripts = nullptr;
    std::unique_ptr<ScriptsNode> owned;
    auto ensure = [&]() -> ScriptsNode & {
        if (!owned) {
            // Adopt a script-less ScriptsNode produced by a command (it carries
            // a \limits setting, e.g. \overbrace or \operatorname).
            if (base && base->kind == NodeKind::Scripts) {
                auto *s = static_cast<ScriptsNode *>(base.get());
                if (!s->sup && !s->sub && !s->preSup && !s->preSub) {
                    owned.reset(static_cast<ScriptsNode *>(base.release()));
                    scripts = owned.get();
                    return *scripts;
                }
            }
            owned = make<ScriptsNode>(base ? base->span : ex_.peek().span);
            owned->base = std::move(base);
            scripts = owned.get();
        }
        return *scripts;
    };

    while (true) {
        const Token &t = ex_.peek();
        if (t.isChar(Cat::Space)) {
            ex_.next();
            continue;
        }
        if (t.isCommand("limits") || t.isCommand("nolimits") || t.isCommand("displaylimits")) {
            Token x = ex_.next();
            const Node *b = owned ? owned->base.get() : base.get();
            if (!b || b->atomClass() != AtomClass::Op) {
                diag(Diagnostic::Severity::Error, "\\" + x.name + " is allowed only on operators", x.span);
                continue;
            }
            ensure().limits = x.name == "limits" ? LimitsMode::Limits
                            : x.name == "nolimits" ? LimitsMode::NoLimits
                                                   : LimitsMode::Default;
            continue;
        }
        if (t.isChar('\'')) {
            SourceSpan span = t.span;
            int count = 0;
            while (ex_.peek().isChar('\'')) {
                ex_.next();
                ++count;
            }
            auto &s = ensure();
            NodePtr primes = makePrimes(*this, count, span);
            if (s.sup) {
                diag(Diagnostic::Severity::Error, "Double superscript", span);
                // Append to existing superscript anyway, which is what users mean.
                auto list = make<MathListNode>(span);
                list->items.push_back(std::move(s.sup));
                list->items.push_back(std::move(primes));
                s.sup = std::move(list);
            } else {
                s.sup = std::move(primes);
            }
            continue;
        }
        if (t.isChar(Cat::Superscript) || t.isChar(Cat::Subscript)) {
            Token x = ex_.next();
            const bool sup = x.isChar(Cat::Superscript);
            auto &s = ensure();
            DepthGuard guard(*this, x);
            NodePtr arg;
            ex_.skipSpaces();
            const Token &n = ex_.peek();
            if (n.isEnd() || isStop(n, currentStops()) || n.isChar(Cat::Superscript) || n.isChar(Cat::Subscript)) {
                arg = error(x, std::string("Missing argument for ") + (sup ? "^" : "_"), "");
                arg->as<ErrorNode>()->source = "";
            } else {
                arg = parseArg(x);
            }
            NodePtr &slot = sup ? s.sup : s.sub;
            if (slot) {
                // "Double superscript": TeX errors out. Keep the first, and
                // start a new empty-based script for the second.
                bool primesOnly = false;
                if (sup) {
                    if (auto *l = slot->as<MathListNode>(); l && !l->items.empty()) {
                        primesOnly = true;
                        for (auto &it : l->items) {
                            auto *sym = it->as<SymbolNode>();
                            if (!sym || sym->name != "prime") primesOnly = false;
                        }
                    }
                }
                if (primesOnly) {
                    // x'^2 is legal: primes and superscript combine.
                    auto list = make<MathListNode>(x.span);
                    list->items.push_back(std::move(slot));
                    list->items.push_back(std::move(arg));
                    slot = std::move(list);
                    continue;
                }
                diag(Diagnostic::Severity::Error, sup ? "Double superscript" : "Double subscript", x.span);
                out.push_back(std::move(owned));
                owned.reset();
                scripts = nullptr;
                auto &s2 = ensure();
                (sup ? s2.sup : s2.sub) = std::move(arg);
                continue;
            }
            slot = std::move(arg);
            continue;
        }
        break;
    }
    if (owned) {
        if (!owned->sup && !owned->sub) {
            // Only \limits etc. were applied; keep the scripts node so the
            // limits setting survives (harmless for layout).
            if (owned->limits == LimitsMode::Default) {
                if (owned->base) out.push_back(std::move(owned->base));
                return;
            }
        }
        out.push_back(std::move(owned));
    } else if (base) {
        out.push_back(std::move(base));
    }
}

MathVariant Parser::applyFont(char32_t cp, MathVariant explicitVariant) const
{
    if (explicitVariant != MathVariant::Default) {
        if (font == MathVariant::Default && !boldsymbol) return explicitVariant;
    }
    const bool latin = (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z');
    const bool digit = cp >= '0' && cp <= '9';
    const bool greek = (cp >= 0x391 && cp <= 0x3A9) || (cp >= 0x3B1 && cp <= 0x3C9) || cp == 0x3D1 || cp == 0x3D5
                    || cp == 0x3D6 || cp == 0x3F0 || cp == 0x3F1 || cp == 0x3F5 || cp == 0x3DD || cp == 0x2202
                    || cp == 0x2207;
    if (boldsymbol) {
        if (latin || (greek && !(cp >= 0x391 && cp <= 0x3A9) && cp != 0x2207)) return MathVariant::BoldItalic;
        if (explicitVariant == MathVariant::Italic) return MathVariant::BoldItalic;
        return MathVariant::Bold;
    }
    if (font == MathVariant::Default) return explicitVariant;
    if (latin || digit || greek) {
        // Script-like alphabets only exist for Latin letters; leave others.
        switch (font) {
        case MathVariant::DoubleStruck: case MathVariant::Script: case MathVariant::Calligraphic:
        case MathVariant::Fraktur: case MathVariant::BoldFraktur: case MathVariant::BoldScript:
            return latin || digit ? font : explicitVariant;
        default: return font;
        }
    }
    return explicitVariant;
}

NodePtr Parser::makeSymbol(const SymbolInfo &info, const Token &tok, std::string name)
{
    auto s = make<SymbolNode>(tok.span);
    s->cp = info.cp;
    s->cls = info.cls;
    s->largeOp = info.largeOp;
    s->displayLimits = info.displayLimits;
    s->variant = applyFont(info.cp, info.variant);
    s->name = std::move(name);
    return s;
}

NodePtr Parser::parseNucleus()
{
    Token t = ex_.next();
    switch (t.type) {
    case Token::Type::End: return nullptr;
    case Token::Type::Char:
        switch (t.cat) {
        case Cat::BeginGroup: {
            DepthGuard guard(*this, t);
            auto list = parseList(StopBrace);
            if (ex_.peek().isChar(Cat::EndGroup)) ex_.next();
            else diag(Diagnostic::Severity::Error, "Missing close brace", t.span);
            list->span = t.span;
            return list;
        }
        case Cat::EndGroup:
            diag(Diagnostic::Severity::Error, "Extra close brace or missing open brace", t.span);
            return nullptr;
        case Cat::Superscript:
        case Cat::Subscript:
            ex_.pushBack(t);
            return nullptr;
        case Cat::Parameter:
            return error(t, "You can't use 'macro parameter character #' in math mode", "#");
        case Cat::MathShift:
            return nullptr;
        case Cat::AlignTab:
            return error(t, "Misplaced &", "&");
        case Cat::Active: {
            auto sp = make<SpaceNode>(t.span);
            sp->width = Dimen::em(0.333);  // ~ = interword space
            return sp;
        }
        case Cat::Space: return nullptr;
        case Cat::Letter:
        case Cat::Other: {
            if (t.cp == 0xFFFD) return error(t, "Invalid UTF-8 in input", "�");
            SymbolInfo info = mathCharInfo(t.cp);
            if (info.cls == AtomClass::None) return nullptr;  // invisible operators
            return makeSymbol(info, t);
        }
        }
        return nullptr;
    case Token::Type::Command: break;
    }

    if (t.name == kEndArg) return nullptr;
    const auto &fns = mathFunctions();
    if (auto it = fns.find(t.name); it != fns.end()) {
        DepthGuard guard(*this, t);
        return it->second(*this, t);
    }
    if (const SymbolInfo *info = findMathSymbol(t.name)) return makeSymbol(*info, t, t.name);
    return error(t, "Undefined control sequence \\" + t.name, "\\" + t.name);
}

// ---------------------------------------------------------------------------
// Arguments

NodePtr Parser::parseArg(const Token &cmd)
{
    ex_.skipSpaces();
    const Token &t = ex_.peek();
    if (t.isEnd() || t.isChar(Cat::EndGroup) || t.isCommand(kEndArg) || t.isChar(Cat::AlignTab)
        || t.isCommand("\\") || t.isCommand("end") || t.isCommand("right")) {
        auto e = make<ErrorNode>(cmd.span);
        e->message = "Missing argument for " + cmd.text();
        e->source = "";
        diag(Diagnostic::Severity::Error, e->message, cmd.span);
        return e;
    }
    if (t.isChar(Cat::Superscript) || t.isChar(Cat::Subscript)) {
        Token x = ex_.next();
        return error(x, "Missing { inserted", x.text());
    }
    DepthGuard guard(*this, t);
    NodePtr n = parseNucleus();
    if (!n) return make<MathListNode>(t.span);
    return n;
}

std::unique_ptr<MathListNode> Parser::parseArgList(const Token &cmd)
{
    NodePtr n = parseArg(cmd);
    if (n->kind == NodeKind::MathList) return std::unique_ptr<MathListNode>(static_cast<MathListNode *>(n.release()));
    auto list = make<MathListNode>(n->span);
    list->items.push_back(std::move(n));
    return list;
}

std::unique_ptr<MathListNode> Parser::parseTokensAsList(const std::vector<Token> &tokens)
{
    std::vector<Token> toks = tokens;
    Token sentinel = Token::command(kEndArg);
    sentinel.noexpand = true;
    toks.push_back(sentinel);
    ex_.pushTokens(toks);
    auto list = parseList(StopArg);
    // Consume up to and including the sentinel (skip anything left over).
    while (true) {
        Token x = ex_.nextRaw();
        if (x.isEnd() || x.isCommand(kEndArg)) break;
    }
    return list;
}

std::unique_ptr<MathListNode> Parser::parseOptArg()
{
    auto raw = ex_.readOptionalRaw();
    if (!raw) return nullptr;
    return parseTokensAsList(*raw);
}

static std::string tokensText(const std::vector<Token> &toks)
{
    std::string s;
    for (const Token &t : toks) {
        if (t.isChar(Cat::Space)) s += ' ';
        else if (t.isCommand()) {
            s += t.text();
        } else s += t.text();
    }
    // trim
    size_t b = s.find_first_not_of(' ');
    if (b == std::string::npos) return {};
    size_t e = s.find_last_not_of(' ');
    return s.substr(b, e - b + 1);
}

std::optional<std::string> Parser::parseStringArg(const Token &cmd)
{
    // Expand macros at the head so that \newcommand\c{red}\color{\c} works.
    ex_.skipSpaces();
    auto raw = ex_.readArgumentRaw();
    if (!raw) {
        diag(Diagnostic::Severity::Error, "Missing argument for " + cmd.text(), cmd.span);
        return std::nullopt;
    }
    if (raw->size() == 1 && raw->front().isCommand() && ex_.isMacro(raw->front().name)) {
        Token sentinel = Token::command(kEndArg);
        sentinel.noexpand = true;
        std::vector<Token> seq = *raw;
        seq.push_back(sentinel);
        ex_.pushTokens(seq);
        std::vector<Token> out;
        while (true) {
            Token x = ex_.next();
            if (x.isEnd() || x.isCommand(kEndArg)) break;
            out.push_back(x);
        }
        return tokensText(out);
    }
    return tokensText(*raw);
}

std::optional<std::string> Parser::parseOptStringArg()
{
    auto raw = ex_.readOptionalRaw();
    if (!raw) return std::nullopt;
    return tokensText(*raw);
}

// Unit conversion to em, assuming 10pt font size like MathJax (1em = 10pt).
static std::optional<double> unitToEm(const std::string &unit, bool &isMu)
{
    isMu = false;
    if (unit == "em") return 1.0;
    if (unit == "ex") return 0.431;  // MathJax's x-height for TeX fonts
    if (unit == "pt") return 0.1;
    if (unit == "pc") return 1.2;
    if (unit == "in") return 7.227;
    if (unit == "cm") return 7.227 / 2.54;
    if (unit == "mm") return 0.7227 / 2.54;
    if (unit == "bp") return 0.1 * 72.27 / 72;
    if (unit == "dd") return 0.1 * 1238.0 / 1157;
    if (unit == "cc") return 1.2 * 1238.0 / 1157;
    if (unit == "sp") return 0.1 / 65536;
    if (unit == "px") return 0.1 * 72.27 / 96;
    if (unit == "mu") {
        isMu = true;
        return 1.0;
    }
    return std::nullopt;
}

static std::optional<Dimen> parseDimenString(const std::string &s)
{
    size_t i = 0;
    auto skipWs = [&] {
        while (i < s.size() && s[i] == ' ') ++i;
    };
    skipWs();
    double sign = 1;
    while (i < s.size() && (s[i] == '-' || s[i] == '+' || s[i] == ' ')) {
        if (s[i] == '-') sign = -sign;
        ++i;
    }
    size_t start = i;
    while (i < s.size() && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.' || s[i] == ',')) ++i;
    if (i == start) return std::nullopt;
    std::string num = s.substr(start, i - start);
    for (char &c : num)
        if (c == ',') c = '.';
    char *endp = nullptr;
    double v = std::strtod(num.c_str(), &endp);
    if (endp == num.c_str() || !std::isfinite(v)) return std::nullopt;
    skipWs();
    std::string unit;
    while (i < s.size() && s[i] >= 'a' && s[i] <= 'z' && unit.size() < 2) unit += s[i++];
    skipWs();
    if (i != s.size()) return std::nullopt;
    bool mu = false;
    auto f = unitToEm(unit, mu);
    if (!f) return std::nullopt;
    // Clamp absurd values: anything beyond 1000em is certainly a mistake or an attack.
    double val = std::clamp(sign * v * *f, -1000.0, 1000.0);
    return mu ? Dimen::mu(std::clamp(sign * v, -18000.0, 18000.0)) : Dimen::em(val);
}

std::optional<Dimen> Parser::parseDimenArg(const Token &cmd)
{
    auto s = parseStringArg(cmd);
    if (!s) return std::nullopt;
    auto d = parseDimenString(*s);
    if (!d) diag(Diagnostic::Severity::Error, "Bad dimension '" + *s + "' for " + cmd.text(), cmd.span);
    return d;
}

std::optional<Dimen> Parser::readInlineDimen()
{
    // Reads [sign] number unit from the raw stream, as TeX does after \kern.
    std::string s;
    ex_.skipSpacesRaw();
    // Allow a braced dimension too (\kern{3mu} is invalid TeX but common).
    if (ex_.peekRaw().isChar(Cat::BeginGroup)) {
        auto raw = ex_.readArgumentRaw();
        return raw ? parseDimenString(tokensText(*raw)) : std::nullopt;
    }
    std::vector<Token> consumed;
    auto take = [&]() {
        Token t = ex_.nextRaw();
        consumed.push_back(t);
        return t;
    };
    while (true) {
        const Token &t = ex_.peekRaw();
        if (t.isChar('-') || t.isChar('+') || t.isChar(Cat::Space)) {
            if (!t.isChar(Cat::Space)) s += static_cast<char>(t.cp);
            take();
            continue;
        }
        break;
    }
    while (true) {
        const Token &t = ex_.peekRaw();
        if (t.type == Token::Type::Char && ((t.cp >= '0' && t.cp <= '9') || t.cp == '.' || t.cp == ',')) {
            s += static_cast<char>(t.cp);
            take();
            continue;
        }
        break;
    }
    ex_.skipSpacesRaw();
    std::string unit;
    for (int k = 0; k < 2; ++k) {
        const Token &t = ex_.peekRaw();
        if (t.isChar(Cat::Letter)) {
            unit += static_cast<char>(t.cp);
            take();
        }
    }
    auto d = parseDimenString(s + unit);
    if (!d) {
        for (auto it = consumed.rbegin(); it != consumed.rend(); ++it) ex_.pushBack(*it);
        return std::nullopt;
    }
    // TeX allows "plus"/"minus" glue specs after \mskip/\hskip; skip them.
    for (const char *kw : {"plus", "minus"}) {
        ex_.skipSpacesRaw();
        std::vector<Token> look;
        std::string word;
        while (ex_.peekRaw().isChar(Cat::Letter) && word.size() < std::string(kw).size()) {
            Token x = ex_.nextRaw();
            word += static_cast<char>(x.cp);
            look.push_back(x);
        }
        if (word == kw) {
            readInlineDimen();
        } else {
            for (auto it = look.rbegin(); it != look.rend(); ++it) ex_.pushBack(*it);
        }
    }
    return d;
}

std::optional<Color> Parser::parseColorArg(const Token &cmd)
{
    auto model = parseOptStringArg();
    auto spec = parseStringArg(cmd);
    if (!spec) return std::nullopt;
    auto c = parseColorSpec(model.value_or(""), *spec);
    if (!c) diag(Diagnostic::Severity::Error, "Undefined color '" + *spec + "'", cmd.span);
    return c;
}

std::optional<char32_t> Parser::parseDelimiter(const Token &cmd)
{
    ex_.skipSpaces();
    Token t = ex_.next();
    if (t.isEnd()) {
        diag(Diagnostic::Severity::Error, "Missing delimiter for " + cmd.text(), cmd.span);
        return std::nullopt;
    }
    char32_t d = 0xFFFFFFFF;
    if (t.isCommand()) d = delimiterFor(t.name, 0, true);
    else if (t.type == Token::Type::Char) d = delimiterFor({}, t.cp, false);
    if (d == 0xFFFFFFFF) {
        diag(Diagnostic::Severity::Error, "Missing or unrecognized delimiter for " + cmd.text(), t.span);
        // Put back structural tokens so that the rest still parses.
        if (t.isChar(Cat::EndGroup) || t.isChar(Cat::BeginGroup) || t.isCommand("right") || t.isCommand("end")
            || t.isChar(Cat::AlignTab) || t.isCommand("\\") || t.isCommand(kEndArg))
            ex_.pushBack(t);
        return std::nullopt;
    }
    return d;
}

// ---------------------------------------------------------------------------
// Text mode

NodePtr Parser::parseTextArg(const Token &cmd, TextStyle style)
{
    auto node = make<TextNode>(cmd.span);
    ex_.skipSpaces();
    const Token &t = ex_.peek();
    if (t.isEnd() || t.isChar(Cat::EndGroup)) {
        diag(Diagnostic::Severity::Error, "Missing argument for " + cmd.text(), cmd.span);
        return node;
    }
    if (!t.isChar(Cat::BeginGroup)) {
        // Single token argument: \text x
        Token x = ex_.next();
        std::vector<Token> one{x};
        Token close = Token::character('}', Cat::EndGroup);
        ex_.pushBack(close);
        ex_.pushBack(x);
        parseTextInto(*node, style, std::nullopt, 0);
        if (ex_.peek().isChar(Cat::EndGroup)) ex_.next();
        return node;
    }
    Token open = ex_.next();
    DepthGuard guard(*this, open);
    parseTextInto(*node, style, std::nullopt, 0);
    if (ex_.peek().isChar(Cat::EndGroup)) ex_.next();
    else diag(Diagnostic::Severity::Error, "Missing close brace", open.span);
    return node;
}

static void appendText(Parser &p, TextNode &node, const TextStyle &style, const std::optional<Color> &color,
                       const std::string &s, SourceSpan span)
{
    if (!node.items.empty()) {
        if (auto *run = node.items.back()->as<TextRunNode>(); run && run->style == style && run->color == color) {
            run->text += s;
            run->span.end = span.end;
            return;
        }
    }
    auto run = p.make<TextRunNode>(span);
    run->text = s;
    run->style = style;
    run->color = color;
    node.items.push_back(std::move(run));
}

void Parser::parseTextInto(TextNode &node, TextStyle style, std::optional<Color> color, unsigned stops)
{
    while (true) {
        const Token &t = ex_.peek();
        if (t.isEnd() || t.isChar(Cat::EndGroup) || t.isCommand(kEndArg)) return;
        // cases* text cells end at & / \\ / \end without consuming them.
        if (stops && isStop(t, stops)) return;
        Token x = ex_.next();
        if (x.type == Token::Type::Char) {
            switch (x.cat) {
            case Cat::BeginGroup: {
                DepthGuard guard(*this, x);
                parseTextInto(node, style, color, 0);
                if (ex_.peek().isChar(Cat::EndGroup)) ex_.next();
                continue;
            }
            case Cat::MathShift: {
                DepthGuard guard(*this, x);
                const MathVariant savedFont = font;
                const bool savedBold = boldsymbol;
                font = MathVariant::Default;
                boldsymbol = false;
                auto math = parseList(StopDollar | StopBrace);
                font = savedFont;
                boldsymbol = savedBold;
                if (ex_.peek().isChar(Cat::MathShift)) ex_.next();
                else diag(Diagnostic::Severity::Error, "Missing $ in text", x.span);
                node.items.push_back(std::move(math));
                continue;
            }
            case Cat::Active: appendText(*this, node, style, color, " ", x.span); continue;
            case Cat::Space: appendText(*this, node, style, color, " ", x.span); continue;
            case Cat::Parameter: node.items.push_back(error(x, "You can't use 'macro parameter character #' in text", "#")); continue;
            case Cat::AlignTab: node.items.push_back(error(x, "Misplaced &", "&")); continue;
            default: {
                // TeX ligatures of the text fonts: `` '' -- --- ` '
                char32_t cp = x.cp;
                if (cp == '-' && ex_.peek().isChar('-')) {
                    ex_.next();
                    cp = 0x2013;
                    if (ex_.peek().isChar('-')) {
                        ex_.next();
                        cp = 0x2014;
                    }
                } else if (cp == '`') {
                    cp = 0x2018;
                    if (ex_.peek().isChar('`')) {
                        ex_.next();
                        cp = 0x201C;
                    }
                } else if (cp == '\'') {
                    cp = 0x2019;
                    if (ex_.peek().isChar('\'')) {
                        ex_.next();
                        cp = 0x201D;
                    }
                }
                appendText(*this, node, style, color, utf8::encode(cp), x.span);
                continue;
            }
            }
        }
        // Commands in text mode.
        const std::string &n = x.name;
        if (n == "(") {
            DepthGuard guard(*this, x);
            auto math = parseList(StopDollar | StopBrace);
            if (ex_.peek().isCommand(")")) ex_.next();
            node.items.push_back(std::move(math));
            continue;
        }
        if (n == " " || n == "space") { appendText(*this, node, style, color, " ", x.span); continue; }
        if (n == "\\" || n == "par" || n == "relax" || n == "/" || n == "-" || n == "nobreak" || n == "allowbreak") {
            if (n == "\\") ex_.readOptionalRaw();
            continue;
        }
        if (n == "textbf" || n == "textit" || n == "textrm" || n == "textsf" || n == "texttt" || n == "textnormal"
            || n == "textup" || n == "textmd" || n == "emph" || n == "text" || n == "mbox" || n == "textsl") {
            TextStyle s2 = style;
            if (n == "textbf") s2.bold = true;
            else if (n == "textit" || n == "textsl") s2.italic = true;
            else if (n == "emph") s2.italic = !s2.italic;
            else if (n == "textrm") s2.family = TextStyle::Family::Roman;
            else if (n == "textsf") s2.family = TextStyle::Family::Sans;
            else if (n == "texttt") s2.family = TextStyle::Family::Mono;
            else if (n == "textnormal") s2 = TextStyle{};
            else if (n == "textup") s2.italic = false;
            else if (n == "textmd") s2.bold = false;
            ex_.skipSpaces();
            if (ex_.peek().isChar(Cat::BeginGroup)) {
                Token open = ex_.next();
                DepthGuard guard(*this, open);
                parseTextInto(node, s2, color, 0);
                if (ex_.peek().isChar(Cat::EndGroup)) ex_.next();
            }
            continue;
        }
        if (n == "bf" || n == "bfseries") { style.bold = true; continue; }
        if (n == "it" || n == "itshape" || n == "sl" || n == "slshape") { style.italic = true; continue; }
        if (n == "rm" || n == "rmfamily" || n == "normalfont" || n == "upshape" || n == "mdseries") {
            if (n == "rm" || n == "rmfamily") style.family = TextStyle::Family::Roman;
            if (n == "normalfont") style = TextStyle{};
            if (n == "upshape") style.italic = false;
            if (n == "mdseries") style.bold = false;
            continue;
        }
        if (n == "sf" || n == "sffamily") { style.family = TextStyle::Family::Sans; continue; }
        if (n == "tt" || n == "ttfamily") { style.family = TextStyle::Family::Mono; continue; }
        if (n == "color") {
            auto c = parseColorArg(x);
            if (c) color = c;
            continue;
        }
        if (n == "textcolor") {
            auto c = parseColorArg(x);
            ex_.skipSpaces();
            if (ex_.peek().isChar(Cat::BeginGroup)) {
                Token open = ex_.next();
                DepthGuard guard(*this, open);
                parseTextInto(node, style, c ? c : color, 0);
                if (ex_.peek().isChar(Cat::EndGroup)) ex_.next();
            }
            continue;
        }
        if (n == "quad" || n == "qquad" || n == "," || n == "enspace" || n == "hspace" || n == "kern"
            || n == "thinspace" || n == ";" || n == ":" || n == "!") {
            auto sp = make<SpaceNode>(x.span);
            if (n == "quad") sp->width = Dimen::em(1);
            else if (n == "qquad") sp->width = Dimen::em(2);
            else if (n == "," || n == "thinspace") sp->width = Dimen::em(1.0 / 6);
            else if (n == ":") sp->width = Dimen::em(2.0 / 9);
            else if (n == ";") sp->width = Dimen::em(5.0 / 18);
            else if (n == "!") sp->width = Dimen::em(-1.0 / 6);
            else if (n == "enspace") sp->width = Dimen::em(0.5);
            else if (n == "hspace") {
                if (ex_.peekRaw().isChar('*')) ex_.nextRaw();
                sp->width = parseDimenArg(x).value_or(Dimen::em(0));
            } else if (n == "kern") {
                sp->width = readInlineDimen().value_or(Dimen::em(0));
            }
            if (sp->width.unit == Dimen::Unit::Mu) sp->width = Dimen::em(sp->width.value / 18);
            node.items.push_back(std::move(sp));
            continue;
        }
        // Text accents: \' \` \^ \" \~ \= \. \u \v \H \c \r
        static const std::unordered_map<std::string, char32_t> textAccents = {
            {"'", 0x301}, {"`", 0x300}, {"^", 0x302}, {"\"", 0x308}, {"~", 0x303}, {"=", 0x304},
            {".", 0x307}, {"u", 0x306}, {"v", 0x30C}, {"H", 0x30B}, {"c", 0x327}, {"r", 0x30A},
        };
        if (auto it = textAccents.find(n); it != textAccents.end()) {
            ex_.skipSpaces();
            std::string base;
            Token b = ex_.next();
            if (b.isChar(Cat::BeginGroup)) {
                Token inner = ex_.next();
                if (inner.type == Token::Type::Char && inner.cat != Cat::EndGroup) {
                    base = utf8::encode(inner.cp);
                    if (ex_.peek().isChar(Cat::EndGroup)) ex_.next();
                } else if (inner.isCommand("i") || inner.isCommand("j")) {
                    base = utf8::encode(inner.name == "i" ? 0x131 : 0x237);
                    if (ex_.peek().isChar(Cat::EndGroup)) ex_.next();
                } else if (!inner.isChar(Cat::EndGroup)) {
                    ex_.pushBack(inner);
                }
            } else if (b.type == Token::Type::Char) {
                base = utf8::encode(b.cp);
            } else if (b.isCommand("i") || b.isCommand("j")) {
                base = utf8::encode(b.name == "i" ? 0x131 : 0x237);
            } else if (!b.isEnd()) {
                ex_.pushBack(b);
            }
            if (base.empty()) base = " ";
            appendText(*this, node, style, color, base + utf8::encode(it->second), x.span);
            continue;
        }
        if (char32_t cp = findTextSymbol(n)) {
            appendText(*this, node, style, color, utf8::encode(cp), x.span);
            continue;
        }
        if (n == "unicode") {
            auto s = parseStringArg(x);
            unsigned long v = 0;
            if (s && !s->empty()) {
                const char *str = s->c_str();
                v = (str[0] == 'x' || str[0] == 'X') ? std::strtoul(str + 1, nullptr, 16) : std::strtoul(str, nullptr, 10);
            }
            if (v > 0 && v <= 0x10FFFF && !(v >= 0xD800 && v <= 0xDFFF))
                appendText(*this, node, style, color, utf8::encode(static_cast<char32_t>(v)), x.span);
            continue;
        }
        if (n == "ref" || n == "eqref" || n == "label") {
            // Handled like in math: delegate.
            ex_.pushBack(x);
            auto math = make<MathListNode>(x.span);
            Token tok = ex_.next();
            auto it = mathFunctions().find(tok.name);
            if (it != mathFunctions().end()) {
                if (NodePtr r = it->second(*this, tok)) math->items.push_back(std::move(r));
            }
            node.items.push_back(std::move(math));
            continue;
        }
        if (n == "begingroup" || n == "endgroup") continue;
        node.items.push_back(error(x, "Undefined control sequence \\" + n + " in text mode", "\\" + n));
    }
}

// ---------------------------------------------------------------------------

int Parser::takeEquationNumber()
{
    if (options_.equationNumber <= 0) return 0;
    return options_.equationNumber + equationsUsed++;
}

ParseResult Parser::run()
{
    ParseResult result;
    try {
        auto list = parseList(StopNone);
        result.root = std::move(list);
        result.tag = std::move(topTag);
        if (!topLabel.empty()) labels.insert(labels.begin(), LabelInfo{topLabel, topTagText, -1});
        result.label = std::move(topLabel);
        result.labels = std::move(labels);
        result.equationsUsed = equationsUsed;
    } catch (const FatalError &e) {
        auto list = std::make_unique<MathListNode>();
        auto err = std::make_unique<ErrorNode>();
        err->message = e.what();
        err->source = e.what();
        err->span = e.span;
        list->items.push_back(std::move(err));
        result.root = std::move(list);
        diag(Diagnostic::Severity::Fatal, e.what(), e.span);
    }
    return result;
}

static ParseResult parseImpl(std::string_view latex, const ParseOptions &options)
{
    std::vector<Diagnostic> diags;
    MacroTable local;
    MacroTable::Impl &macros = options.macros ? options.macros->impl() : local.impl();
    if (latex.size() > options.limits.maxSourceBytes) {
        ParseResult r;
        r.root = std::make_unique<MathListNode>();
        auto err = std::make_unique<ErrorNode>();
        err->message = "Formula is too long";
        err->source = "Formula is too long";
        r.root->items.push_back(std::move(err));
        r.diagnostics.push_back({Diagnostic::Severity::Fatal, "Formula is too long", {0, 0}});
        return r;
    }
    Parser parser(latex, options, macros, diags);
    ParseResult r = parser.run();
    r.diagnostics = std::move(diags);
    return r;
}

static bool isCompleteImpl(std::string_view latex)
{
    std::vector<Token> toks = tokenize(latex);
    int braces = 0;
    int leftRight = 0;
    std::vector<std::string> envs;
    for (size_t i = 0; i < toks.size(); ++i) {
        const Token &t = toks[i];
        if (t.isChar(Cat::BeginGroup)) ++braces;
        else if (t.isChar(Cat::EndGroup)) {
            if (--braces < 0) return false;
        } else if (t.isCommand("left")) ++leftRight;
        else if (t.isCommand("right")) {
            if (--leftRight < 0) return false;
        } else if (t.isCommand("begin") || t.isCommand("end")) {
            std::string name;
            size_t j = i + 1;
            if (j < toks.size() && toks[j].isChar(Cat::BeginGroup)) {
                ++j;
                while (j < toks.size() && !toks[j].isChar(Cat::EndGroup)) name += toks[j++].text();
                if (j >= toks.size()) return false;
                i = j;
            } else {
                return false;
            }
            if (t.isCommand("begin")) envs.push_back(name);
            else {
                if (envs.empty() || envs.back() != name) return false;
                envs.pop_back();
            }
        }
    }
    // A trailing ^ or _ or a command expecting arguments is also unfinished,
    // but cheap balance checks are what callers need for live preview.
    if (!toks.empty()) {
        const Token &last = toks.back();
        if (last.isChar(Cat::Superscript) || last.isChar(Cat::Subscript)) return false;
    }
    return braces == 0 && leftRight == 0 && envs.empty();
}

}  // namespace mathset::tex

namespace mathset {
bool ParseResult::hasErrors() const
{
    for (const auto &d : diagnostics)
        if (d.severity != Diagnostic::Severity::Warning) return true;
    return false;
}

ParseResult parse(std::string_view latex, const ParseOptions &options) { return tex::parseImpl(latex, options); }
bool isComplete(std::string_view latex) { return tex::isCompleteImpl(latex); }
}  // namespace mathset
