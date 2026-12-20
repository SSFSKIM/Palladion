// First revision of a moving Screen over independent moving 3D. The
// geometry_rows.cpp ordinal witness is widened for the finite T sampler.
// Private driver. No original package or 3D data needed by PATCH.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/resource.h>
#include <type_traits>
#include <vector>
#include <zstd.h>

#include "palladion/eval/scene.h"
#include "palladion/ir/keys.h"
#include "palladion/ir/snapshot.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "geometry_local.h"
#include "perf/pq_shot/beam_history.h"
#if __has_include("perf/pq_shot/beam_lanes.h")
#include "perf/pq_shot/beam_lanes.h"
#define PQ_BEAM_LANES 1
#endif
#include "perf/c11/pq_incremental/n1/beam_patch.h"
#include "perf/pq_shot/beam_stream.h"
#include "perf/pq_shot/beam_history_test.h"

namespace {
using namespace palladion;
namespace t = render::tier0;
namespace l = t::lift;
using U = uint32_t;
using Pixels = std::vector<U>;
constexpr U W=1920,H=1080,A=200,N=2,S=8;
static_assert(std::is_same_v<U,unsigned> && std::endian::native==std::endian::little);
void need(bool ok, const char* why) { if (!ok) throw std::runtime_error(why); }
size_t z(size_t n) { need(!ZSTD_isError(n), ZSTD_getErrorName(n)); return n; }

template<class V> size_t capacity(const V& v) { return v.capacity()*sizeof(v.front()); }

size_t strip_capacity(const t::StripBuffer& s) {
  return capacity(s.tiles)+capacity(s.commands)+capacity(s.data)+capacity(s.simple)+
         capacity(s.complex)+capacity(s.paints)+capacity(s.positions);
}


constexpr U nx=W/64, ny=H/4, area=64*4;
constexpr l::Box screen{0,0,int(nx),int(ny)};
using Bands=std::array<U,ny>;
// Absolute coordinates in the original projection, not a new viewport.
constexpr int X0=896,X1=1076,Y0=344,Y1=434;
static_assert((X1-X0)*(Y1-Y0)==16200 && X0>=0 && Y0>=0 && X1<=int(W) && Y1<=int(H));

// Area check and departure/arrival split directly from the two support
// masks. These are always full-scene marks, even for clipped preparation.
size_t crop_area(U pos,const Bands& old,const Bands& current) {
  size_t counts[4]{},tiles=0,bands=0;
  for (int y=Y0/4;y<=(Y1-1)/4;++y) {
    const int height=std::min(Y1,4*y+4)-std::max(Y0,4*y);
    const size_t start=tiles;
    for (int x=X0/64;x<=(X1-1)/64;++x) {
      const int width=std::min(X1,64*x+64)-std::max(X0,64*x);
      const U mask=((old[y]>>x)&1u) | (((current[y]>>x)&1u)<<1);
      counts[mask]+=size_t(width*height);
      tiles+=mask!=0;
    }
    bands+=tiles!=start;
  }
  const auto touched=counts[1]+counts[2]+counts[3];
  need(touched+counts[0]==16200,"window partition");
  std::cout<<"beamCrop frame="<<pos<<" rows="<<bands<<" tiles="<<tiles
           <<" old_only="<<counts[1]<<" new_only="<<counts[2]<<" both="<<counts[3]
           <<" exterior="<<counts[0]<<" candidates="<<touched<<'\n';
  return touched;
}

struct Slot { ir::Hash hash; std::array<U,S> box; };
struct Header { U pos, count; ir::Hash key, view, tier1; };
struct Extent { U size; ir::Hash digest; };
static_assert(sizeof(Slot)==64 && sizeof(Header)==104 && sizeof(Extent)==36);
static_assert(std::is_trivially_copyable_v<Slot> && std::is_trivially_copyable_v<Header>
              && std::is_trivially_copyable_v<Extent>);

struct Bill {
  size_t snapshots=0, hashes=0, hash_inputs=0, support_hash=0, box_reads=0, points=0, probes=0;
  size_t changed=0, moved=0, overlaps=0, fetch=0, gathered=0, draws=0, strokes=0, expanded=0;
  size_t prior=0, current=0, departure=0, arrival=0, tiles=0, rows=0, swept=0;
  size_t work_tiles=0, work_rows=0, skipped_mobile=0;
  size_t segments=0, headers=0, clears=0, bucketed=0, visits=0, emitted=0, emitted_B=0;
  size_t commands=0, strips=0, sites=0, transfers=0, sites_sent=0, merge=0;
  size_t workspace=0, patch_peak=0, resolve_peak=0, proof_peak=0, scratch_peak=0;
};

// One sequential, independently compressed record per exposure. The
// Python runner seals this private file and the matching COLD together.
struct Witness {
  std::fstream stream;
  bool write;
  const char* file;
  explicit Witness(bool seed,const char* path="support.bin") : write(seed),file(path) {
    if (write) need(!std::filesystem::exists(file),"existing support");
    stream.open(file,std::ios::binary | (write ? std::ios::out : std::ios::in));
    need(bool(stream),"open support");
  }
  void transfer(Pixels& words,Bill& b) {
    const size_t bytes=words.size()*4;
    Extent extent{};
    std::vector<uint8_t> buf;
    auto hash=[&](){return ir::blake3({reinterpret_cast<const uint8_t*>(words.data()),bytes});};
    if (write) {
      buf.resize(ZSTD_compressBound(bytes));
      extent.size=U(z(ZSTD_compress(buf.data(),buf.size(),words.data(),bytes,1)));
      extent.digest=hash();
      stream.write(reinterpret_cast<const char*>(&extent),sizeof(extent));
      stream.write(reinterpret_cast<const char*>(buf.data()),extent.size);
    } else {
      stream.read(reinterpret_cast<char*>(&extent),sizeof(extent));
      need(stream && extent.size && extent.size<=ZSTD_compressBound(bytes),"proof size");
      buf.resize(extent.size);
      stream.read(reinterpret_cast<char*>(buf.data()),buf.size());
      need(stream && z(ZSTD_decompress(words.data(),bytes,buf.data(),buf.size()))==bytes &&
           hash()==extent.digest,"proof checksum or draw count");
    }
    need(bool(stream),"support transfer");
    b.scratch_peak=std::max(b.scratch_peak,capacity(buf));
    b.support_hash+=bytes;
    b.transfers+=sizeof(extent)+extent.size;
  }
  void close(const Bill& b) {
    if (!write) need(stream.peek()==EOF && !stream.bad(),"support trailing data");
    stream.clear();
    stream.close();
    need(bool(stream) && std::filesystem::file_size(file)==b.transfers,"support length");
  }
};

struct Input {
  const schema::FrameSnapshot& snap;
  Header header;
  t::PathResource fetch;
  Bill& b;

