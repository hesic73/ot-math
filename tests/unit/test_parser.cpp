#include "check.h"
#include "mathset/parser.h"

#include <fstream>
#include <string>

using namespace mathset;

namespace {

std::string p(std::string_view src)
{
    ParseResult r = parse(src);
    return dump(*r.root);
}

bool ok(std::string_view src) { return !parse(src).hasErrors(); }

std::string firstError(std::string_view src)
{
    ParseResult r = parse(src);
    for (auto &d : r.diagnostics)
        if (d.severity != Diagnostic::Severity::Warning) return d.message;
    return "";
}

}  // namespace

TEST(parser_symbols)
{
    CHECK_EQ(p("x+1"), "[ord:x bin:+ ord:1]");
    CHECK_EQ(p("a-b=c"), "[ord:a bin:− ord:b rel:= ord:c]");
    CHECK_EQ(p("\\alpha\\leq\\Omega"), "[ord:α rel:≤ ord:Ω]");
    CHECK_EQ(p("f(x),y"), "[ord:f open:( ord:x close:) punct:, ord:y]");
    CHECK_EQ(p("\\partial"), "[ord:∂/it]");
    CHECK_EQ(p("α≤∑"), "[ord:α rel:≤ op:∑]");
    CHECK_EQ(p("\\{\\}"), "[open:{ close:}]");
    CHECK_EQ(p("\\ldots\\cdots\\ddots"), "[inner:… inner:⋯ inner:⋱]");
    CHECK_EQ(p("\\coloneqq"), "[rel:≔]");
}

TEST(parser_scripts)
{
    CHECK_EQ(p("x^2"), "[(scripts ord:x ^ord:2)]");
    CHECK_EQ(p("x_i^2"), "[(scripts ord:x ^ord:2 _ord:i)]");
    CHECK_EQ(p("x^{a+b}"), "[(scripts ord:x ^[ord:a bin:+ ord:b])]");
    CHECK_EQ(p("^2"), "[(scripts null ^ord:2)]");
    CHECK_EQ(p("{}_a"), "[(scripts [] _ord:a)]");
    CHECK_EQ(p("x'"), "[(scripts ord:x ^[ord:′/rm])]");
    CHECK_EQ(p("x''"), "[(scripts ord:x ^[ord:″/rm])]");
    CHECK_EQ(p("x'^2"), "[(scripts ord:x ^[[ord:′/rm] ord:2])]");
    CHECK_EQ(p("\\sum\\limits_{i=1}^n"), "[(scripts op:∑ ^ord:n _[ord:i rel:= ord:1] limits)]");
    CHECK_EQ(p("\\int\\nolimits_0"), "[(scripts op:∫ _ord:0 nolimits)]");
    CHECK_EQ(p("x^\\alpha"), "[(scripts ord:x ^ord:α)]");
    CHECK_EQ(p("x^\\frac12"), "[(scripts ord:x ^(frac ord:1 ord:2))]");
    // Double superscript is an error but still renders something.
    CHECK_EQ(firstError("x^1^2"), "Double superscript");
    CHECK_EQ(p("x^1^2"), "[(scripts ord:x ^ord:1) (scripts null ^ord:2)]");
    CHECK_EQ(firstError("x^"), "Missing argument for ^");
    CHECK(!ok("x_"));
}

TEST(parser_fractions)
{
    CHECK_EQ(p("\\frac{a}{b}"), "[(frac [ord:a] [ord:b])]");
    CHECK_EQ(p("\\frac12"), "[(frac ord:1 ord:2)]");
    CHECK_EQ(p("\\dfrac ab"), "[(frac ord:a ord:b style=0)]");
    CHECK_EQ(p("\\binom nk"), "[(frac ord:n ord:k thick=0em delims=())]");
    CHECK_EQ(p("a\\over b"), "[(frac [ord:a] [ord:b] inner)]");
    CHECK_EQ(p("{n\\choose k}"), "[[(frac [ord:n] [ord:k] thick=0em delims=() inner)]]");
    CHECK_EQ(p("\\genfrac{[}{]}{0pt}{1}{a}{b}"), "[(frac [ord:a] [ord:b] thick=0em delims=[] style=1)]");
    CHECK_EQ(p("\\cfrac[l]{1}{2}"), "[(frac [ord:1] [ord:2] style=0 cfrac)]");
    CHECK(!ok("a\\over b\\over c"));
}

