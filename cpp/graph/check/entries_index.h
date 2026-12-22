// A stand-in for the index of kept entries (N3's plan, "Kept entries"), for graph-entries-cost alone (entries_cost.cpp):
// what one batch call does, so its host time can be measured before the frame loop builds the real one. It is no part
// of the store and nothing links it but that tool.
//
// A page holds a run of entries and is written once. The index maps an entry's content key (32 bytes) to its page and
// its offset there. One lock covers the index and every page's fields: whether the page is trusted, and which attempt is
// its maker. A page's product is a shared pointer, which a call copies to hold the page.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include "palladion/ir/hash.h"

namespace palladion::graph::check::entries {

inline constexpr std::uint32_t kNodePages = 16;   // the pages a node reads (the plan's "at most 16 a node")
inline constexpr std::uint32_t kGatherKeeps = 8;  // the fullest pages a gathering attempt keeps
inline constexpr std::uint32_t kAlign = 256;      // an entry's offset in its page

struct Page {
  std::shared_ptr<int> product;  // stands for the page's gpu::Product: a call holds a page by copying it
  bool trusted = false;
  std::uint64_t maker = 0;       // the attempt writing it, while it is not trusted
  std::uint64_t used = 0;        // the last call that found an entry here (eviction's order)
  std::uint32_t local = 0;       // its place among the pages of the call that last touched it (valid while used == call)
};

struct Entry {
  Page* page = nullptr;
  std::uint32_t offset = 0, bytes = 0;
  std::uint64_t remaker = 0;  // the attempt that gathers it into a page of its own (0: none)
};

/// A content key is a hash already, so its first eight bytes index it.
inline std::uint64_t word(const ir::Hash& h) {
  std::uint64_t w;
  std::memcpy(&w, h.bytes.data(), sizeof w);
  return w;
}

/// The plain form: the standard library's map, a node per entry.
class MapIndex {
 public:
  static constexpr const char* kName = "std::unordered_map";
  explicit MapIndex(std::size_t entries) { map_.reserve(entries * 2); }
  void prefetch(const ir::Hash&) const {}
  Entry* find(const ir::Hash& k) {
    const auto it = map_.find(k);
    return it == map_.end() ? nullptr : &it->second;
  }
  void insert(const ir::Hash& k, const Entry& e) { map_.emplace(k, e); }
  void erase(const ir::Hash& k) { map_.erase(k); }

 private:
  struct Word {
    std::size_t operator()(const ir::Hash& h) const { return word(h); }
  };
  std::unordered_map<ir::Hash, Entry, Word> map_;
};

/// The flat form: one array at most half full, linear probing, and a prefetch of a key's place some keys ahead of its
/// lookup, so a batch's cache misses overlap instead of following one another. It never grows (the tool sizes it).
class FlatIndex {
 public:
  static constexpr const char* kName = "flat table";
  explicit FlatIndex(std::size_t entries) {
    std::size_t n = 64;
    while (n < entries * 2) n *= 2;
    slots_.resize(n), mask_ = n - 1;
  }
  void prefetch(const ir::Hash& k) const {
    const auto* s = reinterpret_cast<const char*>(&slots_[word(k) & mask_]);
    __builtin_prefetch(s);
    __builtin_prefetch(s + sizeof(Slot) - 1);
  }
  Entry* find(const ir::Hash& k) {
    for (std::size_t i = word(k) & mask_; slots_[i].entry.page; i = (i + 1) & mask_)
      if (slots_[i].key == k) return &slots_[i].entry;
    return nullptr;
  }
  void insert(const ir::Hash& k, const Entry& e) {
    std::size_t i = word(k) & mask_;
    while (slots_[i].entry.page) i = (i + 1) & mask_;
    slots_[i] = {k, e};
  }
  void erase(const ir::Hash& k) {  // what follows moves back into the hole, so no lookup meets a false end
    std::size_t hole = word(k) & mask_;
    while (!(slots_[hole].key == k)) hole = (hole + 1) & mask_;
    for (std::size_t i = (hole + 1) & mask_; slots_[i].entry.page; i = (i + 1) & mask_) {
      const std::size_t home = word(slots_[i].key) & mask_;
      if (((i - home) & mask_) >= ((i - hole) & mask_)) slots_[hole] = slots_[i], hole = i;
    }
    slots_[hole] = {};
  }

