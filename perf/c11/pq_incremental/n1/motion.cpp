// Two immutable-address streams, never a merged strip buffer. Synchronous:
// alternate rows may grow only before the consumer borrows the exposure.
#include "motion.h"
#include "coverage.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ostream>
#include <stdexcept>
#include <string>

namespace palladion::render::tier0::motion_sweep {
#include "motion-sweep.inc"
}

namespace palladion::pq::motion {
using namespace render::tier0;
using namespace render::tier0::motion_sweep;
using U=uint32_t;
namespace {
constexpr size_t cells=cols*rows, wides=width/64;
using Counts=std::array<uint8_t,cells>;
template<class T> size_t cap(const std::vector<T>& v) { return v.capacity()*sizeof(T); }
size_t nested(const auto& v) {
  size_t bytes=cap(v);
  for (const auto& row:v) bytes+=cap(row);
  return bytes;
}
size_t payload(const StripBuffer& b) {
  return cap(b.positions)+cap(b.tiles)+cap(b.commands)+cap(b.data)+cap(b.paints)
         +cap(b.simple)+cap(b.complex);
}
size_t geometry(const MotionEngine& e) {
  size_t bytes=cap(e.items)+nested(e.row_items);
  for (const auto& it:e.items)
    bytes+=cap(it.segs)+cap(it.contours)+cap(it.bucket_off)+cap(it.bucket);
  return bytes;
}

// Discovery is after expansion. In particular, two stroked draws may
// both have identity transforms and different device-space paths. A
// shared Path is a shortcut only within the pinned, immutable input.
bool same_value(const Draw& a,const Draw& b,Price& cost) {
  cost.key_bytes+=sizeof(a.transform)+sizeof(a.color)+sizeof(a.rule);
  if (a.rule!=b.rule || std::memcmp(&a.transform,&b.transform,sizeof(a.transform)) ||
      std::memcmp(a.color.data(),b.color.data(),sizeof(a.color))) return false;
  if (a.path==b.path) {
    ++cost.aliases;
    return true;
  }
  auto same=[&](const auto& x,const auto& y) {
    if (x.size()!=y.size()) return false;
    const size_t n=x.size()*sizeof(x.front());
    cost.path_bytes+=n;
    return !n || std::memcmp(x.data(),y.data(),n)==0;
  };
  return same(a.path->verbs(),b.path->verbs()) && same(a.path->points(),b.path->points());
}
struct Key {
  U slot;
  curve::Path path;
  curve::Affine transform;
  std::array<float,4> colour;
  FillRule rule;
  bool matches(const Draw& d,Price& cost) const {
    return same_value({&path,transform,colour,rule,0},d,cost);
  }
};

struct Part {
  StripBuffer words;
  std::vector<U> ordinal;
  size_t bytes() const { return payload(words)+cap(ordinal); }
};
struct Mobile {
  std::array<Part,steps> poses;
  std::unique_ptr<Part> patch;
  std::vector<U> labels;
  Counts previous{}, flipped{};
  std::array<bool,rows> need{};
};

struct Temp {
  Scratch s;
  RowOut row;
  std::array<uint8_t,cols> edges;
  size_t bytes() const {
    return sizeof(*this)+cap(s.pieces)+cap(s.ranges)+cap(s.deltas)+cap(s.pt)+cap(s.tiles)
         +cap(s.spans)+cap(s.counts)+nested(s.wt_cmds)
         +cap(row.cmds)+cap(row.data)+cap(row.entries);
  }
};

void layout(StripBuffer& b,Price& w) {
  b.width=width; b.height=height;
  b.tiles_x=wides; b.tiles_y=rows; b.wide_w=64;
  b.tiles.resize(4*wides*rows);
  w.headers+=b.tiles.size();
  const auto& pattern=standard_pattern();
  b.positions=pattern.positions;
  for (unsigned k=0;k<4;++k) b.sample_bits|=U(pattern.bits[k])<<(8*k);
}

// Publish one row directly into its track. Data offsets are row-local;
// only the header bases move. No current track is appended to another.
void emit(MotionEngine& e,U y,Temp& tmp,StripBuffer& b,Price& w) {
  auto& row=tmp.row;
  e.process_row(int(y),tmp.s,row);
  w.draw_rows+=e.row_items[y].size();
  w.pieces+=tmp.s.pieces.size();
  if (!e.contact.empty()) w.counts+=cols;
  for (const auto& entry:row.entries) {
    auto* h=b.tiles.data()+4*(wides*y+entry.wt);
    h[0]=U(b.commands.size()/2)+entry.start;
    h[1]=entry.count;
    h[2]=U(b.data.size());
    h[3]=entry.complex;
  }
  auto append=[&](auto& dst,const auto& src) {
    if (dst.size()+src.size()>dst.capacity()) w.relocation+=dst.size();
    dst.insert(dst.end(),src.begin(),src.end());
  };
  append(b.commands,row.cmds);
  append(b.data,row.data);
  w.commands+=row.cmds.size();
  w.coverage+=row.data.size();
}

// Fold each mobile row into the two exposure bitsets immediately. Raw
// overlap counts expire with the row, even for edges that emitted no
// commands. A newly complex cell needs an alternate iff it was a
// singleton on the static track (two mobile edges alone need none).
struct Discovery {
  Counts& fixed;
  Counts& current;
  Mobile& live;
  void collect(const Temp& tmp,U y,U k,Price& w) const {
    const auto bit=uint8_t(1u<<k);
    for (const auto& entry:tmp.row.entries) {
      ++w.span_headers;
      for (U i=0;i<entry.count;++i) {
        const U word=tmp.row.cmds[2*(entry.start+i)];
        ++w.span_words;
        for (U x=(word>>4)&63;x<=((word>>10)&63);x+=4) {
          current[y*cols+16*entry.wt+x/4]|=bit;
          ++w.marks;
        }
      }
    }
    for (U x=0;x<cols;++x) {
      ++w.edge_visits;
      if (!tmp.edges[x]) continue;
      const U id=y*cols+x;
      w.silent+=!(current[id]&bit);
      current[id]|=bit;
      if (fixed[id]>=2 || tmp.s.counts[x]<2) continue;
      live.flipped[id]|=bit;
      ++w.flips;
      if (fixed[id]==1) {
        live.need[y]=true;
        ++w.switched;
      }
    }
  }
};

// The selected route borrows already tagged sublists. Only the full
// display-list route needs a second copy to partition and assign tags.
void generate(MotionEngine& e,const DisplayList& list,Part& part,Discovery rec,Price& w,
              U k,size_t copied) {
  const bool moving=k!=steps;
  ++w.builds;
  w.flat+=part.ordinal.size();
  e.W=e.WA=width;
  e.H=e.HA=height;
  e.set_pattern(standard_pattern());
  layout(part.words,w);
  e.prepare(list,part.words);
  if (part.words.paints.size()!=part.ordinal.size()) throw std::logic_error("paint rank");
  w.palettes+=part.words.paints.size();
  e.flatten_all();
  e.bucket_all();
  for (auto& it:e.items) {
    w.segments+=it.segs.size();
    it.draw=nullptr; // later mask recovery uses flattened data and buckets only
  }
  Temp tmp;
  for (U y=0;y<rows;++y) if (!e.row_items[y].empty()) {
    auto fixed=std::span<uint8_t>(rec.fixed).subspan(y*cols,cols);
    if (moving) {
      e.contact=tmp.edges;
      e.base=fixed;
    } else e.contact=fixed;
    emit(e,y,tmp,part.words,w);
    if (moving) {
      ++w.mobile;
      rec.collect(tmp,y,k,w);
    } else ++w.stationary;
  }
  e.contact={};
  e.base={};
  w.workspace=std::max(w.workspace,tmp.bytes()+copied+
      (moving ? sizeof(e)+geometry(e) : 0));
}

// The stock preparer assigns compact ranks after removing inactive and
// empty paths. Supply only those draws and tag ranks by source ordinal.
void build_part(MotionEngine& e,const DisplayList& input,std::span<const uint8_t> track,
                Part& part,Discovery rec,Price& w,U k=steps) {
  const bool moving=k!=steps;
  DisplayList list{int(width),int(height),{}};
  const auto n=std::count(track.begin(),track.end(),uint8_t(moving));
  w.partition_slots+=2*track.size(); // count, then select by membership
  list.draws.reserve(n);
  part.ordinal.reserve(n);
  for (U i=0;i<track.size();++i) {
    const auto& d=input.draws[i];
    if (track[i]!=moving || d.color[3]==0 || d.path->empty()) continue;
    list.draws.push_back(d);
    list.draws.back().entity=i+1;
    part.ordinal.push_back(i);
  }
  w.sublist_bytes+=list.draws.size()*sizeof(Draw);
  generate(e,list,part,rec,w,k,cap(list.draws));
}

} // namespace

struct State {
  std::vector<Key> key;
  std::vector<uint8_t> membership;
  std::unique_ptr<MotionEngine> scenery;
  std::vector<uint16_t> owner;
  Part fixed;
  StripBuffer alternate;
  std::array<bool,rows> repaired{};
  Counts background{},current{};
  std::unique_ptr<Mobile> live;
  explicit State(ThreadPool& pool,Producer::Repair policy)
      :scenery(std::make_unique<MotionEngine>(pool)) {
    if (policy==Producer::Repair::OnDemand) {
      owner.resize(cells);
      scenery->owner=owner;
    }
  }