  const schema::Draw2D& draw(U k,U i) const {
    return *snap.overlay()->steps()->Get(k)->draws()->Get(i);
  }
  ir::Hash signature(U i) const {
    std::array<uint8_t,36*S> buf;
    for (U k=0;k<S;++k) {
      const auto& d=draw(k,i);
      const auto hash=ir::canonical_hash(d);
      const U entity=d.entity();
      std::memcpy(buf.data()+36*k,hash.bytes.data(),32);
      std::memcpy(buf.data()+36*k+32,&entity,4);
      ++b.hashes;
    }
    b.hash_inputs+=buf.size();
    return ir::blake3(buf);
  }
  U bounds(const t::Draw& d) const {
    b.points+=d.path->points().size();
    // Stock y buckets stop at the control hull; T bins flattened
    // segments. Rounding can cross an adjacent strip. Widen both axes
    // by 1 pixel for this bounded 0.05px flatten, else use full screen.
    if (!d.color[3] || d.path->empty()) return 0;
    auto guarded=[&]() -> l::Box {
      curve::Bounds c;
      for (auto p:d.path->points()) {
        auto v=d.transform.apply(p);
        if (!(std::abs(v.x)<=16384 && std::abs(v.y)<=16384)) return screen;
        c.add(v.x,v.y);
      }
      auto edge=[](float p,int stride,int end) {
        return std::clamp(int(std::floor(p/stride)),0,end);
      };
      return {edge(c.x0-1,64,nx),edge(c.y0-1,4,ny),
              edge(c.x1+1+64,64,nx),
              edge(c.y1+1+4,4,ny)};
    };
    const auto q=guarded();
    return U(q.l)|(U(q.r)<<6)|(U(q.t)<<12)|(U(q.b)<<22);
  }
  void charge(const t::OverlayLists& lists) const {
    for (const auto& p:lists.paths)
      b.expanded+=p.points().size()*sizeof(curve::Point)+p.verbs().size()*sizeof(curve::Verb);
    for (const auto& step:lists.steps) {
      b.draws+=step.draws.size();
      b.expanded+=step.draws.size()*sizeof(t::Draw);
    }
  }
  // Snapshot-native selection, following 49a29556d:.../support.h.
  // Gather one pose under the unmodified view. The caller owns both
  // expanded path deques until selected-list assembly completes.
  void expand(U k,const Pixels& ids,t::OverlayLists& lists) const {
    if (ids.empty()) return;
    schema::FrameSnapshotT part;
    part.view.reset(snap.view()->UnPack());
    part.overlay=std::make_unique<schema::OverlaySectionT>();
    auto& step=part.overlay->steps.emplace_back(std::make_unique<schema::OverlayStepT>());
    for (U i:ids) {
      const auto& d=draw(k,i);
      b.strokes+=d.stroke()!=nullptr;
      step->draws.emplace_back(d.UnPack());
    }
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(schema::FrameSnapshot::Pack(fbb,&part));
    b.gathered+=fbb.GetSize();
    t::overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(fbb.GetBufferPointer()),
                     W,H,fetch,t::kFlattenTolerance,lists);
    need(lists.steps.size()==1 && lists.steps.front().draws.size()==ids.size(),"gather changed order");
    charge(lists);
  }
};


