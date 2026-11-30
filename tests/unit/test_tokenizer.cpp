#include "check.h"
#include "tex/token.h"

using namespace mathset::tex;

static std::string tok(std::string_view s) { return tokensToString(tokenize(s)); }

TEST(tokenizer_basic)
{
    CHECK_EQ(tok("x+1"), "x + 1");
    CHECK_EQ(tok("\\frac{a}{b}"), "\\frac { a } { b }");
    // Spaces after control words are skipped; runs of spaces collapse.
    CHECK_EQ(tok("\\alpha   b"), "\\alpha b");
    CHECK_EQ(tok("a   b"), "a   b");  // a, one space token, b
    auto t = tokenize("a   b");
    CHECK_EQ(t.size(), 3u);
    CHECK(t[1].isChar(Cat::Space));
}

TEST(tokenizer_control_symbols)
{
    auto t = tokenize("\\,\\ \\\\x");
    CHECK_EQ(t.size(), 4u);
    CHECK(t[0].isCommand(","));
    CHECK(t[1].isCommand(" "));
    CHECK(t[2].isCommand("\\"));
    CHECK(t[3].isChar('x'));
    // Control symbols do not skip following spaces, except control space.
    auto u = tokenize("\\, x");
    CHECK_EQ(u.size(), 3u);
}

TEST(tokenizer_comments_and_lines)
{
    CHECK_EQ(tokenize("a% comment\n   b").size(), 2u);
    auto t = tokenize("a\n\nb");
    // a, space, \par, b
    CHECK_EQ(t.size(), 4u);
    CHECK(t[2].isCommand("par"));
    CHECK(tokenize("a\r\nb")[1].isChar(Cat::Space));
}

TEST(tokenizer_unicode_and_invalid)
{
    auto t = tokenize("α≤β");
    CHECK_EQ(t.size(), 3u);
    CHECK_EQ(t[1].cp, U'≤');
    CHECK_EQ(t[1].span.begin, 2u);
    CHECK_EQ(t[1].span.end, 5u);
    // Invalid UTF-8 becomes U+FFFD and never loops.
    std::string bad = "a\xff\xfe" "b\xe2\x82";
    auto b = tokenize(bad);
    CHECK_EQ(b.size(), 6u);
    CHECK_EQ(b[1].cp, 0xFFFDu);
    // Trailing backslash.
    auto e = tokenize("x\\");
    CHECK_EQ(e.size(), 2u);
    CHECK(e[1].isCommand(" "));
}

TEST(tokenizer_catcodes)
{
    auto t = tokenize("{}$&#^_~a1");
    Cat expect[] = {Cat::BeginGroup, Cat::EndGroup, Cat::MathShift, Cat::AlignTab, Cat::Parameter,
                    Cat::Superscript, Cat::Subscript, Cat::Active, Cat::Letter, Cat::Other};
    CHECK_EQ(t.size(), 10u);
    for (size_t i = 0; i < t.size() && i < 10; ++i) CHECK(t[i].cat == expect[i]);
}
