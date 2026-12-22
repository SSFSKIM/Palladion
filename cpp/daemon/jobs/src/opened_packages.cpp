#include "opened_packages.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

namespace palladion::daemon::jobs::detail {

std::shared_ptr<const eval::OpenedPackage> OpenedPackages::open(const std::filesystem::path& path, ir::Diagnostics& d) {
  std::vector<std::shared_ptr<const eval::OpenedPackage>> kept;
  {
    std::lock_guard lock(mutex_);
    kept.assign(kept_.begin(), kept_.end());
  }
  for (auto& p : kept)
    if (ir::file_holds(path, p->container().file)) {
      keep(p);
      std::lock_guard lock(mutex_);
      ++known_;
      return p;
    }
  std::string error;
  std::optional<std::vector<std::uint8_t>> bytes = ir::read_file(path, error);
  if (!bytes) {
    d.add(ir::code("PACKAGE_INVALID"), path.string() + ": " + error);
    return nullptr;
  }
  auto opened = eval::OpenedPackage::open(std::move(*bytes), d);
  if (opened && opened->container().verified == ir::Verify::Full) {
    keep(opened);
    std::lock_guard lock(mutex_);
    ++verified_;
  }
  return opened;
}

std::shared_ptr<const eval::OpenedPackage> OpenedPackages::built(std::vector<std::uint8_t> file) {
  ir::Diagnostics none;
  auto opened = eval::OpenedPackage::open(std::move(file), none, eval::OpenedPackage::Bytes::Known);
  if (opened) keep(opened);
  return opened;
}

void OpenedPackages::keep(std::shared_ptr<const eval::OpenedPackage> p) {
  std::list<std::shared_ptr<const eval::OpenedPackage>> gone;  // freed outside the lock
  std::lock_guard lock(mutex_);
  std::erase(kept_, p);
  kept_.push_front(std::move(p));
  std::size_t entries = 0, bytes = 0;
  auto at = kept_.begin();
  for (; at != kept_.end() && entries < entries_; ++at, ++entries)
    if (bytes += (*at)->held_bytes(); bytes > bytes_) break;
  gone.splice(gone.end(), kept_, at, kept_.end());
}

OpenedPackages::Counts OpenedPackages::counts() const {
  std::lock_guard lock(mutex_);
  Counts c{verified_, known_, kept_.size(), 0};
  for (const auto& p : kept_) c.bytes += p->held_bytes();
  return c;
}

OpenedPackages& opened_packages() {
  static OpenedPackages& p = *new OpenedPackages;  // never destroyed: a job may outlast main's end
  return p;
}

}  // namespace palladion::daemon::jobs::detail