void charge(const t::StripBuffer& s,Bill& b) {
  need(!s.stats.gap_violations && s.wide_w==64,"invalid stock strips");
  b.segments+=s.stats.segments;
  b.headers+=s.tiles.size()/4;
  b.commands+=s.commands.size()/2;
  b.strips+=4*(s.tiles.size()+s.commands.size()+s.data.size()+s.simple.size()+s.complex.size())+
            s.paints.size()*sizeof(t::Paint);
  b.patch_peak=std::max(b.patch_peak,strip_capacity(s));
}
void resolve(const t::StripBuffer& s,t::ThreadPool& pool,t::Overlay& image,Bill& b) {
  charge(s,b);
  t::resolve(s,pool,image);
  b.sites+=image.entity.size();
  b.resolve_peak=std::max(b.resolve_peak,capacity(image.rgba)+capacity(image.alpha_at)+capacity(image.entity));
}

void audit_support(const Pixels& words,U pos) {
  auto digest=ir::blake3({reinterpret_cast<const uint8_t*>(words.data()),words.size()*4});
  std::cout<<"supportB position="<<pos<<" digest="<<digest.hex()<<'\n';
}

void dense(const Input& in,t::ThreadPool& pool,pqbeam::History& h,Witness* seed,bool audit) {
  t::OverlayLists lists;
  t::overlay_lists(in.snap,W,H,in.fetch,t::kFlattenTolerance,lists);
  need(lists.steps.size()==S,"dense poses");
  in.charge(lists);
  for (U k=0;k<S;++k)
    for (U i=0;i<in.header.count;++i) in.b.strokes+=in.draw(k,i).stroke()!=nullptr;
  if (seed || audit) {
    Pixels words((sizeof(Header)+in.header.count*sizeof(Slot))/4);
    auto* dst=reinterpret_cast<uint8_t*>(words.data());
    std::memcpy(dst,&in.header,sizeof(Header));
    for (U i=0;i<in.header.count;++i) {
      Slot slot{in.signature(i),{}};
      for (U k=0;k<S;++k) slot.box[k]=in.bounds(lists.steps[k].draws.at(i));
      std::memcpy(dst+sizeof(Header)+sizeof(slot)*i,&slot,sizeof(slot));
    }
    if (seed) seed->transfer(words,in.b);
    else audit_support(words,in.header.pos); // independent FRESH1, never read prior support
    in.b.proof_peak=std::max(in.b.proof_peak,capacity(words));
  }
  t::StripBuilder builder(pool);
  t::StripBuffer s;
  t::Overlay image;
  for (U k=0;k<S;++k) {
    builder.build(lists.steps[k],{},s);
    resolve(s,pool,image,in.b);
    h.full(in.header.pos-A,k,lists.steps[k],image);
  }
}

