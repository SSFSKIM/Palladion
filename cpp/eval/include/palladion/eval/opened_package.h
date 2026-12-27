// A package opened once for everything that reads it: its bytes, the container over them, and the evaluator over that.
// What renders its frames, the scene a frame loop describes them from (scene/frame_program.h) and a daemon that is asked
// for the same package again hold the one object, so none of them copies the bytes or prepares a second evaluator.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"

namespace palladion::eval {

class OpenedPackage {
 public:
  enum class Bytes : std::uint8_t {
    Unknown,  // verified in full
    Known,    // the bytes this process built, or verified in full before: only their structure is read
  };
  /// Nothing, with parse_container's PACKAGE_INVALID, for bytes it refuses. A wire container opens; it has no evaluator.
  static std::shared_ptr<const OpenedPackage> open(std::vector<std::uint8_t> bytes, ir::Diagnostics& diagnostics,
                                                   Bytes known = Bytes::Unknown);
  /// What the view of Footage `node` of `package`, or of the package that `package` is itself a view of, sees: the same
  /// resources under a scene of its own (view_scene.h), or another scene's package, which lies in this one. Nothing, with the diagnostics, for a view that it refuses.
  static std::shared_ptr<const OpenedPackage> view(const std::shared_ptr<const OpenedPackage>& package, std::uint32_t node,
                                                   ir::Diagnostics& diagnostics);
  /// What the views that this one shows are views of: itself, or of a view the package that it is one of. Two that show the view
  /// of one node show the same where this is the same.
  const OpenedPackage* whole() const { return of_ ? of_.get() : this; }
  /// The Footage nodes whose views the scene shows.
  const std::vector<std::uint32_t>& views() const { return views_; }
  OpenedPackage(const OpenedPackage&) = delete;
  OpenedPackage& operator=(const OpenedPackage&) = delete;

  const ir::Container& container() const { return container_; }
  /// SceneEvaluator::create's, made at the first call; null where that refuses the package. Every call adds what it said.
  /// Lives as long as this. Thread-safe: callers beside the first wait for it.
  const SceneEvaluator* evaluator(ir::Diagnostics& diagnostics) const;
  /// About what this holds in memory: the bytes and, once it is made, the evaluator's nodes, clips and steps.
  std::size_t held_bytes() const { return bytes_.capacity() + evaluator_bytes_; }  // of a view without those it shares

 private:
  OpenedPackage() = default;
  std::vector<std::uint8_t> bytes_;  // of a view its IR alone
  static std::shared_ptr<const OpenedPackage> given(const std::shared_ptr<const OpenedPackage>& package, std::uint32_t node);
  std::shared_ptr<const OpenedPackage> of_;      // that it is a view of, with the values that it gives (given_scene)
  std::shared_ptr<const OpenedPackage> around_;  // in whose bytes its resources lie: of a shot, or with given values
  std::vector<std::uint32_t> views_;
  ir::Container container_;
  mutable std::mutex mutex_;
  mutable bool made_ = false;
  mutable std::atomic<std::size_t> evaluator_bytes_ = 0;
  mutable std::optional<SceneEvaluator> evaluator_;
  mutable ir::Diagnostics said_;
};

}  // namespace palladion::eval
