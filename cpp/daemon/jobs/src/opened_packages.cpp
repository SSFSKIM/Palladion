#include "opened_packages.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

#include <sys/stat.h>

namespace palladion::daemon::jobs::detail {
namespace {

// What tells a file from itself changed, or from another at its path. None where it can't be asked.
std::optional<std::array<std::int64_t, 7>> file_at(const std::filesystem::path& path) {
  struct stat s;
  if (::stat(path.c_str(), &s) != 0 || !S_ISREG(s.st_mode)) return std::nullopt;
#ifdef __APPLE__
  const timespec &m = s.st_mtimespec, &c = s.st_ctimespec;
#else
  const timespec &m = s.st_mtim, &c = s.st_ctim;
#endif
  return std::array{std::int64_t(s.st_dev), std::int64_t(s.st_ino), std::int64_t(s.st_size), std::int64_t(m.tv_sec), std::int64_t(m.tv_nsec), std::int64_t(c.tv_sec), std::int64_t(c.tv_nsec)};
}

}  // namespace

OpenedPackages::Package OpenedPackages::open(const std::filesystem::path& path, ir::Diagnostics& d) {
  Kept kept;
  Package here;
  const auto file = file_at(path);
  {
    std::lock_guard lock(mutex_);
    kept = kept_;
    for (const Written& w : written_)
      if (file && w.path == path && w.file == *file) here = w.holds.lock();
  }
  if (here) {
    const Kept gone = keep(here);
    std::lock_guard lock(mutex_);
    ++known_;
    return here;
  }
  for (const Package& p : kept)
    if (ir::file_holds(path, p->container().file)) {
      const Kept gone = keep(p);
      std::lock_guard lock(mutex_);
      ++known_, ++compared_;
      return p;
    }
  std::string error;
  std::optional<std::vector<std::uint8_t>> bytes = ir::read_file(path, error);
  if (!bytes) {
    d.add(ir::code("PACKAGE_INVALID"), path.string() + ": " + error);
    return nullptr;
  }
  Package opened = eval::OpenedPackage::open(std::move(*bytes), d);
  if (!opened || opened->container().verified != ir::Verify::Full) return opened;  // refused, or a wire container
  const Kept gone = keep(opened);
  std::lock_guard lock(mutex_);
  ++verified_;
  return opened;
}

OpenedPackages::Package OpenedPackages::built(std::vector<std::uint8_t> file) {
  {
    std::lock_guard lock(mutex_);
    for (auto p = kept_.begin(); p != kept_.end(); ++p)
      if (std::ranges::equal((*p)->container().file, file)) {  // built again, unchanged
        kept_.splice(kept_.begin(), kept_, p);
        return kept_.front();
      }
  }
  ir::Diagnostics d;
  Package opened = eval::OpenedPackage::open(std::move(file), d, eval::OpenedPackage::Bytes::Known);
  if (!opened) throw std::runtime_error("the package just built cannot be read: " + d.items().front().message);
  Kept gone = keep(opened);
  std::lock_guard lock(mutex_);
  std::erase_if(opening_, [](const auto& o) { return o.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
  if (opening_.size() >= kOpening) return opened;  // the request opens this one itself
  try {
    opening_.push_back(std::async(std::launch::async, [next = opened, more = more_, gone = std::move(gone)]() mutable {
      const Package p = std::move(next);  // the future keeps this function, and is to keep no package
      try {
        gone.clear();  // a large scene's evaluator takes a while to free
        ir::Diagnostics said;
        if (p->evaluator(said) && more) more(p);
      } catch (const std::exception&) {  // the request meets it again, and says so
      }
    }));
  } catch (const std::system_error&) {  // no thread to be had
  }
  return opened;
}

void OpenedPackages::written(const std::filesystem::path& path, const Package& package) {
  const auto file = file_at(path);
  std::lock_guard lock(mutex_);
  std::erase_if(written_, [&](const Written& w) { return w.path == path || w.holds.expired(); });
  if (file) written_.push_back({path, *file, package});
}

void OpenedPackages::ahead(std::function<void(const Package&)> more) {
  std::lock_guard lock(mutex_);
  more_ = std::move(more);
}

void OpenedPackages::settle() {
  std::lock_guard lock(mutex_);
  for (const std::future<void>& o : opening_) o.wait();
}

OpenedPackages::Kept OpenedPackages::keep(Package p) {
  Kept gone;
  std::lock_guard lock(mutex_);
  std::erase(kept_, p);
  kept_.push_front(std::move(p));
  std::size_t entries = 0, bytes = 0;
  auto at = kept_.begin();
  for (; at != kept_.end() && entries < entries_; ++at, ++entries)
    if (bytes += (*at)->held_bytes(); bytes > bytes_) break;
  gone.splice(gone.end(), kept_, at, kept_.end());
  return gone;
}

OpenedPackages::Counts OpenedPackages::counts() const {
  std::lock_guard lock(mutex_);
  Counts c{verified_, known_, compared_, kept_.size(), 0};
  for (const Package& p : kept_) c.bytes += p->held_bytes();
  return c;
}

OpenedPackages& opened_packages() {
  static OpenedPackages p;
  return p;
}

}  // namespace palladion::daemon::jobs::detail
