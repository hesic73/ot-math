// mathset — high-level, thread-safe entry point with a result cache.
#pragma once

#include "mathset/mathset.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace mathset {

/// Owns the fonts and an LRU cache of laid-out formulas. Results are shared,
/// immutable and size independent (em units): typeset once, draw at any zoom.
///
/// Thread safety: all methods may be called concurrently. Results are
/// `shared_ptr<const Formula>` and stay valid after eviction.
///
/// Caching: a request is cached by (latex, display, color, error color,
/// display width, limits) when it has no `macros` table and no `resolveLabel`. With either,
/// pass a non-zero `context` that you change whenever the macro table or the
/// label map changes; it becomes part of the key. Formulas that define macros
/// (\newcommand) into a shared table are not replayed from the cache, so keep
/// document-level definitions in the table (MacroTable::define) or pass
/// context = 0 for them.
class Engine {
public:
    struct Config {
        FontConfig fonts;
        size_t cacheEntries = 2048;
    };

    static std::shared_ptr<Engine> create(const Config &config, std::string *error = nullptr);
    static std::shared_ptr<Engine> create(std::string *error = nullptr) { return create(Config{}, error); }
    ~Engine();

    std::shared_ptr<const Formula> typeset(std::string_view latex, const TypesetOptions &options = {},
                                           uint64_t context = 0) const;

    std::shared_ptr<const FontSet> fonts() const;
    void clearCache();
    size_t cacheSize() const;

private:
    struct Impl;
    explicit Engine(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace mathset