TEST(parser_radicals_accents)
{
    CHECK_EQ(p("\\sqrt{x}"), "[(sqrt [ord:x])]");
    CHECK_EQ(p("\\sqrt[3]{x}"), "[(sqrt [ord:x] index=[ord:3])]");
    CHECK_EQ(p("\\sqrt[n+1]x"), "[(sqrt ord:x index=[ord:n bin:+ ord:1])]");
    CHECK_EQ(p("\\hat x"), "[(accent \u0302 ord:x)]");
    CHECK_EQ(p("\\widehat{xy}"), "[(accent \u0302 wide [ord:x ord:y])]");
    CHECK_EQ(p("\\overline{x}"), "[(overline [ord:x])]");
    CHECK_EQ(p("\\overbrace{a+b}^{n}"),
             "[(scripts (op (accent ⏞ wide [ord:a bin:+ ord:b])) ^[ord:n] limits)]");
    CHECK_EQ(p("\\vec v"), "[(accent \u20d7 ord:v)]");
}

TEST(parser_delimiters)
{
    CHECK_EQ(p("\\left(x\\right)"), "[(left ( [ord:x] ))]");
    CHECK_EQ(p("\\left.x\\right|"), "[(left . [ord:x] |)]");
    CHECK_EQ(p("\\left\\langle a\\middle| b\\right\\rangle"), "[(left ⟨ [ord:a (middle |) ord:b] ⟩)]");
    CHECK_EQ(p("\\bigl( x \\bigr)"), "[(big1 open () ord:x (big1 close ))]");
    CHECK_EQ(firstError("\\left( x"), "Missing \\right");
    CHECK_EQ(p("\\left( x"), "[(left ( [ord:x] .)]");
    CHECK(!ok("x\\right)"));
    CHECK(!ok("\\left x \\right)"));
}

TEST(parser_operators)
{
    CHECK_EQ(p("\\sin x"), "[(op [ord:s/rm ord:i/rm ord:n/rm]) ord:x]");
    CHECK_EQ(p("\\lim_{n}"), "[(scripts (op [ord:l/rm ord:i/rm ord:m/rm]) _[ord:n])]");
    CHECK_EQ(p("\\operatorname{rank}"), "[(scripts (op [ord:r/rm ord:a/rm ord:n/rm ord:k/rm]) nolimits)]");
    CHECK_EQ(p("\\operatorname*{arg\\,max}_x"),
             "[(scripts (op [ord:a/rm ord:r/rm ord:g/rm (space 3mu) ord:m/rm ord:a/rm ord:x/rm]) _ord:x)]");
    CHECK_EQ(p("\\mathbin{x}"), "[(bin [ord:x])]");
    CHECK_EQ(p("\\iint"), "[op:∬]");
}

TEST(parser_fonts)
{
    CHECK_EQ(p("\\mathbf{x1+}"), "[[ord:x/bf ord:1/bf bin:+]]");
    CHECK_EQ(p("\\mathbb R"), "[ord:R/bb]");
    CHECK_EQ(p("\\mathbbm{1}"), "[[ord:1/bb]]");
    CHECK_EQ(p("\\mathcal{A}\\mathscr{B}\\mathfrak{g}"), "[[ord:A/cal] [ord:B/scr] [ord:g/frak]]");
    CHECK_EQ(p("\\boldsymbol{\\alpha x}"), "[[ord:α/bfit ord:x/bfit]]");
    CHECK_EQ(p("\\bm{\\Gamma+}"), "[[ord:Γ/bf bin:+/bf]]");
    CHECK_EQ(p("\\mathrm{d}x"), "[[ord:d/rm] ord:x]");
    CHECK_EQ(p("{\\bf x} y"), "[[[~] ord:x/bf] ord:y]");
    CHECK_EQ(p("\\mathbf{\\mathit{x}}"), "[[[ord:x/it]]]");
}

