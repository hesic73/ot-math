// Macro definitions and the macro expander (internal).
#pragma once

#include "mathset/parser.h"
#include "token.h"

#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace mathset::tex {

/// A macro meaning. Parameter references in `body` are Char tokens with
/// cat == Parameter and cp == 1..9; a literal '#' (from "##") is cat ==
/// Parameter with cp == '#'.
struct MacroDef {
    int numParams = 0;
    /// delims[0]: tokens that must follow the macro name (\def\a.#1{..});
    /// delims[i]: delimiter after parameter i (empty = undelimited).
    std::vector<std::vector<Token>> delims;
    std::vector<Token> body;
    /// \newcommand optional first parameter default.
    std::optional<std::vector<Token>> optDefault;
    /// \let to a non-macro token: expands to this single token.
    std::optional<Token> alias;
};

struct EnvDef {
    int numParams = 0;
    std::optional<std::vector<Token>> optDefault;
    std::vector<Token> begin, end;
};

}  // namespace mathset::tex

namespace mathset {
struct MacroTable::Impl {
    std::unordered_map<std::string, tex::MacroDef> macros;
    std::unordered_map<std::string, tex::EnvDef> envs;
};
}  // namespace mathset

namespace mathset::tex {

/// Thrown for unrecoverable problems (resource limits). Caught by parse().
struct FatalError : std::runtime_error {
    FatalError(const std::string &m, SourceSpan s) : std::runtime_error(m), span(s) {}
    SourceSpan span;
};

/// Built-in macros written in TeX (\iff, \pmod, \bmod, ...).
const std::unordered_map<std::string, MacroDef> &builtinMacros();

/// Converts "#1" pairs in a token list into parameter tokens. Returns false
/// on a malformed reference (e.g. #0 or # at the end).
bool markParameters(std::vector<Token> &body, int numParams);

/// Pulls tokens from the source, expanding macros and executing definitions
/// (\newcommand, \def, \let, ...). The parser consumes its output.
class Expander {
public:
    Expander(std::string_view source, MacroTable::Impl &user, const Limits &limits,
             std::vector<Diagnostic> &diags);

    /// Next fully expanded token (End at end of input).
    Token next();
    /// Peeks the next fully expanded token without consuming it.
    const Token &peek();
    /// Next token without expansion.
    Token nextRaw();
    const Token &peekRaw();
    void pushBack(Token t);
    /// Pushes tokens so that tokens[0] is read next.
    void pushTokens(const std::vector<Token> &tokens);

    /// Skips space tokens (expanding macros as needed).
    void skipSpaces();
    void skipSpacesRaw();

    /// Reads a TeX undelimited argument without expanding: a balanced group
    /// (braces stripped) or one token. nullopt at end of input / before '}'.
    std::optional<std::vector<Token>> readArgumentRaw();
    /// Reads "[...]" if present (balanced w.r.t. braces).
    std::optional<std::vector<Token>> readOptionalRaw();

    /// Whether a command name is a user or built-in macro.
    bool isMacro(const std::string &name) const;
    bool isUserEnvironment(const std::string &name) const;

    size_t expansions() const { return expansions_; }
    const Limits &limits() const { return limits_; }

    void diag(Diagnostic::Severity sev, std::string msg, SourceSpan span);

private:
    bool expandOnce();  // expands the head token if expandable; returns true if it did
    void defineNewCommand(const Token &cmd, bool renew, bool provide);
    void defineDef(const Token &cmd);
    void defineLet(const Token &cmd);
    void defineDeclareMathOperator(const Token &cmd);
    void defineNewEnvironment(const Token &cmd);
    bool expandMacro(const Token &cmd, const MacroDef &def);
    bool expandEnvironment(const Token &cmd, bool isBegin);
    std::optional<std::vector<Token>> readDelimited(const std::vector<Token> &delim, const Token &cmd);
    std::optional<std::string> readCommandName();  // {\name} or \name
    std::optional<int> readParamCount();
    void countExpansion(const Token &cmd);
    void checkBuffer(const Token &cmd);

    std::vector<Token> stack_;  // reversed; back() is the next token
    MacroTable::Impl &user_;
    Limits limits_;
    std::vector<Diagnostic> &diags_;
    size_t expansions_ = 0;
    Token endToken_;
    uint32_t sourceEnd_ = 0;
    /// Pending \end code of user environments: name -> stack of end token lists
    std::vector<std::pair<std::string, std::vector<Token>>> envStack_;
};

}  // namespace mathset::tex
