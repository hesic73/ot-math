#include "symbols.h"

#include <string>
#include <unordered_map>

namespace otmath::tex {

namespace {

using A = AtomClass;
using V = MathVariant;

struct Entry {
    const char *name;
    char32_t cp;
    AtomClass cls;
};

// Code points follow unicode-math's unicode-math-table.tex where it and
// MathJax agree; deviations are commented.
constexpr Entry kOrd[] = {
    // Greek (lowercase italic, uppercase upright by default; see MathVariant::Default)
    {"alpha", 0x3B1, A::Ord}, {"beta", 0x3B2, A::Ord}, {"gamma", 0x3B3, A::Ord}, {"delta", 0x3B4, A::Ord},
    {"epsilon", 0x3F5, A::Ord}, {"varepsilon", 0x3B5, A::Ord}, {"zeta", 0x3B6, A::Ord}, {"eta", 0x3B7, A::Ord},
    {"theta", 0x3B8, A::Ord}, {"vartheta", 0x3D1, A::Ord}, {"iota", 0x3B9, A::Ord}, {"kappa", 0x3BA, A::Ord},
    {"varkappa", 0x3F0, A::Ord}, {"lambda", 0x3BB, A::Ord}, {"mu", 0x3BC, A::Ord}, {"nu", 0x3BD, A::Ord},
    {"xi", 0x3BE, A::Ord}, {"omicron", 0x3BF, A::Ord}, {"pi", 0x3C0, A::Ord}, {"varpi", 0x3D6, A::Ord},
    {"rho", 0x3C1, A::Ord}, {"varrho", 0x3F1, A::Ord}, {"sigma", 0x3C3, A::Ord}, {"varsigma", 0x3C2, A::Ord},
    {"tau", 0x3C4, A::Ord}, {"upsilon", 0x3C5, A::Ord}, {"phi", 0x3D5, A::Ord}, {"varphi", 0x3C6, A::Ord},
    {"chi", 0x3C7, A::Ord}, {"psi", 0x3C8, A::Ord}, {"omega", 0x3C9, A::Ord}, {"digamma", 0x3DD, A::Ord},
    {"Gamma", 0x393, A::Ord}, {"Delta", 0x394, A::Ord}, {"Theta", 0x398, A::Ord}, {"Lambda", 0x39B, A::Ord},
    {"Xi", 0x39E, A::Ord}, {"Pi", 0x3A0, A::Ord}, {"Sigma", 0x3A3, A::Ord}, {"Upsilon", 0x3A5, A::Ord},
    {"Phi", 0x3A6, A::Ord}, {"Psi", 0x3A8, A::Ord}, {"Omega", 0x3A9, A::Ord},
    // Hebrew
    {"aleph", 0x2135, A::Ord}, {"beth", 0x2136, A::Ord}, {"gimel", 0x2137, A::Ord}, {"daleth", 0x2138, A::Ord},
    // Letter-like and miscellaneous
    {"infty", 0x221E, A::Ord}, {"nabla", 0x2207, A::Ord}, {"ell", 0x2113, A::Ord},
    {"hbar", 0x210F, A::Ord}, {"hslash", 0x210F, A::Ord}, {"wp", 0x2118, A::Ord}, {"Re", 0x211C, A::Ord},
    {"Im", 0x2111, A::Ord}, {"mho", 0x2127, A::Ord}, {"forall", 0x2200, A::Ord}, {"exists", 0x2203, A::Ord},
    {"nexists", 0x2204, A::Ord}, {"neg", 0xAC, A::Ord}, {"lnot", 0xAC, A::Ord}, {"top", 0x22A4, A::Ord},
    {"bot", 0x22A5, A::Ord}, {"emptyset", 0x2205, A::Ord}, {"varnothing", 0x2205, A::Ord},
    {"angle", 0x2220, A::Ord}, {"measuredangle", 0x2221, A::Ord}, {"sphericalangle", 0x2222, A::Ord},
    {"triangle", 0x25B3, A::Ord}, {"triangledown", 0x25BD, A::Ord}, {"square", 0x25A1, A::Ord},
    {"Box", 0x25A1, A::Ord}, {"blacksquare", 0x25A0, A::Ord}, {"lozenge", 0x25CA, A::Ord},
    {"blacklozenge", 0x29EB, A::Ord}, {"blacktriangle", 0x25B4, A::Ord}, {"blacktriangledown", 0x25BE, A::Ord},
    {"bigstar", 0x2605, A::Ord}, {"diamondsuit", 0x2662, A::Ord}, {"heartsuit", 0x2661, A::Ord},
    {"clubsuit", 0x2663, A::Ord}, {"spadesuit", 0x2660, A::Ord}, {"flat", 0x266D, A::Ord},
    {"natural", 0x266E, A::Ord}, {"sharp", 0x266F, A::Ord}, {"prime", 0x2032, A::Ord},
    {"backprime", 0x2035, A::Ord}, {"surd", 0x221A, A::Ord}, {"checkmark", 0x2713, A::Ord},
    {"dag", 0x2020, A::Ord}, {"ddag", 0x2021, A::Ord}, {"S", 0xA7, A::Ord}, {"P", 0xB6, A::Ord},
    {"copyright", 0xA9, A::Ord}, {"pounds", 0xA3, A::Ord}, {"yen", 0xA5, A::Ord}, {"circledR", 0xAE, A::Ord},
    {"circledS", 0x24C8, A::Ord}, {"eth", 0xF0, A::Ord}, {"Finv", 0x2132, A::Ord}, {"Game", 0x2141, A::Ord},
    {"Bbbk", 0x1D55C, A::Ord}, {"complement", 0x2201, A::Ord}, {"diagdown", 0x2572, A::Ord},
    {"diagup", 0x2571, A::Ord}, {"degree", 0xB0, A::Ord}, {"vdots", 0x22EE, A::Ord},
    {"ldots", 0x2026, A::Inner}, {"cdots", 0x22EF, A::Inner}, {"ddots", 0x22F1, A::Inner},
    {"iddots", 0x22F0, A::Inner}, {"adots", 0x22F0, A::Inner}, {"mathellipsis", 0x2026, A::Inner},
    {"hdots", 0x2026, A::Inner}, {"cdotp", 0x22C5, A::Punct}, {"ldotp", 0x2E, A::Punct},
    {"colon", 0x3A, A::Punct}, {"maltese", 0x2720, A::Ord}, {"backslash", 0x5C, A::Ord},
    {"vert", 0x7C, A::Ord}, {"Vert", 0x2016, A::Ord}, {"|", 0x2016, A::Ord}, {"#", 0x23, A::Ord},
    {"$", 0x24, A::Ord}, {"%", 0x25, A::Ord}, {"&", 0x26, A::Ord}, {"_", 0x5F, A::Ord},
    {"imath", 0x131, A::Ord}, {"jmath", 0x237, A::Ord}, {"partial", 0x2202, A::Ord},
    {"varclubsuit", 0x2667, A::Ord}, {"vardiamondsuit", 0x2666, A::Ord}, {"varheartsuit", 0x2665, A::Ord},
    {"varspadesuit", 0x2664, A::Ord}, {"bigtriangleup", 0x25B3, A::Bin}, {"bigtriangledown", 0x25BD, A::Bin},
    {"Diamond", 0x25CA, A::Ord}, {"textdollar", 0x24, A::Ord}, {"unicodecdots", 0x22EF, A::Inner},
    {"minuscolon", 0x2239, A::Rel},

    // Binary operators
    {"pm", 0xB1, A::Bin}, {"mp", 0x2213, A::Bin}, {"times", 0xD7, A::Bin}, {"div", 0xF7, A::Bin},
    {"cdot", 0x22C5, A::Bin}, {"ast", 0x2217, A::Bin}, {"star", 0x22C6, A::Bin}, {"circ", 0x2218, A::Bin},
    {"bullet", 0x2219, A::Bin}, {"cap", 0x2229, A::Bin}, {"cup", 0x222A, A::Bin}, {"uplus", 0x228E, A::Bin},
    {"sqcap", 0x2293, A::Bin}, {"sqcup", 0x2294, A::Bin}, {"vee", 0x2228, A::Bin}, {"lor", 0x2228, A::Bin},
    {"wedge", 0x2227, A::Bin}, {"land", 0x2227, A::Bin}, {"setminus", 0x29F5, A::Bin},
    {"smallsetminus", 0x2216, A::Bin}, {"wr", 0x2240, A::Bin}, {"diamond", 0x22C4, A::Bin},
    {"triangleleft", 0x25C3, A::Bin}, {"triangleright", 0x25B9, A::Bin}, {"lhd", 0x22B2, A::Bin},
    {"rhd", 0x22B3, A::Bin}, {"unlhd", 0x22B4, A::Bin}, {"unrhd", 0x22B5, A::Bin}, {"oplus", 0x2295, A::Bin},
    {"ominus", 0x2296, A::Bin}, {"otimes", 0x2297, A::Bin}, {"oslash", 0x2298, A::Bin}, {"odot", 0x2299, A::Bin},
    {"bigcirc", 0x25EF, A::Bin}, {"amalg", 0x2A3F, A::Bin}, {"dotplus", 0x2214, A::Bin}, {"ltimes", 0x22C9, A::Bin},
    {"rtimes", 0x22CA, A::Bin}, {"leftthreetimes", 0x22CB, A::Bin}, {"rightthreetimes", 0x22CC, A::Bin},
    {"curlywedge", 0x22CF, A::Bin}, {"curlyvee", 0x22CE, A::Bin}, {"barwedge", 0x22BC, A::Bin},
    {"veebar", 0x22BB, A::Bin}, {"doublebarwedge", 0x2A5E, A::Bin}, {"boxminus", 0x229F, A::Bin},
    {"boxtimes", 0x22A0, A::Bin}, {"boxdot", 0x22A1, A::Bin}, {"boxplus", 0x229E, A::Bin},
    {"divideontimes", 0x22C7, A::Bin}, {"Cap", 0x22D2, A::Bin}, {"Cup", 0x22D3, A::Bin},
    {"doublecap", 0x22D2, A::Bin}, {"doublecup", 0x22D3, A::Bin}, {"intercal", 0x22BA, A::Bin},
    {"circledast", 0x229B, A::Bin}, {"circledcirc", 0x229A, A::Bin}, {"circleddash", 0x229D, A::Bin},
    {"centerdot", 0x22C5, A::Bin}, {"dagger", 0x2020, A::Bin}, {"ddagger", 0x2021, A::Bin},
    {"mathplus", 0x2B, A::Bin},

    // Relations
    {"leq", 0x2264, A::Rel}, {"le", 0x2264, A::Rel}, {"geq", 0x2265, A::Rel}, {"ge", 0x2265, A::Rel},
    {"equiv", 0x2261, A::Rel}, {"models", 0x22A8, A::Rel}, {"prec", 0x227A, A::Rel}, {"succ", 0x227B, A::Rel},
    {"sim", 0x223C, A::Rel}, {"perp", 0x27C2, A::Rel}, {"preceq", 0x2AAF, A::Rel}, {"succeq", 0x2AB0, A::Rel},
    {"simeq", 0x2243, A::Rel}, {"mid", 0x2223, A::Rel}, {"ll", 0x226A, A::Rel}, {"gg", 0x226B, A::Rel},
    {"asymp", 0x224D, A::Rel}, {"parallel", 0x2225, A::Rel}, {"subset", 0x2282, A::Rel},
    {"supset", 0x2283, A::Rel}, {"approx", 0x2248, A::Rel}, {"bowtie", 0x22C8, A::Rel}, {"Join", 0x22C8, A::Rel},
    {"subseteq", 0x2286, A::Rel}, {"supseteq", 0x2287, A::Rel}, {"cong", 0x2245, A::Rel},
    {"sqsubset", 0x228F, A::Rel}, {"sqsupset", 0x2290, A::Rel}, {"neq", 0x2260, A::Rel}, {"ne", 0x2260, A::Rel},
    {"smile", 0x2323, A::Rel}, {"frown", 0x2322, A::Rel}, {"sqsubseteq", 0x2291, A::Rel},
    {"sqsupseteq", 0x2292, A::Rel}, {"doteq", 0x2250, A::Rel}, {"in", 0x2208, A::Rel}, {"ni", 0x220B, A::Rel},
    {"owns", 0x220B, A::Rel}, {"notin", 0x2209, A::Rel}, {"propto", 0x221D, A::Rel}, {"varpropto", 0x221D, A::Rel},
    {"vdash", 0x22A2, A::Rel}, {"dashv", 0x22A3, A::Rel}, {"Vdash", 0x22A9, A::Rel}, {"vDash", 0x22A8, A::Rel},
    {"Vvdash", 0x22AA, A::Rel}, {"approxeq", 0x224A, A::Rel}, {"thicksim", 0x223C, A::Rel},
    {"thickapprox", 0x2248, A::Rel}, {"backsim", 0x223D, A::Rel}, {"backsimeq", 0x22CD, A::Rel},
    {"eqsim", 0x2242, A::Rel}, {"leqq", 0x2266, A::Rel}, {"geqq", 0x2267, A::Rel}, {"leqslant", 0x2A7D, A::Rel},
    {"geqslant", 0x2A7E, A::Rel}, {"eqslantless", 0x2A95, A::Rel}, {"eqslantgtr", 0x2A96, A::Rel},
    {"lesssim", 0x2272, A::Rel}, {"gtrsim", 0x2273, A::Rel}, {"lessapprox", 0x2A85, A::Rel},
    {"gtrapprox", 0x2A86, A::Rel}, {"lessgtr", 0x2276, A::Rel}, {"gtrless", 0x2277, A::Rel},
    {"lesseqgtr", 0x22DA, A::Rel}, {"gtreqless", 0x22DB, A::Rel}, {"lesseqqgtr", 0x2A8B, A::Rel},
    {"gtreqqless", 0x2A8C, A::Rel}, {"lll", 0x22D8, A::Rel}, {"ggg", 0x22D9, A::Rel}, {"llless", 0x22D8, A::Rel},
    {"gggtr", 0x22D9, A::Rel}, {"lessdot", 0x22D6, A::Rel}, {"gtrdot", 0x22D7, A::Rel},
    {"doteqdot", 0x2251, A::Rel}, {"Doteq", 0x2251, A::Rel}, {"risingdotseq", 0x2253, A::Rel},
    {"fallingdotseq", 0x2252, A::Rel}, {"eqcirc", 0x2256, A::Rel}, {"circeq", 0x2257, A::Rel},
    {"triangleq", 0x225C, A::Rel}, {"bumpeq", 0x224F, A::Rel}, {"Bumpeq", 0x224E, A::Rel},
    {"curlyeqprec", 0x22DE, A::Rel}, {"curlyeqsucc", 0x22DF, A::Rel}, {"preccurlyeq", 0x227C, A::Rel},
    {"succcurlyeq", 0x227D, A::Rel}, {"precsim", 0x227E, A::Rel}, {"succsim", 0x227F, A::Rel},
    {"precapprox", 0x2AB7, A::Rel}, {"succapprox", 0x2AB8, A::Rel}, {"subseteqq", 0x2AC5, A::Rel},
    {"supseteqq", 0x2AC6, A::Rel}, {"Subset", 0x22D0, A::Rel}, {"Supset", 0x22D1, A::Rel},
    {"vartriangleleft", 0x22B2, A::Rel}, {"vartriangleright", 0x22B3, A::Rel},
    {"trianglelefteq", 0x22B4, A::Rel}, {"trianglerighteq", 0x22B5, A::Rel}, {"between", 0x226C, A::Rel},
    {"pitchfork", 0x22D4, A::Rel}, {"shortmid", 0x2223, A::Rel}, {"shortparallel", 0x2225, A::Rel},
    {"smallsmile", 0x2323, A::Rel}, {"smallfrown", 0x2322, A::Rel}, {"therefore", 0x2234, A::Rel},
    {"because", 0x2235, A::Rel}, {"backepsilon", 0x220D, A::Rel}, {"blacktriangleleft", 0x25C0, A::Rel},
    {"blacktriangleright", 0x25B6, A::Rel}, {"coloneqq", 0x2254, A::Rel}, {"eqqcolon", 0x2255, A::Rel},
    {"Coloneqq", 0x2A74, A::Rel}, {"vcentcolon", 0x2236, A::Rel}, {"ratio", 0x2236, A::Rel},
    {"dblcolon", 0x2237, A::Rel}, {"Colon", 0x2237, A::Rel}, {"coloneq", 0x2254, A::Rel},
    {"eqcolon", 0x2239, A::Rel}, {"approxcolon", 0x2248, A::Rel}, {"origof", 0x22B6, A::Rel},
    {"imageof", 0x22B7, A::Rel}, {"multimap", 0x22B8, A::Rel}, {"Eqcolon", 0x2255, A::Rel},
    {"eqdef", 0x225D, A::Rel}, {"measeq", 0x225E, A::Rel}, {"questeq", 0x225F, A::Rel},
    // Negated relations
    {"nless", 0x226E, A::Rel}, {"ngtr", 0x226F, A::Rel}, {"nleq", 0x2270, A::Rel}, {"ngeq", 0x2271, A::Rel},
    {"nleqslant", 0x2270, A::Rel}, {"ngeqslant", 0x2271, A::Rel}, {"nleqq", 0x2270, A::Rel},
    {"ngeqq", 0x2271, A::Rel}, {"lneq", 0x2A87, A::Rel}, {"gneq", 0x2A88, A::Rel}, {"lneqq", 0x2268, A::Rel},
    {"gneqq", 0x2269, A::Rel}, {"lvertneqq", 0x2268, A::Rel}, {"gvertneqq", 0x2269, A::Rel},
    {"lnsim", 0x22E6, A::Rel}, {"gnsim", 0x22E7, A::Rel}, {"lnapprox", 0x2A89, A::Rel},
    {"gnapprox", 0x2A8A, A::Rel}, {"nprec", 0x2280, A::Rel}, {"nsucc", 0x2281, A::Rel},
    {"npreceq", 0x22E0, A::Rel}, {"nsucceq", 0x22E1, A::Rel}, {"precneqq", 0x2AB5, A::Rel},
    {"succneqq", 0x2AB6, A::Rel}, {"precnsim", 0x22E8, A::Rel}, {"succnsim", 0x22E9, A::Rel},
    {"precnapprox", 0x2AB9, A::Rel}, {"succnapprox", 0x2ABA, A::Rel}, {"nsim", 0x2241, A::Rel},
    {"ncong", 0x2247, A::Rel}, {"nshortmid", 0x2224, A::Rel}, {"nmid", 0x2224, A::Rel},
    {"nparallel", 0x2226, A::Rel}, {"nshortparallel", 0x2226, A::Rel}, {"nvdash", 0x22AC, A::Rel},
    {"nvDash", 0x22AD, A::Rel}, {"nVdash", 0x22AE, A::Rel}, {"nVDash", 0x22AF, A::Rel},
    {"ntriangleleft", 0x22EA, A::Rel}, {"ntriangleright", 0x22EB, A::Rel}, {"ntrianglelefteq", 0x22EC, A::Rel},
    {"ntrianglerighteq", 0x22ED, A::Rel}, {"nsubseteq", 0x2288, A::Rel}, {"nsupseteq", 0x2289, A::Rel},
    {"nsubseteqq", 0x2288, A::Rel}, {"nsupseteqq", 0x2289, A::Rel}, {"subsetneq", 0x228A, A::Rel},
    {"supsetneq", 0x228B, A::Rel}, {"subsetneqq", 0x2ACB, A::Rel}, {"supsetneqq", 0x2ACC, A::Rel},
    {"varsubsetneq", 0x228A, A::Rel}, {"varsupsetneq", 0x228B, A::Rel}, {"varsubsetneqq", 0x2ACB, A::Rel},
    {"varsupsetneqq", 0x2ACC, A::Rel}, {"nexists", 0x2204, A::Ord},
    // Arrows
    {"leftarrow", 0x2190, A::Rel}, {"gets", 0x2190, A::Rel}, {"rightarrow", 0x2192, A::Rel},
    {"to", 0x2192, A::Rel}, {"uparrow", 0x2191, A::Rel}, {"downarrow", 0x2193, A::Rel},
    {"leftrightarrow", 0x2194, A::Rel}, {"updownarrow", 0x2195, A::Rel}, {"Leftarrow", 0x21D0, A::Rel},
    {"Rightarrow", 0x21D2, A::Rel}, {"Uparrow", 0x21D1, A::Rel}, {"Downarrow", 0x21D3, A::Rel},
    {"Leftrightarrow", 0x21D4, A::Rel}, {"Updownarrow", 0x21D5, A::Rel}, {"longleftarrow", 0x27F5, A::Rel},
    {"longrightarrow", 0x27F6, A::Rel}, {"longleftrightarrow", 0x27F7, A::Rel},
    {"Longleftarrow", 0x27F8, A::Rel}, {"Longrightarrow", 0x27F9, A::Rel},
    {"Longleftrightarrow", 0x27FA, A::Rel}, {"mapsto", 0x21A6, A::Rel}, {"longmapsto", 0x27FC, A::Rel},
    {"mapsfrom", 0x21A4, A::Rel}, {"longmapsfrom", 0x27FB, A::Rel},
    {"hookleftarrow", 0x21A9, A::Rel}, {"hookrightarrow", 0x21AA, A::Rel}, {"leftharpoonup", 0x21BC, A::Rel},
    {"leftharpoondown", 0x21BD, A::Rel}, {"rightharpoonup", 0x21C0, A::Rel},
    {"rightharpoondown", 0x21C1, A::Rel}, {"rightleftharpoons", 0x21CC, A::Rel},
    {"leftrightharpoons", 0x21CB, A::Rel}, {"nearrow", 0x2197, A::Rel}, {"searrow", 0x2198, A::Rel},
    {"swarrow", 0x2199, A::Rel}, {"nwarrow", 0x2196, A::Rel}, {"leadsto", 0x21DD, A::Rel},
    {"rightsquigarrow", 0x21DD, A::Rel}, {"leftleftarrows", 0x21C7, A::Rel},
    {"rightrightarrows", 0x21C9, A::Rel}, {"leftrightarrows", 0x21C6, A::Rel},
    {"rightleftarrows", 0x21C4, A::Rel}, {"Lleftarrow", 0x21DA, A::Rel}, {"Rrightarrow", 0x21DB, A::Rel},
    {"twoheadleftarrow", 0x219E, A::Rel}, {"twoheadrightarrow", 0x21A0, A::Rel},
    {"leftarrowtail", 0x21A2, A::Rel}, {"rightarrowtail", 0x21A3, A::Rel}, {"looparrowleft", 0x21AB, A::Rel},
    {"looparrowright", 0x21AC, A::Rel}, {"curvearrowleft", 0x21B6, A::Rel},
    {"curvearrowright", 0x21B7, A::Rel}, {"circlearrowleft", 0x21BA, A::Rel},
    {"circlearrowright", 0x21BB, A::Rel}, {"Lsh", 0x21B0, A::Rel}, {"Rsh", 0x21B1, A::Rel},
    {"upuparrows", 0x21C8, A::Rel}, {"downdownarrows", 0x21CA, A::Rel}, {"upharpoonleft", 0x21BF, A::Rel},
    {"upharpoonright", 0x21BE, A::Rel}, {"restriction", 0x21BE, A::Rel}, {"downharpoonleft", 0x21C3, A::Rel},
    {"downharpoonright", 0x21C2, A::Rel}, {"leftrightsquigarrow", 0x21AD, A::Rel},
    {"nleftarrow", 0x219A, A::Rel}, {"nrightarrow", 0x219B, A::Rel}, {"nLeftarrow", 0x21CD, A::Rel},
    {"nRightarrow", 0x21CF, A::Rel}, {"nleftrightarrow", 0x21AE, A::Rel}, {"nLeftrightarrow", 0x21CE, A::Rel},
    {"dashrightarrow", 0x21E2, A::Rel}, {"dashleftarrow", 0x21E0, A::Rel},
    {"leftrightarrowtriangle", 0x21FF, A::Rel},
    // Big operators are in kOps; delimiters
    {"lbrace", 0x7B, A::Open}, {"rbrace", 0x7D, A::Close}, {"{", 0x7B, A::Open}, {"}", 0x7D, A::Close},
    {"lbrack", 0x5B, A::Open}, {"rbrack", 0x5D, A::Close}, {"langle", 0x27E8, A::Open},
    {"rangle", 0x27E9, A::Close}, {"lceil", 0x2308, A::Open}, {"rceil", 0x2309, A::Close},
    {"lfloor", 0x230A, A::Open}, {"rfloor", 0x230B, A::Close}, {"lvert", 0x7C, A::Open},
    {"rvert", 0x7C, A::Close}, {"lVert", 0x2016, A::Open}, {"rVert", 0x2016, A::Close},
    {"lgroup", 0x27EE, A::Open}, {"rgroup", 0x27EF, A::Close}, {"lmoustache", 0x23B0, A::Open},
    {"rmoustache", 0x23B1, A::Close}, {"ulcorner", 0x231C, A::Open}, {"urcorner", 0x231D, A::Close},
    {"llcorner", 0x231E, A::Open}, {"lrcorner", 0x231F, A::Close}, {"llbracket", 0x27E6, A::Open},
    {"rrbracket", 0x27E7, A::Close}, {"lBrack", 0x27E6, A::Open}, {"rBrack", 0x27E7, A::Close},
    {"lparen", 0x28, A::Open}, {"rparen", 0x29, A::Close},
};

struct OpEntry {
    const char *name;
    char32_t cp;
    bool displayLimits;
};

constexpr OpEntry kOps[] = {
    {"sum", 0x2211, true}, {"prod", 0x220F, true}, {"coprod", 0x2210, true},
    {"int", 0x222B, false}, {"iint", 0x222C, false}, {"iiint", 0x222D, false}, {"iiiint", 0x2A0C, false},
    {"oint", 0x222E, false}, {"oiint", 0x222F, false}, {"oiiint", 0x2230, false},
    {"intop", 0x222B, true}, {"ointop", 0x222E, true},
    {"bigcap", 0x22C2, true}, {"bigcup", 0x22C3, true}, {"bigvee", 0x22C1, true}, {"bigwedge", 0x22C0, true},
    {"bigodot", 0x2A00, true}, {"bigoplus", 0x2A01, true}, {"bigotimes", 0x2A02, true},
    {"biguplus", 0x2A04, true}, {"bigsqcup", 0x2A06, true}, {"bigsqcap", 0x2A05, true},
    {"varointclockwise", 0x2232, false}, {"ointctrclockwise", 0x2233, false}, {"fint", 0x2A0F, false},
};

struct Tables {
    std::unordered_map<std::string, SymbolInfo> math;
    std::unordered_map<char32_t, SymbolInfo> byChar;
    Tables()
    {
        for (const Entry &e : kOrd) {
            SymbolInfo info{e.cp, e.cls};
            math.emplace(e.name, info);
            // First entry wins for reverse lookup; skip ASCII (handled by mathcodes).
            if (e.cp >= 0x80) byChar.emplace(e.cp, info);
        }
        for (const OpEntry &e : kOps) {
            SymbolInfo info{e.cp, A::Op, true, e.displayLimits};
            math.emplace(e.name, info);
            byChar.emplace(e.cp, info);
        }
        math["smallint"] = SymbolInfo{0x222B, A::Op, false, false};
        // Letter-like symbols with a fixed italic default.
        math["partial"].variant = V::Italic;
        math["imath"].variant = V::Italic;
        math["jmath"].variant = V::Italic;
        byChar[0x2202].variant = V::Italic;
        // Greek variants of uppercase: \varGamma etc. are italic capitals.
        const std::pair<const char *, char32_t> varGreek[] = {
            {"varGamma", 0x393}, {"varDelta", 0x394}, {"varTheta", 0x398}, {"varLambda", 0x39B},
            {"varXi", 0x39E}, {"varPi", 0x3A0}, {"varSigma", 0x3A3}, {"varUpsilon", 0x3A5},
            {"varPhi", 0x3A6}, {"varPsi", 0x3A8}, {"varOmega", 0x3A9},
        };
        for (auto [n, cp] : varGreek) math[n] = SymbolInfo{cp, A::Ord, false, true, V::Italic};
        // Upright Greek (upgreek package names used by some authors).
        const std::pair<const char *, char32_t> upGreek[] = {
            {"upalpha", 0x3B1}, {"upbeta", 0x3B2}, {"upgamma", 0x3B3}, {"updelta", 0x3B4},
            {"upepsilon", 0x3F5}, {"upvarepsilon", 0x3B5}, {"upmu", 0x3BC}, {"uppi", 0x3C0},
            {"upphi", 0x3D5}, {"upvarphi", 0x3C6}, {"uptheta", 0x3B8}, {"upsigma", 0x3C3},
            {"uptau", 0x3C4}, {"uplambda", 0x3BB}, {"upomega", 0x3C9}, {"uprho", 0x3C1},
        };
        for (auto [n, cp] : upGreek) math[n] = SymbolInfo{cp, A::Ord, false, true, V::Normal};
        // Extra Unicode-only characters typed directly.
        const std::pair<char32_t, AtomClass> extra[] = {
            {0x2212, A::Bin}, {0x2217, A::Bin}, {0x2215, A::Bin}, {0x2032, A::Ord}, {0x2033, A::Ord},
            {0x2034, A::Ord}, {0x221A, A::Ord}, {0x2016, A::Ord}, {0x2061, A::None}, {0x2062, A::None},
            {0x2063, A::None}, {0x2064, A::None}, {0x00B7, A::Bin}, {0x2026, A::Inner},
            {0x2236, A::Rel}, {0x27C2, A::Rel}, {0x22A5, A::Ord}, {0x00AC, A::Ord}, {0x2200, A::Ord},
        };
        for (auto [cp, cls] : extra) byChar.emplace(cp, SymbolInfo{cp, cls});
    }
};

const Tables &tables()
{
    static const Tables t;
    return t;
}

}  // namespace

const SymbolInfo *findMathSymbol(std::string_view name)
{
    const auto &m = tables().math;
    auto it = m.find(std::string(name));
    return it == m.end() ? nullptr : &it->second;
}

SymbolInfo mathCharInfo(char32_t cp)
{
    switch (cp) {
    case '+': return {cp, A::Bin};
    case '-': return {0x2212, A::Bin};
    case '*': return {0x2217, A::Bin};
    case '=': case '<': case '>': case ':': return {cp, A::Rel};
    case ',': case ';': return {cp, A::Punct};
    case '!': case '?': case ')': case ']': return {cp, A::Close};
    case '(': case '[': return {cp, A::Open};
    default: break;
    }
    if (cp < 0x80) return {cp, A::Ord};
    const auto &m = tables().byChar;
    if (auto it = m.find(cp); it != m.end()) return it->second;
    // Unicode general heuristics for characters not in the table.
    if (cp >= 0x2190 && cp <= 0x21FF) return {cp, A::Rel};  // arrows
    if (cp >= 0x27F0 && cp <= 0x27FF) return {cp, A::Rel};  // supplemental arrows A
    if (cp >= 0x2900 && cp <= 0x297F) return {cp, A::Rel};  // supplemental arrows B
    if (cp >= 0x2A00 && cp <= 0x2A0F) return {cp, A::Op, true, true};
    return {cp, A::Ord};
}

char32_t findTextSymbol(std::string_view name)
{
    static const std::unordered_map<std::string_view, char32_t> m = {
        {"textbackslash", '\\'}, {"&", '&'}, {"%", '%'}, {"$", '$'}, {"#", '#'}, {"_", '_'},
        {"{", '{'}, {"}", '}'}, {"textbraceleft", '{'}, {"textbraceright", '}'}, {"ldots", 0x2026},
        {"dots", 0x2026}, {"textasciitilde", '~'}, {"textasciicircum", '^'}, {"textbar", '|'},
        {"textless", '<'}, {"textgreater", '>'}, {"textendash", 0x2013}, {"textemdash", 0x2014},
        {"textquoteleft", 0x2018}, {"textquoteright", 0x2019}, {"textquotedblleft", 0x201C},
        {"textquotedblright", 0x201D}, {"textdagger", 0x2020}, {"textdaggerdbl", 0x2021},
        {"dag", 0x2020}, {"ddag", 0x2021}, {"S", 0xA7}, {"P", 0xB6}, {"copyright", 0xA9},
        {"textregistered", 0xAE}, {"texttrademark", 0x2122}, {"pounds", 0xA3}, {"textsterling", 0xA3},
        {"textdegree", 0xB0}, {"textbullet", 0x2022}, {"ss", 0xDF}, {"ae", 0xE6}, {"AE", 0xC6},
        {"oe", 0x153}, {"OE", 0x152}, {"o", 0xF8}, {"O", 0xD8}, {"aa", 0xE5}, {"AA", 0xC5},
        {"l", 0x142}, {"L", 0x141}, {"i", 0x131}, {"j", 0x237}, {"textperiodcentered", 0xB7},
        {"textellipsis", 0x2026}, {"textdollar", '$'}, {"checkmark", 0x2713},
    };
    auto it = m.find(name);
    return it == m.end() ? 0 : it->second;
}

char32_t delimiterFor(std::string_view name, char32_t cp, bool isCommand)
{
    if (!isCommand) {
        switch (cp) {
        case '(': case ')': case '[': case ']': case '|': case '/': case '<': case '>':
            if (cp == '<') return 0x27E8;
            if (cp == '>') return 0x27E9;
            return cp;
        case '.': return 0;
        default: break;
        }
        // Unicode delimiters typed directly.
        switch (cp) {
        case 0x27E8: case 0x27E9: case 0x2308: case 0x2309: case 0x230A: case 0x230B: case 0x2016:
        case 0x27E6: case 0x27E7: case 0x27EE: case 0x27EF: case 0x23B0: case 0x23B1: case 0x2223:
        case 0x2225: case 0x2191: case 0x2193: case 0x2195: case 0x21D1: case 0x21D3: case 0x21D5:
        case 0x231C: case 0x231D: case 0x231E: case 0x231F: case '\\': case 0x2216: case 0x29F5:
            return cp;
        default: return 0xFFFFFFFF;
        }
    }
    static const std::unordered_map<std::string_view, char32_t> m = {
        {"{", '{'}, {"}", '}'}, {"lbrace", '{'}, {"rbrace", '}'}, {"lbrack", '['}, {"rbrack", ']'},
        {"langle", 0x27E8}, {"rangle", 0x27E9}, {"lceil", 0x2308}, {"rceil", 0x2309},
        {"lfloor", 0x230A}, {"rfloor", 0x230B}, {"vert", '|'}, {"lvert", '|'}, {"rvert", '|'},
        {"|", 0x2016}, {"Vert", 0x2016}, {"lVert", 0x2016}, {"rVert", 0x2016}, {"lgroup", 0x27EE},
        {"rgroup", 0x27EF}, {"lmoustache", 0x23B0}, {"rmoustache", 0x23B1}, {"uparrow", 0x2191},
        {"downarrow", 0x2193}, {"updownarrow", 0x2195}, {"Uparrow", 0x21D1}, {"Downarrow", 0x21D3},
        {"Updownarrow", 0x21D5}, {"backslash", '\\'}, {"ulcorner", 0x231C}, {"urcorner", 0x231D},
        {"llcorner", 0x231E}, {"lrcorner", 0x231F}, {"llbracket", 0x27E6}, {"rrbracket", 0x27E7},
        {"lBrack", 0x27E6}, {"rBrack", 0x27E7}, {"lparen", '('}, {"rparen", ')'}, {"mid", 0x2223},
        {"parallel", 0x2225}, {"arrowvert", 0x23D0}, {"Arrowvert", 0x2016}, {"bracevert", 0x23AA},
        {"lt", 0x27E8}, {"gt", 0x27E9}, {"slash", '/'},
    };
    auto it = m.find(name);
    return it == m.end() ? 0xFFFFFFFF : it->second;
}

char32_t negatedOf(char32_t cp)
{
    switch (cp) {
    case '=': return 0x2260;
    case '<': return 0x226E;
    case '>': return 0x226F;
    case 0x2264: return 0x2270;
    case 0x2265: return 0x2271;
    case 0x2208: return 0x2209;
    case 0x220B: return 0x220C;
    case 0x2261: return 0x2262;
    case 0x223C: return 0x2241;
    case 0x2243: return 0x2244;
    case 0x2245: return 0x2247;
    case 0x2248: return 0x2249;
    case 0x2282: return 0x2284;
    case 0x2283: return 0x2285;
    case 0x2286: return 0x2288;
    case 0x2287: return 0x2289;
    case 0x227A: return 0x2280;
    case 0x227B: return 0x2281;
    case 0x2223: return 0x2224;
    case 0x2225: return 0x2226;
    case 0x22A2: return 0x22AC;
    case 0x22A8: return 0x22AD;
    case 0x22A9: return 0x22AE;
    case 0x22AB: return 0x22AF;
    case 0x2203: return 0x2204;
    case 0x2190: return 0x219A;
    case 0x2192: return 0x219B;
    case 0x2194: return 0x21AE;
    case 0x21D0: return 0x21CD;
    case 0x21D2: return 0x21CF;
    case 0x21D4: return 0x21CE;
    case 0x2291: return 0x22E2;
    case 0x2292: return 0x22E3;
    case 0x22B2: return 0x22EA;
    case 0x22B3: return 0x22EB;
    case 0x22B4: return 0x22EC;
    case 0x22B5: return 0x22ED;
    case 0x2272: return 0x2274;
    case 0x2273: return 0x2275;
    case 0x2276: return 0x2278;
    case 0x2277: return 0x2279;
    case 0x227C: return 0x22E0;
    case 0x227D: return 0x22E1;
    case 0x224D: return 0x226D;
    default: return 0;
    }
}

}  // namespace otmath::tex
