// The frame cache's bound (C7; root I3): how much <cache root>/frames may hold, and what goes when it holds more. An
// entry's modification time is when it was written or last served (frame_cache.h); the entries served longest ago go
// first, whatever epoch they are of, so those of an engine build that is gone go before any other in use. A reader needs no
// lock: an entry it has open stays readable when it is unlinked, and one that is gone is a miss.
#pragma once
#include <cstdint>
#include <filesystem>

namespace palladion::render::delegate {

struct FrameCacheUse {
  std::uint64_t entries = 0, bytes = 0;          // what stays, temporaries included
  std::uint64_t removed = 0, removed_bytes = 0;  // entries unlinked
  std::uint64_t temporaries = 0;                 // those of killed writers (older than an hour), unlinked
};

/// Reads every entry's size and time under `frames` (<cache root>/frames) and, when they hold more than `most` bytes,
/// unlinks the least recently used until nine tenths of it are left. Any number of processes may do so at once: each
/// removes only what it has just seen to be old, and the worst is a few more misses.
FrameCacheUse bound_frame_cache(const std::filesystem::path& frames, std::uint64_t most);

/// $PALLADION_FRAME_CACHE_GB (a number; 0 keeps nothing), else 10 GB.
std::uint64_t frame_cache_bound();

/// Keeps `frames` within frame_cache_bound() while a daemon uses it: `stored` bytes of entries were just published (each
/// entry says so as it is, so a long job stays within the bound), or 0 as a job starts to use it. The directory is read,
/// and bounded, on a thread of its own: the first time, when what was seen and stored since passes the bound, and when it
/// was last read ten minutes ago (other daemons write there too). Never waits.
void frame_cache_grew(const std::filesystem::path& frames, std::uint64_t stored);

}  // namespace palladion::render::delegate
