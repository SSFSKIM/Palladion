// Private one-exposure producer for validated Direct Resource fills only.
// Single translation unit, serial. Call only for demanded, successful inputs.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <compare>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "coverage.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/scene/bridge.h"

namespace palladion::pq::resource {
using namespace render::tier0;

struct RowEngine { struct Impl; };
#include "resource-engine.inc"

enum class Policy { Program, Buckets, Rows };
struct Work {
  bool hit = false;
  size_t lookups = 0, fetches = 0, resource_bytes = 0, bridge_bytes = 0;
  size_t flattened = 0, segments = 0, sweeps = 0, reused_visits = 0;
  size_t processed_rows = 0, rebind_words = 0;
};

inline size_t program_bytes(const StripBuffer& o) {
  return 4*(o.tiles.size()+o.commands.size()+o.data.size()+o.simple.size()+o.complex.size())
       + sizeof(SamplePosition)*o.positions.size();
}

// CPU model of the five word bases and independent paint/output bases in
// gpu_resolve.cpp. The only donor is the preceding program in this bank.
// Keep offsets, not pointers, across growth. Not a device admission test.
struct WordBank {
  struct Range { uint32_t base, count; };
  struct Step {
    std::array<Range,5> blocks;
    Range palette;
    uint32_t out_base;
  };
  std::vector<Step> steps;
  std::vector<uint32_t> words;
  std::vector<Paint> paints;
  size_t dense_words=0;

  static auto fields(const StripBuffer& b) {
    return std::array{&b.tiles,&b.commands,&b.data,&b.simple,&b.complex};
  }
  void append(const StripBuffer& b, bool repeat) {
    if (steps.size()>=8 || (repeat && steps.empty()) || b.width!=1920 || b.height!=1080 ||
        b.paints.size()>kMaxPaints) throw std::logic_error("outside the private bank");
    Step s{};
    const auto arrays=fields(b);
    for (size_t i=0; i<arrays.size(); ++i) {
      const auto& v=*arrays[i];
      if (v.size()>UINT32_MAX-dense_words) throw std::length_error("dense word limit");
      dense_words+=v.size();
      if (repeat) s.blocks[i]=steps.back().blocks[i];
      else {
        s.blocks[i]={uint32_t(words.size()),uint32_t(v.size())};
        words.insert(words.end(),v.begin(),v.end());
      }
    }
    s.palette={uint32_t(paints.size()),uint32_t(b.paints.size())};
    paints.insert(paints.end(),b.paints.begin(),b.paints.end());
    s.out_base=uint32_t(steps.size()*1920*1080);
    steps.push_back(s);
  }
  bool matches(size_t k, const StripBuffer& fresh) const {
    const auto& s=steps.at(k);
    const auto arrays=fields(fresh);
    for (size_t i=0; i<arrays.size(); ++i) {
      auto [base,count]=s.blocks[i];
      const auto& v=*arrays[i];
      if (v.size()!=count || size_t(base)+count>words.size() ||
          !std::equal(v.begin(),v.end(),words.begin()+base)) return false;
    }
    auto [base,count]=s.palette;
    return s.out_base==k*1920*1080 && count==fresh.paints.size() &&
           size_t(base)+count<=paints.size() &&
           (!count || !std::memcmp(paints.data()+base,fresh.paints.data(),count*sizeof(Paint)));
  }
};

struct Signature {
  struct Key {
    ir::Hash path;
    std::array<uint32_t, 6> transform;
    schema::FillRule rule;
    auto operator<=>(const Key&) const = default;
  };
  scene::Vec2 frame_size;
  std::vector<Key> order;
  bool operator==(const Signature&) const = default;
};

class Producer : private RowEngine::Impl {
  using Draw2 = scene::Draw2;
  using Source = std::vector<const Draw2*>;
  using Key = Signature::Key;
  static constexpr int width=1920, height=1080, strips=height/kTileRows;
  PathResource fetch;
  Policy policy;
  StripBuilder full;
  StripBuffer output;
  bool valid=false, poisoned=false;
  scene::Vec2 frame_size{};
  std::vector<Key> previous;
  std::vector<size_t> paint_sources;

  // Only the two layered policies use these. items[id] owns the post-bucket
  // geometry; row_items[R] is the exact donor projection (including repeats).
  std::map<Key,int> index;
  std::vector<uint8_t> empty;
  std::vector<std::vector<uint32_t>> ranks;

  static void setup(RowEngine::Impl& e) {
    e.cfg={};
    e.set_pattern(standard_pattern());
    e.W=e.WA=width;
    e.H=e.HA=height;
    e.ww=64;
  }

