// The packages this daemon had open last, each as the bytes of its file with the container over them and its evaluator.
//
// A frame, a sheet or a video is asked for right after the build that wrote its package, and often for the same package
// again. So the file a request names is compared with what is here: one that is byte for byte what this process built, or
// verified in full before, needs no hash of its resources again and no second evaluator. Every other file is read and
// verified whole, a damaged one with the header of a kept one too.
//
// What a build has just made is opened beside the job's end, its file's writing and its reply: the request that follows
// finds the evaluator, or waits for the rest of it.
//
// Used by several jobs at once (Lane::Processor builds beside each other and beside the job that draws), which may share
// one package and its evaluator.
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <list>
#include <memory>
#include <mutex>
#include <vector>

#include "palladion/eval/opened_package.h"

namespace palladion::daemon::jobs::detail {

class OpenedPackages {
 public:
  using Package = std::shared_ptr<const eval::OpenedPackage>;
  // Keeps the last `entries`, of `bytes` in all, about (OpenedPackage::held_bytes). A preview of an edit builds two (the
  // first picture's, and the whole scene's), so with 8 four authors edit at once, and none's package goes before its frame.
  explicit OpenedPackages(std::size_t entries = 8, std::size_t bytes = std::size_t(256) << 20)
      : entries_(entries), bytes_(bytes) {}

  // The package the file holds. Nothing, with PACKAGE_INVALID, for one that cannot be read or is refused.
  Package open(const std::filesystem::path&, ir::Diagnostics&);
  // The one this process has just built, whose file may still have to be written.
  Package built(std::vector<std::uint8_t> file);
  // What a request makes of a package beyond its evaluator: made ahead too from then on.
  void ahead(std::function<void(const Package&)>);
  // Until nothing is being opened ahead.
  void settle();

  struct Counts {
    std::uint64_t verified = 0;  // files verified in full
    std::uint64_t known = 0;     // files that were a kept package's bytes
    std::size_t entries = 0, bytes = 0;
  };
  Counts counts() const;

 private:
  using Kept = std::list<Package>;
  Kept keep(Package);  // what goes for it
  const std::size_t entries_, bytes_;
  mutable std::mutex mutex_;
  Kept kept_;  // the last used first
  std::uint64_t verified_ = 0, known_ = 0;
  std::function<void(const Package&)> more_;
  static constexpr std::size_t kOpening = 4;
  std::vector<std::future<void>> opening_;  // of those being opened ahead; waited for at the end
};

// The daemon's.
OpenedPackages& opened_packages();

}  // namespace palladion::daemon::jobs::detail
