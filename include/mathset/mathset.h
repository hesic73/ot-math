// mathset — LaTeX math typesetting. Main entry point.
//
//   auto fonts = mathset::FontSet::load();
//   mathset::TypesetOptions opt;
//   opt.display = true;
//   mathset::Formula f = mathset::typeset(*fonts, "\\frac{a}{b}", opt);
//   // f.list.items: glyphs/rects to paint; f.list.width/height/depth in em.
#pragma once

#include "mathset/ast.h"
#include "mathset/display_list.h"
#include "mathset/fonts.h"
#include "mathset/parser.h"

#include <string_view>
#include <vector>

namespace mathset {

struct TypesetOptions {
    bool display = true;
    Color color{0, 0, 0, 255};
    /// Color used for error nodes (unknown macros etc.).
    Color errorColor{204, 0, 0, 255};
    /// Frame colour of the placeholder box drawn for a missing argument
    /// (e.g. "\frac{a}" or "x^" while the user is still typing).
    Color placeholderColor{150, 150, 150, 255};
    Limits limits;
    /// Optional persistent macro table (document-wide \newcommand).
    MacroTable *macros = nullptr;
    /// Max number of display items; beyond it the formula is replaced by an error.
    size_t maxItems = 200000;
    /// Resolves \ref/\eqref (see ParseOptions::resolveLabel).
    LabelResolver resolveLabel;
    /// See ParseOptions::equationNumber. 0 keeps today's unnumbered default.
    int equationNumber = 0;
    /// Line width available to \begin{multline} and multlined, in em.
    /// 0 (the default) means the caller does not know it: the line is as wide
    /// as the widest row plus 2\times\multlinegap (10pt = 1em). open-typora
    /// should pass the measure of the display (the editor's content width).
    double displayWidth = 0;
};

struct Formula {
    DisplayList list;
    std::vector<PlacedTag> tags;
    /// \label definitions with their tag text, for building a label map.
    /// Automatic numbers are recorded here the same way as \tag text.
    std::vector<LabelInfo> labels;
    std::vector<Diagnostic> diagnostics;
    /// See ParseResult::equationsUsed.
    int equationsUsed = 0;
    bool hasErrors() const;
};

/// Typesets one formula. Never throws for bad input.
Formula typeset(const FontSet &fonts, std::string_view latex, const TypesetOptions &options = {});

/// Lays out an already parsed formula.
Formula layoutParsed(const FontSet &fonts, const ParseResult &parsed, const TypesetOptions &options = {});

}  // namespace mathset
