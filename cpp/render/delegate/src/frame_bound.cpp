#include "palladion/render/delegate/frame_bound.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace palladion::render::delegate {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

FrameCacheUse bound_frame_cache(const fs::path& frames, std::uint64_t most) {
  struct Seen {
    fs::path path;
    std::uint64_t bytes;
    fs::file_time_type used;
  };
  std::vector<Seen> entries;
  std::vector<fs::path> folders;  // <epoch>/<hh> and, after them, <epoch>
  FrameCacheUse use;
  const auto now = fs::file_time_type::clock::now();
  // What is in `dir`, when that is a directory and no link to one: nothing outside the cache is looked at.
  const auto each = [](const fs::path& dir, const auto& f) {
    std::error_code ec;
    if (!fs::is_directory(fs::symlink_status(dir, ec)) || ec) return false;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) f(*it);
    return true;
  };
  each(frames, [&](const fs::directory_entry& epoch) {
    const bool ours = each(epoch.path(), [&](const fs::directory_entry& hh) {
      const bool folder = each(hh.path(), [&](const fs::directory_entry& file) {
        std::error_code ec;
        const fs::file_status s = file.symlink_status(ec);
        const std::uint64_t bytes = ec || !fs::is_regular_file(s) ? 0 : file.file_size(ec);
        const fs::file_time_type used = ec ? now : file.last_write_time(ec);
        if (ec || !fs::is_regular_file(s)) return;  // gone meanwhile, or nothing of the cache's
        const std::string name = file.path().filename().string();
        if (name[0] == '.' && name.ends_with(".tmp")) {
          if (used < now - std::chrono::hours(1) && fs::remove(file.path(), ec)) ++use.temporaries;
          else use.bytes += bytes;
        } else if (name.ends_with(".frame")) {
          use.bytes += bytes;
          entries.push_back({file.path(), bytes, used});
        }
      });
      if (folder) folders.push_back(hh.path());
    });
    if (ours) folders.push_back(epoch.path());
  });
  use.entries = entries.size();
  if (use.bytes <= most) return use;
  std::sort(entries.begin(), entries.end(), [](const Seen& a, const Seen& b) { return a.used < b.used; });
  const std::uint64_t keep = most / 10 * 9;
  for (const Seen& e : entries) {
    if (use.bytes <= keep) break;
    std::error_code ec;
    // Served or written again since it was read: not old after all.
    if (fs::last_write_time(e.path, ec) != e.used && !ec) continue;
    const bool removed = fs::remove(e.path, ec);
    if (ec) continue;
    use.bytes -= e.bytes;
    --use.entries;
    use.removed += removed;
    use.removed_bytes += removed ? e.bytes : 0;
  }
  // An epoch's directories, once empty and untouched for a day: a writer about to use one makes it again only once.
  for (const fs::path& f : folders) {
    std::error_code ec;
    if (fs::last_write_time(f, ec) < now - std::chrono::hours(24) && !ec) fs::remove(f, ec);
  }
  return use;
}

std::uint64_t frame_cache_bound() {
  const char* v = std::getenv("PALLADION_FRAME_CACHE_GB");
  char* end = nullptr;
  double gb = v && *v ? std::strtod(v, &end) : 10;
  if (v && *v && (*end || !(gb >= 0))) gb = 10;
  return std::uint64_t(std::min(gb, 1e9) * 1e9);
}

void frame_cache_grew(const fs::path& frames, std::uint64_t stored) {
  struct Root {
    std::uint64_t bytes = 0;  // when last read
    std::uint64_t since = 0;  // stored after that
    Clock::time_point read{};
    bool known = false, reading = false;
  };
  struct Roots {
    std::mutex m;
    std::map<std::string, Root> by_path;
  };
  // Never destroyed: a thread may still be reading when the process ends.
  static Roots& roots = *new Roots;
  const std::uint64_t most = frame_cache_bound();
  std::lock_guard lock(roots.m);
  Root& r = roots.by_path[frames.string()];
  r.since += stored;
  if (r.reading || (r.known && r.bytes + r.since <= most && Clock::now() - r.read < std::chrono::minutes(10))) return;
  r.reading = true;
  std::thread([frames, most, &r] {
    for (;;) {
      {
        std::lock_guard inner(roots.m);
        r.since = 0;  // what is stored from here on may or may not be seen: at worst it is counted twice
      }
      std::uint64_t bytes = 0;
      try {
        bytes = bound_frame_cache(frames, most).bytes;
      } catch (...) {  // out of memory: the next job tries again
      }
      std::lock_guard inner(roots.m);
      r.bytes = bytes, r.read = Clock::now(), r.known = true;
      if (r.since && r.bytes + r.since > most) continue;
      r.reading = false;
      return;
    }
  }).detach();
}

}  // namespace palladion::render::delegate