TEST(parser_text)
{
    CHECK_EQ(p("\\text{if } x"), "[(text \"if \") ord:x]");
    CHECK_EQ(p("\\text{a $x^2$ b}"), "[(text \"a \" [(scripts ord:x ^ord:2)] \" b\")]");
    CHECK_EQ(p("\\textbf{B}\\textit{I}"), "[(text \"B\"/b) (text \"I\"/i)]");
    CHECK_EQ(p("\\text{中文}"), "[(text \"中文\")]");
    CHECK_EQ(p("\\text{\\'e}"), "[(text \"e\u0301\")]");
    CHECK_EQ(p("\\text{a\\textbf{b}c}"), "[(text \"a\" \"b\"/b \"c\")]");
    CHECK(!ok("\\text{\\alpha}"));
}

TEST(parser_spacing_styles)
{
    CHECK_EQ(p("a\\,b"), "[ord:a (space 3mu) ord:b]");
    CHECK_EQ(p("a\\quad b"), "[ord:a (space 1em) ord:b]");
    CHECK_EQ(p("\\hspace{1cm}"), "[(space 2.84528em)]");
    CHECK_EQ(p("\\kern-3mu\\mkern 4mu"), "[(space -3mu) (space 4mu)]");
    CHECK_EQ(p("\\mskip 3mu plus 1mu x"), "[(space 3mu) ord:x]");
    CHECK_EQ(p("\\displaystyle x"), "[(style 0) ord:x]");
    CHECK_EQ(p("a~b"), "[ord:a (space 0.333em) ord:b]");
    CHECK(!ok("\\hspace{3furlongs}"));
}

TEST(parser_colors_boxes)
{
    CHECK_EQ(p("\\color{red}{x}y"), "[(color #ff0000 [[ord:x] ord:y])]");
    CHECK_EQ(p("a{\\color{blue}b}c"), "[ord:a [(color #0000ff [ord:b])] ord:c]");
    CHECK_EQ(p("\\textcolor{#0f0}{x}"), "[(color #00ff00 [ord:x])]");
    CHECK_EQ(p("\\color[rgb]{1,0.5,0}x"), "[(color #ff8000 [ord:x])]");
    CHECK_EQ(p("\\color{red!50}x"), "[(color #ff8080 [ord:x])]");
    CHECK_EQ(p("\\boxed{x}"), "[(boxed [(style 0) [ord:x]])]");
    CHECK_EQ(p("\\colorbox{yellow}{t}"), "[(boxed bg=#ffff00 (text \"t\"))]");
    CHECK_EQ(p("\\cancel{x}\\cancelto{0}{y}"), "[(cancel [ord:x]) (cancelto [ord:y] to=[ord:0])]");
    CHECK(!ok("\\color{notacolor}x"));
}