 private:
  struct Slot {
    ir::Hash key;
    Entry entry;
  };
  std::vector<Slot> slots_;
  std::size_t mask_ = 0;
};

struct Ask {
  ir::Hash key;
  std::uint32_t bytes = 0;
};

/// What the shader reads for one entry: a page slot of the node and an offset, or one of the two slots written here.
struct Place {
  std::uint32_t slot = 0, offset = 0;
};
inline constexpr std::uint32_t kNewPage = kNodePages, kFrameLocal = kNodePages + 1;

struct Answer {
  std::vector<std::shared_ptr<int>> held;  // at most kNodePages, held until the attempt lets go
  std::vector<Place> table;                // one place an entry, in the order asked
  std::uint32_t found = 0, made = 0, local = 0;
  std::uint64_t new_bytes = 0, local_bytes = 0;
  std::uint64_t locked_ns = 0;             // the lock's hold, apart from the wait for it
};

/// The scratch a caller keeps from call to call (a pool thread's), so that a call allocates nothing of its own.
struct Scratch {
  struct Seen {
    Page* page = nullptr;  // null: missing, or being made by another attempt (`missing` says which)
    std::uint32_t local = 0, offset = 0;
    bool missing = false;
    Entry* entry = nullptr;
  };
  std::vector<Seen> seen;
  std::vector<std::pair<Page*, std::uint32_t>> pages;  // each page of the call, and how many of its entries it holds
  std::vector<std::uint32_t> order, slot;
};

inline std::uint64_t ns_since(std::chrono::steady_clock::time_point t) {
  return std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t).count());
}

template <class Index>
struct Store {
  explicit Store(std::size_t entries) : index(entries) {}
  std::mutex m;
  Index index;
  std::uint64_t calls = 0;

  /// The one call a node makes: every entry looked up, the pages chosen and held, the missing entries noted as this
  /// attempt's, and the table written. `mine` is the page this attempt would write (it is not made here).
  void batch(std::uint64_t attempt, std::span<const Ask> asks, Page& mine, Scratch& s, Answer& out) {
    s.seen.resize(asks.size());
    s.pages.clear();
    out.held.clear();
    out.table.resize(asks.size());
    out.found = out.made = out.local = 0;
    out.new_bytes = out.local_bytes = 0;
    {
      std::lock_guard<std::mutex> l(m);
      const auto t0 = std::chrono::steady_clock::now();
      const std::uint64_t call = ++calls;
      constexpr std::size_t kAhead = 12;
      for (std::size_t i = 0; i < std::min(kAhead, asks.size()); ++i) index.prefetch(asks[i].key);
      for (std::size_t i = 0; i < asks.size(); ++i) {
        if (i + kAhead < asks.size()) index.prefetch(asks[i + kAhead].key);
        Scratch::Seen& e = s.seen[i];
        e = {};
        e.entry = index.find(asks[i].key);
        if (!e.entry) {
          e.missing = true;
          continue;
        }
        Page* p = e.entry->page;
        if (!p->trusted) continue;  // being made: for this frame
        if (p->used != call) p->used = call, p->local = std::uint32_t(s.pages.size()), s.pages.push_back({p, 0});
        ++s.pages[p->local].second;
        e.page = p, e.local = p->local, e.offset = e.entry->offset;
      }
      // The fullest first, at most kNodePages; one page more, and the entries outside the kGatherKeeps fullest are made
      // again into this attempt's page (those another attempt already gathers are drawn for this frame).
      const std::size_t n = s.pages.size();
      const bool gather = n > kNodePages;
      const std::size_t keep = gather ? kGatherKeeps : n;
      s.order.resize(n), s.slot.assign(n, kFrameLocal);
      for (std::uint32_t i = 0; i < n; ++i) s.order[i] = i;
      std::partial_sort(s.order.begin(), s.order.begin() + std::ptrdiff_t(keep), s.order.end(),
                        [&](std::uint32_t a, std::uint32_t b) {
                          return s.pages[a].second != s.pages[b].second ? s.pages[a].second > s.pages[b].second : a < b;
                        });
      for (std::uint32_t i = 0; i < keep; ++i) {
        s.slot[s.order[i]] = i;
        out.held.push_back(s.pages[s.order[i]].first->product);
      }
      for (std::size_t i = 0; i < asks.size(); ++i) {
        Scratch::Seen& e = s.seen[i];
        const std::uint32_t bytes = (asks[i].bytes + kAlign - 1) & ~(kAlign - 1);
        if (e.missing) {
          index.insert(asks[i].key, Entry{&mine, std::uint32_t(out.new_bytes), bytes, 0});
        } else if (gather && e.page && s.slot[e.local] == kFrameLocal && !e.entry->remaker) {
          e.entry->remaker = attempt, e.missing = true;
        }
        if (e.missing) e.offset = std::uint32_t(out.new_bytes), out.new_bytes += bytes, ++out.made;
      }
      mine.maker = attempt;
      out.locked_ns = ns_since(t0);
    }
    for (std::size_t i = 0; i < asks.size(); ++i) {
      const Scratch::Seen& e = s.seen[i];
      if (e.missing) {
        out.table[i] = {kNewPage, e.offset};
      } else if (e.page && s.slot[e.local] != kFrameLocal) {
        out.table[i] = {s.slot[e.local], e.offset};
        ++out.found;
      } else {
        out.table[i] = {kFrameLocal, std::uint32_t(out.local_bytes)};
        out.local_bytes += (asks[i].bytes + kAlign - 1) & ~(kAlign - 1);
        ++out.local;
      }
    }
  }

  /// An attempt that died, or a page evicted: its entries leave the index (`keys`, those the page lists).
  void forget(std::span<const ir::Hash> keys) {
    std::lock_guard<std::mutex> l(m);
    for (const ir::Hash& k : keys) index.erase(k);
  }
};

}  // namespace palladion::graph::check::entries
