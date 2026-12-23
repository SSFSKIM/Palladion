#include "palladion/scene/scene_cache.h"

#include <algorithm>
#include <chrono>
#include <vector>

#include "palladion/scene/encoder.h"

namespace palladion::scene {

namespace {

/// The cache's key: the package hash and the options that change the opened scene.
ir::Hash key_of(const ir::Hash& package, const OpenOptions& options) {
  Encoder h("palladion.scene.opened-scene.v2");
  h.hash(package).u8(options.every_step_varies ? 1 : 0);
  return h.done();
}

}  // namespace

SceneCache::SceneCache(std::size_t entries, std::size_t bytes)
    : SceneCache(entries, [](std::span<const std::uint8_t> bytes, ir::Diagnostics& diagnostics,
                             const OpenOptions& options) {
        auto package = eval::OpenedPackage::open(std::vector<std::uint8_t>(bytes.begin(), bytes.end()), diagnostics,
                                                 eval::OpenedPackage::Bytes::Known);
        return package ? OpenedScene::open(std::move(package), diagnostics, options) : nullptr;
      }) {
  bytes_ = bytes;
}
SceneCache::SceneCache(std::size_t entries, Opener opener) : SceneCache(entries, std::move(opener), {}) {}
SceneCache::SceneCache(std::size_t entries, Opener opener, std::function<void()> published)
    : bound_(entries), opener_(std::move(opener)), published_(std::move(published)) {}
SceneCache::~SceneCache() = default;

std::shared_ptr<const OpenedScene> SceneCache::open(std::span<const std::uint8_t> bytes, ir::Diagnostics& diagnostics,
                                                    const OpenOptions& options) {
  const auto t0 = std::chrono::steady_clock::now();
  auto container = ir::parse_container(bytes, ir::Verify::Full, diagnostics);
  const double verify_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  {
    std::lock_guard lock(mutex_);
    counts_.last_verify_ms = verify_ms;
  }
  if (!container) return nullptr;
  if (!container->built()) {  // a wire container: no package hash to key it by
    auto out = opener_(bytes, diagnostics, options);
    std::lock_guard lock(mutex_);
    ++counts_.uncached;
    if (out) ++counts_.opened;
    return out;
  }
  return lookup_or_open(container->package_hash, options, diagnostics,
                        [&](ir::Diagnostics& d) { return opener_(bytes, d, options); });
}

std::shared_ptr<const OpenedScene> SceneCache::open(std::shared_ptr<const eval::OpenedPackage> package,
                                                    ir::Diagnostics& diagnostics, const OpenOptions& options) {
  const ir::Container& verified = package->container();
  if (verified.verified != ir::Verify::Full || !verified.built()) return open(verified.file, diagnostics, options);
  {
    std::lock_guard lock(mutex_);
    counts_.last_verify_ms = 0;
  }
  return lookup_or_open(verified.package_hash, options, diagnostics,
                        [&](ir::Diagnostics& d) { return OpenedScene::open(package, d, options); });
}

std::shared_ptr<const OpenedScene> SceneCache::lookup_or_open(
    const ir::Hash& package, const OpenOptions& options, ir::Diagnostics& diagnostics,
    const std::function<std::shared_ptr<const OpenedScene>(ir::Diagnostics&)>& opened) {
  // D19's test-only switches are not in the key: such an open is neither served from the cache nor
  // kept in it, so it gets the decision it asked for and leaves the key's scene as it was.
  if (options.carry_off || options.unknown_read >= 0) {
    auto out = opened(diagnostics);
    std::lock_guard lock(mutex_);
    ++counts_.uncached;
    if (out) ++counts_.opened;
    return out;
  }
  const ir::Hash key = key_of(package, options);
  std::shared_ptr<Opening> opening;
  {
    std::lock_guard lock(mutex_);
    if (auto it = entries_.find(key); it != entries_.end()) {
      ++counts_.hits;
      lru_.splice(lru_.begin(), lru_, it->second.at);
      return it->second.scene;
    }
    if (auto it = opening_.find(key); it != opening_.end()) {
      opening = it->second;
      ++counts_.hits;
    } else {
      opening_.emplace(key, std::make_shared<Opening>());
    }
  }
  if (opening) {  // another caller is opening this key: its result is this one's
    std::unique_lock wait(opening->m);
    opening->done_cv.wait(wait, [&] { return opening->done; });
    if (opening->error) std::rethrow_exception(opening->error);
    for (const ir::Diagnostic& x : opening->diagnostics.items()) diagnostics.add(*x.code, x.message);
    return opening->scene;
  }
  // Opened outside the lock (it may take a second at 10^5 nodes), no other key held behind it.
  // The scene goes into the cache, the bound evicts, and the key's opening ends in one critical
  // section, so no clear() or eviction falls between them: a caller after a clear never joins an
  // opening whose scene the clear dropped. Whatever happens, the opening ends before this returns
  // or throws, and its waiters are woken outside the lock.
  std::vector<std::shared_ptr<const OpenedScene>> gone;
  std::shared_ptr<const OpenedScene> made;
  ir::Diagnostics own;
  std::shared_ptr<Opening> mine;
  try {
    made = opened(own);
    {
      std::lock_guard lock(mutex_);
      if (made) {
        lru_.push_front(key);
        try {
          entries_.emplace(key, Entry{made, lru_.begin()});
        } catch (...) {
          lru_.pop_front();
          throw;
        }
        ++counts_.opened;
        gone = evict(bytes_);
      }
      mine = end_opening(key);
    }
    for (const ir::Diagnostic& x : own.items()) diagnostics.add(*x.code, x.message);
    // The test hook, outside the mutex and inside the try: if it throws, the waiters are woken
    // with its exception through `mine`, which the opening already detached.
    if (made && published_) published_();
  } catch (...) {
    if (!mine) {
      std::lock_guard lock(mutex_);
      mine = end_opening(key);
    }
    wake(*mine, nullptr, {}, std::current_exception());
    throw;
  }
  wake(*mine, made, std::move(own), nullptr);
  return made;
}

std::shared_ptr<const OpenedScene> SceneCache::find(const ir::Hash& package, const OpenOptions& options) {
  if (options.carry_off || options.unknown_read >= 0) return nullptr;
  std::lock_guard lock(mutex_);
  const auto it = entries_.find(key_of(package, options));
  if (it == entries_.end()) return nullptr;
  ++counts_.hits;
  lru_.splice(lru_.begin(), lru_, it->second.at);
  return it->second.scene;
}

std::vector<std::shared_ptr<const OpenedScene>> SceneCache::evict(std::size_t most) {
  std::vector<std::shared_ptr<const OpenedScene>> gone;
  std::size_t bytes = 0;
  for (const auto& [key, e] : entries_) bytes += e.scene->held_bytes();
  for (auto at = lru_.end(); at != lru_.begin() && (entries_.size() > bound_ || bytes > most);) {
    --at;
    const auto it = entries_.find(*at);
    if (it->second.scene.use_count() > 1) continue;
    bytes -= std::min(bytes, it->second.scene->held_bytes());
    gone.push_back(std::move(it->second.scene));
    entries_.erase(it);
    at = lru_.erase(at);
    ++counts_.evicted;
  }
  return gone;
}

std::shared_ptr<SceneCache::Opening> SceneCache::end_opening(const ir::Hash& key) {
  const auto it = opening_.find(key);
  std::shared_ptr<Opening> mine = std::move(it->second);
  opening_.erase(it);
  return mine;
}

void SceneCache::wake(Opening& opening, std::shared_ptr<const OpenedScene> scene, ir::Diagnostics diagnostics,
                      std::exception_ptr error) {
  {
    std::lock_guard done(opening.m);
    opening.scene = std::move(scene);
    opening.diagnostics = std::move(diagnostics);
    opening.error = std::move(error);
    opening.done = true;
  }
  opening.done_cv.notify_all();
}

void SceneCache::clear() {
  std::lock_guard lock(mutex_);
  counts_.evicted += entries_.size();
  entries_.clear();
  lru_.clear();
}

void SceneCache::trim(std::size_t bytes) {
  std::vector<std::shared_ptr<const OpenedScene>> gone;
  std::lock_guard lock(mutex_);
  gone = evict(bytes);
}

SceneCacheCounts SceneCache::counts() const {
  std::lock_guard lock(mutex_);
  SceneCacheCounts c = counts_;
  c.entries = entries_.size();
  for (const auto& [key, e] : entries_) c.bytes += e.scene->held_bytes();
  return c;
}

}  // namespace palladion::scene
