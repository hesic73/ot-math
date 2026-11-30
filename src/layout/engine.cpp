#include "mathset/engine.h"

#include <list>
#include <mutex>
#include <unordered_map>

namespace mathset {

struct Engine::Impl {
    std::shared_ptr<FontSet> fonts;
    size_t capacity = 0;
    mutable std::mutex mutex;
    using Entry = std::pair<std::string, std::shared_ptr<const Formula>>;
    mutable std::list<Entry> lru;  // front = most recent
    mutable std::unordered_map<std::string, std::list<Entry>::iterator> index;
};

Engine::Engine(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Engine::~Engine() = default;

std::shared_ptr<Engine> Engine::create(const Config &config, std::string *error)
{
    auto fonts = FontSet::load(config.fonts, error);
    if (!fonts) return nullptr;
    auto impl = std::make_unique<Impl>();
    impl->fonts = std::move(fonts);
    impl->capacity = config.cacheEntries;
    return std::shared_ptr<Engine>(new Engine(std::move(impl)));
}

std::shared_ptr<const FontSet> Engine::fonts() const { return impl_->fonts; }

static std::string cacheKey(std::string_view latex, const TypesetOptions &o, uint64_t context)
{
    std::string k;
    k.reserve(latex.size() + 64);
    k += o.display ? 'D' : 'T';
    auto color = [&](const Color &c) {
        k += static_cast<char>(c.r);
        k += static_cast<char>(c.g);
        k += static_cast<char>(c.b);
        k += static_cast<char>(c.a);
    };
    color(o.color);
    color(o.errorColor);
    k += std::to_string(context) + ':' + std::to_string(o.equationNumber) + ':' + std::to_string(o.displayWidth) + ':' +
         std::to_string(o.maxItems) + ':' +
         std::to_string(o.limits.maxExpansions) + ':' + std::to_string(o.limits.maxDepth) + ':' +
         std::to_string(o.limits.maxSourceBytes) + '|';
    k.append(latex);
    return k;
}

std::shared_ptr<const Formula> Engine::typeset(std::string_view latex, const TypesetOptions &options,
                                               uint64_t context) const
{
    const bool cacheable = impl_->capacity > 0 && ((!options.macros && !options.resolveLabel) || context != 0);
    std::string key;
    if (cacheable) {
        key = cacheKey(latex, options, context);
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (auto it = impl_->index.find(key); it != impl_->index.end()) {
            impl_->lru.splice(impl_->lru.begin(), impl_->lru, it->second);
            return it->second->second;
        }
    }
    auto result = std::make_shared<const Formula>(mathset::typeset(*impl_->fonts, latex, options));
    if (cacheable) {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (!impl_->index.count(key)) {
            impl_->lru.emplace_front(key, result);
            impl_->index[key] = impl_->lru.begin();
            while (impl_->lru.size() > impl_->capacity) {
                impl_->index.erase(impl_->lru.back().first);
                impl_->lru.pop_back();
            }
        }
    }
    return result;
}

void Engine::clearCache()
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->lru.clear();
    impl_->index.clear();
}

size_t Engine::cacheSize() const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->lru.size();
}

}  // namespace mathset