TEST(parser_environments)
{
    CHECK_EQ(p("\\begin{matrix}a&b\\\\c&d\\end{matrix}"), "[(array matrix (row [ord:a] [ord:b]) (row [ord:c] [ord:d]))]");
    CHECK_EQ(p("\\begin{pmatrix}1\\end{pmatrix}"), "[(left ( [(array pmatrix (row [ord:1]))] ))]");
    CHECK_EQ(p("\\begin{array}{|c|l}\\hline a&b\\\\\\hline\\end{array}"),
             "[(array array cols=|c|l (row hline [ord:a] [ord:b]) hline)]");
    CHECK_EQ(p("\\begin{array}{*{3}{c}}a\\end{array}"), "[(array array cols=ccc (row [ord:a]))]");
    CHECK_EQ(p("\\begin{cases}1&x>0\\\\0&\\text{else}\\end{cases}"),
             "[(left { [(array cases cols=ll (row [ord:1] [ord:x rel:> ord:0]) (row [ord:0] [(text \"else\")]))] .)]");
    CHECK_EQ(p("\\begin{aligned}a&=b\\\\&=c\\end{aligned}"),
             "[(array aligned (row [ord:a] [rel:= ord:b]) (row [] [rel:= ord:c]))]");
    CHECK_EQ(p("\\begin{align}a&=b\\tag{1}\\\\c\\end{align}"),
             "[(array align (row [ord:a] [rel:= ord:b] tag=(text \"(\" \"1\" \")\")) (row [ord:c]))]");
    CHECK_EQ(p("a\\\\[2pt]b"), "[ord:a ord:b]");
    CHECK_EQ(p("\\begin{matrix}a\\\\[2pt]b\\end{matrix}"), "[(array matrix (row [ord:a] gap=0.2em) (row [ord:b]))]");
    CHECK_EQ(p("\\substack{a\\\\b}"), "[[(array subarray cols=c (row [ord:a]) (row [ord:b]))]]");
    CHECK_EQ(firstError("\\begin{foo}x\\end{foo}"), "Unknown environment 'foo'");
    CHECK_EQ(firstError("\\begin{matrix}x\\end{pmatrix}"), "\\begin{matrix} ended by \\end{pmatrix}");
    CHECK_EQ(firstError("\\begin{matrix}x"), "Missing \\end{matrix}");
    CHECK_EQ(firstError("a&b"), "Misplaced &");
}

TEST(parser_tags)
{
    ParseResult r = parse("x=1\\tag{3.1}\\label{eq:x}");
    CHECK(r.tag != nullptr);
    if (r.tag) CHECK_EQ(dump(*r.tag), "(text \"(\" \"3.1\" \")\")");
    CHECK_EQ(r.label, "eq:x");
    ParseResult s = parse("x\\tag*{A}");
    if (s.tag) CHECK_EQ(dump(*s.tag), "(text \"A\")");
    CHECK_EQ(p("\\eqref{x}"), "[(text \"(???)\")]");
    ParseOptions ro;
    ro.resolveLabel = [](std::string_view l) -> std::optional<std::string> {
        if (l == "eq:a") return "2.3";
        return std::nullopt;
    };
    CHECK_EQ(dump(*parse("\\eqref{eq:a}+\\ref{eq:a}+\\ref{zz}", ro).root),
             "[(text \"(2.3)\") bin:+ (text \"2.3\") bin:+ (text \"???\")]");
    ParseResult lr = parse("\\begin{align}a\\tag{1}\\label{one}\\\\b\\label{two}\\end{align}");
    CHECK_EQ(lr.labels.size(), 2u);
    if (lr.labels.size() == 2) {
        CHECK_EQ(lr.labels[0].name, "one");
        CHECK_EQ(lr.labels[0].tag, "1");
        CHECK_EQ(lr.labels[0].row, 0);
        CHECK_EQ(lr.labels[1].name, "two");
        CHECK_EQ(lr.labels[1].tag, "");
    }
    ParseResult tl = parse("x\\label{top}\\tag{A.1}");
    CHECK(tl.labels.size() == 1 && tl.labels[0].tag == "A.1");
    CHECK_EQ(firstError("x\\tag{1}\\tag{2}"), "Multiple \\tag");
}

TEST(parser_macros_in_formulas)
{
    CHECK_EQ(p("\\newcommand{\\R}{\\mathbb{R}}x\\in\\R"), "[ord:x rel:∈ [ord:R/bb]]");
    CHECK_EQ(p("\\def\\sq#1{#1^2}\\sq{y}"), "[(scripts ord:y ^ord:2)]");
    CHECK_EQ(p("\\DeclareMathOperator{\\Tr}{Tr}\\Tr A"),
             "[(scripts (op [ord:T/rm ord:r/rm]) nolimits) ord:A]");
    CHECK_EQ(p("\\newenvironment{pm}{\\begin{pmatrix}}{\\end{pmatrix}}\\begin{pm}1\\end{pm}"),
             "[[~ (left ( [(array pmatrix (row [ord:1]))] ))]]");
    MacroTable t;
    ParseOptions o;
    o.macros = &t;
    parse("\\newcommand{\\E}{\\mathbb{E}}", o);
    CHECK_EQ(dump(*parse("\\E", o).root), "[[ord:E/bb]]");
}

