// The packages this daemon had open last, each as the bytes of its file with the container over them and its evaluator.
//
// A frame, a sheet or a video is asked for right after the build that wrote its package, and often for the same package
// again. So the file a request names is compared with what is here: one that is byte for byte what this process built, or
// verified in full before, needs no hash of its resources again and no second evaluator. Every other file is read and
// verified whole, a damaged one with the header of a kept one too. The one that this process wrote is not even compared
// while nobody has touched it: a scene of large meshes has 150 MB, which take as long to read as its frame to draw. That goes
// by the file's inode and times, so other bytes of the same number, written into the same file within the tick of the clock
// (a few ms) in which it was put there, are not seen.
//
// What a build has just made is opened beside the job's end, its file's writing and its reply: the request that follows
// finds the evaluator, or waits for the rest of it.
//
// Used by several jobs at once (Lane::Processor builds beside each other and beside the job that draws), which may share
// one package and its evaluator.
#pragma once
#include <array>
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
  // What tells a file from itself changed, or from another at its path. None where it can't be asked.
  struct File {
    std::array<std::int64_t, 5> is;       // stays when it is renamed
    std::array<std::int64_t, 2> changed;  // may not
    bool operator==(const File&) const = default;
  };
  static std::optional<File> file_at(const std::filesystem::path&);
  // This process has just moved the package's file there; `put`: what it was before that. Another process may have put its own
  // there since, which is then not taken for it.
  void written(const std::filesystem::path&, const std::optional<File>& put, const Package&);
  // What a request makes of a package beyond its evaluator: made ahead too from then on.
  void ahead(std::function<void(const Package&)>);
  // Until nothing is being opened ahead.
  void settle();

  struct Counts {
    std::uint64_t verified = 0;  // files verified in full
    std::uint64_t known = 0;     // files that were a kept package's bytes
    std::uint64_t compared = 0;  // ... of which so many were read to see it
    std::size_t entries = 0, bytes = 0;
  };
  Counts counts() const;

 private:
  using Kept = std::list<Package>;
  Kept keep(Package);  // what goes for it
  const std::size_t entries_, bytes_;
  mutable std::mutex mutex_;
  Kept kept_;  // the last used first
  struct Written {
    std::filesystem::path path;
    File file;
    std::weak_ptr<const eval::OpenedPackage> holds;
  };
  std::vector<Written> written_;
  std::uint64_t verified_ = 0, known_ = 0, compared_ = 0;
  std::function<void(const Package&)> more_;
  static constexpr std::size_t kOpening = 4;
  std::vector<std::future<void>> opening_;  // of those being opened ahead; waited for at the end
};

// The daemon's.
OpenedPackages& opened_packages();

}  // namespace palladion::daemon::jobs::detail
