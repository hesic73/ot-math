#include "fontset_impl.h"

#include <fontconfig/fontconfig.h>

#include <algorithm>
#include <filesystem>

#ifndef MATHSET_DEFAULT_MATH_FONT
#define MATHSET_DEFAULT_MATH_FONT ""
#endif

namespace mathset {

std::string defaultMathFontPath()
{
    if (const char *env = std::getenv("MATHSET_MATH_FONT"); env && *env) return env;
    // OTMATH_MATH_FONT is the pre-rename name, accepted for one release.
    if (const char *env = std::getenv("OTMATH_MATH_FONT"); env && *env) return env;
    return MATHSET_DEFAULT_MATH_FONT;
}

FontSet::FontSet(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
FontSet::~FontSet() = default;

size_t FontSet::fontCount() const { return impl_->count(); }
const std::string &FontSet::fontPath(size_t i) const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->entries.at(i)->path;
}
int FontSet::faceIndex(size_t i) const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->entries.at(i)->index;
}
unsigned FontSet::unitsPerEm(size_t i) const { return impl_->at(i).upem(); }

const font::OtFont &FontSet::Impl::at(size_t i) const
{
    std::lock_guard<std::mutex> lock(mutex);
    return *entries.at(i)->font;
}

size_t FontSet::Impl::count() const
{
    std::lock_guard<std::mutex> lock(mutex);
    return entries.size();
}

int FontSet::Impl::addFont(const std::string &path, int index)
{
    // Caller holds no lock; dedupe by path+index.
    {
        std::lock_guard<std::mutex> lock(mutex);
        for (size_t i = 0; i < entries.size(); ++i)
            if (entries[i]->path == path && entries[i]->index == index) return static_cast<int>(i);
    }
    std::string err;
    auto f = font::OtFont::open(path, index, &err);
    if (!f) return -1;
    std::lock_guard<std::mutex> lock(mutex);
    auto e = std::make_unique<Entry>();
    e->path = path;
    e->index = index;
    e->font = std::move(f);
    entries.push_back(std::move(e));
    return static_cast<int>(entries.size() - 1);
}

int FontSet::Impl::textFont(const TextStyle &s, int level) const
{
    if (level > 0 && s.family == TextStyle::Family::Roman && !(s.bold && s.italic)) {
        const int k = s.bold ? 1 : s.italic ? 2 : 0;
        const int f = textOptical[std::min(level, 2) - 1][k];
        if (f >= 0) return f;
    }
    if (s.family == TextStyle::Family::Mono) return textMono;
    if (s.family == TextStyle::Family::Sans) return textSans;
    if (s.bold && s.italic) return textBoldItalic;
    if (s.bold) return textBold;
    if (s.italic) return textItalic;
    return textRegular;
}

int FontSet::Impl::fontFor(char32_t cp, int preferred)
{
    if (preferred >= 0 && at(preferred).hasGlyph(cp)) return preferred;
    if (at(textRegular).hasGlyph(cp)) return textRegular;
    if (math().hasGlyph(cp)) return 0;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (auto it = fallbackByChar.find(cp); it != fallbackByChar.end()) return it->second;
    }
    int result = -1;
    if (config.fontconfigFallback) {
        // Fontconfig is not thread-safe to initialise concurrently; serialise.
        static std::mutex fcMutex;
        std::lock_guard<std::mutex> fcLock(fcMutex);
        if (!fontconfigReady) {
            FcInit();
            fontconfigReady = true;
        }
        FcPattern *pat = FcPatternCreate();
        FcCharSet *cs = FcCharSetCreate();
        FcCharSetAddChar(cs, cp);
        FcPatternAddCharSet(pat, FC_CHARSET, cs);
        FcPatternAddBool(pat, FC_SCALABLE, FcTrue);
        // Prefer serif families to match the math font's look.
        FcPatternAddString(pat, FC_FAMILY, reinterpret_cast<const FcChar8 *>("serif"));
        FcConfigSubstitute(nullptr, pat, FcMatchPattern);
        FcDefaultSubstitute(pat);
        FcResult res;
        FcPattern *match = FcFontMatch(nullptr, pat, &res);
        if (match) {
            FcChar8 *file = nullptr;
            int idx = 0;
            FcCharSet *mcs = nullptr;
            if (FcPatternGetString(match, FC_FILE, 0, &file) == FcResultMatch
                && FcPatternGetCharSet(match, FC_CHARSET, 0, &mcs) == FcResultMatch && FcCharSetHasChar(mcs, cp)) {
                FcPatternGetInteger(match, FC_INDEX, 0, &idx);
                int i = addFont(reinterpret_cast<const char *>(file), idx);
                if (i >= 0 && at(i).hasGlyph(cp)) result = i;
            }
            FcPatternDestroy(match);
        }
        FcCharSetDestroy(cs);
        FcPatternDestroy(pat);
    }
    std::lock_guard<std::mutex> lock(mutex);
    if (fallbackByChar.size() < 100000) fallbackByChar[cp] = result;
    return result;
}