  void remember(const DisplayList& d,std::span<const uint8_t> moving) {
    membership.assign(moving.begin(),moving.end());
    key.reserve(std::count(moving.begin(),moving.end(),0));
    for (U i=0;i<moving.size();++i) if (!moving[i]) {
      const auto& x=d.draws[i];
      key.push_back({i,*x.path,x.transform,x.color,x.rule});
    }
  }
  void price(Price& w) const {
    w.standby=payload(alternate);
    w.buckets=scenery ? sizeof(*scenery)+geometry(*scenery) : 0;
    w.owner_bytes=cap(owner);
    w.retained=sizeof(*this)+cap(key)+cap(membership)+w.owner_bytes+w.buckets+fixed.bytes()+w.standby;
    for (const auto& k:key) w.retained+=cap(k.path.points())+cap(k.path.verbs());
    if (live) {
      if (live->patch) w.mask_bytes=sizeof(Part)+live->patch->bytes();
      w.exposure=sizeof(*live)+cap(live->labels)+w.mask_bytes;
      for (const auto& p:live->poses) w.exposure+=p.bytes();
    }
  }

  // Generate an alternate only on the first promotion in that row.
  // The whole row's winding is needed, not just edges inside the cell.
  void repair(U y,Price& w) {
    if (repaired[y]) return;
    if (alternate.tiles.empty()) {
      layout(alternate,w);
      alternate.mode=Mode::Mask64;
      alternate.paints=fixed.words.paints;
      w.palettes+=alternate.paints.size();
    }
    Temp tmp;
    scenery->cfg.mode=Mode::Mask64;
    emit(*scenery,y,tmp,alternate,w);
    w.workspace=std::max(w.workspace,tmp.bytes());
    repaired[y]=true;
    ++w.repairs;
  }

