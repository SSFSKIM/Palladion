// Opened scenes kept by package hash (C12 N1, the plan's D8): a second open of the same package
// returns the same OpenedScene and creates nothing. The oracle's mode (OpenOptions::every_step_varies)
// is in the key: it is another scene of the package.
//
// Only a built package is kept (a wire container's package hash is zero: it is opened uncached),
// and the lookup comes after the bytes offered are known to hash to its key: a package already
// verified in full by whoever opened it, or the cache's own full verification of the bytes first,
// whose cost a second open still pays (counts().last_verify_ms). An opened scene shares the package
// it was opened from; of bytes it owns a copy, so the caller's buffer may be freed as soon as open returns.
//
// Bounded by entries and by bytes (OpenedScene::held_bytes, its package's among them): what was not used
// lately leaves first, and one that somebody else holds is passed over, since dropping it would free nothing and
// have the next caller open it a second time. Emptied by clear(), counted: what it opened (an evaluator created
// each), reused and evicted. Safe to use from any number of threads.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

#include "palladion/eval/opened_package.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/scene/frame_program.h"

namespace palladion::scene {

struct SceneCacheCounts {
  std::uint64_t opened = 0;    // scenes opened (each creates an evaluator), cached or not
  std::uint64_t hits = 0;      // opens answered by a scene already open
  std::uint64_t evicted = 0;   // dropped by the bound or by clear()
  // Opens never kept: wire containers offered (the evaluator refuses them today), and opens with a
  // test-only switch of D19 (OpenOptions::carry_off, unknown_read).
  std::uint64_t uncached = 0;
  std::size_t entries = 0, bytes = 0;
  double last_verify_ms = 0;   // the full verification of the last open's bytes (0 when the caller's container was)
};

class SceneCache {
 public:
  /// How a miss is opened: OpenedScene's own, on bytes already verified in full (a test gives one
  /// that fails). An exception it throws reaches its caller and every caller waiting on the key,
  /// and the key opens again at the next call.
  using Opener = std::function<std::shared_ptr<const OpenedScene>(std::span<const std::uint8_t> bytes,
                                                                   ir::Diagnostics& diagnostics,
                                                                   const OpenOptions& options)>;
  explicit SceneCache(std::size_t entries = 8, std::size_t bytes = ~std::size_t(0));
  SceneCache(std::size_t entries, Opener opener);
  /// A test's: `published` runs on the caller that opened a key, once its scene is in the cache
  /// and the key's opening has ended, before the callers waiting on the key are woken.
  SceneCache(std::size_t entries, Opener opener, std::function<void()> published);
  ~SceneCache();
  SceneCache(const SceneCache&) = delete;
  SceneCache& operator=(const SceneCache&) = delete;

  /// The opened scene of `bytes` with `options`: the one already open for the same package hash
  /// and options, or a new one. A built package's bytes are verified in full before the lookup.
  /// Nothing, with the diagnostics, when they or the evaluator refuse them (D15).
  std::shared_ptr<const OpenedScene> open(std::span<const std::uint8_t> bytes, ir::Diagnostics& diagnostics,
                                          const OpenOptions& options = {});
  /// The same from a package its caller opened, verified in full: looked up with no verification; on a
  /// miss the scene shares it.
  std::shared_ptr<const OpenedScene> open(std::shared_ptr<const eval::OpenedPackage> package, ir::Diagnostics& diagnostics,
                                          const OpenOptions& options = {});

  /// The scene of this package hash that is open, or null: nothing is read, verified or opened.
  std::shared_ptr<const OpenedScene> find(const ir::Hash& package, const OpenOptions& options = {});

  /// Drops every scene it keeps (the control).
  void clear();
  /// Drops scenes until the rest hold no more than `bytes`, as its own bound does.
  void trim(std::size_t bytes);
  SceneCacheCounts counts() const;

 private:
  std::shared_ptr<const OpenedScene> lookup_or_open(
      const ir::Hash& package, const OpenOptions& options, ir::Diagnostics& diagnostics,
      const std::function<std::shared_ptr<const OpenedScene>(ir::Diagnostics&)>& opened);
  mutable std::mutex mutex_;
  std::size_t bound_, bytes_ = ~std::size_t(0);
  std::list<ir::Hash> lru_;  // most recent first
  struct Entry {
    std::shared_ptr<const OpenedScene> scene;
    std::list<ir::Hash>::iterator at;
  };
  std::map<ir::Hash, Entry> entries_;
  /// What goes for the bounds (mutex_ held), to be freed without it: a large scene takes a while.
  std::vector<std::shared_ptr<const OpenedScene>> evict(std::size_t bytes);
  /// A key being opened: the first caller opens it outside the lock; later callers of the same key
  /// wait for its result (one evaluator created per key, D8), callers of other keys do not.
  struct Opening {
    std::mutex m;
    std::condition_variable done_cv;
    bool done = false;
    std::shared_ptr<const OpenedScene> scene;
    ir::Diagnostics diagnostics;  // the refusal, when it refused
    std::exception_ptr error;     // what the opener threw
  };
  std::map<ir::Hash, std::shared_ptr<Opening>> opening_;
  /// Ends a key's opening: its in-flight entry removed (mutex_ held) and returned, for wake().
  std::shared_ptr<Opening> end_opening(const ir::Hash& key);
  /// Gives an ended opening's waiters its result and wakes them (mutex_ not held).
  static void wake(Opening& opening, std::shared_ptr<const OpenedScene> scene, ir::Diagnostics diagnostics,
                   std::exception_ptr error);
  Opener opener_;
  std::function<void()> published_;
  SceneCacheCounts counts_;
};

}  // namespace palladion::scene
