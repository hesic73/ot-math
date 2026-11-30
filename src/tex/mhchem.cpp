// Subset of mhchem \ce / \pu (mhchemParser 4.2 / mhchem.sty 4).
//
// The output is TeX: element runs in \mathrm, digit subscripts as
// \vphantom{A}_{\smash[t]{…}} (so the box matches LuaLaTeX), charges as
// superscripts, and reaction arrows as \mharrow (a 2em extensible arrow,
// which is what mhchem ships out). Not the whole state machine — bonds of
// type ~, oxidation states beyond ^{…}, and crystal-system states are left
// as a best-effort copy.
#include "parser_impl.h"
#include "utf8.h"

#include <cctype>
#include <string>

namespace mathset::tex {
namespace {

struct In {
    std::string_view s;
    size_t i = 0;

    bool eof() const { return i >= s.size(); }
    char32_t peek() const
    {
        size_t j = i;
        if (j >= s.size()) return 0;
        return utf8::decode(s, j);
    }
    char32_t get()
    {
        if (i >= s.size()) return 0;
        return utf8::decode(s, i);
    }
    bool eat(std::string_view t)
    {
        if (s.substr(i).starts_with(t)) {
            i += t.size();
            return true;
        }
        return false;
    }
    void skipSpaces()
    {
        while (!eof() && (s[i] == ' ' || s[i] == '\t')) ++i;
    }
    /// True if [i, i+n) is `t`, not consuming.
    bool starts(std::string_view t) const { return s.substr(i).starts_with(t); }
};

bool isLetter(char32_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool isDigit(char32_t c) { return c >= '0' && c <= '9'; }
bool isUpper(char32_t c) { return c >= 'A' && c <= 'Z'; }
bool isLower(char32_t c) { return c >= 'a' && c <= 'z'; }

/// A chemical group can start here (letter, parenthesis, command, prescript).
bool groupStart(const In &in)
{
    const char32_t c = in.peek();
    if (isLetter(c) || c == '(' || c == '[' || c == '\\' || c == '{') return true;
    if (c == '^' || c == '_') {
        // prescript ^{…} or _{…}, not a bare ^ gas arrow
        const size_t j = in.i + 1;
        if (j < in.s.size() && (in.s[j] == '{' || isDigit(static_cast<unsigned char>(in.s[j])))) return true;
    }
    return false;
}

std::string subOf(const std::string &body)
{
    return "{\\vphantom{A}}_{\\smash[t]{" + body + "}}";
}
/// Letter superscripts (oxidation numbers ^{II}) are upright; digits stay math.
std::string mathrmIfLetters(const std::string &body)
{
    if (body.empty()) return body;
    for (unsigned char c : body)
        if (!std::isalpha(c)) return body;
    return "\\mathrm{" + body + "}";
}
std::string supOf(const std::string &body) { return "{\\vphantom{A}}^{" + body + "}"; }

/// Isotope prescript, matching mhchem's \hphantom/\llap construction.
std::string isotope(const std::string &sup, const std::string &sub)
{
    // \mathllap, not \llap: \llap reads a text argument, where \smash is unknown.
    return "{\\vphantom{A}}^{\\hphantom{" + sup + "}}_{\\hphantom{" + sub + "}}\\mkern-1.5mu"
           "{\\vphantom{A}}^{\\smash[t]{\\vphantom{2}}\\mathllap{" + sup + "}}"
           "_{\\vphantom{2}\\mathllap{\\smash[t]{" + sub + "}}}";
}

class Ce {
public:
    explicit Ce(std::string_view in) : in_{in} {}

    std::string run()
    {
        out_ = "{";
        equation(false);
        out_ += "}";
        return out_;
    }

private:
    In in_;
    std::string out_;

    void equation(bool inner)
    {
        while (!in_.eof()) {
            const bool skipped = skipSpacesCounted();
            if (in_.eof()) break;
            if (!inner && tryArrow()) continue;
            if (!inner && in_.peek() == '+') {
                in_.get();
                out_ += "{}+{} ";
                continue;
            }
            if (in_.peek() == '.' || in_.peek() == '*') {
                in_.get();
                out_ += "\\,{\\cdot}\\,";
                continue;
            }
            if (!inner && in_.peek() == 'v' && !isLetter(nextAfter(1))) {
                in_.get();
                // mhchem.sty inserts a tie before the arrow; a math space would vanish.
                // \mathord so the tie is the only space; a Rel would also take thickmuskip.
                out_ += "~\\mathord{\\downarrow}";
                continue;
            }
            // A ^ with no space before it (H2^) is dropped; "H2 ^" and a
            // leading ^ are the gas arrow.
            if (!inner && in_.peek() == '^' && !groupStart(in_)) {
                if (skipped) {
                    in_.get();
                    out_ += "~\\mathord{\\uparrow}";
                } else {
                    in_.get();
                }
                continue;
            }
            molecule();
        }
    }

    bool skipSpacesCounted()
    {
        const size_t before = in_.i;
        in_.skipSpaces();
        return in_.i != before;
    }

    /// Character `ahead` code points past i, or 0 if the input ends first.
    char32_t nextAfter(int ahead) const
    {
        size_t j = in_.i;
        char32_t c = 0;
        for (int k = 0; k <= ahead; ++k) {
            if (j >= in_.s.size()) return 0;
            c = utf8::decode(in_.s, j);
        }
        return c;
    }

    bool tryArrow()
    {
        std::string kind;
        if (in_.eat("<->")) kind = "<->";
        else if (in_.eat("<=>>")) kind = "<=>>";
        else if (in_.eat("<<=>")) kind = "<<=>";
        else if (in_.eat("<=>")) kind = "<=>";
        else if (in_.eat("->")) kind = "->";
        else if (in_.eat("<-")) kind = "<-";
        else return false;
        // Labels are [above][below] with no space before '['. "-> [x]" and
        // "->[x] [y]" leave the bracket as a formula (mhchem).
        std::string above, below;
        bool hasAbove = false, hasBelow = false;
        if (in_.peek() == '[') {
            above = translatePiece(readBracket());
            hasAbove = true;
            if (in_.peek() == '[') {
                below = translatePiece(readBracket());
                hasBelow = true;
            }
        }
        // First bracket is the label above the arrow (mhchem), second below.
        out_ += "\\mharrow{" + kind + "}";
        if (hasBelow) out_ += "[" + below + "]";
        out_ += "{" + (hasAbove ? above : std::string()) + "}";
        return true;
    }

    std::string readBracket()
    {
        in_.get();  // [
        std::string body;
        int depth = 1;
        while (!in_.eof() && depth > 0) {
            const char32_t c = in_.get();
            if (c == '[') ++depth;
            if (c == ']') {
                if (--depth == 0) break;
            }
            utf8::append(body, c);
        }
        return body;
    }

    /// One ce expression used as an arrow label (no outer braces).
    static std::string translatePiece(const std::string &piece)
    {
        Ce inner(piece);
        std::string t = inner.run();
        if (t.size() >= 2 && t.front() == '{' && t.back() == '}') return t.substr(1, t.size() - 2);
        return t;
    }

    void molecule()
    {
        // $...$ is math, copied through, with a thin space before a formula.
        if (in_.peek() == '$') {
            in_.get();
            while (!in_.eof() && in_.peek() != '$') utf8::append(out_, in_.get());
            if (in_.peek() == '$') in_.get();
            in_.skipSpaces();
            if (groupStart(in_) || isDigit(in_.peek())) out_ += "\\,";
        }
        // Single lowercase variable: nH2O, n-H2O.
        if (isLower(in_.peek()) && (isUpper(nextAfter(1)) || (nextAfter(1) == ' ' && formulaAfterSpaces()))) {
            utf8::append(out_, in_.get());
            in_.skipSpaces();
            out_ += "\\,";
        } else if (isLower(in_.peek()) && nextAfter(1) == '-') {
            utf8::append(out_, in_.get());
            in_.get();
            out_ += " \\text{-}";
        } else if (tryFraction()) {
            // emitted inside tryFraction
        } else if (isDigit(in_.peek())) {
            const size_t save = in_.i;
            std::string num;
            while (isDigit(in_.peek())) utf8::append(num, in_.get());
            const size_t after = in_.i;
            in_.skipSpaces();
            if (groupStart(in_)) {
                out_ += num;
                out_ += "\\,";
            } else {
                in_.i = after;
                out_ += num;
                return;
            }
            (void)save;
        }
        // \frac{a}{b} glued to the following formula (no thin space).
        if (in_.starts("\\frac") || in_.starts("\\dfrac") || in_.starts("\\tfrac")) {
            copyCommand();
        }
        // Items of one molecule, including bonds and a trailing state.
        while (!in_.eof() && groupStart(in_)) {
            if (in_.peek() == '(' && looksLikeState()) {
                tryState();
                break;
            }
            item();
            // "->" is an arrow, not a bond or a charge. Leave it for equation().
            if (in_.starts("->") || in_.starts("<-") || in_.starts("<->") || in_.starts("<=>") ||
                in_.starts("<=>>") || in_.starts("<<=>"))
                break;
            if (in_.peek() == '-' || in_.peek() == '=' || in_.peek() == '#') {
                const char bond = static_cast<char>(in_.peek());
                const size_t save = in_.i;
                in_.get();
                if (groupStart(in_)) {
                    if (bond == '-') out_ += "{-}";
                    else if (bond == '=') out_ += "{=}";
                    else out_ += "{\\equiv}";
                } else {
                    in_.i = save;
                    break;
                }
            } else if (!groupStart(in_)) {
                break;
            }
        }
        // (aq) (s) (l) (g) and similar 1–3 letter lowercase states.
        if (in_.peek() == '(') tryState();
    }

    /// True when, skipping spaces, a formula (not another operator) follows.
    bool formulaAfterSpaces() const
    {
        In look = in_;
        if (look.eof()) return false;
        look.get();  // the lowercase letter still under peek()
        look.skipSpaces();
        return groupStart(look) || isDigit(look.peek());
    }

    bool tryFraction()
    {
        if (!isDigit(in_.peek())) return false;
        const size_t save = in_.i;
        std::string a, b;
        while (isDigit(in_.peek())) utf8::append(a, in_.get());
        if (in_.peek() != '/' ) {
            in_.i = save;
            return false;
        }
        in_.get();
        if (!isDigit(in_.peek())) {
            in_.i = save;
            return false;
        }
        while (isDigit(in_.peek())) utf8::append(b, in_.get());
        out_ += "\\mathchoice{\\textstyle\\frac{" + a + "}{" + b + "}}{\\frac{" + a + "}{" + b + "}}{\\frac{" + a +
                "}{" + b + "}}{\\frac{" + a + "}{" + b + "}}\\,";
        in_.skipSpaces();
        return true;
    }

    void item()
    {
        if (in_.starts("\\bond")) {
            in_.i += 5;
            if (in_.peek() == '{') {
                const std::string spec = readBrace();
                if (spec == "=") out_ += "{=}";
                else if (spec == "#") out_ += "{\\equiv}";
                else if (spec == "~") out_ += "{\\equiv}";
                else out_ += "{-}";
            }
            return;
        }
        if ((in_.peek() == '^' || in_.peek() == '_') && groupStart(in_)) {
            std::string sup, sub;
            readPrescript(sup, sub);
            out_ += isotope(sup, sub);
            if (isLetter(in_.peek())) {
                out_ += "\\mathrm{";
                while (isLetter(in_.peek())) utf8::append(out_, in_.get());
                out_ += "}";
            }
            scripts();
            return;
        }
        if (in_.peek() == '(' || in_.peek() == '[') {
            const char32_t open = in_.get();
            const char32_t close = open == '(' ? ')' : ']';
            utf8::append(out_, open);
            // Inside a group, only formula items (no top-level + / arrows).
            while (!in_.eof() && in_.peek() != close) {
                if (in_.peek() == ' ') {
                    in_.get();
                    continue;
                }
                if (!groupStart(in_) && in_.peek() != '-' && in_.peek() != '=' && in_.peek() != '#') break;
                if (in_.peek() == '-' || in_.peek() == '=' || in_.peek() == '#') {
                    const char bond = static_cast<char>(in_.get());
                    if (bond == '-') out_ += "{-}";
                    else if (bond == '=') out_ += "{=}";
                    else out_ += "{\\equiv}";
                    continue;
                }
                item();
            }
            if (in_.peek() == close) in_.get();
            utf8::append(out_, close);
            scripts();
            return;
        }
        if (in_.peek() == '\\') {
            const size_t before = out_.size();
            copyCommand();
            // \alpha-glucose: a hyphen after a command is a text hyphen.
            if (in_.peek() == '-' && (isLetter(nextAfter(1)) || nextAfter(1) == '\\')) {
                in_.get();
                out_ += "\\text{-}";
            }
            (void)before;
            scripts();
            return;
        }
        if (in_.peek() == '{') {
            // {}^{14}_{6}C — a leading empty group before a prescript.
            const std::string inner = readBrace();
            if (inner.empty() && (in_.peek() == '^' || in_.peek() == '_')) {
                out_ += "\\mkern2mu";
                item();
            } else {
                out_ += "{";
                out_ += Ce(inner).translatePiece(inner);
                out_ += "}";
                scripts();
            }
            return;
        }
        if (isLetter(in_.peek())) {
            out_ += "\\mathrm{";
            while (isLetter(in_.peek())) utf8::append(out_, in_.get());
            out_ += "}";
            scripts();
            return;
        }
        // Unknown character: copy it so the input isn't dropped silently.
        utf8::append(out_, in_.get());
    }

    void readPrescript(std::string &sup, std::string &sub)
    {
        auto one = [&](std::string &dst) {
            if (in_.peek() == '{') dst = readBrace();
            else {
                while (isDigit(in_.peek())) utf8::append(dst, in_.get());
            }
        };
        if (in_.peek() == '^') {
            in_.get();
            one(sup);
        }
        if (in_.peek() == '_') {
            in_.get();
            one(sub);
        }
        if (sup.empty() && in_.peek() == '^') {
            in_.get();
            one(sup);
        }
    }

    void scripts()
    {
        while (!in_.eof()) {
            if (in_.starts("->") || in_.starts("<-") || in_.starts("<->") || in_.starts("<=>") ||
                in_.starts("<=>>") || in_.starts("<<=>"))
                break;
            if (isDigit(in_.peek())) {
                std::string d;
                while (isDigit(in_.peek())) utf8::append(d, in_.get());
                out_ += subOf(d);
                continue;
            }
            if (in_.peek() == '^') {
                const size_t save = in_.i;
                in_.get();
                const std::string body = readSupBody();
                if (body.empty()) {
                    in_.i = save;
                    break;
                }
                out_ += supOf(mathrmIfLetters(body));
                continue;
            }
            if (in_.peek() == '_') {
                in_.get();
                std::string b;
                if (in_.peek() == '{') b = readBrace();
                else if (isLetter(in_.peek()) || isDigit(in_.peek())) utf8::append(b, in_.get());
                out_ += subOf(b);
                continue;
            }
            // Charge glued on: e-, OH-, Fe2+, A+B (the + is a charge, B follows).
            // A charge after a subscript is its own superscript atom
            // ({\vphantom{A}}_{4}{\vphantom{A}}^{2-}), not a script on the
            // subscript's base. That is mhchem v4's staggered-flat layout and
            // what MathJax's mhchem texify emits when dType is not 'kv'.
            // layout=stacked (one base, 2− directly above 4) is an option
            // neither oracle uses by default; it is ~0.45em narrower.
            if ((in_.peek() == '+' || in_.peek() == '-') && !bondNext()) {
                const char32_t c = in_.get();
                out_ += supOf(c == '+' ? "+" : "-");
                continue;
            }
            break;
        }
    }

    bool bondNext() const
    {
        if (in_.peek() != '-' && in_.peek() != '=' && in_.peek() != '#') return false;
        In look = in_;
        look.get();
        return groupStart(look);
    }

    std::string readSupBody()
    {
        if (in_.peek() == '{') return readBrace();
        std::string b;
        if (in_.peek() == '+' || in_.peek() == '-') {
            utf8::append(b, in_.get());
            return b;
        }
        while (isDigit(in_.peek())) utf8::append(b, in_.get());
        if (in_.peek() == '+' || in_.peek() == '-') utf8::append(b, in_.get());
        else if (b.empty() && isLetter(in_.peek())) utf8::append(b, in_.get());
        return b;
    }

    std::string readBrace()
    {
        if (in_.peek() != '{') return {};
        in_.get();
        std::string body;
        int depth = 1;
        while (!in_.eof() && depth > 0) {
            const char32_t c = in_.get();
            if (c == '{') ++depth;
            else if (c == '}') {
                if (--depth == 0) break;
            }
            utf8::append(body, c);
        }
        return body;
    }

    void copyCommand()
    {
        in_.get();  // backslash
        std::string name;
        while (isLetter(in_.peek())) utf8::append(name, in_.get());
        if (name == "frac" || name == "dfrac" || name == "tfrac" || name == "overset" || name == "underset") {
            const std::string a = in_.peek() == '{' ? readBrace() : "";
            const std::string b = in_.peek() == '{' ? readBrace() : "";
            out_ += "\\" + name + "{" + a + "}{" + b + "}";
            return;
        }
        if (!name.empty() && in_.peek() == '{') {
            // \ce{...} nested, or \color{...}{...} — re-enter for \ce, copy otherwise.
            if (name == "ce") {
                out_ += translatePiece(readBrace());
                return;
            }
            out_ += "\\" + name + "{" + readBrace() + "}";
            if (in_.peek() == '{') out_ += "{" + readBrace() + "}";
            return;
        }
        out_ += "\\mathrm{\\" + name + "}";
    }

    bool looksLikeState() const
    {
        if (in_.peek() != '(') return false;
        size_t j = in_.i + 1;
        int n = 0;
        while (j < in_.s.size() && isLower(static_cast<unsigned char>(in_.s[j])) && n < 4) {
            ++j;
            ++n;
        }
        return n >= 1 && n <= 3 && j < in_.s.size() && in_.s[j] == ')';
    }

    void tryState()
    {
        in_.get();  // (
        std::string name;
        while (isLower(in_.peek())) utf8::append(name, in_.get());
        if (in_.peek() == ')') in_.get();
        out_ += "\\mskip2mu (\\mathrm{" + name + "})";
    }
};

// ---- \pu -----------------------------------------------------------------

class Pu {
public:
    explicit Pu(std::string_view in) : in_{in} {}

    std::string run()
    {
        out_ = "{";
        number();
        in_.skipSpaces();
        if (!in_.eof()) {
            if (!out_.empty() && out_.back() != '{') out_ += "~";
            units();
        }
        out_ += "}";
        return out_;
    }

private:
    In in_;
    std::string out_;

    void number()
    {
        if (!(isDigit(in_.peek()) || in_.peek() == '.')) return;
        std::string mant;
        while (isDigit(in_.peek()) || in_.peek() == '.') utf8::append(mant, in_.get());
        out_ += mant;
        if (in_.peek() == 'e' || in_.peek() == 'E') {
            in_.get();
            std::string exp;
            if (in_.peek() == '+' || in_.peek() == '-') utf8::append(exp, in_.get());
            while (isDigit(in_.peek())) utf8::append(exp, in_.get());
            out_ += "\\cdot 10^{" + exp + "}";
        }
    }

    void units()
    {
        // A // splits the surrounding units into a fraction.
        const std::string all = std::string(in_.s.substr(in_.i));
        const auto slash = all.find("//");
        if (slash != std::string::npos) {
            const std::string L = unitList(all.substr(0, slash));
            const std::string R = unitList(all.substr(slash + 2));
            out_ += "\\mathchoice{\\textstyle\\frac{" + L + "}{" + R + "}}{\\frac{" + L + "}{" + R + "}}{\\frac{" + L +
                    "}{" + R + "}}{\\frac{" + L + "}{" + R + "}}";
            in_.i = in_.s.size();
            return;
        }
        out_ += unitList(all);
        in_.i = in_.s.size();
    }

    static std::string unitList(std::string_view s)
    {
        In in{s, 0};
        std::string o;
        bool first = true;
        while (!in.eof()) {
            in.skipSpaces();
            if (in.eof()) break;
            if (!first) {
                if (in.peek() == '/') {
                    in.get();
                    o += "/";
                    in.skipSpaces();
                } else if (in.peek() == '*') {
                    in.get();
                    o += "\\mkern1mu{\\cdot}\\mkern1mu ";
                } else {
                    o += "\\mkern3mu ";
                }
            }
            first = false;
            o += oneUnit(in);
        }
        return o;
    }

    static std::string oneUnit(In &in)
    {
        if (in.peek() == 0xB0) {  // °
            in.get();
            std::string rest;
            while (isLetter(in.peek())) utf8::append(rest, in.get());
            return "\\mathrm{{}^{\\circ}" + rest + "}";
        }
        std::string name;
        while (isLetter(in.peek())) utf8::append(name, in.get());
        std::string sup;
        if (in.peek() == '^') {
            in.get();
            if (in.peek() == '{') {
                // rare in \pu; read a brace
                in.get();
                while (!in.eof() && in.peek() != '}') utf8::append(sup, in.get());
                if (in.peek() == '}') in.get();
            } else {
                if (in.peek() == '+' || in.peek() == '-') utf8::append(sup, in.get());
                while (isDigit(in.peek())) utf8::append(sup, in.get());
            }
        } else if (in.peek() == '-' && isDigit(nextDigit(in))) {
            utf8::append(sup, in.get());
            while (isDigit(in.peek())) utf8::append(sup, in.get());
        }
        if (sup.empty()) return "\\mathrm{" + name + "}";
        return "\\mathrm{" + name + "^{" + sup + "}}";
    }

    static bool nextDigit(const In &in)
    {
        if (in.i + 1 >= in.s.size()) return false;
        return isDigit(static_cast<unsigned char>(in.s[in.i + 1]));
    }
};

}  // namespace

std::string mhchemToTex(std::string_view input, bool physicalUnits)
{
    if (physicalUnits) return Pu(input).run();
    return Ce(input).run();
}

}  // namespace mathset::tex
