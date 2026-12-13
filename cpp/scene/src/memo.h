// A worker's memo (the plan's D7): a bounded table from the value hash of a generator's inputs to
// its output, owned by one worker and used by one thread, so it takes no lock. Keys are values
// only (the bits of what the generator reads, hashed with the description's encoder under a
// domain of their own; never a pointer, never a frame index). Least recently used first out past
// either bound. In one process only, never written to disk (D12).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <list>
#include <unordered_map>
#include <utility>

#include "palladion/ir/hash.h"
#include "palladion/scene/frame_program.h"

namespace palladion::scene::detail {

struct HashOfHash {
  std::size_t operator()(const ir::Hash& h) const {
    std::size_t v;
    std::memcpy(&v, h.bytes.data(), sizeof v);
    return v;
  }
};

template <class V>
class Memo {
 public:
  /// `entries` 0 turns the memo off: every find misses and nothing is kept.
  void bound(std::size_t entries, std::size_t bytes) {
    entries_ = entries;
    bytes_cap_ = bytes;
    trim();
  }
  bool on() const { return entries_ > 0; }

  const V* find(const ir::Hash& key) {
    const auto it = map_.find(key);
    if (it == map_.end()) {
      ++counts_.misses;
      return nullptr;
    }
    ++counts_.hits;
    lru_.splice(lru_.begin(), lru_, it->second.at);
    return &it->second.value;
  }

  /// Keeps `value` under `key` (a key already held keeps its first value: the generator is pure).
  void put(const ir::Hash& key, V value, std::size_t bytes) {
    if (!on()) return;
    ++counts_.made;
    if (map_.count(key)) return;
    lru_.push_front(key);
    map_.emplace(key, Entry{std::move(value), bytes, lru_.begin()});
    held_ += bytes;
    trim();
  }

  /// Empties it (the control every cache of N1 has; counted as evictions).
  void clear() {
    counts_.evicted += map_.size();
    map_.clear();
    lru_.clear();
    held_ = 0;
  }

  /// Calls f with each value it holds (a worker's accounting: what it holds is counted here).
  template <class F>
  void each(F&& f) const {
    for (const auto& [key, e] : map_) f(e.value);
  }
  MemoCounts counts() const {
    MemoCounts c = counts_;
    c.entries = map_.size();
    c.bytes = held_;
    return c;
  }

 private:
  struct Entry {
    V value;
    std::size_t bytes = 0;
    std::list<ir::Hash>::iterator at;
  };
  void trim() {
    while (!lru_.empty() && (map_.size() > entries_ || held_ > bytes_cap_)) {
      const auto it = map_.find(lru_.back());
      held_ -= it->second.bytes;
      map_.erase(it);
      lru_.pop_back();
      ++counts_.evicted;
    }
  }

  std::unordered_map<ir::Hash, Entry, HashOfHash> map_;
  std::list<ir::Hash> lru_;  // most recent first
  std::size_t entries_ = 0, bytes_cap_ = 0, held_ = 0;
  MemoCounts counts_;
};

}  // namespace palladion::scene::detail