  // A promoted cell can gain a draw which had no ordinary command.
  // The sole static edge bearer is the only such draw. Include it plus
  // every intersecting ordinary command, even interiors with edges far
  // outside the cell. This forms a complete replacement static stream
  // in these cells, never a new foreground overlay.
  void recover(ThreadPool& pool,Price& w) {
    if (!w.switched) return;
    std::vector<uint8_t> take(fixed.ordinal.size());
    const auto& b=fixed.words;
    for (U t=0;t<wides*rows;++t) {
      if (!live->need[t/wides]) continue;
      U mask=0;
      for (U x=0;x<16;++x) {
        const U id=16*t+x;
        ++w.owner_tests;
        if (background[id]!=1 || !live->flipped[id]) continue;
        mask|=1u<<x;
        take.at(owner[id])=1;
      }
      if (!mask) continue;
      const auto* h=b.tiles.data()+4*t;
      for (U j=0;j<h[1];++j) {
        ++w.select_cmds;
        const U cmd=b.commands[2*(h[0]+j)];
        const U lo=(cmd>>6)&15,hi=(cmd>>12)&15;
        if (mask&(65535u<<lo)&(65535u>>(15-hi))) take.at(cmd>>16)=1;
      }
    }
    // The key owns path contents, not a borrowed scene. Rebuild once
    // across the shutter, even if several poses request the same rank.
    live->patch=std::make_unique<Part>();
    auto& p=*live->patch;
    w.selected=std::count(take.begin(),take.end(),uint8_t{1});
    p.ordinal.reserve(w.selected);
    DisplayList d{int(width),int(height),{}};
    d.draws.reserve(w.selected);
    size_t rank=0;
    for (const auto& item:key) {
      ++w.partition_slots;
      if (rank==fixed.ordinal.size() || fixed.ordinal[rank]!=item.slot) continue;
      if (!take[rank++]) continue;
      p.ordinal.push_back(item.slot);
      d.draws.push_back({&item.path,item.transform,item.colour,item.rule,item.slot+1});
    }
    w.sublist_bytes+=sizeof(Draw)*d.draws.size();
    const auto before=w.headers+w.commands+w.coverage;
    MotionEngine e(pool);
    e.W=e.WA=width; e.H=e.HA=height;
    e.cfg.mode=Mode::Mask64;
    e.set_pattern(standard_pattern());
    layout(p.words,w);
    p.words.mode=Mode::Mask64;
    e.prepare(d,p.words);
    if (p.words.paints.size()!=w.selected) throw std::logic_error("repair projection");
    e.flatten_all();
    e.bucket_all();
    ++w.builds;
    w.flat+=w.selected;
    w.palettes+=w.selected;
    for (const auto& it:e.items) w.extra_segments+=it.segs.size();
    w.segments+=w.extra_segments;
    Temp tmp;
    for (U y=0;y<rows;++y) if (live->need[y]) {
      emit(e,y,tmp,p.words,w);
      ++w.repairs;
    }
    w.extra_words=w.headers+w.commands+w.coverage-before;
    w.workspace=std::max(w.workspace,sizeof(e)+geometry(e)+tmp.bytes()+cap(take)+cap(d.draws));
  }

