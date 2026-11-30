// Tokens and the tokenizer (internal).
#pragma once

#include "mathset/ast.h"

#include <string>
#include <string_view>
#include <vector>

namespace mathset::tex {

/// TeX category codes we distinguish. Catcodes are fixed (no \catcode).
enum class Cat : uint8_t {
    BeginGroup,   // {
    EndGroup,     // }
    MathShift,    // $
    AlignTab,     // &
    Parameter,    // #
    Superscript,  // ^
    Subscript,    // _
    Space,        // space, tab, newline (collapsed)
    Letter,       // a-z A-Z
    Other,        // everything else, including non-ASCII
    Active,       // ~
};

struct Token {
    enum class Type : uint8_t { Char, Command, End };
    Type type = Type::End;
    Cat cat = Cat::Other;     ///< Char only
    char32_t cp = 0;          ///< Char only
    std::string name;         ///< Command only: name without backslash ("frac", ",", " ")
    SourceSpan span;
    /// Set on tokens produced by \noexpand-like mechanisms or \let aliases to
    /// stop further expansion. (Currently only used internally.)
    bool noexpand = false;

    bool isEnd() const { return type == Type::End; }
    bool isCommand() const { return type == Type::Command; }
    bool isCommand(std::string_view n) const { return type == Type::Command && name == n; }
    bool isChar(Cat c) const { return type == Type::Char && cat == c; }
    bool isChar(char32_t c) const { return type == Type::Char && cp == c; }
    bool sameMeaning(const Token &o) const
    {
        if (type != o.type) return false;
        if (type == Type::Command) return name == o.name;
        if (type == Type::Char) return cp == o.cp && cat == o.cat;
        return true;
    }

    static Token command(std::string n, SourceSpan s = {})
    {
        Token t;
        t.type = Type::Command;
        t.name = std::move(n);
        t.span = s;
        return t;
    }
    static Token character(char32_t c, Cat cat, SourceSpan s = {})
    {
        Token t;
        t.type = Type::Char;
        t.cp = c;
        t.cat = cat;
        t.span = s;
        return t;
    }
    static Token end(SourceSpan s = {})
    {
        Token t;
        t.span = s;
        return t;
    }

    /// Source-like text of the token ("\\frac", "x", "{").
    std::string text() const;
};

Cat catcodeOf(char32_t cp);

/// Tokenizes a whole string following TeX's reading rules (TeXbook ch. 8):
/// spaces after control words are skipped, runs of spaces collapse, a blank
/// line becomes \par, '%' starts a comment. Never fails.
std::vector<Token> tokenize(std::string_view source, uint32_t spanOffset = 0);

/// Debug representation of a token list, e.g. "\\frac {a} {b}".
std::string tokensToString(const std::vector<Token> &tokens);

}  // namespace mathset::tex
