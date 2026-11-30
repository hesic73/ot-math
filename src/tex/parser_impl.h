// Parser internals shared by parser.cpp, functions.cpp, environments.cpp.
#pragma once

#include "macros.h"
#include "mathset/parser.h"
#include "symbols.h"

#include <functional>
#include <optional>
#include <string>
#include <unordered_map>

namespace mathset::tex {

/// Bit set of tokens that end the current math list (without being consumed).
enum Stop : unsigned {
    StopNone = 0,
    StopBrace = 1u << 0,   // }
    StopAmp = 1u << 1,     // &
    StopRow = 1u << 2,     // \\ (and \cr via macro)
    StopEnd = 1u << 3,     // \end
    StopRight = 1u << 4,   // \right, \middle
    StopDollar = 1u << 5,  // $ or \) ending math nested in text
    StopArg = 1u << 6,     // internal end-of-argument sentinel
};

/// Name of the internal sentinel command; cannot be typed (contains '@').
inline constexpr const char *kEndArg = "@endarg@";

class Parser;
using Handler = std::function<NodePtr(Parser &, const Token &)>;

const std::unordered_map<std::string, Handler> &mathFunctions();

struct EnvSpec;
const EnvSpec *findEnvironment(const std::string &name);
NodePtr parseEnvironment(Parser &p, const Token &beginTok, const std::string &name);

std::optional<Color> parseColorSpec(const std::string &model, const std::string &spec);

/// Translates an mhchem argument to TeX our parser already understands.
/// `physicalUnits` selects \pu (numbers and units) over \ce (formulas).
std::string mhchemToTex(std::string_view input, bool physicalUnits);

class Parser {
public:
    Parser(std::string_view source, const ParseOptions &options, MacroTable::Impl &macros,
           std::vector<Diagnostic> &diags);

    ParseResult run();

    // ---- building blocks used by handlers ----
    template <class T> std::unique_ptr<T> make(SourceSpan span = {})
    {
        if (++nodeCount_ > options_.limits.maxNodes) throw FatalError("Formula is too large", span);
        auto n = std::make_unique<T>();
        n->span = span;
        return n;
    }

    /// Parses items until a stop token; does not consume the stop token.
    std::unique_ptr<MathListNode> parseList(unsigned stops);
    /// Parses one atom with its scripts and appends to `out`.
    void parseAtomInto(NodeList &out, unsigned stops);
    /// Parses a nucleus (no scripts). May return null if the next token is a script marker.
    NodePtr parseNucleus();

    /// Required argument in math mode: {list} or a single nucleus. Never null:
    /// a missing argument yields an ErrorNode and a diagnostic.
    NodePtr parseArg(const Token &cmd);
    /// Same, but always returns a MathListNode.
    std::unique_ptr<MathListNode> parseArgList(const Token &cmd);
    /// [optional] argument parsed as math; null if absent.
    std::unique_ptr<MathListNode> parseOptArg();
    /// Parses the given tokens as a math list (used for raw-read arguments).
    std::unique_ptr<MathListNode> parseTokensAsList(const std::vector<Token> &tokens);
    /// Required argument as raw string (env names, colors, labels, dimens).
    std::optional<std::string> parseStringArg(const Token &cmd);
    std::optional<std::string> parseOptStringArg();
    std::optional<Dimen> parseDimenArg(const Token &cmd);
    /// Reads a TeX dimension inline (\kern-3mu, \mkern5mu, \above 1pt).
    std::optional<Dimen> readInlineDimen();
    std::optional<Color> parseColorArg(const Token &cmd);
    /// Text-mode argument {..} -> TextNode.
    NodePtr parseTextArg(const Token &cmd, TextStyle style);

    /// Delimiter after \left, \big etc. Returns nullopt (with diagnostic) if missing/invalid.
    std::optional<char32_t> parseDelimiter(const Token &cmd);

    NodePtr error(const Token &at, std::string message, std::string shown = {});
    void diag(Diagnostic::Severity s, std::string message, SourceSpan span) { ex_.diag(s, std::move(message), span); }

    void enter(const Token &at);
    void leave() { --depth_; }
    struct DepthGuard {
        Parser &p;
        DepthGuard(Parser &pp, const Token &at) : p(pp) { p.enter(at); }
        ~DepthGuard() { p.leave(); }
    };

    Expander &ex() { return ex_; }
    const ParseOptions &options() const { return options_; }
    unsigned currentStops() const { return stops_; }

    /// Current font for alphanumerics (\mathbf{...} etc.).
    MathVariant font = MathVariant::Default;
    /// \boldsymbol: also bolden Greek and symbols (bold italic for letters).
    bool boldsymbol = false;

    /// Row of the innermost display environment being parsed (for \tag/\label).
    ArrayRow *currentRow = nullptr;
    bool inTagEnvironment = false;
    /// \notag outside a row (the equation environment).
    bool topNoTag = false;
    NodePtr topTag;
    std::string topTagText;
    std::string topLabel;
    std::vector<LabelInfo> labels;
    int equationsUsed = 0;

    /// Next automatic equation number, or 0 when numbering is off.
    /// Increments the counter when it returns a number.
    int takeEquationNumber();

    /// Creates a SymbolNode for a math character, applying the current font.
    NodePtr makeSymbol(const SymbolInfo &info, const Token &tok, std::string name = {});
    MathVariant applyFont(char32_t cp, MathVariant explicitVariant) const;

    /// Text mode parsing until '}' (consumed by caller), end, or a stop token.
    /// `stops` uses the Stop bit set (\text cells of cases* stop on & and \\).
    void parseTextInto(TextNode &node, TextStyle style, std::optional<Color> color, unsigned stops = 0);

    /// \sqrt[\uproot n \leftroot m ...] accumulates these while the index is parsed.
    int radicalUp = 0;
    int radicalLeft = 0;

    int depth() const { return depth_; }

private:
    void finishInfix(MathListNode &list);
    void parseScripts(NodeList &out, NodePtr base, unsigned stops);

    ParseOptions options_;
    Expander ex_;
    int depth_ = 0;
    size_t nodeCount_ = 0;
    unsigned stops_ = StopNone;

    // Infix fraction (\over etc.) seen in the current list.
    struct Infix {
        std::string name;
        std::optional<Dimen> thickness;
        char32_t left = 0, right = 0;
        size_t position = 0;
        SourceSpan span;
    };
    std::vector<std::optional<Infix>> infixStack_;
};

}  // namespace mathset::tex