  bool discover(ThreadPool& pool,Price& w) {
    for (U id=0;id<cells;++id) {
      ++w.union_tests;
      const bool old=live->previous[id], now=current[id]!=0;
      w.old_cells+=old;
      w.new_cells+=now;
      w.restore+=old && !now;
      w.dirty+=old || now;
    }
    // A deliberately conservative refusal. Charge discovery already
    // spent; don't build or hold a second full-frame coverage program.
    if (w.dirty>cells/2) return false;
    if (scenery) {
      for (U y=0;y<rows;++y) if (live->need[y]) repair(y,w);
    } else recover(pool,w);
    return true;
  }
};

Cell Exposure::cell(U k,U id) const {
  if (!state || k>=steps || id>=cells) throw std::out_of_range("track cell");
  const auto& fixed=state->fixed;
  const auto& pose=state->live->poses[k];
  const auto a=state->background[id];
  const bool flip=state->live->flipped[id]&(1u<<k);
  const bool complex=a>=2 || flip;
  // A singleton static edge might now use Mask64, even if the mover
  // emitted nothing. Locally complex edges and untouched gaps already
  // have the correct representation. Do not redirect a whole wide tile.
  const bool promote=a==1 && flip;
  if (promote && state->live->patch) {
    const auto& p=*state->live->patch;
    return {complex,flip,{Stream{&p.words,p.ordinal},Stream{&pose.words,pose.ordinal}}};
  }
  if (promote && !state->repaired[id/cols]) throw std::logic_error("missing static repair");
  const auto* art=promote ? &state->alternate : &fixed.words;
  return {complex,flip,{Stream{art,fixed.ordinal},Stream{&pose.words,pose.ordinal}}};
}

Producer::Producer(ThreadPool& p,Repair r):pool(p),policy(r) {}
Producer::~Producer()=default;
Exposure Producer::exposure() const {
  if (!state || work.route!=Route::Accepted) throw std::logic_error("ordinary exposure");
  return {state->live->labels,state->current,state->live->previous,work.cold,state.get()};
}

void Producer::reset() {
  state.reset();
  work={};
}
bool Producer::build(const Frame& frame) { return produce(frame,{},true); }
bool Producer::build(const Frame& frame,std::span<const uint8_t> moving) {
  return produce(frame,moving,false);
}

bool Producer::produce(const Frame& frame,std::span<const uint8_t> moving,bool discover) {
  work={};
  auto s=std::move(state); // a refusal or throw revokes both donor and history
  work.cold=!s;
  auto reject=[&](Route r) {
    work.route=r;
    if (s) s->price(work);
    return false;
  };
  if (s) s->live.reset();
  const auto n=frame[0].draws.size();
  if (!n || n>kMaxPaints || (!discover && (moving.size()!=n ||
      std::ranges::any_of(moving,[](auto b){return b>1;})))) return reject(Route::Unsupported);
  for (const auto& d:frame) {
    if (d.width!=int(width) || d.height!=int(height) || d.draws.size()!=n)
      return reject(Route::Unsupported);
    for (const auto& x:d.draws) {
      ++work.slots;
      if (!x.path) return reject(Route::Unsupported);
    }
  }
  std::vector<uint8_t> found;
  if (discover) {
    if (s && s->membership.size()!=n) return reject(Route::Mismatch);
    found.resize(n);
    work.discovery_bytes=cap(found);
    work.workspace=work.discovery_bytes;
    for (size_t i=0;i<n;++i) {
      for (U k=1;k<steps;++k) {
        ++work.discovery_pairs;
        if (!same_value(frame[0].draws[i],frame[k].draws[i],work)) {
          ++work.movers;
          found[i]=1;
          break;
        }
      }
      // A held mover is not necessarily back at the original placement.
      if (s) found[i]|=s->membership[i];
    }
    moving=found;
  }
  work.tracked=std::count(moving.begin(),moving.end(),uint8_t{1});
  if (work.tracked==n) return reject(Route::Broad);
  if (!s) {
    s=std::make_unique<State>(pool,policy);
    s->remember(frame[0],moving);
  } else if (!std::ranges::equal(moving,s->membership)) return reject(Route::Mismatch);
  // Discovery already checked all static poses against the opening.
  // A warm donor also needs that opening compared to the owned key.
  const U checks=discover ? (work.cold ? 0 : 1) : steps;
  for (U k=0;k<checks;++k)
    for (const auto& key:s->key)
      if (!key.matches(frame[k].draws[key.slot],work)) return reject(Route::Mismatch);
  moving=s->membership;
  std::vector<uint8_t>().swap(found);

  std::vector<U> labels;
  labels.reserve(moving.size());
  for (const auto& d:frame[0].draws) labels.push_back(d.entity);
  return assemble(std::move(s),std::move(labels),[&](MotionEngine& e,Part& p,Discovery rec,U k) {
    build_part(e,frame[k==steps ? 0 : k],moving,p,rec,work,k);
  });
}

void Producer::retire_current() {
  if (state) state->live.reset();
  work={};
}

bool Producer::selected(const DisplayList* fixed,std::span<const DisplayList> poses,
                        std::span<const uint8_t> moving,std::vector<U> labels) {
  auto s=std::move(state);
  work.cold=!s;
  if (work.cold!=(fixed!=nullptr) || poses.size()!=steps || labels.size()!=moving.size()) return false;
  work.tracked=poses[0].draws.size();
  work.partition_slots=moving.size();
  if (!s) {
    s=std::make_unique<State>(pool,policy);
    s->membership.assign(moving.begin(),moving.end());
    // Resident rows use only the prepared geometry after admission.
    // On-demand repair needs its own copy of the stationary values.
    if (policy==Repair::OnDemand) {
      s->key.reserve(fixed->draws.size());
      for (const auto& d:fixed->draws)
        s->key.push_back({d.entity-1,*d.path,d.transform,d.color,d.rule});
    }
  } else if (!std::ranges::equal(moving,s->membership)) return false;
  return assemble(std::move(s),std::move(labels),[&](MotionEngine& e,Part& p,Discovery rec,U k) {
    const auto& list=k==steps ? *fixed : poses[k];
    p.ordinal.reserve(list.draws.size());
    for (const auto& d:list.draws) {
      ++work.slots;
      if (d.color[3]!=0 && !d.path->empty()) p.ordinal.push_back(d.entity-1);
    }
    generate(e,list,p,rec,work,k,0);
  });
}

template<class Build>
bool Producer::assemble(std::unique_ptr<State> s,std::vector<U> labels,Build build) {
  s->live=std::make_unique<Mobile>();
  auto& live=*s->live;
  const Discovery rec{s->background,s->current,live};
  if (work.cold) {
    build(*s->scenery,s->fixed,rec,steps);
    if (policy==Repair::OnDemand) {
      work.workspace+=sizeof(*s->scenery)+geometry(*s->scenery);
      s->scenery.reset();
    }
  }
  live.labels=std::move(labels);
  for (U i=0;i<cells;++i) live.previous[i]=s->current[i]!=0;
  s->current.fill(0);
  for (U k=0;k<steps;++k) {
    MotionEngine engine(pool);
    build(engine,live.poses[k],rec,k);
  }
  if (!s->discover(pool,work)) {
    work.route=Route::Broad;
    s->price(work);
    return false;
  }
  s->price(work);
  state=std::move(s);
  work.route=Route::Accepted;
  return true;
}

std::ostream& operator<<(std::ostream& out,const Price& w) {
  return out<<"route="<<int(w.route)<<" cold="<<w.cold<<" slots="<<w.slots
    <<" movers="<<w.movers<<" tracked="<<w.tracked<<" discover_pairs="<<w.discovery_pairs
    <<" aliases="<<w.aliases<<" discovery_B="<<w.discovery_bytes
    <<" slot_key_B="<<w.key_bytes<<" path_cmp_B="<<w.path_bytes<<" sublist_B="<<w.sublist_bytes
    <<" partition_slots="<<w.partition_slots
    <<" builds="<<w.builds<<" flat="<<w.flat<<" segments="<<w.segments
    <<" static_rows="<<w.stationary<<" moving_rows="<<w.mobile<<" repair_rows="<<w.repairs
    <<" draw_rows="<<w.draw_rows<<" pieces="<<w.pieces<<" counts="<<w.counts
    <<" span_headers="<<w.span_headers
    <<" span_words="<<w.span_words<<" marks="<<w.marks<<" contacts="<<w.edge_visits
    <<" silent="<<w.silent<<" flips="<<w.flips<<" switched="<<w.switched
    <<" union_tests="<<w.union_tests<<" old="<<w.old_cells<<" new="<<w.new_cells
    <<" restore="<<w.restore<<" dirty="<<w.dirty
    <<" source_u32="<<w.headers+w.commands+w.coverage<<" cmd_u32="<<w.commands
    <<" data_u32="<<w.coverage<<" palette_B="<<w.palettes*sizeof(Paint)
    <<" row_copy_u32="<<2*w.commands+w.coverage<<" growth_u32="<<w.relocation
    <<" merge_copy_u32=0 retained_B="<<w.retained<<" alt_B="<<w.standby<<" buckets_B="<<w.buckets
    <<" owner_B="<<w.owner_bytes<<" owner_tests="<<w.owner_tests
    <<" selection_cmd="<<w.select_cmds<<" picked="<<w.selected
    <<" reflat_segments="<<w.extra_segments<<" repair_u32="<<w.extra_words
    <<" exposure_B="<<w.exposure<<" exposure_mask_B="<<w.mask_bytes
    <<" workspace_B="<<w.workspace;
}
} // namespace palladion::pq::motion