TEST(parser_misc)
{
    CHECK_EQ(p("\\not="), "[rel:≠]");
    CHECK_EQ(p("\\not\\in"), "[rel:∉]");
    CHECK_EQ(p("\\not\\approx"), "[rel:≉]");
    CHECK_EQ(p("\\not\\succeq"), "[(not rel:⪰)]");
    CHECK_EQ(p("\\overset{!}{=}"), "[(rel (scripts (op [rel:=]) ^[close:!] limits))]");
    CHECK_EQ(p("\\stackrel{a}{b}"), "[(rel (scripts (op [ord:b]) ^[ord:a] limits))]");
    CHECK_EQ(p("\\xrightarrow[f]{g}"), "[(xarrow → over=[ord:g] under=[ord:f])]");
    CHECK_EQ(p("\\phantom{x}\\smash[b]{y}"), "[(phantom [ord:x]) (smash [ord:y])]");
    CHECK_EQ(p("\\unicode{x2200}"), "[ord:∀]");
    CHECK_EQ(p("\\dots+\\dots x"), "[inner:⋯ bin:+ inner:… ord:x]");
    CHECK_EQ(p("\\ket{\\psi}"), "[(inner [(open [ord:|]) ord:ψ (close [close:⟩])])]");
    CHECK(ok("\\Braket{\\phi|\\psi}"));
    CHECK(ok("\\Set{x|x>0}"));
    CHECK(ok("\\sideset{_a^b}{_c^d}\\sum"));
    CHECK(ok("\\mathchoice{a}{b}{c}{d}"));
    CHECK(ok("\\rule[-1pt]{2em}{1ex}"));
}

TEST(parser_errors_recover)
{
    CHECK_EQ(p("a\\foo b"), "[ord:a (error \"\\foo\") ord:b]");
    CHECK_EQ(firstError("\\foo"), "Undefined control sequence \\foo");
    CHECK_EQ(p("{a"), "[[ord:a]]");
    CHECK_EQ(firstError("{a"), "Missing close brace");
    CHECK_EQ(p("a}b"), "[ord:a ord:b]");
    CHECK_EQ(p("\\frac{a}"), "[(frac [ord:a] (error \"\"))]");
    CHECK_EQ(p("\\sqrt"), "[(sqrt (error \"\"))]");
    CHECK(!ok("\\end{matrix}"));
    CHECK(!ok("#"));
    CHECK(ok("\\ce{H2O}"));
    CHECK(ok("\\pu{1.2e3 kg}"));
    CHECK(ok("\\ce{H2O + CO2 -> H2CO3}"));
}