std::shared_ptr<FontSet> FontSet::load(const FontConfig &config, std::string *error)
{
    auto impl = std::make_unique<Impl>();
    impl->config = config;
    std::string mathPath = config.mathFont.empty() ? defaultMathFontPath() : config.mathFont;
    if (mathPath.empty()) {
        if (error) *error = "no math font configured and no default available";
        return nullptr;
    }
    if (impl->addFont(mathPath, 0) != 0) {
        if (error) *error = "cannot load math font " + mathPath;
        return nullptr;
    }
    if (!impl->math().hasMath()) {
        if (error) *error = "font has no MATH table: " + mathPath;
        return nullptr;
    }
    // Derive Latin Modern text fonts from the math font location:
    // .../opentype/public/lm-math/latinmodern-math.otf -> .../opentype/public/lm/lmroman10-*.otf
    namespace fs = std::filesystem;
    const fs::path mathDir = fs::path(mathPath).parent_path();
    auto guess = [&](const std::string &configured, const char *file) -> std::string {
        if (!configured.empty()) return configured;
        for (const fs::path &dir : {mathDir, mathDir.parent_path() / "lm"}) {
            std::error_code ec;
            if (fs::exists(dir / file, ec)) return (dir / file).string();
        }
        return {};
    };
    auto load = [&](const std::string &path, int fallback) {
        if (path.empty()) return fallback;
        int i = impl->addFont(path, 0);
        return i >= 0 ? i : fallback;
    };
    impl->textRegular = load(guess(config.textRegular, "lmroman10-regular.otf"), 0);
    impl->textBold = load(guess(config.textBold, "lmroman10-bold.otf"), impl->textRegular);
    impl->textItalic = load(guess(config.textItalic, "lmroman10-italic.otf"), impl->textRegular);
    impl->textBoldItalic = load(guess(config.textBoldItalic, "lmroman10-bolditalic.otf"), impl->textBold);
    impl->textSans = load(guess(config.textSans, "lmsans10-regular.otf"), impl->textRegular);
    impl->textMono = load(guess(config.textMono, "lmmono10-regular.otf"), impl->textRegular);
    // Optical sizes are only derived when the regular text font was derived
    // too (i.e. we are using Latin Modern).
    if (config.textRegular.empty() && impl->textRegular != 0) {
        const char *files[2][3] = {{"lmroman7-regular.otf", "lmroman7-bold.otf", "lmroman7-italic.otf"},
                                   {"lmroman5-regular.otf", "lmroman5-bold.otf", "lmroman7-italic.otf"}};
        for (int l = 0; l < 2; ++l)
            for (int k = 0; k < 3; ++k) impl->textOptical[l][k] = load(guess("", files[l][k]), -1);
    }
    return std::shared_ptr<FontSet>(new FontSet(std::move(impl)));
}

}  // namespace mathset
