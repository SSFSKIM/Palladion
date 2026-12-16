// Private immutable original-shot support. No pixels, paths or strip recipes.
#pragma once
#include "prefilter.h"
#include "history_grid.h"
#include "palladion/ir/keys.h"
#include <type_traits>

namespace palladion::direct_rows {
struct Charges {
  uint64_t lookups{}, hashes{}, seed_boxes{}, seed_points{}, comparisons{}, reads{}, stores{},
           probes{}, changed{}, overlaps{}, points{}, gathered{}, attempted{};
  uint64_t extra{}, tests{}, details{}, rescued{};
  uint64_t full_prep{}, fingerprints{}, groups{}, old_expanded{}, outline_work{};
  const char* reason = "none";
};

struct Revision {
  OverlayLists moved, still;
  DisplayList selected;
  std::vector<unsigned> dirty;
  // Optional part-level gather retains the already expanded changed
  // draws, but defers stationary overlaps until the part mask is known.
  std::vector<unsigned> changed;
  std::vector<std::pair<unsigned,Box>> pending;
};

// Scope to one immutable original, render epoch, preset, sample pattern
// and extent. add() receives the exact display list used for that seed.
// An unavailable slot or unchecked source can never license an override.
template<class Source> class BasicBook {
  using Snapshot = schema::FrameSnapshot;
  static constexpr bool ir_source = std::is_same_v<Source,Snapshot>;
  struct Identity { ir::Hash key, view, tier1; };
  static Identity identity(const Source& s, Charges& c) {
    if constexpr (ir_source) {
      ++c.hashes;
      auto h = ir::section_hashes(s);
      return {ir::frame_key(h),h.view,h.tier1};
    } else return {s.frame.digest,s.frame.view->hash,s.frame.scene3->hash};
  }
  using SlotId = uint32_t;
  static constexpr SlotId missing = ~0u;
  struct Slot {
    ir::Hash key{};
    SlotId begin = missing, size = 0;
  };
  static_assert(sizeof(Slot) == 40);
  unsigned width, height, count, block_limit;
  bool adaptive, exceptions;
  unsigned floor;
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
  template<class T> static bool valid(const T& s) { return s.valid(); }
  template<class T> static unsigned size(const T& s) { return s.size(); }
  template<class T> ir::Hash block(const T& s,unsigned start,unsigned group,Charges& c) const {
    return s.block(start,group,c);
  }
  template<class T> void expand(const T& s,const PathResource& get,const std::vector<unsigned>& ids,
                                OverlayLists& lists, Charges& c) const {
    s.expand(get,ids,lists,c,width,height);
  }
  static uint32_t pack(Box q) {
    return unsigned(q.l) | (unsigned(q.r)<<6) | (unsigned(q.t)<<12) | (unsigned(q.b)<<22);
  }
  static Box unpack(uint32_t x) {
    return {int(x&63),int((x>>12)&1023),int((x>>6)&63),int(x>>22)};
  }
  static size_t nblocks(size_t n, unsigned group) { return (n+group-1)/group; }
  ir::Hash block(const Snapshot& s, unsigned start, unsigned group, Charges& c) const {
    // Fixed records: canonical Draw2D including every semantic dependency,
    // plus its explicitly non-semantic entity (not a pick certificate).
    std::array<uint8_t,36*16> buf;
    size_t n = 0;
    for (unsigned i=start; i<std::min(start+group,size(s)); ++i) {
      auto d = draws(s)->Get(i);
      auto digest = ir::canonical_hash(*d);
      ++c.fingerprints;
      std::memcpy(buf.data()+n,digest.bytes.data(),32);
      n += 32;
      for (int k=0; k<4; ++k) buf[n++] = uint8_t(d->entity()>>(8*k));
    }
    ++c.groups;
    return ir::blake3(std::span<const uint8_t>(buf.data(),n));
  }
  void put(const ir::Hash& h) {
    std::memcpy(slab.get()+cursor,h.bytes.data(),32);
    cursor += 8;
  }
  ir::Hash at(size_t offset) const {
    ir::Hash h;
    std::memcpy(h.bytes.data(),slab.get()+offset,32);
    return h;
  }
  // Score excess support over other draws within the block.
  // The cap pays for index, entity and one strong digest (40 bytes).
  void save_exceptions(const Snapshot& s, unsigned begin, unsigned group, size_t limit, Charges& c) {
    if (!limit) return;
    const unsigned n = size(s);
    std::vector<std::pair<unsigned,unsigned>> scores;
    auto area = [](Box q) { return unsigned(q.r-q.l)*unsigned(q.b-q.t); };
    for (unsigned base=0; base<n; base+=group) {
      const auto end = std::min(n,base+group);
      for (unsigned j=base; j<end; ++j) {
        auto box = unpack(slab[begin+j]);
        unsigned score = 0;
        for (unsigned k=base; k<end; ++k) if (k!=j) {
          auto other = unpack(slab[begin+k]);
          unsigned w = std::max(0,std::min(box.r,other.r)-std::max(box.l,other.l));
          unsigned h = std::max(0,std::min(box.b,other.b)-std::max(box.t,other.t));
          score += area(box)-w*h;
        }
        if (score) scores.emplace_back(~score,j);
      }
    }
    std::sort(scores.begin(),scores.end());
    if (scores.size()>limit) scores.resize(limit);
    std::sort(scores.begin(),scores.end(),[](auto a, auto b) { return a.second<b.second; });
    slab[begin+n] |= uint32_t(scores.size())<<8;
    for (auto [priority,j] : scores) {
      auto d = draws(s)->Get(j);
      slab[cursor++] = j;
      slab[cursor++] = d->entity();
      put(ir::canonical_hash(*d));
      ++c.extra;
    }
  }

  // Never cross an existing exact match. Within one unmatched gap,
  // accept additional records only in strictly increasing order.
  void recover(const Snapshot& s, size_t pos, unsigned number, std::vector<unsigned>& origin,
               unsigned na, Charges& c) const {
    unsigned begin=0, start=0, nb=size(s);
    for (unsigned end=0; end<=nb && number; ++end) {
      if (end<nb && origin[end]==missing) continue;
      const unsigned stop = end<nb ? origin[end] : na;
      while (number && slab[pos]<stop) {
        unsigned old = slab[pos], entity = slab[pos+1];
        if (old>=start) {
          for (unsigned j=std::max(begin,old>8 ? old-8 : 0u); j<end && j<=old+8; ++j) {
            ++c.tests;
            auto d = draws(s)->Get(j);
            if (d->entity()!=entity) continue;
            ++c.details;
            if (ir::canonical_hash(*d) != at(pos+2)) continue;
            origin[j] = old;
            begin = j+1;
            ++c.rescued;
            break;
          }
        }
        pos += 10;
        --number;
      }
      begin = end+1;
      start = stop+1;
    }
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
  BasicBook(unsigned w, unsigned h, unsigned n, size_t budget, unsigned block_size=0, bool fit=false, unsigned minimum=1,
              bool secondary=false)
      : width(w), height(h), count(n), block_limit(block_size), adaptive(fit), exceptions(secondary), floor(minimum),
        view{0,0,int(w/64),int(h/4)} {
    require(!exceptions || floor==4, "supplement requires quartets");
    require(ir_source || (adaptive && floor==1 && !exceptions), "description requires adaptive groups");
    require(block_limit<=16 && (!adaptive || block_limit == 16) &&
            (floor == 1 || (adaptive && floor == 4)), "block size");
    require(w && h && w%64 == 0 && h%4 == 0 && w <= 3840 && h <= 2160, "support extent");
    if (!n || budget/sizeof(Slot) < n) { count = 0; return; }
    capacity = std::min<size_t>((budget-size_t(n)*sizeof(Slot))/4,missing-1);
    slots = std::make_unique<Slot[]>(n);
    slab = std::make_unique_for_overwrite<uint32_t[]>(capacity);
  }
  size_t bytes() const { return size_t(count)*sizeof(Slot)+4*capacity; }
  size_t used() const { return size_t(count)*sizeof(Slot)+4*cursor; }
  unsigned stride(unsigned i) const {
    if (!adaptive || i>=count || slots[i].begin == missing) return block_limit;
    return slab[slots[i].begin+slots[i].size] & 255u;
  }
  bool add(unsigned i, const Source& s, const ir::Hash& key, const DisplayList& list, Charges& c) {
    if (list.width != int(width) || list.height != int(height) || !valid(s) ||
        size(s) != list.draws.size()) return false;
    return store(i,s,key,c,[&](unsigned j) { return measure(list.draws[j],c); });
  }
  // Survey oracle: even a last-position box, never subsequently consumed,
  // must agree with complete independent expansion.
  bool same_support(unsigned i, const ir::Hash& key, const DisplayList& list) const {
    if (i>=count || slots[i].begin==missing || slots[i].key!=key ||
        slots[i].size!=list.draws.size()) return false;
    for (unsigned j=0;j<slots[i].size;++j)
      if (slab[slots[i].begin+j]!=pack(bounds(list.draws[j],view,64))) return false;
    return true;
  }

 private:
  uint32_t measure(const Draw& d, Charges& c) const {
    ++c.seed_boxes;
    c.seed_points += d.path->points().size();
    return pack(bounds(d,view,64));
  }
  template<class Locate>
  bool store(unsigned i, const Source& s, const ir::Hash& key, Charges& c, Locate locate,
             unsigned source_group=0, std::span<const ir::Hash> current={}) {
    ++c.lookups;
    if (i >= count || slots[i].begin != missing || !valid(s) || size(s)>kMaxPaints) return false;
    unsigned group = block_limit;
    auto words = [&](unsigned g) {
      return size(s)+(g ? size_t(adaptive)+16+8*nblocks(size(s),g) : 0);
    };
    size_t share = (capacity-cursor)/(count-i);
    if (adaptive) {
      group = floor;
      while (group<block_limit && words(group)>share) group *= 2;
    }
    if (words(group)>capacity-cursor) return false;
    auto header = identity(s,c);
    if (header.key != key) return false;
    auto begin = SlotId(cursor);
    for (unsigned j=0;j<size(s);++j) slab[cursor++]=locate(j);
    if (group) {
      if (adaptive) slab[cursor++] = group;
      put(header.view);
      put(header.tier1);
      for (unsigned j=0; j<size(s); j+=group)
        put(group==source_group ? current[j/group] : block(s,j,group,c));
      if constexpr (ir_source) {
        if (exceptions && group==4 && words(group)<share)
          save_exceptions(s,begin,group,std::min(nblocks(size(s),4),(share-words(group))/10),c);
      }
    }
    slots[i] = {key,begin,size(s)};
    ++c.stores;
    return true;
  }

 public:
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
  // Does not take an original snapshot or original resource lookup.
  std::optional<Revision> witness(unsigned i, const Source& b, const PathResource& get,
      const ir::Hash* checked, const ir::Hash& expected, unsigned max_extent,
      Charges& c, bool ids=false, bool pack_full=false, bool defer=false,
      BasicBook* successor=nullptr) const {
    auto refuse = [&](const char* why) -> std::optional<Revision> { c.reason = why; return {}; };
    ++c.attempted;
    if (!checked || ids || !block_limit) return refuse("source");
    ++c.lookups;
    if (i >= count || slots[i].begin == missing) return refuse("absent");
    const Slot& slot = slots[i];
    if (slot.key != *checked || !valid(b) || size(b)>kMaxPaints) return refuse("header");
    auto right = identity(b,c);
    const unsigned group = stride(i);
    size_t offset = size_t(slot.begin)+slot.size+size_t(adaptive);
    if (right.key!=expected || at(offset)!=right.view || at(offset+8)!=right.tier1)
      return refuse("keys");

    unsigned na = slot.size, nb = size(b);
    std::vector<ir::Hash> hashes;
    hashes.reserve(nblocks(nb,group));
    for (unsigned j=0; j<nb; j+=group) hashes.push_back(block(b,j,group,c));
    std::vector<unsigned> old, moved, origin(nb,missing);
    auto same = [&](unsigned u, unsigned v) {
      ++c.comparisons;
      return std::min(group,na-u*group)==std::min(group,nb-v*group) &&
             at(offset+16+8*u)==hashes[v];
    };
    unsigned aend = nblocks(na,group), bend = nblocks(nb,group);
    auto keep = [&](unsigned u, unsigned v) {
      for (unsigned k=0; k<group && v*group+k<nb; ++k) origin[v*group+k] = u*group+k;
    };
    while (aend && bend && same(aend-1,bend-1)) {
      --aend; --bend;
      keep(aend,bend);
    }
    unsigned u=0,v=0;
    while (u<aend && v<bend) {
      if (same(u,v)) { keep(u++,v++); continue; }
      bool found = false;
      for (unsigned k=1; k<=8; ++k) {
        if (u+k<aend && same(u+k,v)) { u+=k; found=true; break; }
        if (v+k<bend && same(u,v+k)) { v+=k; found=true; break; }
      }
      if (found) keep(u,v);
      ++u; ++v;
    }
    if constexpr (ir_source) {
      if (exceptions)
        recover(b,offset+16+8*nblocks(na,group),slab[slot.begin+na]>>8,origin,na,c);
    }
    unsigned next = 0;
    for (unsigned j=0; j<nb; ++j) {
      if (origin[j] == missing) moved.push_back(j);
      else {
        require(next<=origin[j] && origin[j]<na, "nonmonotone witness");
        while (next<origin[j]) old.push_back(next++);
        ++next;
      }
    }
    while (next<na) old.push_back(next++);
    std::vector<uint32_t> support;
    auto result=gather(slot,b,get,origin,old,moved,max_extent,c,pack_full,nullptr,nullptr,defer,
                       successor ? &support : nullptr);
    if (result && successor) {
      // Reuse only support of exactly matched draws, including inactive
      // ones omitted from pending. Keep the previous book immutable until
      // the cut closes. A later full fallback must discard the new book.
      if (!defer || ir_source || successor==this || successor->width!=width ||
          successor->height!=height) return refuse("successor");
      size_t changed=0;
      auto locate = [&](unsigned j) {
        if (origin[j]!=missing) {
          ++c.reads;
          return slab[slot.begin+origin[j]];
        }
        require(moved.at(changed)==j,"changed order");
        ++c.seed_boxes;
        return support.at(changed++);
      };
      if (!successor->store(i,b,expected,c,locate,group,hashes)) return refuse("successor");
    }
    return result;
  }
  // 'checked' links the original picture already verified by the caller
  // to its manifest frame key. Neither a readback nor a digest of one is
  // an input to the dirty decision. Requests for IDs always take fresh.
  std::optional<Revision> patch(unsigned i, const Snapshot& a, const Snapshot& b,
      const PathResource& get, const ir::Hash* checked, const ir::Hash& expected,
      unsigned max_extent, Charges& c, bool ids = false, bool pack_full = false,
      const PathResource* previous = nullptr) const {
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
    return gather(slot,b,get,origin,old,moved,max_extent,c,pack_full,&a,previous);
  }

  void widen(const Source& b, const PathResource& get, Revision& out,
             const HistoryGrid& used, Charges& c) const {
    require(width==1920 && height==1080,"slice geometry");
    std::vector<unsigned> still;
    for (auto [j,q] : out.pending) {
      if (used.hits(q,c.probes)) still.push_back(j);
    }
    complete(b,get,out,out.changed,still,c);
  }

 private:
  void complete(const Source& b, const PathResource& get, Revision& out,
                const std::vector<unsigned>& moved, const std::vector<unsigned>& still,
                Charges& c) const {
    c.overlaps += still.size();
    expand(b,get,still,out.still,c);
    size_t u=0,v=0;
    while (u<moved.size() || v<still.size()) {
      if (v==still.size() || (u<moved.size() && moved[u]<still[v]))
        out.selected.draws.push_back(out.moved.steps.front().draws[u++]);
      else
        out.selected.draws.push_back(out.still.steps.front().draws[v++]);
    }
  }
  std::optional<Revision> gather(const Slot& slot, const Source& b, const PathResource& get,
      const std::vector<unsigned>& origin, const std::vector<unsigned>& old,
      const std::vector<unsigned>& moved, unsigned max_extent, Charges& c, bool pack_full,
      const Snapshot* prior=nullptr, const PathResource* previous=nullptr, bool defer=false,
      std::vector<uint32_t>* support=nullptr) const {
    auto refuse = [&](const char* why) -> std::optional<Revision> { c.reason = why; return {}; };
    unsigned na = slot.size, nb = size(b);
    if (nb && moved.size() == nb) return refuse("all_changed");
    Revision out;
    out.selected = {int(width),int(height),{}};
    std::vector<uint64_t> rows(view.b);
    const size_t grid = size_t(view.r)*view.b;
    size_t budget = 8*grid+na+nb;
    size_t cells = 0;
    auto read = [&](unsigned j) { ++c.reads; return unpack(slab[slot.begin+j]); };
    auto bits = [](Box q) { return (uint64_t(1)<<q.r) - (uint64_t(1)<<q.l); };
    // Second chance only if this one old draw would force a refusal.
    // Recompute both whole outlines, not the rest of the original.
    Outline outline;
    bool refine = false;
    size_t work = 0;
    auto mark = [&](Box q, const Draw* d=nullptr) {
      if (d) {
        auto result = outline.scan(*d,q,view,work,32*grid);
        c.outline_work = work;
        if (result != Outline::Refine) return false;
      }
      for (int r=q.t; r<q.b; ++r) {
        auto mask = d ? outline.edges[r-q.t] : bits(q);
        if (!budget) return false;
        --budget; ++c.probes;
        cells += std::popcount(mask & ~rows[r]);
        if (cells > max_extent/4 || cells >= grid) return false;
        rows[r] |= mask;
      }
      return true;
    };
    for (auto j : old) {
      auto q = read(j);
      if (previous && prior && old.size()==1 && moved.size()==1 &&
          size_t(q.r-q.l)*(q.b-q.t) > max_extent/4) {
        OverlayLists prior_shape;
        expand(*prior,*previous,old,prior_shape,c);
        ++c.old_expanded;
        const auto& draw = prior_shape.steps.front().draws.front();
        c.points += draw.path->points().size();
        if (pack(bounds(draw,view,64)) != pack(q) || !mark(q,&draw)) return refuse("old_budget");
        refine = true;
      } else if (!mark(q)) return refuse("old_budget");
    }
    c.changed += moved.size();
    expand(b,get,moved,out.moved,c);
    if (support) support->reserve(moved.size());
    if (!moved.empty()) for (const auto& d : out.moved.steps.front().draws) {
      c.points += d.path->points().size();
      auto box=bounds(d,view,64);
      if (support) support->push_back(pack(box));
      if (!mark(box,refine ? &d : nullptr)) return refuse("new_budget");
    }
    if (!cells && !defer) { c.reason = "same"; return out; }
    if (defer) out.changed = moved;
    std::vector<unsigned> still;
    bool spared = false;
    for (unsigned j=0; j<nb; ++j) {
      if (origin[j] == missing) continue;
      Box q = read(origin[j]);
      auto mask = bits(q);
      if (!mask || q.t == q.b) continue;
      if (defer) {
        out.pending.emplace_back(j,q);
        continue;
      }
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
    if (!defer && nb && !spared) {
      if (!pack_full || cells > grid/4) return refuse("all_selected");
      // Explicit alternative, not a preparation saving. Bound output
      // first, then gather the remaining active overlaps only once.
      ++c.full_prep;
    }
    if (!defer) complete(b,get,out,moved,still,c);
    out.dirty.reserve(cells);
    for (int r=0; r<view.b; ++r)
      for (auto mask=rows[r]; mask; mask &= mask-1)
        out.dirty.push_back(r*view.r + std::countr_zero(mask));
    c.reason = "local";
    return out;
  }
};
using SupportBook = BasicBook<schema::FrameSnapshot>;
}  // namespace palladion::direct_rows
