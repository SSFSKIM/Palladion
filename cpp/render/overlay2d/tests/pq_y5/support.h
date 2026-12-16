// Private immutable original-shot support. No pixels, paths or strip recipes.
#pragma once
#include "prefilter.h"
#include "palladion/ir/keys.h"

namespace palladion::pq {
struct Charges {
  uint64_t lookups{}, hashes{}, seed_boxes{}, seed_points{}, comparisons{}, reads{}, stores{},
           probes{}, changed{}, overlaps{}, points{}, gathered{}, attempted{};
  uint64_t full_prep{};
  const char* reason = "none";
};

struct Revision {
  OverlayLists moved, still;
  DisplayList selected;
  std::vector<unsigned> dirty;
};

// Scope to one immutable original, render epoch, preset, sample pattern
// and extent. add() receives the exact display list used for that seed.
// An unavailable slot or unchecked source can never license an override.
class SupportBook {
  using Snapshot = schema::FrameSnapshot;
  using SlotId = uint32_t;
  static constexpr SlotId missing = ~0u;
  struct Slot {
    ir::Hash key{};
    SlotId begin = missing, size = 0;
  };
  static_assert(sizeof(Slot) == 40);
  unsigned width, height, count;
  Box view;
  size_t capacity = 0, cursor = 0;
  std::unique_ptr<Slot[]> slots;
  std::unique_ptr<uint32_t[]> slab;

  static bool valid(const Snapshot& s) {
    auto t = s.tier1();
    return (!t || ((!t->draws() || !t->draws()->size()) && (!t->cards() || !t->cards()->size()))) &&
        s.view() && s.overlay() && s.overlay()->steps() && s.overlay()->steps()->size() == 1;
  }
  static auto draws(const Snapshot& s) { return s.overlay()->steps()->Get(0)->draws(); }
  static unsigned size(const Snapshot& s) { return draws(s) ? draws(s)->size() : 0; }
  static uint32_t pack(Box q) {
    return unsigned(q.l) | (unsigned(q.r)<<6) | (unsigned(q.t)<<12) | (unsigned(q.b)<<22);
  }
  static Box unpack(uint32_t x) {
    return {int(x&63),int((x>>12)&1023),int((x>>6)&63),int(x>>22)};
  }
  static bool match(const schema::Draw2D& a, const schema::Draw2D& b) {
    return a.entity() == b.entity() && a.fill_rule() == b.fill_rule() && a.opacity() == b.opacity() &&
           Expanded::same(a.transform(), b.transform()) &&
           Expanded::same(a.paint_as_SolidPaint()->color(), b.paint_as_SolidPaint()->color()) &&
           Expanded::compatible(a,b);
  }
  void expand(const Snapshot& s, const PathResource& get, const std::vector<unsigned>& ids,
              OverlayLists& lists, Charges& c) const {
    if (ids.empty()) return;
    schema::FrameSnapshotT part;
    part.view.reset(s.view()->UnPack());
    part.overlay = std::make_unique<schema::OverlaySectionT>();
    auto& step = part.overlay->steps.emplace_back(std::make_unique<schema::OverlayStepT>());
    for (auto i : ids) step->draws.emplace_back(draws(s)->Get(i)->UnPack());
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(schema::FrameSnapshot::Pack(fbb,&part));
    c.gathered += fbb.GetSize();
    overlay_lists(*flatbuffers::GetRoot<Snapshot>(fbb.GetBufferPointer()),width,height,get,
                  kFlattenTolerance,lists);
    require(lists.steps.at(0).draws.size() == ids.size(), "subset expansion");
  }