U mask(U packed) {
  return (1u<<((packed>>6)&63))-(1u<<(packed&63));
}
void mark(Bands& rows,U packed,Bill& b) {
  for (U y=(packed>>12)&1023;y<(packed>>22);++y) {
    ++b.probes;
    rows.at(y)|=mask(packed);
  }
}
// Only restrict the work list. Never crop a contour (lateral winding)
// or narrow the permanent support. Partial tiles use the normal sampler.
constexpr U first_row=Y0/4,end_row=(Y1+3)/4;
constexpr U panel_columns=(1u<<((X1+63)/64))-(1u<<(X0/64));
bool reaches_panel(U packed) {
  const U start=(packed>>12)&1023,end=packed>>22;
  return (mask(packed)&panel_columns) && std::max(start,first_row)<std::min(end,end_row);
}
bool hits(const Bands& rows,U packed,Bill& b,bool clip) {
  const U columns=mask(packed);
  U start=(packed>>12)&1023,end=packed>>22;
  if (clip) {
    if (!(columns&panel_columns)) return false;
    start=std::max(start,first_row);
    end=std::min(end,end_row);
  }
  for (U y=start;y<end;++y) {
    ++b.probes;
    if (rows.at(y)&columns) return true;
  }
  return false;
}

// A remains immutable. PATCH1 records just B's changed slots, with an
// exact A key and B header. PATCH2 overlays them on A in place before
// comparing C. Neither patch reads decoded source records or dense B.
struct WrongPredecessor {};
struct Hop {
  Witness file;
  Bill cost{};
  size_t audit=0, changed=0, peak=0;
#ifdef PQ_BEAM_LANES
  pqbeam::Lanes lanes;
#endif
  explicit Hop(bool first):file(first,"hop.bin") {}

  void next(Pixels& proof,const Header& a,Header& b,const Pixels& moved) {
    U n=U(moved.size());
    if (file.write) file.stream.write(reinterpret_cast<const char*>(&n),4);
    else file.stream.read(reinterpret_cast<char*>(&n),4);
    need(file.stream && n<=a.count,"hop count");
    cost.transfers+=4;
    changed+=n;
    constexpr size_t prefix=sizeof(ir::Hash)+sizeof(Header),stride=4+sizeof(Slot);
    Pixels words((prefix+n*stride)/4);
    peak=std::max(peak,capacity(words));
    auto* data=reinterpret_cast<uint8_t*>(words.data());
    auto* base=reinterpret_cast<uint8_t*>(proof.data());
    if (file.write) {
      std::memcpy(data,a.key.bytes.data(),32);
      std::memcpy(data+32,&b,sizeof(b));
    } else {
      file.transfer(words,cost);
      need(!std::memcmp(data,a.key.bytes.data(),32),"wrong A for hop");
      std::memcpy(static_cast<void*>(&b),data+32,sizeof(b));
    }
    need(b.pos==a.pos && b.count==a.count && b.key!=a.key &&
         b.view==a.view && b.tier1==a.tier1,"hop context");
    std::memcpy(base,&b,sizeof(b));
    U last=0;
    for (U v=0;v<n;++v) {
      auto* record=data+prefix+v*stride;
      U id;
      if (file.write) {
        id=moved[v];
        std::memcpy(record,&id,4);
      } else std::memcpy(&id,record,4);
      need(id<a.count && (!v || id>last),"hop slot");
      last=id;
      auto* slot=base+sizeof(Header)+id*sizeof(Slot);
      if (file.write) std::memcpy(record+4,slot,sizeof(Slot));
      else std::memcpy(slot,record+4,sizeof(Slot));
    }
    if (file.write) file.transfer(words,cost);
    audit_support(proof,b.pos);
    audit+=proof.size()*4;
  }

  void finish() {
    file.close(cost);
    std::cout<<"beamHop mode="<<(file.write ? "produce" : "read")
      <<" replaced_slots="<<changed<<" raw_B="<<cost.support_hash+N*4
      <<" file_B="<<cost.transfers<<" record_peak_B="<<peak
      <<" compressed_scratch_peak_B="<<cost.scratch_peak<<" audit_hash_B="<<audit<<'\n';
  }
};

