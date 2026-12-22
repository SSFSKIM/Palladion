// The packages this daemon had open last, each as the bytes of its file with the container over them and its evaluator.
//
// A frame, a sheet or a video is asked for right after the build that wrote its package, and often for the same package
// again. So what a request opens is compared with what is here: a file that is byte for byte the one this process built,
// or verified in full before, needs no hash of its resources again and no second evaluator. Every other file is read and
// verified whole, a damaged one with the header of a kept one too.
#pragma once
#include <cstdint>
#include <filesystem>
#include <list>
#include <memory>
#include <mutex>
#include <vector>

#include "palladion/eval/opened_package.h"

namespace palladion::daemon::jobs::detail {

class OpenedPackages {
 public:
  // The last `entries` (a preview of an edit builds two: the first picture's, and the whole scene's), of `bytes` in all,
  // about (OpenedPackage::held_bytes).
  explicit OpenedPackages(std::size_t entries = 2, std::size_t bytes = std::size_t(256) << 20)
      : entries_(entries), bytes_(bytes) {}

  // The package the file holds. Nothing, with PACKAGE_INVALID, for one that cannot be read or is refused.
  std::shared_ptr<const eval::OpenedPackage> open(const std::filesystem::path&, ir::Diagnostics&);
  // The one this process has just built, once its file is written.
  std::shared_ptr<const eval::OpenedPackage> built(std::vector<std::uint8_t> file);

  struct Counts {
    std::uint64_t verified = 0;  // files verified in full
    std::uint64_t known = 0;     // files that were a kept package's bytes
    std::size_t entries = 0, bytes = 0;
  };
  Counts counts() const;

 private:
  void keep(std::shared_ptr<const eval::OpenedPackage>);
  const std::size_t entries_, bytes_;
  mutable std::mutex mutex_;
  std::list<std::shared_ptr<const eval::OpenedPackage>> kept_;  // the last used first
  std::uint64_t verified_ = 0, known_ = 0;
};

// The daemon's.
OpenedPackages& opened_packages();

}  // namespace palladion::daemon::jobs::detail
