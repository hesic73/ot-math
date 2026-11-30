#include "macros.h"

#include <algorithm>

namespace mathset {

MacroTable::MacroTable() : impl_(std::make_unique<Impl>()) {}
MacroTable::~MacroTable() = default;
MacroTable::MacroTable(const MacroTable &o) : impl_(std::make_unique<Impl>(*o.impl_)) {}
MacroTable &MacroTable::operator=(const MacroTable &o)
{
    if (this != &o) *impl_ = *o.impl_;
    return *this;
}

bool MacroTable::define(std::string_view name, int params, std::string_view body)
{
    if (params < 0 || params > 9) return false;
    tex::MacroDef def;
    def.numParams = params;
    def.delims.assign(params + 1, {});
    def.body = tex::tokenize(body);
    if (!tex::markParameters(def.body, params)) return false;
    impl_->macros[std::string(name)] = std::move(def);
    return true;
}

bool MacroTable::contains(std::string_view name) const { return impl_->macros.count(std::string(name)) > 0; }
void MacroTable::clear()
{
    impl_->macros.clear();
    impl_->envs.clear();
}

}  // namespace mathset

namespace mathset::tex {

bool markParameters(std::vector<Token> &body, int numParams)
{
    std::vector<Token> out;
    out.reserve(body.size());
    for (size_t i = 0; i < body.size(); ++i) {
        const Token &t = body[i];
        if (t.isChar(Cat::Parameter)) {
            if (i + 1 >= body.size()) return false;
            const Token &n = body[i + 1];
            if (n.isChar(Cat::Parameter)) {
                Token lit = n;
                lit.cp = '#';
                out.push_back(lit);
                ++i;
                continue;
            }
            if (n.type == Token::Type::Char && n.cp >= '1' && n.cp <= '9' && static_cast<int>(n.cp - '0') <= numParams) {
                Token p = t;
                p.cp = n.cp - '0';
                out.push_back(p);
                ++i;
                continue;
            }
            return false;
        }
        out.push_back(t);
    }
    body = std::move(out);
    return true;
}

namespace {

MacroDef makeMacro(int params, std::string_view body)
{
    MacroDef def;
    def.numParams = params;
    def.delims.assign(params + 1, {});
    def.body = tokenize(body);
    markParameters(def.body, params);
    return def;
}

}  // namespace

const std::unordered_map<std::string, MacroDef> &builtinMacros()
{
    static const std::unordered_map<std::string, MacroDef> table = [] {
        std::unordered_map<std::string, MacroDef> m;
        auto def = [&](const char *name, int params, const char *body) { m[name] = makeMacro(params, body); };
        def("iff", 0, "\\;\\Longleftrightarrow\\;");
        def("implies", 0, "\\;\\Longrightarrow\\;");
        def("impliedby", 0, "\\;\\Longleftarrow\\;");
        def("bmod", 0, "\\mathbin{\\mkern1mu\\mathrm{mod}\\mkern1mu}");
        def("pod", 1, "\\mathchoice{\\mkern18mu}{\\mkern8mu}{\\mkern8mu}{\\mkern8mu}(#1)");
        def("pmod", 1, "\\pod{\\mathrm{mod}\\mkern6mu #1}");
        def("mod", 1, "\\mathchoice{\\mkern18mu}{\\mkern12mu}{\\mkern12mu}{\\mkern12mu}\\mathrm{mod}\\,\\,#1");
        def("dotsc", 0, "\\ldots\\,");
        def("dotsb", 0, "\\cdots");
        def("dotsm", 0, "\\cdots");
        def("dotsi", 0, "\\!\\cdots");
        def("dotso", 0, "\\ldots");
        def("Bbb", 1, "\\mathbb{#1}");
        def("bold", 1, "\\mathbf{#1}");
        def("mathstrut", 0, "\\vphantom{(}");
        def("strut", 0, "\\rule[-0.36em]{0em}{1.2em}");  // .7/.3 baselineskip
        def("TeX", 0, "\\text{TeX}");
        def("LaTeX", 0, "\\text{LaTeX}");
        def("hbox", 1, "\\mbox{#1}");
        def("lt", 0, "<");
        def("gt", 0, ">");
        def("thinspace", 0, "\\,");
        def("medspace", 0, "\\:");
        def("thickspace", 0, "\\;");
        def("negthinspace", 0, "\\!");
        def("negmedspace", 0, "\\mkern-4mu");
        def("negthickspace", 0, "\\mkern-5mu");
        def("enspace", 0, "\\kern.5em");
        def("enskip", 0, "\\kern.5em");
        def("nobreakspace", 0, "~");
        def("newline", 0, "\\\\");
        def("cr", 0, "\\\\");
        def("underbar", 1, "\\underline{#1}");
        // Two \int with \cdots between. -5.5mu (rather than amsmath's
        // \intkern@) matches the LuaLaTeX width of \idotsint_V within 0.05em;
        // -3mu was 0.26em too wide and the bare \cdots form 0.59em too wide.
        def("idotsint", 0, "\\mathop{\\int\\mkern-5.5mu\\cdots\\mkern-5.5mu\\int}\\nolimits");
        // \Eqqcolon is not in the Unicode table. mathtools builds it as
        // =\mkern-1.2mu\dblcolon; \Coloneqq stays the Unicode character, which
        // is what unicode-math (loaded after mathtools) actually ships.
        def("Eqqcolon", 0, "\\mathrel{=\\mkern-1.2mu\\dblcolon}");
        def("varliminf", 0, "\\mathop{\\underline{\\mathrm{lim}}}");
        def("varlimsup", 0, "\\mathop{\\overline{\\mathrm{lim}}}");
        def("varinjlim", 0, "\\mathop{\\underrightarrow{\\mathrm{lim}}}");
        def("varprojlim", 0, "\\mathop{\\underleftarrow{\\mathrm{lim}}}");
        def("centernot", 1, "\\not{#1}");
        // amsmath: \\nobreak\\mskip2mu\\mathpunct{}\\nonscript\\mkern-\\thinmuskip{:}\\mskip6mu
        def("colon", 0, "\\nobreak\\mskip2mu\\mathpunct{}\\nonscript\\mkern-3mu{\\ratio}\\mskip6mu");
        def("doublecolon", 0, "\\dblcolon");
        // MathJax braket (braket.sty itself has no \ketbra).
        def("ketbra", 2, "{\\vert{#1}\\rangle\\langle{#2}\\vert}");
        def("Ketbra", 2, "{\\left\\vert{#1}\\right\\rangle\\left\\langle{#2}\\right\\vert}");
        return m;
    }();
    return table;
}

Expander::Expander(std::string_view source, MacroTable::Impl &user, const Limits &limits,
                   std::vector<Diagnostic> &diags)
    : user_(user), limits_(limits), diags_(diags)
{
    std::vector<Token> tokens = tokenize(source);
    stack_.assign(tokens.rbegin(), tokens.rend());
    sourceEnd_ = static_cast<uint32_t>(source.size());
    endToken_ = Token::end({sourceEnd_, sourceEnd_});
}

void Expander::diag(Diagnostic::Severity sev, std::string msg, SourceSpan span)
{
    if (diags_.size() < 100) diags_.push_back({sev, std::move(msg), span});
}

Token Expander::nextRaw()
{
    if (stack_.empty()) return endToken_;
    Token t = std::move(stack_.back());
    stack_.pop_back();
    return t;
}

const Token &Expander::peekRaw()
{
    return stack_.empty() ? endToken_ : stack_.back();
}

void Expander::pushBack(Token t)
{
    stack_.push_back(std::move(t));
}

void Expander::pushTokens(const std::vector<Token> &tokens)
{
    for (auto it = tokens.rbegin(); it != tokens.rend(); ++it) stack_.push_back(*it);
    checkBuffer(tokens.empty() ? endToken_ : tokens.front());
}

void Expander::checkBuffer(const Token &cmd)
{
    if (stack_.size() > limits_.maxTokenBuffer)
        throw FatalError("MathJax buffer size exceeded; is there a recursive macro call?", cmd.span);
}

void Expander::countExpansion(const Token &cmd)
{
    if (++expansions_ > limits_.maxExpansions)
        throw FatalError("Maximum macro substitution count exceeded; is there a recursive macro call?", cmd.span);
}

bool Expander::isMacro(const std::string &name) const
{
    return user_.macros.count(name) || builtinMacros().count(name);
}

bool Expander::isUserEnvironment(const std::string &name) const { return user_.envs.count(name) > 0; }

Token Expander::next()
{
    while (expandOnce()) {
    }
    return nextRaw();
}

const Token &Expander::peek()
{
    while (expandOnce()) {
    }
    return peekRaw();
}

void Expander::skipSpaces()
{
    while (peek().isChar(Cat::Space)) nextRaw();
}

void Expander::skipSpacesRaw()
{
    while (peekRaw().isChar(Cat::Space)) nextRaw();
}

bool Expander::expandOnce()
{
    if (stack_.empty()) return false;
    const Token &head = stack_.back();
    if (head.type != Token::Type::Command || head.noexpand) return false;
    const std::string &name = head.name;

    // Definitions are executed here, before the parser sees them.
    if (name == "newcommand" || name == "renewcommand" || name == "providecommand") {
        Token cmd = nextRaw();
        defineNewCommand(cmd, cmd.name == "renewcommand", cmd.name == "providecommand");
        return true;
    }
    if (name == "def" || name == "gdef" || name == "edef" || name == "xdef") {
        Token cmd = nextRaw();
        defineDef(cmd);
        return true;
    }
    if (name == "let") {
        Token cmd = nextRaw();
        defineLet(cmd);
        return true;
    }
    if (name == "DeclareMathOperator") {
        Token cmd = nextRaw();
        defineDeclareMathOperator(cmd);
        return true;
    }
    if (name == "newenvironment" || name == "renewenvironment") {
        Token cmd = nextRaw();
        defineNewEnvironment(cmd);
        return true;
    }
    if (name == "begin" || name == "end") {
        if (user_.envs.empty()) return false;
        Token cmd = nextRaw();
        return expandEnvironment(cmd, cmd.name == "begin");
    }

    auto it = user_.macros.find(name);
    const MacroDef *def = nullptr;
    if (it != user_.macros.end()) def = &it->second;
    else if (auto bit = builtinMacros().find(name); bit != builtinMacros().end()) def = &bit->second;
    if (!def) return false;
    Token cmd = nextRaw();
    MacroDef copy = *def;  // the definition may be replaced while expanding
    return expandMacro(cmd, copy);
}

std::optional<std::vector<Token>> Expander::readArgumentRaw()
{
    skipSpacesRaw();
    const Token &t = peekRaw();
    if (t.isEnd() || t.isChar(Cat::EndGroup)) return std::nullopt;
    if (!t.isChar(Cat::BeginGroup)) return std::vector<Token>{nextRaw()};
    Token open = nextRaw();
    std::vector<Token> out;
    int depth = 1;
    while (true) {
        Token x = nextRaw();
        if (x.isEnd()) {
            diag(Diagnostic::Severity::Error, "Missing close brace", open.span);
            return out;
        }
        if (x.isChar(Cat::BeginGroup)) ++depth;
        if (x.isChar(Cat::EndGroup) && --depth == 0) return out;
        out.push_back(std::move(x));
    }
}

std::optional<std::vector<Token>> Expander::readOptionalRaw()
{
    // LaTeX's \@ifnextchar skips spaces before looking for '['.
    size_t saved = stack_.size();
    std::vector<Token> skipped;
    while (peekRaw().isChar(Cat::Space)) skipped.push_back(nextRaw());
    if (!peekRaw().isChar('[')) {
        for (auto it = skipped.rbegin(); it != skipped.rend(); ++it) stack_.push_back(*it);
        (void)saved;
        return std::nullopt;
    }
    Token open = nextRaw();
    std::vector<Token> out;
    int depth = 0;
    while (true) {
        Token x = nextRaw();
        if (x.isEnd()) {
            diag(Diagnostic::Severity::Error, "Missing ']' for optional argument", open.span);
            return out;
        }
        if (x.isChar(Cat::BeginGroup)) ++depth;
        if (x.isChar(Cat::EndGroup)) --depth;
        if (depth == 0 && x.isChar(']')) return out;
        out.push_back(std::move(x));
    }
}

std::optional<std::string> Expander::readCommandName()
{
    skipSpacesRaw();
    Token t = nextRaw();
    if (t.isChar(Cat::BeginGroup)) {
        skipSpacesRaw();
        Token n = nextRaw();
        skipSpacesRaw();
        Token close = nextRaw();
        if (n.type != Token::Type::Command || !close.isChar(Cat::EndGroup)) {
            // Put back what we can so that parsing continues sensibly.
            if (!close.isEnd()) pushBack(close);
            return std::nullopt;
        }
        return n.name;
    }
    if (t.type == Token::Type::Command) return t.name;
    if (!t.isEnd()) pushBack(t);
    return std::nullopt;
}

std::optional<int> Expander::readParamCount()
{
    auto opt = readOptionalRaw();
    if (!opt) return 0;
    std::string digits;
    for (const Token &t : *opt) {
        if (t.isChar(Cat::Space)) continue;
        if (t.type != Token::Type::Char || t.cp < '0' || t.cp > '9') return std::nullopt;
        digits += static_cast<char>(t.cp);
    }
    if (digits.empty() || digits.size() > 1) return std::nullopt;
    return digits[0] - '0';
}

void Expander::defineNewCommand(const Token &cmd, bool renew, bool provide)
{
    (void)renew;  // MathJax allows redefinition with \newcommand too
    if (peekRaw().isChar('*')) nextRaw();
    auto name = readCommandName();
    if (!name) {
        diag(Diagnostic::Severity::Error, "\\" + cmd.name + " must be followed by a control sequence", cmd.span);
        return;
    }
    auto n = readParamCount();
    if (!n) {
        diag(Diagnostic::Severity::Error, "Illegal number of parameters specified in \\" + cmd.name, cmd.span);
        return;
    }
    MacroDef def;
    def.numParams = *n;
    def.delims.assign(*n + 1, {});
    if (*n > 0) {
        if (auto opt = readOptionalRaw()) def.optDefault = std::move(*opt);
    }
    auto body = readArgumentRaw();
    if (!body) {
        diag(Diagnostic::Severity::Error, "Missing argument for \\" + cmd.name, cmd.span);
        return;
    }
    def.body = std::move(*body);
    if (!markParameters(def.body, *n)) {
        diag(Diagnostic::Severity::Error, "Illegal parameter number in definition of \\" + *name, cmd.span);
        return;
    }
    if (provide && isMacro(*name)) return;
    user_.macros[*name] = std::move(def);
}

void Expander::defineDef(const Token &cmd)
{
    skipSpacesRaw();
    Token nameTok = nextRaw();
    if (nameTok.type != Token::Type::Command) {
        diag(Diagnostic::Severity::Error, "\\" + cmd.name + " must be followed by a control sequence", cmd.span);
        if (!nameTok.isEnd()) pushBack(nameTok);
        return;
    }
    MacroDef def;
    def.delims.emplace_back();
    // Parameter text up to the first '{'.
    while (true) {
        const Token &t = peekRaw();
        if (t.isEnd()) {
            diag(Diagnostic::Severity::Error, "Missing replacement text for \\" + nameTok.name, cmd.span);
            return;
        }
        if (t.isChar(Cat::BeginGroup)) break;
        Token x = nextRaw();
        if (x.isChar(Cat::Parameter)) {
            Token d = nextRaw();
            if (d.type == Token::Type::Char && d.cp == static_cast<char32_t>('1' + def.numParams) && def.numParams < 9) {
                ++def.numParams;
                def.delims.emplace_back();
                continue;
            }
            diag(Diagnostic::Severity::Error, "Parameters must be numbered sequentially", x.span);
            return;
        }
        def.delims.back().push_back(std::move(x));
    }
    auto body = readArgumentRaw();
    def.body = body ? std::move(*body) : std::vector<Token>{};
    if (!markParameters(def.body, def.numParams)) {
        diag(Diagnostic::Severity::Error, "Illegal parameter number in definition of \\" + nameTok.name, cmd.span);
        return;
    }
    user_.macros[nameTok.name] = std::move(def);
}

void Expander::defineLet(const Token &cmd)
{
    skipSpacesRaw();
    Token nameTok = nextRaw();
    if (nameTok.type != Token::Type::Command) {
        diag(Diagnostic::Severity::Error, "\\let must be followed by a control sequence", cmd.span);
        if (!nameTok.isEnd()) pushBack(nameTok);
        return;
    }
    skipSpacesRaw();
    if (peekRaw().isChar('=')) {
        nextRaw();
        if (peekRaw().isChar(Cat::Space)) nextRaw();
    }
    Token target = nextRaw();
    if (target.isEnd()) {
        diag(Diagnostic::Severity::Error, "Missing target for \\let", cmd.span);
        return;
    }
    if (target.type == Token::Type::Command) {
        if (auto it = user_.macros.find(target.name); it != user_.macros.end()) {
            MacroDef copy = it->second;
            user_.macros[nameTok.name] = std::move(copy);
            return;
        }
        if (auto it = builtinMacros().find(target.name); it != builtinMacros().end()) {
            user_.macros[nameTok.name] = it->second;
            return;
        }
    }
    if (target.type == Token::Type::Command && target.name == nameTok.name) {
        user_.macros.erase(nameTok.name);  // \let\a\a: keep primitive meaning
        return;
    }
    MacroDef def;
    def.delims.emplace_back();
    target.noexpand = true;
    def.alias = target;
    user_.macros[nameTok.name] = std::move(def);
}

void Expander::defineDeclareMathOperator(const Token &cmd)
{
    bool star = false;
    if (peekRaw().isChar('*')) {
        nextRaw();
        star = true;
    }
    auto name = readCommandName();
    auto body = readArgumentRaw();
    if (!name || !body) {
        diag(Diagnostic::Severity::Error, "Bad \\DeclareMathOperator", cmd.span);
        return;
    }
    MacroDef def;
    def.delims.emplace_back();
    def.body.push_back(Token::command("operatorname"));
    if (star) def.body.push_back(Token::character('*', Cat::Other));
    def.body.push_back(Token::character('{', Cat::BeginGroup));
    def.body.insert(def.body.end(), body->begin(), body->end());
    def.body.push_back(Token::character('}', Cat::EndGroup));
    user_.macros[*name] = std::move(def);
}

void Expander::defineNewEnvironment(const Token &cmd)
{
    if (peekRaw().isChar('*')) nextRaw();
    auto nameToks = readArgumentRaw();
    if (!nameToks) {
        diag(Diagnostic::Severity::Error, "Missing environment name", cmd.span);
        return;
    }
    std::string name;
    for (const Token &t : *nameToks) name += t.text();
    auto n = readParamCount();
    if (!n) {
        diag(Diagnostic::Severity::Error, "Illegal number of parameters", cmd.span);
        return;
    }
    EnvDef env;
    env.numParams = *n;
    if (*n > 0) {
        if (auto opt = readOptionalRaw()) env.optDefault = std::move(*opt);
    }
    auto b = readArgumentRaw();
    auto e = readArgumentRaw();
    if (!b || !e) {
        diag(Diagnostic::Severity::Error, "Missing begin/end code for environment " + name, cmd.span);
        return;
    }
    env.begin = std::move(*b);
    env.end = std::move(*e);
    if (!markParameters(env.begin, *n)) {
        diag(Diagnostic::Severity::Error, "Illegal parameter in environment " + name, cmd.span);
        return;
    }
    user_.envs[name] = std::move(env);
}

bool Expander::expandEnvironment(const Token &cmd, bool isBegin)
{
    // Peek at the name without consuming in case it is a built-in environment.
    std::vector<Token> consumed;
    while (peekRaw().isChar(Cat::Space)) consumed.push_back(nextRaw());
    auto restore = [&](std::vector<Token> &extra) {
        for (auto it = extra.rbegin(); it != extra.rend(); ++it) stack_.push_back(*it);
        for (auto it = consumed.rbegin(); it != consumed.rend(); ++it) stack_.push_back(*it);
        Token c = cmd;
        c.noexpand = true;  // the parser handles it
        stack_.push_back(c);
    };
    if (!peekRaw().isChar(Cat::BeginGroup)) {
        std::vector<Token> none;
        restore(none);
        return false;
    }
    std::vector<Token> group;
    group.push_back(nextRaw());
    std::string name;
    while (!peekRaw().isEnd() && !peekRaw().isChar(Cat::EndGroup) && !peekRaw().isChar(Cat::BeginGroup)) {
        Token t = nextRaw();
        name += t.text();
        group.push_back(t);
    }
    if (!peekRaw().isChar(Cat::EndGroup) || !user_.envs.count(name)) {
        restore(group);
        return false;
    }
    nextRaw();  // '}'
    countExpansion(cmd);
    const EnvDef env = user_.envs.at(name);
    if (isBegin) {
        std::vector<std::vector<Token>> args;
        int first = 0;
        if (env.optDefault) {
            auto opt = readOptionalRaw();
            args.push_back(opt ? *opt : *env.optDefault);
            first = 1;
        }
        for (int i = first; i < env.numParams; ++i) {
            auto a = readArgumentRaw();
            if (!a) {
                diag(Diagnostic::Severity::Error, "Missing argument for environment " + name, cmd.span);
                a = std::vector<Token>{};
            }
            args.push_back(std::move(*a));
        }
        std::vector<Token> out;
        out.push_back(Token::command("begingroup", cmd.span));
        for (const Token &t : env.begin) {
            if (t.isChar(Cat::Parameter) && t.cp >= 1 && t.cp <= 9) {
                for (const Token &a : args[t.cp - 1]) out.push_back(a);
            } else {
                Token c = t;
                if (c.isChar(Cat::Parameter)) c.cp = '#';
                c.span = cmd.span;
                out.push_back(c);
            }
        }
        pushTokens(out);
    } else {
        std::vector<Token> out = env.end;
        for (Token &t : out) t.span = cmd.span;
        out.push_back(Token::command("endgroup", cmd.span));
        pushTokens(out);
    }
    return true;
}

std::optional<std::vector<Token>> Expander::readDelimited(const std::vector<Token> &delim, const Token &cmd)
{
    std::vector<Token> out;
    int depth = 0;
    while (true) {
        Token x = nextRaw();
        if (x.isEnd()) {
            diag(Diagnostic::Severity::Error, "Runaway argument for \\" + cmd.name + "?", cmd.span);
            return std::nullopt;
        }
        if (x.isChar(Cat::BeginGroup)) ++depth;
        if (x.isChar(Cat::EndGroup)) {
            if (depth == 0) {
                diag(Diagnostic::Severity::Error, "Argument of \\" + cmd.name + " has an extra }", x.span);
                pushBack(x);
                return std::nullopt;
            }
            --depth;
        }
        out.push_back(std::move(x));
        if (depth == 0 && out.size() >= delim.size()) {
            bool match = true;
            for (size_t k = 0; k < delim.size(); ++k) {
                if (!out[out.size() - delim.size() + k].sameMeaning(delim[k])) {
                    match = false;
                    break;
                }
            }
            if (match) {
                out.resize(out.size() - delim.size());
                // Strip one pair of braces around the whole argument.
                if (out.size() >= 2 && out.front().isChar(Cat::BeginGroup) && out.back().isChar(Cat::EndGroup)) {
                    int d = 0;
                    bool whole = true;
                    for (size_t k = 0; k < out.size(); ++k) {
                        if (out[k].isChar(Cat::BeginGroup)) ++d;
                        if (out[k].isChar(Cat::EndGroup)) --d;
                        if (d == 0 && k + 1 < out.size()) {
                            whole = false;
                            break;
                        }
                    }
                    if (whole) out = std::vector<Token>(out.begin() + 1, out.end() - 1);
                }
                return out;
            }
        }
    }
}

bool Expander::expandMacro(const Token &cmd, const MacroDef &def)
{
    countExpansion(cmd);
    if (def.alias) {
        Token t = *def.alias;
        t.span = cmd.span;
        pushBack(std::move(t));
        return true;
    }
    // Leading delimiter (\def\a.#1{...} requires "." right after \a).
    for (const Token &d : def.delims.empty() ? std::vector<Token>{} : def.delims[0]) {
        Token x = nextRaw();
        if (!x.sameMeaning(d)) {
            diag(Diagnostic::Severity::Error, "Use of \\" + cmd.name + " doesn't match its definition", cmd.span);
            if (!x.isEnd()) pushBack(x);
            return true;
        }
    }
    std::vector<std::vector<Token>> args;
    args.reserve(def.numParams);
    for (int i = 0; i < def.numParams; ++i) {
        if (i == 0 && def.optDefault) {
            auto opt = readOptionalRaw();
            args.push_back(opt ? std::move(*opt) : *def.optDefault);
            continue;
        }
        const std::vector<Token> &delim = def.delims.size() > static_cast<size_t>(i + 1) ? def.delims[i + 1] : std::vector<Token>{};
        if (delim.empty()) {
            auto a = readArgumentRaw();
            if (!a) {
                diag(Diagnostic::Severity::Error, "Missing argument for \\" + cmd.name, cmd.span);
                a = std::vector<Token>{};
            }
            args.push_back(std::move(*a));
        } else {
            auto a = readDelimited(delim, cmd);
            args.push_back(a ? std::move(*a) : std::vector<Token>{});
        }
    }
    size_t total = def.body.size();
    for (const Token &t : def.body)
        if (t.isChar(Cat::Parameter) && t.cp >= 1 && t.cp <= 9) total += args[t.cp - 1].size();
    if (total + stack_.size() > limits_.maxTokenBuffer)
        throw FatalError("MathJax buffer size exceeded; is there a recursive macro call?", cmd.span);
    std::vector<Token> out;
    out.reserve(total);
    for (const Token &t : def.body) {
        if (t.isChar(Cat::Parameter) && t.cp >= 1 && t.cp <= 9) {
            for (const Token &a : args[t.cp - 1]) out.push_back(a);
        } else {
            Token c = t;
            if (c.isChar(Cat::Parameter)) c.cp = '#';
            c.span = cmd.span;
            out.push_back(std::move(c));
        }
    }
    pushTokens(out);
    return true;
}

}  // namespace mathset::tex