template<class History>
void local(const Input& in,t::ThreadPool& pool,History& h,Witness& witness,
           const char* expected,Bands& both,Hop* hop,size_t* crop_count,bool clip) {
  Bill& b=in.b;
  Pixels proof((sizeof(Header)+in.header.count*sizeof(Slot))/4);
  witness.transfer(proof,b);
  const U f=in.header.pos-A;
  Header before{};
  std::memcpy(static_cast<void*>(&before),proof.data(),sizeof(before));
  if (hop && !hop->file.write) {
    Header a=before;
    need(a.count==in.header.count,"unexpected A size");
    hop->next(proof,a,before,{});
  }
  if (before.key.hex()!=expected) throw WrongPredecessor{};
  need(before.pos==in.header.pos && before.count==in.header.count &&
       before.key!=in.header.key && before.view==in.header.view && before.tier1==in.header.tier1,
       "source, view or track shape mismatch");
  auto* bytes=reinterpret_cast<uint8_t*>(proof.data())+sizeof(Header);
  auto box=[&](U i,U k) {
    U packed;
    std::memcpy(&packed,bytes+i*sizeof(Slot)+offsetof(Slot,box)+4*k,4);
    b.box_reads+=4;
    return packed;
  };
  Pixels moved;
  std::vector<uint8_t> changed(before.count);
  for (U i=0;i<before.count;++i) {
    const auto current=in.signature(i);
    if (std::memcmp(current.bytes.data(),bytes+i*sizeof(Slot),32)) {
      moved.push_back(i);
      changed[i]=1;
      if (hop && hop->file.write) std::memcpy(bytes+i*sizeof(Slot),current.bytes.data(),32);
    }
  }
  need(moved.size()<before.count,"not a local revision");
  b.changed+=moved.size();

  // One common set of sites across the exposure, never a class or
  // final-pixel decision. Include every old and new moving footprint.
  std::array<t::OverlayLists,S> mobile;
  std::vector<uint8_t> keep(clip ? S*moved.size() : 0);
  Bands prior{},after{};
  for (U k=0;k<S;++k) {
    in.expand(k,moved,mobile[k]);
    b.moved+=moved.size();
    for (U v=0;v<moved.size();++v) {
      mark(prior,box(moved[v],k),b);
      const U packed=in.bounds(mobile[k].steps.front().draws.at(v));
      mark(after,packed,b);
      // A current moved box participates in the union by construction.
      // Its intersection with that union in the panel is just box ∩ panel.
      if (clip) keep[k*moved.size()+v]=reaches_panel(packed);
      // Each old box was marked before the update. Overlap lookup
      // below reads only unchanged slots.
      if (hop && hop->file.write)
        std::memcpy(bytes+moved[v]*sizeof(Slot)+offsetof(Slot,box)+4*k,&packed,4);
    }
  }
  if (hop && hop->file.write) {
    Header next=in.header;
    hop->next(proof,before,next,moved);
  }
  if (crop_count) *crop_count=crop_area(in.header.pos,prior,after);
  Pixels dirty;
  U bands=0,full_rows=0,full_tiles=0;
  // Retain the unmodified union for the address audit. Reuse the old
  // mask storage after charging both old and new marks on each row.
  Bands& work=prior;
  for (U y=0;y<ny;++y) {
    both[y]=prior[y]|after[y];
    b.prior+=std::popcount(prior[y]);
    b.current+=std::popcount(after[y]);
    b.departure+=std::popcount(prior[y]&~after[y]);
    b.arrival+=std::popcount(after[y]&~prior[y]);
    full_rows+=both[y]!=0;
    full_tiles+=std::popcount(both[y]);
    work[y]=both[y];
    if (clip) work[y]=(y>=first_row && y<end_row) ? both[y]&panel_columns : 0;
    bands+=work[y]!=0;
    for (U bits=work[y];bits;bits&=bits-1) {
      const U x=std::countr_zero(bits);
      dirty.push_back(y*nx+x);
    }
  }
  need(full_rows<ny && full_tiles<=nx*ny/2,"unbounded revision");
  b.rows+=full_rows;
  b.tiles+=full_tiles;
  b.work_rows+=bands;
  b.work_tiles+=dirty.size();
  b.proof_peak=std::max(b.proof_peak,capacity(proof)+capacity(moved)+capacity(changed)+
                        capacity(dirty)+capacity(keep)+2*sizeof(Bands));
  std::cout<<"footprint position="<<before.pos<<" changed_ordinals="<<moved.size()
           <<" union_rows="<<full_rows<<" union_tiles="<<full_tiles
           <<" work_rows="<<bands<<" work_tiles="<<dirty.size()<<'\n';
  if (dirty.empty()) { h.empty(f); return; }


  t::Overlay image;
  l::LocalRows assembler(pool);
  for (U k=0;k<S;++k) {
    Pixels still;
    for (U i=0;i<before.count;++i)
      if (!changed[i] && hits(work,box(i,k),b,clip)) still.push_back(i);
    b.overlaps+=still.size();
    t::OverlayLists stationary;
    in.expand(k,still,stationary);
    t::DisplayList selected;
    selected.width=W; selected.height=H;
    selected.draws.reserve(moved.size()+still.size());
    size_t a=0,d=0;
    while (a<moved.size() || d<still.size()) {
      if (d==still.size() || (a<moved.size() && moved[a]<still[d])) {
        if (!clip || keep[k*moved.size()+a])
          selected.draws.push_back(mobile[k].steps.front().draws.at(a));
        else ++b.skipped_mobile;
        ++a;
      } else selected.draws.push_back(stationary.steps.front().draws.at(d++));
    }
    l::Rows cost;
    const auto patch=assembler.assemble(selected,dirty,cost);
    need(cost.strips==bands && cost.grid==dirty.size(),"swept outside damage");
    b.workspace=std::max(b.workspace,assembler.workspace()+cost.temp+
                         capacity(selected.draws)+capacity(still));
    b.swept+=cost.strips;
    b.clears+=cost.clears;
    b.bucketed+=cost.total_sweeps;
    b.visits+=cost.sweeps;
    b.emitted+=cost.emitted;
    b.emitted_B+=cost.emitted_bytes;
    b.merge+=selected.draws.size()*sizeof(t::Draw);
#ifdef PQ_BEAM_LANES
    if (hop) {
      charge(patch,b);
      b.sites+=hop->lanes.add(h,f,k,selected,dirty,patch,assembler);
      continue;
    }
#endif
    resolve(patch,pool,image,b);
    need(image.width==64 && image.entity.size()==dirty.size()*area,"packed overlay");
    // Synchronous borrow: both path owners and all original flattened
    // segments are live. LocalRows may recycle these on its next call.
    h.local(f,k,selected,dirty,image,assembler);
  }
}