TEST(parser_equation_numbers)
{
    auto parsed = [](const char *src, int start) {
        ParseOptions o;
        o.equationNumber = start;
        return parse(src, o);
    };
    auto tagOf = [](const ParseResult &r, std::string_view name) -> std::string {
        for (const auto &l : r.labels)
            if (l.name == name) return l.tag;
        return {};
    };
    // Default: no automatic numbers.
    ParseResult off = parse("\\begin{equation} a=b \\label{e} \\end{equation}");
    CHECK(off.equationsUsed == 0);
    CHECK(tagOf(off, "e").empty());
    CHECK(!off.tag);

    ParseResult eq = parsed("\\begin{equation} a=b \\label{e} \\end{equation}", 3);
    CHECK(eq.equationsUsed == 1);
    CHECK_EQ(tagOf(eq, "e"), "3");
    CHECK(eq.tag);

    ParseResult starred = parsed("\\begin{equation*} a=b \\label{e} \\end{equation*}", 3);
    CHECK(starred.equationsUsed == 0);
    CHECK(!starred.tag);

    ParseResult tagged = parsed("\\begin{equation} a=b \\tag{*} \\label{e} \\end{equation}", 3);
    CHECK(tagged.equationsUsed == 0);
    CHECK_EQ(tagOf(tagged, "e"), "*");

    ParseResult notag = parsed("\\begin{equation} a=b \\notag \\label{e} \\end{equation}", 3);
    CHECK(notag.equationsUsed == 0);
    CHECK(tagOf(notag, "e").empty());

    ParseResult al = parsed("\\begin{align} a&=b \\label{a} \\\\ c&=d \\notag \\\\ e&=f \\label{e} \\end{align}", 5);
    CHECK(al.equationsUsed == 2);
    CHECK_EQ(tagOf(al, "a"), "5");
    CHECK_EQ(tagOf(al, "e"), "6");

    ParseResult ml = parsed("\\begin{multline} a \\\\ b \\label{m} \\end{multline}", 1);
    CHECK(ml.equationsUsed == 1);
    CHECK_EQ(tagOf(ml, "m"), "1");

    ParseResult gather = parsed("\\begin{gather*} a \\\\ b \\end{gather*}", 1);
    CHECK(gather.equationsUsed == 0);
}

TEST(parser_limits)
{
    auto fatal = [](std::string_view s, Limits l = {}) {
        ParseOptions o;
        o.limits = l;
        ParseResult r = parse(s, o);
        for (auto &d : r.diagnostics)
            if (d.severity == Diagnostic::Severity::Fatal) return true;
        return false;
    };
    CHECK(fatal("\\def\\a{\\a}\\a"));
    CHECK(fatal("\\def\\a{\\a\\a}\\a"));
    CHECK(fatal(std::string(1000, '{') + std::string(1000, '}')));
    CHECK(!fatal(std::string(100, '{') + "x" + std::string(100, '}')));
    std::string deepScripts = "x";
    for (int i = 0; i < 1000; ++i) deepScripts = "x^{" + deepScripts + "}";
    CHECK(fatal(deepScripts));
    Limits small;
    small.maxArrayCells = 10;
    CHECK(fatal("\\begin{matrix}" + std::string(20, '&') + "\\end{matrix}", small));
    CHECK(fatal(std::string(100000, 'x')));
    // Many sequential (non-nested) macro uses within the limit are fine.
    std::string many = "\\def\\a{x}";
    for (int i = 0; i < 1000; ++i) many += "\\a";
    CHECK(!fatal(many));
}

TEST(parser_is_complete)
{
    CHECK(isComplete("\\frac{a}{b}"));
    CHECK(!isComplete("\\frac{a}{b"));
    CHECK(!isComplete("\\left( x"));
    CHECK(!isComplete("\\begin{matrix} a"));
    CHECK(isComplete("\\begin{matrix} a \\end{matrix}"));
    CHECK(!isComplete("x^"));
}

// Every corpus formula must parse without crashing or exceeding limits in a
// way that throws; adversarial inputs must terminate quickly.
TEST(parser_corpus_smoke)
{
    const char *files[] = {"scripts", "fractions", "radicals", "delimiters", "accents", "bigops", "matrices",
                           "environments", "fonts", "spacing", "arrows", "symbols", "colors-boxes", "tags",
                           "newcommand", "text", "unicode", "cjk", "misc-ams", "mathtools", "braket", "mhchem",
                           "errors", "adversarial", "realworld"};
    int count = 0;
    for (const char *f : files) {
        std::ifstream in(std::string(MATHSET_SOURCE_DIR) + "/tests/corpus/" + f + ".txt");
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            if (line.rfind("@inline ", 0) == 0) line = line.substr(8);
            ParseResult r = parse(line);
            CHECK(r.root != nullptr);
            ++count;
        }
    }
    CHECK(count > 300);
}
