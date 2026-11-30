#include "check.h"
#include "tex/macros.h"

using namespace mathset;
using namespace mathset::tex;

namespace {

struct Run {
    std::string out;
    std::vector<Diagnostic> diags;
    bool fatal = false;
};

Run expand(std::string_view src, MacroTable *table = nullptr, Limits limits = {})
{
    Run r;
    MacroTable local;
    Expander ex(src, (table ? *table : local).impl(), limits, r.diags);
    std::vector<Token> toks;
    try {
        while (true) {
            Token t = ex.next();
            if (t.isEnd()) break;
            toks.push_back(t);
        }
    } catch (const FatalError &) {
        r.fatal = true;
    }
    r.out = tokensToString(toks);
    return r;
}

}  // namespace

TEST(expander_newcommand)
{
    CHECK_EQ(expand("\\newcommand{\\R}{\\mathbb{R}}\\R^n").out, "\\mathbb { R } ^ n");
    CHECK_EQ(expand("\\newcommand\\pair[2]{(#1,#2)}\\pair{a}{b}").out, "( a , b )");
    CHECK_EQ(expand("\\newcommand{\\v}[2][x]{#1_#2}\\v{1}\\v[y]{2}").out, "x _ 1 y _ 2");
    CHECK_EQ(expand("\\renewcommand{\\a}{A}\\a").out, "A");
    CHECK_EQ(expand("\\newcommand{\\a}{A}\\providecommand{\\a}{B}\\a").out, "A");
}

TEST(expander_def)
{
    CHECK_EQ(expand("\\def\\a#1#2{#2#1}\\a xy").out, "y x");
    CHECK_EQ(expand("\\def\\a#1.{[#1]}\\a abc.d").out, "[ a b c ] d");
    CHECK_EQ(expand("\\def\\a(#1,#2){#1+#2}\\a(x,{y,z})").out, "x + y , z");
    // ## in a body defines a nested macro's parameter.
    CHECK_EQ(expand("\\def\\a{\\def\\b##1{<##1>}}\\a\\b q").out, "< q >");
}

TEST(expander_let)
{
    CHECK_EQ(expand("\\def\\a{A}\\let\\b\\a\\def\\a{C}\\b\\a").out, "A C");
    CHECK_EQ(expand("\\let\\x=\\alpha \\x").out, "\\alpha");
}

TEST(expander_declaremathoperator)
{
    CHECK_EQ(expand("\\DeclareMathOperator{\\Tr}{Tr}\\Tr").out, "\\operatorname { T r }");
    CHECK_EQ(expand("\\DeclareMathOperator*{\\am}{arg\\,max}\\am").out, "\\operatorname * { a r g \\, m a x }");
}

TEST(expander_newenvironment)
{
    CHECK_EQ(expand("\\newenvironment{e}{<}{>}\\begin{e}x\\end{e}").out, "\\begingroup < x > \\endgroup");
    // Built-in environments pass through untouched.
    CHECK_EQ(expand("\\newenvironment{e}{<}{>}\\begin{matrix}x\\end{matrix}").out,
             "\\begin { m a t r i x } x \\end { m a t r i x }");
}

TEST(expander_builtins)
{
    CHECK_EQ(expand("\\iff").out, "\\; \\Longleftrightarrow \\;");
    CHECK(expand("\\pmod{p}").out.find("m o d") != std::string::npos);
}

TEST(expander_persistent_table)
{
    MacroTable t;
    expand("\\newcommand{\\N}{\\mathbb{N}}", &t);
    CHECK(t.contains("N"));
    CHECK_EQ(expand("\\N", &t).out, "\\mathbb { N }");
    CHECK(t.define("half", 1, "\\frac{#1}{2}"));
    CHECK_EQ(expand("\\half x", &t).out, "\\frac { x } { 2 }");
}

TEST(expander_limits)
{
    // Infinite recursion hits the expansion limit.
    Run a = expand("\\def\\a{\\a}\\a");
    CHECK(a.fatal);
    // Exponential growth hits the token buffer or expansion limit quickly.
    Run b = expand("\\def\\a{\\a\\a}\\a");
    CHECK(b.fatal);
    Run c = expand("\\newcommand{\\x}{x\\x}\\x");
    CHECK(c.fatal);
    // Growth by arguments.
    Run d = expand("\\def\\a#1{\\a{#1#1}}\\a x");
    CHECK(d.fatal);
}

TEST(expander_errors_are_recoverable)
{
    Run a = expand("\\newcommand{x}{y}z");
    CHECK(!a.diags.empty());
    Run b = expand("\\def\\a#1.{#1}\\a xyz");
    CHECK(!b.diags.empty());
    Run c = expand("\\newcommand{\\a}[2]{#1#2}\\a{x}");
    CHECK(!c.diags.empty());
    Run d = expand("\\newcommand{\\a}[1]{#2}\\a");
    CHECK(!d.diags.empty());
}