// Check every ordered address, independently of History's tile index.
// Selection uses no record predicates, donor or fresh output.
template<class Sites>
void verify_sites(const Sites& sites,const Bands* rows,bool crop) {
  if (crop) {
    size_t i=0;
    for (int x=X0;x<X1;++x) for (int y=Y0;y<Y1;++y) {
      if (rows && !((*rows)[y/4]&(1u<<(x/64)))) continue;
      need(i<sites.size() && sites[i].x==x && sites[i].y==y,"window address or order");
      ++i;
    }
    need(i==sites.size(),"window address count");
    return;
  }
  U seed=15485863;
  std::vector<std::pair<int,int>> keys;
  for (U p=0;p<W*H;p+=128) {
    seed=1664525u*seed+1013904223u;
    const U q=p+(seed>>25),x=q%W,y=q/W;
    if (!rows || ((*rows)[y/4]&(1u<<(x/64)))) keys.emplace_back(x,y);
  }
  std::sort(keys.begin(),keys.end());
  need(keys.size()==sites.size(),"address count");
  for (size_t i=0;i<sites.size();++i)
    need(sites[i].x==keys[i].first && sites[i].y==keys[i].second,"address order");
}

void trial(const std::string& mode,eval::SceneEvaluator& eval,char** keys,bool crop,bool clip,bool stream) {
  const bool cold=mode=="COLD",chain=mode=="PATCH1" || mode=="PATCH2";
  const bool patch=chain || mode=="PATCH";
  need(!clip || (crop && chain),"clip requires a window patch");
  need(!stream || clip,"stream requires a clipped window patch");
  need(cold || patch || mode=="FRESH" || mode=="FRESH1" || mode=="FRESH2","mode");
  const auto* dir=std::getenv("PLD_CUT_EXPORT");
  need(dir && *dir,"missing PLD_CUT_EXPORT");
  const auto path=std::filesystem::path(dir)/mode;
  need(!std::filesystem::exists(path),"output exists");
  Bill b;
  t::ThreadPool pool(1);
  using Grid=pqbeam::History::Grid;
  std::unique_ptr<pqbeam::History> h;
  std::unique_ptr<pqbeam::StreamHistory> tapes;
  if (stream) tapes=std::make_unique<pqbeam::StreamHistory>(Grid::Window,path.c_str());
  else h=std::make_unique<pqbeam::History>(crop ? Grid::Window : Grid::Strata);
  if (crop) std::cout<<"beamGrid window x="<<X0<<':'<<X1<<" y="<<Y0<<':'<<Y1
                     <<" order=x,y sites="<<(X1-X0)*(Y1-Y0)<<'\n';
  std::array<size_t,N> count{};
  std::array<Bands,N> damage{};
  auto audit=[&](U j,const auto& sites) {
    verify_sites(sites,&damage[j],crop);
    if (crop) need(count[j]==sites.size(),"intersection area differs from packet");
    b.sites_sent+=sites.size();
    std::cout<<"beamPatch frame="<<A+j<<" candidates="<<sites.size()<<'\n';
  };
  std::unique_ptr<Witness> witness;
  if (cold || patch) witness=std::make_unique<Witness>(cold);
  std::unique_ptr<Hop> hop;
  if (chain) hop=std::make_unique<Hop>(mode=="PATCH1");
  for (U j=0;j<N;++j) {
    const U pos=A+j;
    ir::Diagnostics diag;
    const auto bytes=eval.snapshot(pos,S,diag);
    need(bytes && !diag.has_errors() && !ir::validate_snapshot(*bytes,S).has_errors(),"snapshot");
    b.snapshots+=bytes->size();
    const auto& snap=*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes->data());
    const auto sections=ir::section_hashes(snap);
    const auto key=ir::frame_key(sections);
    need(key.hex()==keys[j],"SDK order/key");
    auto any=[](const auto* v){return v && v->size();};
    need(!any(snap.tier1()->draws()) && !any(snap.tier1()->cards()) &&
         snap.overlay()->steps() && snap.overlay()->steps()->size()==S,"not eight overlay poses");
    U n=0;
    for (const auto* step:*snap.overlay()->steps()) {
      need(step && any(step->draws()),"empty step");
      if (!n) n=step->draws()->size();
      need(n<=t::kMaxPaints && n==step->draws()->size(),"pose ordinal count");
    }
    Input in{snap,{pos,n,key,sections.view,sections.tier1},[&](const schema::Hash256& h) {
      ir::Hash hash;
      std::memcpy(hash.bytes.data(),h.bytes()->data(),32);
      auto data=eval.resource(hash).value();
      b.fetch+=data.size();
      return data;
    },b};
    std::cout<<"beamPosition="<<pos<<" mode="<<mode<<" key="<<key.hex()<<'\n';
    if (patch) {
      auto emit=[&](auto& history) {
        local(in,pool,history,*witness,keys[N+j],damage[j],hop.get(),crop ? &count[j] : nullptr,clip);
      };
      if (tapes) {
        emit(*tapes);
        // Borrow the current exposure's xy only; no materialised Site
        // arrays or replay of stock lanes or transmission for this check.
        audit(j,tapes->addresses(j));
      } else emit(*h);
    } else dense(in,pool,*h,witness.get(),mode=="FRESH1");
  }
  if (witness) witness->close(b);
  if (hop) hop->finish();
  if (patch) {
    const auto* rows=h ? &h->sparse() : nullptr;
    if (rows) for (U j=0;j<N;++j) audit(j,(*rows)[j]);
    size_t expected=S*b.work_tiles*area;
#ifdef PQ_BEAM_LANES
    if (hop) {
      hop->lanes.report();
      expected=S*b.sites_sent;
      need(b.resolve_peak==0,"unexpected float plane");
    }
#endif
    need(b.headers==S*b.work_tiles && b.swept==S*b.work_rows && b.sites==expected &&
         b.changed && b.departure && b.arrival && b.sites_sent>0,"missing union repair");
    if (tapes) tapes->finish();
    else pqbeam::patch(path.c_str(),*rows);
  } else {
    const auto& all=h->complete();
    verify_sites(all,nullptr,crop);
    b.sites_sent=N*all.size();
    pqbeam::save(path.c_str(),A,all);
  }
  struct rusage ru{};
  need(!getrusage(RUSAGE_SELF,&ru),"usage");
  std::cout<<"beamDamage mode="<<mode<<" snapshot_B="<<b.snapshots<<" canonical_draw_hashes="<<b.hashes
    <<" ordinal_hash_input_B="<<b.hash_inputs<<" support_hash_B="<<b.support_hash
    <<" support_file_B="<<b.transfers<<" old_boxes_read_B="<<b.box_reads
    <<" bound_input_points="<<b.points<<" row_probes="<<b.probes
    <<" changed_ordinals="<<b.changed<<" moved_draws="<<b.moved<<" overlaps="<<b.overlaps
    <<" resource_fetch_B="<<b.fetch<<" gathered_snapshot_B="<<b.gathered<<" merge_B="<<b.merge
    <<" expanded_draws="<<b.draws<<" strokes="<<b.strokes<<" expanded_B="<<b.expanded
    <<" old_tiles="<<b.prior<<" new_tiles="<<b.current<<" old_only="<<b.departure
    <<" new_only="<<b.arrival<<" union_tiles="<<b.tiles<<" union_rows="<<b.rows
    <<" clipped="<<int(clip)<<" work_tiles="<<b.work_tiles<<" work_rows="<<b.work_rows
    <<" skipped_mobile="<<b.skipped_mobile<<" streamed="<<int(stream)
    <<" processed_rows="<<(patch ? b.swept : N*S*ny)
    <<" selected_bucketed_draw_rows="<<b.bucketed<<" selected_swept_draw_rows="<<b.visits
    <<" emitted_commands="<<b.emitted<<" emitted_cmd_data_B="<<b.emitted_B
    <<" segments="<<b.segments<<" output_headers="<<b.headers<<" empty_replacements="<<b.clears
    <<" output_commands="<<b.commands<<" output_strip_B="<<b.strips<<" stock_pixel_poses="<<b.sites
    <<" announced_site_poses="<<b.sites_sent*S<<" stream_B="<<std::filesystem::file_size(path)
    <<" rows_workspace_B="<<b.workspace<<" strip_peak_B="<<b.patch_peak
    <<" resolve_peak_B="<<b.resolve_peak<<" proof_peak_B="<<b.proof_peak
    <<" support_scratch_peak_B="<<b.scratch_peak<<" process_peak_KiB="<<ru.ru_maxrss<<'\n';
  std::cout<<"PASS "<<mode<<'\n';
}
} // namespace