 public:
  SupportBook(unsigned w, unsigned h, unsigned n, size_t budget)
      : width(w), height(h), count(n), view{0,0,int(w/64),int(h/4)} {
    require(w && h && w%64 == 0 && h%4 == 0 && w <= 3840 && h <= 2160, "support extent");
    if (!n || budget/sizeof(Slot) < n) { count = 0; return; }
    capacity = std::min<size_t>((budget-size_t(n)*sizeof(Slot))/4,missing-1);
    slots = std::make_unique<Slot[]>(n);
    slab = std::make_unique_for_overwrite<uint32_t[]>(capacity);
  }
  size_t bytes() const { return size_t(count)*sizeof(Slot)+4*capacity; }
  size_t used() const { return size_t(count)*sizeof(Slot)+4*cursor; }
  bool add(unsigned i, const Snapshot& s, const ir::Hash& key, const DisplayList& list, Charges& c) {
    ++c.lookups;
    if (i >= count || slots[i].begin != missing || !valid(s) ||
        list.width != int(width) || list.height != int(height) || size(s) != list.draws.size() ||
        size(s) > capacity-cursor) return false;
    ++c.hashes;
    if (ir::frame_key(s) != key) return false;
    auto begin = SlotId(cursor);
    for (auto& d : list.draws) {
      ++c.seed_boxes;
      c.seed_points += d.path->points().size();
      slab[cursor++] = pack(bounds(d,view,64));
    }
    slots[i] = {key,begin,size(s)};
    ++c.stores;
    return true;
  }
  bool hold(unsigned i, const ir::Hash& key, Charges& c) {
    ++c.lookups;
    if (!i || i >= count || slots[i].begin != missing) return false;
    ++c.lookups;
    if (slots[i-1].begin == missing || slots[i-1].key != key) return false;
    slots[i] = slots[i-1];
    ++c.stores;
    return true;
  }
  // Optional preflight to avoid re-evaluating an original on a known miss.
  bool has(unsigned i, const ir::Hash& key, Charges& c) const {
    ++c.lookups;
    return i<count && slots[i].begin != missing && slots[i].key == key;
  }
  // 'checked' links the original picture already verified by the caller
  // to its manifest frame key. Neither a readback nor a digest of one is
  // an input to the dirty decision. Requests for IDs always take fresh.
  std::optional<Revision> patch(unsigned i, const Snapshot& a, const Snapshot& b,
      const PathResource& get, const ir::Hash* checked, const ir::Hash& expected,
      unsigned max_extent, Charges& c, bool ids = false, bool pack_full = false) const {
    auto refuse = [&](const char* why) -> std::optional<Revision> { c.reason = why; return {}; };
    ++c.attempted;
    if (!checked || ids) return refuse("source");
    ++c.lookups;
    if (i >= count || slots[i].begin == missing) return refuse("absent");
    const Slot& slot = slots[i];
    if (slot.key != *checked || !valid(a) || !valid(b) || slot.size != size(a)) return refuse("header");
    auto left = ir::section_hashes(a), right = ir::section_hashes(b);
    c.hashes += 2;
    if (ir::frame_key(left) != slot.key || ir::frame_key(right) != expected ||
        left.view != right.view || left.tier1 != right.tier1) return refuse("keys");

    const auto x = draws(a), y = draws(b);
    unsigned na = size(a), nb = size(b);
    if (na > kMaxPaints || nb > kMaxPaints) return refuse("slots");
    std::vector<unsigned> old, moved, origin(nb,missing);
    auto same = [&](unsigned u, unsigned v) {
      ++c.comparisons;
      return match(*x->Get(u),*y->Get(v));
    };
    // Exact matches form an ordered subsequence. A fixed lookahead
    // resynchronizes insertions/deletions without a quadratic diff. Never
    // use an entity alone to establish equivalence.
    unsigned u0=na,v0=nb;
    while (u0 && v0 && same(u0-1,v0-1)) { --u0; --v0; origin[v0] = u0; }
    unsigned i0=0,j0=0;
    while (i0<u0 && j0<v0) {
      if (same(i0,j0)) { origin[j0++] = i0++; continue; }
      bool aligned = false;
      if (x->Get(i0)->entity() != y->Get(j0)->entity()) {
        for (unsigned k=1; k<=8; ++k) {
          if (i0+k<u0 && same(i0+k,j0)) {
            for (unsigned t=0; t<k; ++t) old.push_back(i0++);
            aligned = true;
            break;
          }
          if (j0+k<v0 && same(i0,j0+k)) {
            for (unsigned t=0; t<k; ++t) moved.push_back(j0++);
            aligned = true;
            break;
          }
        }
      }
      if (aligned) origin[j0++] = i0++;
      else { old.push_back(i0++); moved.push_back(j0++); }
    }
    while (i0<u0) old.push_back(i0++);
    while (j0<v0) moved.push_back(j0++);
    if (nb && moved.size() == nb) return refuse("all_changed");
    Revision out;
    out.selected = {int(width),int(height),{}};
    std::vector<uint64_t> rows(view.b);
    const size_t grid = size_t(view.r)*view.b;
    size_t budget = 8*grid+na+nb;
    size_t cells = 0;
    auto read = [&](unsigned j) { ++c.reads; return unpack(slab[slot.begin+j]); };
    auto bits = [](Box q) { return (uint64_t(1)<<q.r) - (uint64_t(1)<<q.l); };
    auto mark = [&](Box q) {
      auto mask = bits(q);
      for (int r=q.t; r<q.b; ++r) {
        if (!budget) return false;
        --budget; ++c.probes;
        cells += std::popcount(mask & ~rows[r]);
        if (cells > max_extent/4 || cells >= grid) return false;
        rows[r] |= mask;
      }
      return true;
    };
    for (auto j : old) if (!mark(read(j))) return refuse("old_budget");
    c.changed += moved.size();
    expand(b,get,moved,out.moved,c);
    if (!moved.empty()) for (const auto& d : out.moved.steps.front().draws) {
      c.points += d.path->points().size();
      if (!mark(bounds(d,view,64))) return refuse("new_budget");
    }
    if (!cells) { c.reason = "same"; return out; }
    std::vector<unsigned> still;
    bool spared = false;
    for (unsigned j=0; j<nb; ++j) {
      if (origin[j] == missing) continue;
      Box q = read(origin[j]);
      auto mask = bits(q);
      if (!mask || q.t == q.b) continue;
      bool hit = false;
      for (int r=q.t; r<q.b; ++r) {
        if (!budget) return refuse("overlap_budget");
        --budget; ++c.probes;
        if (rows[r] & mask) { hit = true; break; }
      }
      if (hit) still.push_back(j);
      else spared = true;
    }
    // Demand at least one proven active on-screen support not selected,
    // except when the current list is completely empty (pure clears).
    if (nb && !spared) {
      if (!pack_full || cells > grid/4) return refuse("all_selected");
      // Explicit alternative, not a preparation saving. Bound output
      // first, then gather the remaining active overlaps only once.
      ++c.full_prep;
    }
    c.overlaps += still.size();
    expand(b,get,still,out.still,c);
    size_t u=0,v=0;
    while (u<moved.size() || v<still.size()) {
      if (v==still.size() || (u<moved.size() && moved[u]<still[v]))
        out.selected.draws.push_back(out.moved.steps.front().draws[u++]);
      else
        out.selected.draws.push_back(out.still.steps.front().draws[v++]);
    }
    out.dirty.reserve(cells);
    for (int r=0; r<view.b; ++r)
      for (auto mask=rows[r]; mask; mask &= mask-1)
        out.dirty.push_back(r*view.r + std::countr_zero(mask));
    c.reason = "local";
    return out;
  }
};
}  // namespace palladion::pq
