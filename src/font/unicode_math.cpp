#include "unicode_math.h"

namespace mathset::font {

namespace {

using V = MathVariant;

// Holes in the Mathematical Alphanumeric Symbols block, filled by older
// Letterlike Symbols code points.
char32_t latinException(char32_t mapped)
{
    switch (mapped) {
    case 0x1D455: return 0x210E;  // italic h
    case 0x1D49D: return 0x212C;  // script B
    case 0x1D4A0: return 0x2130;  // script E
    case 0x1D4A1: return 0x2131;  // script F
    case 0x1D4A3: return 0x210B;  // script H
    case 0x1D4A4: return 0x2110;  // script I
    case 0x1D4A7: return 0x2112;  // script L
    case 0x1D4A8: return 0x2133;  // script M
    case 0x1D4AD: return 0x211B;  // script R
    case 0x1D4BA: return 0x212F;  // script e
    case 0x1D4BC: return 0x210A;  // script g
    case 0x1D4C4: return 0x2134;  // script o
    case 0x1D506: return 0x212D;  // fraktur C
    case 0x1D50B: return 0x210C;  // fraktur H
    case 0x1D50C: return 0x2111;  // fraktur I
    case 0x1D515: return 0x211C;  // fraktur R
    case 0x1D51D: return 0x2128;  // fraktur Z
    case 0x1D53A: return 0x2102;  // double-struck C
    case 0x1D53F: return 0x210D;  // double-struck H
    case 0x1D545: return 0x2115;  // double-struck N
    case 0x1D547: return 0x2119;  // double-struck P
    case 0x1D548: return 0x211A;  // double-struck Q
    case 0x1D549: return 0x211D;  // double-struck R
    case 0x1D551: return 0x2124;  // double-struck Z
    default: return mapped;
    }
}

char32_t latinBase(V v)
{
    switch (v) {
    case V::Bold: return 0x1D400;
    case V::Italic: return 0x1D434;
    case V::BoldItalic: return 0x1D468;
    case V::Script: case V::Calligraphic: return 0x1D49C;
    case V::BoldScript: return 0x1D4D0;
    case V::Fraktur: return 0x1D504;
    case V::DoubleStruck: return 0x1D538;
    case V::BoldFraktur: return 0x1D56C;
    case V::SansSerif: return 0x1D5A0;
    case V::SansSerifBold: return 0x1D5D4;
    case V::SansSerifItalic: return 0x1D608;
    case V::SansSerifBoldItalic: return 0x1D63C;
    case V::Monospace: return 0x1D670;
    default: return 0;
    }
}

char32_t digitBase(V v)
{
    switch (v) {
    case V::Bold: case V::BoldItalic: return 0x1D7CE;
    case V::DoubleStruck: return 0x1D7D8;
    case V::SansSerif: case V::SansSerifItalic: return 0x1D7E2;
    case V::SansSerifBold: case V::SansSerifBoldItalic: return 0x1D7EC;
    case V::Monospace: return 0x1D7F6;
    default: return 0;
    }
}

// Greek: base of capital Alpha for each styled alphabet.
char32_t greekBase(V v)
{
    switch (v) {
    case V::Bold: return 0x1D6A8;
    case V::Italic: return 0x1D6E2;
    case V::BoldItalic: return 0x1D71C;
    case V::SansSerifBold: return 0x1D756;
    case V::SansSerifBoldItalic: return 0x1D790;
    default: return 0;
    }
}

// Index of a Greek character within a styled Greek alphabet (58 slots:
// 25 capitals incl. ϴ, ∇, 25 small, ∂, ϵ ϑ ϰ ϕ ϱ ϖ), or -1.
int greekIndex(char32_t cp)
{
    if (cp >= 0x391 && cp <= 0x3A9 && cp != 0x3A2) return static_cast<int>(cp - 0x391);
    if (cp == 0x3F4) return 17;  // capital theta symbol
    if (cp == 0x2207) return 25;  // nabla
    if (cp >= 0x3B1 && cp <= 0x3C9) return 26 + static_cast<int>(cp - 0x3B1);
    switch (cp) {
    case 0x2202: return 51;
    case 0x3F5: return 52;
    case 0x3D1: return 53;
    case 0x3F0: return 54;
    case 0x3D5: return 55;
    case 0x3F1: return 56;
    case 0x3D6: return 57;
    default: return -1;
    }
}

bool isLatin(char32_t cp) { return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z'); }

}  // namespace

char32_t applyVariant(char32_t cp, MathVariant v)
{
    if (v == V::Default) {
        // TeX default: italic Latin and lowercase Greek; upright capitals.
        if (isLatin(cp)) v = V::Italic;
        else if (int gi = greekIndex(cp); gi >= 26) v = V::Italic;
        else if (cp == 0x131) return 0x1D6A4;
        else if (cp == 0x237) return 0x1D6A5;
        else return cp;
    }
    if (v == V::Normal) return cp;
    if (isLatin(cp)) {
        char32_t base = latinBase(v);
        if (!base) return cp;
        const char32_t idx = cp >= 'a' ? 26 + (cp - 'a') : (cp - 'A');
        return latinException(base + idx);
    }
    if (cp >= '0' && cp <= '9') {
        char32_t base = digitBase(v);
        return base ? base + (cp - '0') : cp;
    }
    if (int gi = greekIndex(cp); gi >= 0) {
        if (v == V::SansSerif) v = V::SansSerifBold;  // no plain sans Greek in Unicode
        if (v == V::SansSerifItalic) v = V::SansSerifBoldItalic;
        char32_t base = greekBase(v);
        if (!base) return cp;
        return base + static_cast<char32_t>(gi);
    }
    if (v == V::Italic || v == V::BoldItalic) {
        if (cp == 0x131) return 0x1D6A4;
        if (cp == 0x237) return 0x1D6A5;
    }
    return cp;
}

}  // namespace mathset::font