  OverlayLists bridge(const scene::FrameDescription& f, const Source& draws) {
    // The borrowed records and the description's resident pins are alive
    // throughout this call. No record address enters the donor.
    auto step=std::make_shared<scene::OverlayStep>();
    step->draws=draws;
    scene::FrameDescription part;
    part.view=f.view;
    part.overlay.push_back(step);
    const auto bytes=scene::to_snapshot(part);
    work.bridge_bytes+=bytes.size();
    OverlayLists lists;
    overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data()),width,height,
                  [&](const schema::Hash256& key) {
                    auto data=fetch(key);
                    ++work.fetches;
                    work.resource_bytes+=data.size();
                    return data;
                  },kFlattenTolerance,lists);
    if (lists.steps.size()!=1 || lists.steps[0].draws.size()!=draws.size())
      throw std::logic_error("resource bridge changed the draw order");
    return lists;
  }

  // Direct solid paint arithmetic from overlay.cpp, then strips.cpp::prepare.
  // Re-evaluate the opaque flag, both colour encodings and the current label.
  static Paint paint(const Draw2& d) {
    const float a=d.color[3]*d.opacity;
    Paint p;
    p.entity=d.entity;
    p.flags=a==1.f ? kPaintOpaque : 0;
    for (int j=0; j<4; ++j) {
      float c=j==3 ? a : d.color[j]*a;
      p.color[j]=c==0.f ? 0.f : c;
      p.fixed[j]=to_fixed(p.color[j]);
    }
    return p;
  }

  static bool active(const Draw2* d) {
    if (!d || d->place!=scene::Place::Direct || d->stroke || d->paint!=scene::PaintKind::Solid ||
        d->geometry.kind!=scene::GeometryRef::Kind::Resource || d->geometry.path)
      throw std::invalid_argument("expected Direct Resource fills");
    return d->color[3]*d->opacity!=0.f;
  }
  static Key key(const Draw2& d) {
    return {d.geometry.hash,std::bit_cast<std::array<uint32_t,6>>(d.transform),d.fill_rule};
  }

  // Hits need no temporary key or pointer array. The previous result is no
  // longer borrowed: writes before a late mismatch are replaced on rebuild.
  bool bind(std::span<const Draw2* const> raw) {
    size_t i=0, rank=0;
    for (const auto* d : raw) {
      if (!active(d)) continue;
      if (i==previous.size() || previous[i]!=key(*d)) return false;
      if (rank<paint_sources.size() && paint_sources[rank]==i)
        output.paints[rank++]=paint(*d);
      ++i;
    }
    return i==previous.size();
  }

  void whole(const scene::FrameDescription& f, const Source& draws) {
    auto lists=bridge(f,draws);
    const auto& list=lists.steps.front();
    for (size_t i=0; i<list.draws.size(); ++i)
      if (!list.draws[i].path->empty()) paint_sources.push_back(i);
    full.build(list,{},output);
    work.flattened=output.paints.size();
    work.segments=output.stats.segments;
  }

  // Batch only never-seen active geometry through the standard Resource
  // lookup, affine composition, validation, flattening and bucket builder.
  void append(const scene::FrameDescription& f, const Source& missing) {
    if (missing.empty()) return;
    auto lists=bridge(f,missing);
    const auto& list=lists.steps.front();
    RowEngine::Impl incoming(pool);
    setup(incoming);
    StripBuffer unused;
    incoming.prepare(list,unused);
    incoming.flatten_all();
    incoming.bucket_all();
    size_t j=0;
    for (const Draw& d : list.draws) {
      empty.push_back(d.path->empty());
      if (empty.back()) {
        items.emplace_back();
        continue;
      }
      Item& item=incoming.items.at(j++);
      item.draw=nullptr;
      work.segments+=item.segs.size();
      items.push_back(std::move(item));
    }
    if (j!=incoming.n_items || items.size()!=index.size())
      throw std::logic_error("changed active rank during conversion");
    work.flattened=j;
  }

  void relocate(const RowOut& row, const std::vector<uint32_t>& paints, StripBuffer& o) {
    for (size_t j=0; j<row.cmds.size(); j+=2) {
      const auto word=row.cmds[j];
      o.commands[row.cmd_base+j]=(word&0xffffu) | (paints.at(word>>16)<<16);
      o.commands[row.cmd_base+j+1]=row.cmds[j+1];
    }
    work.rebind_words+=row.cmds.size()/2;
  }

  void assemble(StripBuffer& o) {
    const int nrows=strips;
    const auto& pattern=standard_pattern();
    o.width=W;
    o.height=H;
    o.tiles_x=WA/ww;
    o.tiles_y=nrows;
    o.wide_w=ww;
    o.mode=cfg.mode;
    o.positions=pattern.positions;
    o.sample_bits=0;
    for (int i=0; i<4; ++i) o.sample_bits|=uint32_t(pattern.bits[i])<<(8*i);
#include "resource-pack.inc"
  }

  void project(const scene::FrameDescription& f, const Source& draws, const std::vector<Key>& keys) {
    Source missing;
    std::vector<int> ids;
    ids.reserve(keys.size());
    for (size_t i=0; i<keys.size(); ++i) {
      auto [it,added]=index.try_emplace(keys[i],int(index.size()));
      ++work.lookups;
      if (added) missing.push_back(draws[i]);
      ids.push_back(it->second);
    }
    append(f,missing);
    std::vector<std::vector<int>> projection(strips);
    for (auto& row : ranks) row.clear();
    size_t segments=0;
    for (size_t i=0; i<ids.size(); ++i) {
      const int id=ids[i];
      if (empty[id]) continue;
      const auto& item=items[id];
      segments+=item.segs.size();
      for (int r=item.row0; r<=item.row1; ++r) {
        projection[r].push_back(id);
        ranks[r].push_back(uint32_t(paint_sources.size()));
      }
      paint_sources.push_back(i);
    }
    // No proof by visible commands: a zero-emission edge may change the
    // count in a neighbour's 4x4 tile, invalidating its analytic coverage.
    for (int r=0; r<strips; ++r) {
      if (policy==Policy::Rows && projection[r]==row_items[r]) {
        work.reused_visits+=projection[r].size();
        continue;
      }
      row_items[r].swap(projection[r]);
      ++work.processed_rows;
      work.sweeps+=row_items[r].size();
      process_row(r,scratch.front(),rows[r]);
    }
    assemble(output);
    output.stats.segments=segments; // logical occurrences, not unique keys
    output.paints.resize(paint_sources.size());
    for (size_t i=0; i<paint_sources.size(); ++i)
      output.paints[i]=paint(*draws[paint_sources[i]]);
  }

 public:
  // Incidence only. Same support and field comparisons as bind(), no
  // snapshots or resource bytes. The caller fixes the package lifetime.
  static Signature signature(const scene::FrameDescription& f, size_t k) {
    if (!f.view || !f.overlay.at(k) || f.overlay[k]->header)
      throw std::invalid_argument("wrong view or overlay context");
    Signature result{f.view->frame_size,{}};
    result.order.reserve(f.overlay[k]->draws.size());
    for (const auto* d : f.overlay[k]->draws)
      if (active(d)) result.order.push_back(key(*d));
    if (result.order.size()>kMaxPaints) throw std::length_error("fixture exceeds paint bound");
    return result;
  }

  Work work;
  Producer(ThreadPool& p, PathResource resource, Policy mode)
      : RowEngine::Impl(p), fetch(std::move(resource)), policy(mode), full(p) {
    if (p.size()!=1) throw std::invalid_argument("serial comparison only");
    if (policy!=Policy::Program) {
      setup(*this);
      scratch.resize(1);
      rows.resize(strips);
      row_items.resize(strips);
      ranks.resize(strips);
    }
  }

  // Borrowed until the next call. A caller requiring simultaneous products
  // must copy or consume them before then. On error discard this producer.
  const StripBuffer& build(const scene::FrameDescription& f, size_t k) {
    if (poisoned) throw std::logic_error("discard failed producer");
    poisoned=true;
    work={};
    if (!f.view || !f.overlay.at(k) || f.overlay[k]->header ||
        (valid && frame_size!=f.view->frame_size))
      throw std::invalid_argument("wrong view or overlay context");
    frame_size=f.view->frame_size;
    const auto raw=f.overlay[k]->draws;
    if (valid && bind(raw)) {
      work.hit=true;
    } else {
      Source draws;
      draws.reserve(raw.size());
      previous.clear();
      previous.reserve(raw.size());
      for (const auto* d : raw) {
        if (!active(d)) continue;
        if (previous.size()>=kMaxPaints) throw std::length_error("fixture exceeds paint bound");
        previous.push_back(key(*d));
        draws.push_back(d);
      }
      paint_sources.clear();
      if (policy==Policy::Program) whole(f,draws);
      else project(f,draws,previous);
      valid=true;
    }
    poisoned=false;
    return output;
  }

  // Both layered arms reuse the allocations. Only Rows consumes their
  // contents after a structural change.
  size_t row_bytes() const {
    auto cap=[](const auto& v){ return v.capacity()*sizeof(v.front()); };
    size_t bytes=cap(rows)+cap(row_items)+cap(ranks);
    for (const auto& r : rows) bytes+=cap(r.entries)+cap(r.cmds)+cap(r.data);
    for (const auto& r : row_items) bytes+=cap(r);
    for (const auto& r : ranks) bytes+=cap(r);
    return bytes;
  }

  // Retained vector capacities and map payload for admission/reuse, not
  // allocator or map-node overhead, output, ordinary scratch or temporaries.
  size_t cache_bytes() const {
    auto cap=[](const auto& v){ return v.capacity()*sizeof(v.front()); };
    size_t bytes=cap(previous)+cap(paint_sources)+cap(empty)+index.size()*sizeof(decltype(index)::value_type)
                +cap(items)+row_bytes();
    for (const auto& i : items)
      bytes+=cap(i.segs)+cap(i.contours)+cap(i.bucket)+cap(i.bucket_off);
    return bytes;
  }
};
}  // namespace palladion::pq::resource
