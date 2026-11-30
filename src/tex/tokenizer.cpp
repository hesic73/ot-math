#include "token.h"
#include "utf8.h"

namespace mathset::tex {

Cat catcodeOf(char32_t cp)
{
    switch (cp) {
    case '{': return Cat::BeginGroup;
    case '}': return Cat::EndGroup;
    case '$': return Cat::MathShift;
    case '&': return Cat::AlignTab;
    case '#': return Cat::Parameter;
    case '^': return Cat::Superscript;
    case '_': return Cat::Subscript;
    case ' ': case '\t': case '\n': case '\r': return Cat::Space;
    case '~': return Cat::Active;
    default: break;
    }
    if ((cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z')) return Cat::Letter;
    return Cat::Other;
}

std::string Token::text() const
{
    switch (type) {
    case Type::Command: return "\\" + name;
    case Type::Char: return utf8::encode(cp);
    case Type::End: return "";
    }
    return "";
}

static bool isAsciiLetter(char32_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

std::vector<Token> tokenize(std::string_view src, uint32_t off)
{
    std::vector<Token> out;
    enum class State { NewLine, Mid, SkipBlanks } state = State::NewLine;
    size_t i = 0;
    auto span = [&](size_t b, size_t e) { return SourceSpan{static_cast<uint32_t>(b + off), static_cast<uint32_t>(e + off)}; };

    while (i < src.size()) {
        const size_t start = i;
        char32_t c = utf8::decode(src, i);
        if (c == '\r') {
            // Treat CR LF and lone CR as a single end of line.
            if (i < src.size() && src[i] == '\n') ++i;
            c = '\n';
        }
        if (c == '\\') {
            if (i >= src.size()) {
                // A lone trailing backslash: TeX would read the end-of-line
                // character. Produce "\ " (control space), which is harmless.
                out.push_back(Token::command(" ", span(start, i)));
                state = State::SkipBlanks;
                continue;
            }
            size_t j = i;
            char32_t n = utf8::decode(src, j);
            if (isAsciiLetter(n)) {
                size_t k = i;
                while (k < src.size() && isAsciiLetter(static_cast<unsigned char>(src[k]))) ++k;
                out.push_back(Token::command(std::string(src.substr(i, k - i)), span(start, k)));
                i = k;
                state = State::SkipBlanks;
            } else {
                if (n == '\r' || n == '\n' || n == '\t') n = ' ';
                if (n == '\r' && j < src.size() && src[j] == '\n') ++j;
                out.push_back(Token::command(utf8::encode(n), span(start, j)));
                i = j;
                state = n == ' ' ? State::SkipBlanks : State::Mid;
            }
            continue;
        }
        if (c == '%') {
            while (i < src.size() && src[i] != '\n' && src[i] != '\r') ++i;
            if (i < src.size()) {
                if (src[i] == '\r' && i + 1 < src.size() && src[i + 1] == '\n') ++i;
                ++i;
            }
            state = State::NewLine;
            continue;
        }
        Cat cat = catcodeOf(c);
        if (cat == Cat::Space) {
            if (c == '\n') {
                if (state == State::NewLine) {
                    out.push_back(Token::command("par", span(start, i)));
                    state = State::SkipBlanks;
                    // Further blank lines are absorbed until something else appears.
                    continue;
                }
                if (state == State::Mid) out.push_back(Token::character(' ', Cat::Space, span(start, i)));
                state = State::NewLine;
                continue;
            }
            if (state == State::Mid) {
                out.push_back(Token::character(' ', Cat::Space, span(start, i)));
                state = State::SkipBlanks;
            }
            continue;
        }
        out.push_back(Token::character(c, cat, span(start, i)));
        state = State::Mid;
    }
    return out;
}

std::string tokensToString(const std::vector<Token> &tokens)
{
    std::string s;
    for (const Token &t : tokens) {
        if (!s.empty()) s += ' ';
        s += t.text();
    }
    return s;
}

}  // namespace mathset::tex
