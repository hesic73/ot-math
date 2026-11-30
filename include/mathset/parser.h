// mathset — LaTeX front end: tokenizer -> macro expander -> parser.
#pragma once

#include "mathset/ast.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mathset {

/// A problem found while reading the source. Parsing never throws to the
/// caller; problems are reported here and as ErrorNodes in the tree.
struct Diagnostic {
    enum class Severity : uint8_t { Warning, Error, Fatal };
    Severity severity = Severity::Error;
    std::string message;
    SourceSpan span;
};

/// Resource limits. Input is untrusted: every loop in the front end is bounded
/// by one of these.
struct Limits {
    size_t maxSourceBytes = 64 * 1024;
    /// Total macro expansions per formula (MathJax: maxMacros = 10000).
    size_t maxExpansions = 10000;
    /// Max tokens pending in the expander's input stack (guards \def\a{\a\a}).
    size_t maxTokenBuffer = 200000;
    /// Max nesting of groups/arguments/environments while parsing.
    int maxDepth = 200;
    /// Max cells (rows*columns) of one array.
    size_t maxArrayCells = 20000;
    /// Max number of AST nodes per formula.
    size_t maxNodes = 200000;
};

/// User macro definitions (\newcommand, \def, \let, \DeclareMathOperator,
/// \newenvironment). Like MathJax, definitions are global to the table, and a
/// table can be shared across formulas of one document to emulate MathJax's
/// page-wide macros. Not thread-safe; use one table per thread/document.
class MacroTable {
public:
    MacroTable();
    ~MacroTable();
    MacroTable(const MacroTable &);
    MacroTable &operator=(const MacroTable &);

    /// Defines `name` (without backslash) as a macro with `params` undelimited
    /// parameters and the given body (LaTeX source). Returns false if the body
    /// does not tokenize.
    bool define(std::string_view name, int params, std::string_view body);
    bool contains(std::string_view name) const;
    void clear();

    struct Impl;
    Impl &impl() { return *impl_; }
    const Impl &impl() const { return *impl_; }

private:
    std::unique_ptr<Impl> impl_;
};

/// Resolves \ref/\eqref labels; returns the text to show (e.g. "3") or nothing.
using LabelResolver = std::function<std::optional<std::string>(std::string_view label)>;

struct ParseOptions {
    bool display = true;
    Limits limits;
    /// Optional persistent macro table; when null a fresh table is used.
    MacroTable *macros = nullptr;
    /// Resolves \ref/\eqref labels to their displayed number (e.g. "3.1").
    /// Unresolved labels show "???" like MathJax.
    LabelResolver resolveLabel;
    /// First automatic equation number for unstarred display environments
    /// (equation, align, gather, multline, eqnarray). 0 disables numbering;
    /// explicit \tag still works. \notag/\nonumber skips a row without
    /// consuming a number. \tag replaces the number and does not consume one.
    int equationNumber = 0;
};

/// A \label found in the formula, with the text of the tag it labels (empty
/// if the equation/row has no \tag).
struct LabelInfo {
    std::string name;
    std::string tag;
    int row = -1;  ///< row index in a top-level display environment, or -1
};

struct ParseResult {
    /// Never null: on fatal errors it is a MathList containing one ErrorNode.
    std::unique_ptr<MathListNode> root;
    /// Contents of a top-level \tag (TextNode), or null.
    NodePtr tag;
    /// \label{...} at the top level (not inside an environment row).
    std::string label;
    /// All labels (top level and environment rows).
    std::vector<LabelInfo> labels;
    std::vector<Diagnostic> diagnostics;
    /// How many automatic equation numbers this formula consumed.
    /// The next formula should start at equationNumber + equationsUsed.
    int equationsUsed = 0;
    bool hasErrors() const;
};

ParseResult parse(std::string_view latex, const ParseOptions &options = {});

/// True when braces, \begin/\end and \left/\right all balance, i.e. the user
/// has finished typing a construct. Cheap; does not expand macros.
bool isComplete(std::string_view latex);

}  // namespace mathset
