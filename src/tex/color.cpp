// Color names and color models for \color, \textcolor, \colorbox.
#include "parser_impl.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>

namespace mathset::tex {

namespace {

std::optional<Color> hex(const std::string &s)
{
    std::string h = s;
    if (!h.empty() && h[0] == '#') h = h.substr(1);
    if (h.size() == 3) h = {h[0], h[0], h[1], h[1], h[2], h[2]};
    if (h.size() != 6) return std::nullopt;
    for (char c : h)
        if (!std::isxdigit(static_cast<unsigned char>(c))) return std::nullopt;
    unsigned long v = std::strtoul(h.c_str(), nullptr, 16);
    return Color{static_cast<uint8_t>(v >> 16), static_cast<uint8_t>((v >> 8) & 0xFF), static_cast<uint8_t>(v & 0xFF), 255};
}

std::vector<double> numbers(const std::string &s)
{
    std::vector<double> out;
    std::string cur;
    for (char c : s + ",") {
        if (c == ',' || c == ' ') {
            if (!cur.empty()) {
                char *end = nullptr;
                double v = std::strtod(cur.c_str(), &end);
                if (*end != 0 || !std::isfinite(v)) return {};
                out.push_back(v);
                cur.clear();
            }
        } else {
            cur += c;
        }
    }
    return out;
}

uint8_t unit(double v) { return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255)); }

const std::unordered_map<std::string, std::string> &named()
{
    // CSS basic names (MathJax resolves lowercase names via CSS) and the
    // dvipsnames set (as defined by MathJax's color extension).
    static const std::unordered_map<std::string, std::string> m = {
        {"black", "000000"}, {"white", "FFFFFF"}, {"red", "FF0000"}, {"green", "008000"}, {"blue", "0000FF"},
        {"cyan", "00FFFF"}, {"magenta", "FF00FF"}, {"yellow", "FFFF00"}, {"gray", "808080"}, {"grey", "808080"},
        {"darkgray", "404040"}, {"lightgray", "BFBFBF"}, {"orange", "FFA500"}, {"purple", "800080"},
        {"brown", "A52A2A"}, {"pink", "FFC0CB"}, {"lime", "00FF00"}, {"olive", "808000"}, {"teal", "008080"},
        {"violet", "EE82EE"}, {"navy", "000080"}, {"maroon", "800000"}, {"silver", "C0C0C0"}, {"gold", "FFD700"},
        {"aqua", "00FFFF"}, {"fuchsia", "FF00FF"}, {"darkblue", "00008B"}, {"darkred", "8B0000"},
        {"darkgreen", "006400"}, {"lightblue", "ADD8E6"},
        {"Apricot", "FBB982"}, {"Aquamarine", "00B5BE"}, {"Bittersweet", "C04F17"}, {"Black", "221E1F"},
        {"Blue", "2D2F92"}, {"BlueGreen", "00B3B8"}, {"BlueViolet", "473992"}, {"BrickRed", "B6321C"},
        {"Brown", "792500"}, {"BurntOrange", "F7921D"}, {"CadetBlue", "74729A"}, {"CarnationPink", "F282B4"},
        {"Cerulean", "00A2E3"}, {"CornflowerBlue", "41B0E4"}, {"Cyan", "00AEEF"}, {"Dandelion", "FDBC42"},
        {"DarkOrchid", "A4538A"}, {"Emerald", "00A99D"}, {"ForestGreen", "009B55"}, {"Fuchsia", "8C368C"},
        {"Goldenrod", "FFDF42"}, {"Gray", "949698"}, {"Green", "00A64F"}, {"GreenYellow", "DFE674"},
        {"JungleGreen", "00A99A"}, {"Lavender", "F49EC4"}, {"LimeGreen", "8DC73E"}, {"Magenta", "EC008C"},
        {"Mahogany", "A9341F"}, {"Maroon", "AF3235"}, {"Melon", "F89E7B"}, {"MidnightBlue", "006795"},
        {"Mulberry", "A93C93"}, {"NavyBlue", "006EB8"}, {"OliveGreen", "3C8031"}, {"Orange", "F58137"},
        {"OrangeRed", "ED135A"}, {"Orchid", "AF72B0"}, {"Peach", "F7965A"}, {"Periwinkle", "7977B8"},
        {"PineGreen", "008B72"}, {"Plum", "92268F"}, {"ProcessBlue", "00B0F0"}, {"Purple", "99479B"},
        {"RawSienna", "974006"}, {"Red", "ED1B23"}, {"RedOrange", "F26035"}, {"RedViolet", "A1246B"},
        {"Rhodamine", "EF559F"}, {"RoyalBlue", "0071BC"}, {"RoyalPurple", "613F99"}, {"RubineRed", "ED017D"},
        {"Salmon", "F69289"}, {"SeaGreen", "3FBC9D"}, {"Sepia", "671800"}, {"SkyBlue", "46C5DD"},
        {"SpringGreen", "C6DC67"}, {"Tan", "DA9D76"}, {"TealBlue", "00AEB3"}, {"Thistle", "D883B7"},
        {"Turquoise", "00B4CE"}, {"Violet", "58429B"}, {"VioletRed", "EF58A0"}, {"White", "FFFFFF"},
        {"WildStrawberry", "EE2967"}, {"Yellow", "FFF200"}, {"YellowGreen", "98CC70"}, {"YellowOrange", "FAA21A"},
    };
    return m;
}

}  // namespace

std::optional<Color> parseColorSpec(const std::string &model, const std::string &spec)
{
    if (model.empty() || model == "named") {
        if (auto it = named().find(spec); it != named().end()) return hex(it->second);
        if (!spec.empty() && spec[0] == '#') return hex(spec);
        // xcolor expressions like red!50 (mix with white).
        if (auto bang = spec.find('!'); bang != std::string::npos) {
            auto base = parseColorSpec("", spec.substr(0, bang));
            std::string rest = spec.substr(bang + 1);
            char *end = nullptr;
            double pct = std::strtod(rest.c_str(), &end);
            if (!base || end == rest.c_str()) return std::nullopt;
            Color other{255, 255, 255, 255};
            if (*end == '!') {
                auto o = parseColorSpec("", std::string(end + 1));
                if (!o) return std::nullopt;
                other = *o;
            }
            double t = std::clamp(pct, 0.0, 100.0) / 100.0;
            auto mix = [&](uint8_t a, uint8_t b) { return static_cast<uint8_t>(std::lround(a * t + b * (1 - t))); };
            return Color{mix(base->r, other.r), mix(base->g, other.g), mix(base->b, other.b), 255};
        }
        return std::nullopt;
    }
    if (model == "HTML") return hex(spec);
    auto v = numbers(spec);
    if (model == "rgb" && v.size() == 3) return Color{unit(v[0]), unit(v[1]), unit(v[2]), 255};
    if (model == "RGB" && v.size() == 3)
        return Color{unit(v[0] / 255), unit(v[1] / 255), unit(v[2] / 255), 255};
    if (model == "gray" && v.size() == 1) return Color{unit(v[0]), unit(v[0]), unit(v[0]), 255};
    if (model == "cmyk" && v.size() == 4) {
        auto c = [&](double x) { return unit((1 - x) * (1 - v[3])); };
        return Color{c(v[0]), c(v[1]), c(v[2]), 255};
    }
    return std::nullopt;
}

}  // namespace mathset::tex