int main(int argc,char** argv) try {
  const bool crop=argc>1 && std::string_view(argv[1])=="--crop";
  if (crop) { --argc; ++argv; }
  const bool clip=crop && argc>1 && std::string_view(argv[1])=="--clip";
  if (clip) { --argc; ++argv; }
  const bool stream=clip && argc>1 && std::string_view(argv[1])=="--stream";
  if (stream) { --argc; ++argv; }
  if (argc==2 && std::string_view(argv[1])=="controls") {
    pqbeam::historyControls();
    std::cout<<"PASS historyControls\n";
    if (crop) {
      pqbeam::windowControls();
      std::cout<<"PASS windowControls\n";
    }
    if (stream) {
      pqbeam::streamControls();
      std::cout<<"PASS streamControls\n";
    }
#ifdef PQ_BEAM_LANES
    pqbeam::laneControls();
    std::cout<<"PASS laneControls\n";
#endif
    return 0;
  }
  need(argc>1 && argc==int(4+N+(std::string_view(argv[1]).starts_with("PATCH") ? N : 0)),
       "mode package hash keys [source keys]");
  std::string error;
  auto bytes=palladion::ir::read_file(argv[2],error);
  if (!bytes) throw std::runtime_error(error);
  palladion::ir::Diagnostics diag;
  auto pkg=palladion::ir::parse_container(*bytes,palladion::ir::Verify::Full,diag);
  need(pkg && pkg->built() && pkg->package_hash.hex()==argv[3],"wrong package");
  auto eval=palladion::eval::SceneEvaluator::create(*pkg,diag);
  need(eval && eval->duration()==360 && eval->grid().num()==60*eval->grid().den(),"wrong clock");
  trial(argv[1],*eval,argv+4,crop,clip,stream);
  return 0;
} catch (const WrongPredecessor&) {
  std::cout<<"REFUSED wrong predecessor\n";
  return 3;
} catch (const std::exception& e) {
  std::cerr<<"beam_revision: "<<e.what()<<'\n';
  return 1;
}
