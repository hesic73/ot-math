// Symbol tables: control sequence -> (code point, atom class) (internal).
#pragma once

#include "mathset/ast.h"

#include <string_view>

namespace mathset::tex {

struct SymbolInfo {
    char32_t cp = 0;
    AtomClass cls = AtomClass::Ord;
    /// Big operator that grows in display style.
    bool largeOp = false;
    /// For big operators: limits in display style (sum) vs nolimits (int).
    bool displayLimits = true;
    /// Forced variant (e.g. \partial is italic by default, \imath italic).
    MathVariant variant = MathVariant::Default;
};

/// Math-mode symbol by control sequence name (without backslash).
const SymbolInfo *findMathSymbol(std::string_view name);

/// Class/info for a literal character typed in math mode (ASCII or Unicode).
SymbolInfo mathCharInfo(char32_t cp);

/// Text-mode symbol commands (\textbackslash, \&, \ldots ...).
char32_t findTextSymbol(std::string_view name);

/// Delimiter code point for a token usable after \left, \big etc.; 0 if not a
/// delimiter. `name` is a command name, or empty with `cp` a character.
char32_t delimiterFor(std::string_view commandName, char32_t cp, bool isCommand);

/// For \not: the precomposed negated relation, or 0.
char32_t negatedOf(char32_t cp);

}  // namespace mathset::tex
