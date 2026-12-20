// Private lift revision. Matched codec, wire and shutter Run from
// 9ae1fb3f4:cpp/media/tests/delivery/ink_regions.cpp. No production sink.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cerrno>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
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
#include <unistd.h>
#include <utility>
#include <vector>
#include <zstd.h>

#include "palladion/eval/scene.h"
#include "palladion/ir/keys.h"
#include "palladion/ir/snapshot.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "cpp/render/regions/tests/no_view_fold.h"
#include "geometry_local.h"

namespace {
using namespace palladion;
namespace t = render::tier0;
namespace f = no_view_fold;
namespace l = t::lift;
using U = uint32_t;
using Pixels = std::vector<U>;
constexpr U W=1920, H=1080, X=128, Y=120, NX=W/X, NY=H/Y, T=NX*NY;
constexpr U A=198, N=4, S=8, tile=X*Y, full=W*H;
static_assert(W%X==0 && H%Y==0 && T==135 && std::endian::native==std::endian::little);

void need(bool ok, const char* why) { if (!ok) throw std::runtime_error(why); }
size_t z(size_t n) { need(!ZSTD_isError(n), ZSTD_getErrorName(n)); return n; }

// Fixed-size wire, no in-memory dictionary omitted from the bill.
// The high offset bit selects the append-only patch file.
constexpr U patchBit=1u<<31;
struct Block { U offset, size; };
struct Frame {
  U position;
  ir::Hash key, proof;
  std::array<uint8_t,T+1> support;
  std::array<Block,T> blocks;
};
struct Index {
  U magic, version, width, height, tw, th, first, count;
  std::array<Frame,N> frames;
};
constexpr U magic=0x3154464c;
static_assert(sizeof(Index)==32+N*(4+64+136+8*T) && std::is_trivially_copyable_v<Index>);

Index read_index(const char* name, U version) {
  std::ifstream in(name,std::ios::binary);
  Index idx{};
  in.read(reinterpret_cast<char*>(&idx),sizeof(idx));
  need(in && in.peek()==EOF && idx.magic==magic && idx.version==version && idx.width==W &&
       idx.height==H && idx.tw==X && idx.th==Y && idx.first==A && idx.count==N, "bad index");
  for (U j=0;j<N;++j) need(idx.frames[j].position==A+j,"wrong frame order");
  return idx;
}

// Buffered seek/read can pull the following (even obsolete) packets.
// Exact extents here count successful pread bytes, not physical I/O.
struct Reader {
  int fd=-1;
  explicit Reader(const char* path) {
    if (path) {
      fd=::open(path,O_RDONLY);
      need(fd>=0,"open payload");
    }
  }
  Reader(const Reader&)=delete;
  ~Reader() { if (fd>=0) ::close(fd); }
};

struct Codec {
  std::unique_ptr<ZSTD_CCtx,decltype(&ZSTD_freeCCtx)> enc{ZSTD_createCCtx(),ZSTD_freeCCtx};
  std::unique_ptr<ZSTD_DCtx,decltype(&ZSTD_freeDCtx)> dec{ZSTD_createDCtx(),ZSTD_freeDCtx};
  std::vector<uint8_t> scratch;
  uint64_t inputs=0, calls=0, payload=0, reads=0, decoded=0, decodes=0;
  size_t peak=0;

  Block put(std::ofstream& out, std::span<const U> words) {
    const size_t bytes=words.size_bytes();
    scratch.resize(ZSTD_compressBound(bytes));
    z(ZSTD_CCtx_reset(enc.get(), ZSTD_reset_session_and_parameters));
    z(ZSTD_CCtx_setParameter(enc.get(), ZSTD_c_compressionLevel,1));
    z(ZSTD_CCtx_setParameter(enc.get(), ZSTD_c_contentSizeFlag,1));
    z(ZSTD_CCtx_setParameter(enc.get(), ZSTD_c_checksumFlag,1));
    size_t n=z(ZSTD_compress2(enc.get(),scratch.data(),scratch.size(),words.data(),bytes));
    need(payload+n<patchBit && n,"pack too large");
    Block block{U(payload),U(n)};
    out.write(reinterpret_cast<char*>(scratch.data()),n);
    need(bool(out),"payload write");
    inputs+=bytes; ++calls; payload+=n;
    peak=std::max(peak,ZSTD_sizeof_CCtx(enc.get()));
    return block;
  }

  void get(const Reader& in, Block b, std::span<U> words) {
    need(b.size && b.size<=ZSTD_compressBound(words.size_bytes()),"record size");
    scratch.resize(b.size);
    for (size_t i=0;i<b.size;) {
      auto n=::pread(in.fd,scratch.data()+i,b.size-i,(b.offset & ~patchBit)+i);
      if (n<0 && errno==EINTR) continue;
      need(n>0,"short backing");
      i+=size_t(n);
    }
    need(z(ZSTD_findFrameCompressedSize(scratch.data(),b.size))==b.size &&
         ZSTD_getFrameContentSize(scratch.data(),b.size)==words.size_bytes(),"not one complete record");
    need(z(ZSTD_decompressDCtx(dec.get(),words.data(),words.size_bytes(),scratch.data(),b.size))
         ==words.size_bytes(),"decode size");
    reads+=b.size; decoded+=words.size_bytes(); ++decodes;
    peak=std::max(peak,ZSTD_sizeof_DCtx(dec.get()));
  }
};

struct Run {
  f::Raw raw{};
  f::RGB linear{};
  U start=0;
  void add(const t::Overlay& o, U p, U k, const f::RGB& bg) {
    f::Raw next{};
    for (U c=0;c<4;++c) {
      next[c]=std::bit_cast<uint16_t>(_Float16(o.rgba[4*p+c]));
      next[c+4]=std::bit_cast<uint16_t>(_Float16(o.alpha_at[4*p+c]));
    }
    if (k && raw!=next) {
      f::detail::emit(linear,raw,float(k-start),bg);
      start=k;
    }
    raw=next;
  }
};
static_assert(sizeof(Run)==32);
float upload(double v) {
  const double a=std::abs(v), d=a<=.04045 ? a/12.92 : std::pow((a+.055)/1.055,2.4);
  return float(_Float16(float(std::copysign(std::min(d,65504.0),v))));
}

template<class V> size_t capacity(const V& v) { return v.capacity()*sizeof(v.front()); }

size_t strip_capacity(const t::StripBuffer& s) {
  return capacity(s.tiles)+capacity(s.commands)+capacity(s.data)+capacity(s.simple)+
         capacity(s.complex)+capacity(s.paints)+capacity(s.positions);
}


constexpr U nx=W/64, ny=H/4, area=64*4;
constexpr l::Box screen{0,0,int(nx),int(ny)};
using Bands=std::array<U,ny>;
using Negative=std::array<Bands,N>;
static_assert(nx<32 && ny<1024 && X%64==0 && Y%4==0);

// One digest per *ordinal across the shutter*, not per neighboring group.
// Store all S bounds separately for gathering current overlaps. Fixed 64 B
// plus a per-exposure identity and a 12 B compressed extent descriptor.
struct Slot { ir::Hash hash; std::array<U,S> box; };
struct Header { U pos, count; ir::Hash key, view, tier1; };
struct Extent { Block block; U words; };
using Directory=std::array<Extent,N>;
struct Whole {
  U magic, version, width, height, first, count;
  struct Item { U pos; ir::Hash key; Block block; };
  std::array<Item,N> frames;
};
static_assert(sizeof(Slot)==64 && sizeof(Header)==104 && sizeof(Directory)==48 && sizeof(Whole)==200);
static_assert(std::is_trivially_copyable_v<Slot> && std::is_trivially_copyable_v<Header>);

template<class T> void save(const std::string& name, const T& v) {
  std::ofstream out(name,std::ios::binary);
  out.write(reinterpret_cast<const char*>(&v),sizeof(v));
  out.close();
  need(bool(out),"directory close");
}
template<class T> T load(const std::string& name) {
  T v{};
  std::ifstream in(name,std::ios::binary);
  in.read(reinterpret_cast<char*>(&v),sizeof(v));
  need(in && in.peek()==EOF,"directory length");
  return v;
}
ir::Hash digest(const Pixels& v) {
  return ir::blake3({reinterpret_cast<const uint8_t*>(v.data()),v.size()*4});
}

struct Bill {
  size_t snapshots=0, hashes=0, hash_inputs=0, support_hash=0, box_reads=0, points=0, probes=0;
  size_t changed=0, moved=0, overlaps=0, fetch=0, gathered=0, draws=0, strokes=0, expanded=0;
  size_t prior=0, current=0, departure=0, arrival=0, tiles=0, rows=0, swept=0;
  size_t segments=0, headers=0, clears=0, bucketed=0, visits=0, emitted=0, emitted_B=0;
  size_t commands=0, strips=0, sites=0, gather=0, scatter=0, rejoin=0;
  size_t workspace=0, patch_peak=0, resolve_peak=0, proof_peak=0, wrong=0;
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
    const auto q=l::bounds(d,screen,64);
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

struct Fold {
  std::vector<Run> runs;
  t::Overlay overlay;
  f::RGB bg;
  t::ThreadPool& pool;
  Bill& b;
  Fold(size_t n,const Input& in,t::ThreadPool& workers):runs(n),pool(workers),b(in.b) {
    const auto& c=*in.snap.view()->background();
    bg={upload(c.x()),upload(c.y()),upload(c.z())};
  }
  void add(const t::StripBuffer& s,U k) {
    need(!s.stats.gap_violations && s.wide_w==64,"bad strips");
    b.segments+=s.stats.segments;
    b.headers+=s.tiles.size()/4;
    b.commands+=s.commands.size()/2;
    b.strips+=4*(s.tiles.size()+s.commands.size()+s.data.size()+s.simple.size()+s.complex.size())+
              s.paints.size()*sizeof(t::Paint);
    b.patch_peak=std::max(b.patch_peak,strip_capacity(s));
    t::resolve(s,pool,overlay);
    need(overlay.entity.size()==runs.size(),"resolve extent");
    b.resolve_peak=std::max(b.resolve_peak,capacity(runs)+capacity(overlay.rgba)+
                            capacity(overlay.alpha_at)+capacity(overlay.entity));
    b.sites+=runs.size();
    for (U p=0;p<runs.size();++p) runs[p].add(overlay,p,k,bg);
  }
  Pixels finish() {
    Pixels rgba(runs.size());
    f::Traffic stats;
    for (U p=0;p<runs.size();++p) {
      auto& r=runs[p];
      f::detail::emit(r.linear,r.raw,float(S-r.start),bg);
      rgba[p]=f::detail::picture(r.linear,0,stats,p).rgba;
    }
    return rgba;
  }
};

Pixels dense(const Input& in,t::ThreadPool& pool,Pixels* support=nullptr) {
  t::OverlayLists lists;
  t::overlay_lists(in.snap,W,H,in.fetch,t::kFlattenTolerance,lists);
  need(lists.steps.size()==S,"dense poses");
  in.charge(lists);
  for (U k=0;k<S;++k)
    for (U i=0;i<in.header.count;++i) in.b.strokes+=in.draw(k,i).stroke()!=nullptr;
  if (support) {
    support->resize((sizeof(Header)+in.header.count*sizeof(Slot))/4);
    auto* dst=reinterpret_cast<uint8_t*>(support->data());
    std::memcpy(dst,&in.header,sizeof(Header));
    for (U i=0;i<in.header.count;++i) {
      Slot slot{in.signature(i),{}};
      for (U k=0;k<S;++k) slot.box[k]=in.bounds(lists.steps[k].draws.at(i));
      std::memcpy(dst+sizeof(Header)+sizeof(slot)*i,&slot,sizeof(slot));
    }
    in.b.proof_peak=std::max(in.b.proof_peak,capacity(*support));
  }
  t::StripBuilder builder(pool);
  t::StripBuffer s;
  Fold fold(full,in,pool);
  for (U k=0;k<S;++k) {
    builder.build(lists.steps[k],{},s);
    fold.add(s,k);
  }
  return fold.finish();
}

U region(U x,U y) { return y/Y*NX+x/X; }
U pixel(U id,U row) { return (id/NX*Y+row)*W+id%NX*X; }
U mask(U packed) {
  return (1u<<((packed>>6)&63))-(1u<<(packed&63));
}
void mark(Bands& rows,U packed,Bill& b) {
  for (U y=(packed>>12)&1023;y<(packed>>22);++y) {
    ++b.probes;
    rows.at(y)|=mask(packed);
  }
}
bool hits(const Bands& rows,U packed,Bill& b) {
  const U columns=mask(packed);
  for (U y=(packed>>12)&1023;y<(packed>>22);++y) {
    ++b.probes;
    if (rows.at(y)&columns) return true;
  }
  return false;
}

Pixels revise(const Input& in,t::ThreadPool& pool,Frame& entry,const Pixels& proof,
              const Reader& old,Codec& codec,Bands& omitted) {
  Bill& b=in.b;
  Header before{};
  need(std::ranges::none_of(entry.support,[](auto bit){return bit!=0;}) &&
       proof.size()*4==sizeof(Header)+in.header.count*sizeof(Slot) && digest(proof)==entry.proof,
       "bad support commitment");
  b.support_hash+=proof.size()*4;
  std::memcpy(static_cast<void*>(&before),proof.data(),sizeof(before));
  need(before.pos==in.header.pos && before.count==in.header.count && before.key==entry.key &&
       before.key!=in.header.key && before.view==in.header.view && before.tier1==in.header.tier1,
       "source, view or track shape mismatch");
  const auto* bytes=reinterpret_cast<const uint8_t*>(proof.data())+sizeof(Header);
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
    }
  }
  need(!moved.empty() && moved.size()<before.count,"not a local revision");
  b.changed+=moved.size();

  // Do not fold each pose's patch independently: the donor is already
  // shutter-averaged. Establish one common domain before choosing overlaps.
  std::array<t::OverlayLists,S> mobile;
  Bands prior{},after{},both{};
  for (U k=0;k<S;++k) {
    in.expand(k,moved,mobile[k]);
    b.moved+=moved.size();
    for (U v=0;v<moved.size();++v) {
      mark(prior,box(moved[v],k),b);
      mark(after,in.bounds(mobile[k].steps.front().draws.at(v)),b);
    }
  }
  Pixels dirty;
  U bands=0;
  for (U y=0;y<ny;++y) {
    both[y]=prior[y]|after[y];
    omitted[y]=prior[y]&~after[y];
    b.prior+=std::popcount(prior[y]);
    b.current+=std::popcount(after[y]);
    b.departure+=std::popcount(omitted[y]);
    b.arrival+=std::popcount(after[y]&~prior[y]);
    bands+=both[y]!=0;
    for (U bits=both[y];bits;bits&=bits-1) {
      const U x=std::countr_zero(bits);
      dirty.push_back(y*nx+x);
      entry.support.at(region(x*64,y*4))=1;
    }
  }
  need(bands && bands<ny && dirty.size()<=nx*ny/2,"unbounded revision");
  b.rows+=bands;
  b.tiles+=dirty.size();
  b.proof_peak=std::max(b.proof_peak,capacity(proof)+capacity(moved)+capacity(changed)+
                        capacity(dirty)+3*sizeof(Bands));
  std::cout<<"footprint position="<<before.pos<<" changed_ordinals="<<moved.size()
           <<" union_rows="<<bands<<" union_tiles="<<dirty.size()<<'\n';

  Fold fold(dirty.size()*area,in,pool);
  l::LocalRows assembler(pool);
  for (U k=0;k<S;++k) {
    Pixels still;
    for (U i=0;i<before.count;++i)
      if (!changed[i] && hits(both,box(i,k),b)) still.push_back(i);
    b.overlaps+=still.size();
    t::OverlayLists stationary;
    in.expand(k,still,stationary);
    t::DisplayList selected;
    selected.width=W; selected.height=H;
    selected.draws.reserve(moved.size()+still.size());
    size_t a=0,d=0;
    while (a<moved.size() || d<still.size()) {
      if (d==still.size() || (a<moved.size() && moved[a]<still[d]))
        selected.draws.push_back(mobile[k].steps.front().draws.at(a++));
      else selected.draws.push_back(stationary.steps.front().draws.at(d++));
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
    fold.add(patch,k);
  }
  const auto patch=fold.finish();
  std::array<U,T> base{};
  U n=0;
  for (U id=0;id<T;++id) if (entry.support[id]) { base[id]=n; n+=tile; }
  need(n && n<full,"no region saving");
  Pixels out(n);
  for (U id=0;id<T;++id) if (entry.support[id]) {
    need(!(entry.blocks[id].offset&patchBit),"not an original donor");
    codec.get(old,entry.blocks[id],std::span<U>(out).subspan(base[id],tile));
  }
  for (U i=0;i<dirty.size();++i) {
    const U x=dirty[i]%nx*64, y=dirty[i]/nx*4;
    const U dest=base[region(x,y)]+y%Y*X+x%X;
    for (U r=0;r<4;++r)
      std::memcpy(out.data()+dest+r*X,patch.data()+i*area+r*64,64*4);
  }
  b.scatter+=patch.size()*4;
  entry.key=in.header.key;
  return out;
}

void report(std::string_view mode,const Bill& b,const Codec& c,const Codec& meta,
            size_t reads,size_t writes,size_t obsolete) {
  struct rusage ru{};
  need(!getrusage(RUSAGE_SELF,&ru),"usage");
  std::cout<<"TOTAL mode="<<mode<<" snapshot_B="<<b.snapshots<<" canonical_draw_hashes="<<b.hashes
    <<" ordinal_hash_input_B="<<b.hash_inputs<<" support_hash_B="<<b.support_hash
    <<" old_boxes_read_B="<<b.box_reads<<" bound_input_points="<<b.points<<" row_probes="<<b.probes
    <<" changed_ordinals="<<b.changed<<" moved_draws="<<b.moved<<" overlaps="<<b.overlaps
    <<" resource_fetch_B="<<b.fetch<<" gathered_snapshot_B="<<b.gathered
    <<" expanded_draws="<<b.draws<<" strokes="<<b.strokes<<" expanded_B="<<b.expanded
    <<" old_tiles="<<b.prior<<" new_tiles="<<b.current<<" old_only="<<b.departure
    <<" new_only="<<b.arrival<<" union_tiles="<<b.tiles<<" union_rows="<<b.rows
    <<" swept_rows="<<b.swept<<" dense_possible_rows="<<N*S*ny
    <<" bucketed_draw_rows="<<b.bucketed<<" swept_draw_rows="<<b.visits
    <<" emitted_commands="<<b.emitted<<" emitted_cmd_data_B="<<b.emitted_B
    <<" segments="<<b.segments<<" output_headers="<<b.headers<<" empty_replacements="<<b.clears
    <<" output_commands="<<b.commands<<" output_strip_B="<<b.strips<<" resolved_sites="<<b.sites
    <<" gather_B="<<b.gather<<" scatter_B="<<b.scatter<<" rejoin_B="<<b.rejoin
    <<" colour_calls="<<c.calls<<" input_B="<<c.inputs<<" payload_B="<<c.payload
    <<" colour_decodes="<<c.decodes<<" colour_read_B="<<c.reads<<" decode_B="<<c.decoded
    <<" support_calls="<<meta.calls<<" support_input_B="<<meta.inputs<<" support_payload_B="<<meta.payload
    <<" support_decodes="<<meta.decodes<<" support_read_B="<<meta.reads<<" support_decode_B="<<meta.decoded
    <<" read_B="<<reads<<" written_B="<<writes<<" obsolete_B="<<obsolete
    <<" rows_workspace_B="<<b.workspace<<" strip_peak_B="<<b.patch_peak
    <<" fold_peak_B="<<b.resolve_peak<<" proof_peak_B="<<b.proof_peak
    <<" codec_capacity_B="<<c.peak+meta.peak<<" scratch_B="<<capacity(c.scratch)+capacity(meta.scratch)
    <<" new_only_wrong_pixels="<<b.wrong<<" process_peak_KiB="<<ru.ru_maxrss<<'\n';
}

// With the correct rejoin already proved, simulate a new-box-only writer
// by restoring exactly the omitted old-only 64x4 tiles. Never omit an
// entire storage region because part of it also overlaps the new location.
void negative(U j,const Bands& omitted,const Frame& prior,const Frame& revised,
              const Reader& old,Codec& reject,Pixels& joined,const Pixels& fresh,Bill& b) {
  Pixels donor(tile);
  for (U id=0;id<T;++id) {
    bool loaded=false;
    const U x0=id%NX*(X/64), y0=id/NX*(Y/4);
    for (U row=0;row<Y/4;++row) for (U col=0;col<X/64;++col) {
      if (!(omitted[y0+row]&(1u<<(x0+col)))) continue;
      need(revised.support[id],"omission outside patch");
      if (!loaded) {
        reject.get(old,prior.blocks[id],donor);
        loaded=true;
      }
      for (U r=0;r<4;++r) {
        const U y=row*4+r;
        std::memcpy(joined.data()+pixel(id,y)+col*64,donor.data()+y*X+col*64,64*4);
      }
    }
  }
  for (U p=0;p<full;++p) if (joined[p]!=fresh[p]) {
    if (!b.wrong) std::cout<<"REFUSED new-only position="<<A+j<<" x="<<p%W<<" y="<<p/W
                           <<" stale="<<joined[p]<<" fresh="<<fresh[p]<<'\n';
    ++b.wrong;
  }
}

void trial(std::string mode,eval::SceneEvaluator& eval,char** keys) {
  const bool cold=mode=="cold",repair=mode=="repair",check=!cold && !repair;
  const bool edit=repair || mode=="check-edit";
  need(!check || edit || mode=="check-original","mode");
  const std::string prefix=edit ? "edit" : "old";
  const std::string payload=prefix+".tiles", index=prefix+".idx", file=prefix+".whole";
  Index idx=cold ? Index{magic,0,W,H,X,Y,A,N,{}} : read_index((repair ? "old.idx" : index.c_str()),!repair && edit);
  idx.version=edit;
  Directory dir{};
  if (repair) dir=load<Directory>("old.directory");
  Negative omitted{};
  Index prior{};
  if (check && edit) {
    prior=read_index("old.idx",0);
    omitted=load<Negative>("omitted.test");
  }
  Whole whole{magic,U(edit),W,H,A,N,{}};
  std::array<ir::Hash,N> truth{};
  Reader old(cold ? nullptr : "old.tiles"), witness(repair ? "old.support" : nullptr);
  Reader delta(check && edit ? "edit.tiles" : nullptr);
  std::ofstream blob(check ? file : payload,std::ios::binary);
  std::ofstream support;
  if (cold) support.open("old.support",std::ios::binary);
  Codec colour, meta, control, reject;
  need(colour.enc && colour.dec && meta.enc && meta.dec && control.enc && control.dec && reject.dec,
       "codec setup");
  Bill b;
  size_t obsolete=0, inherited=0, replaced=0;
  t::ThreadPool pool(1);
  for (U j=0;j<N;++j) {
    const U pos=A+j;
    Frame& item=idx.frames[j];
    ir::Diagnostics diag;
    const auto bytes=eval.snapshot(pos,S,diag);
    need(bytes && !diag.has_errors() && !ir::validate_snapshot(*bytes,S).has_errors(),"snapshot");
    b.snapshots+=bytes->size();
    const auto& snap=*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes->data());
    const auto sections=ir::section_hashes(snap);
    const auto key=ir::frame_key(sections);
    need(key.hex()==keys[j] && (!check || key==item.key),"SDK order/key");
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
    std::cout<<"position="<<pos<<" key="<<key.hex()<<'\n';
    if (check) {
      // Independent re-evaluation has no support file or donor geometry.
      const auto fresh=dense(in,pool);
      truth[j]=digest(fresh);
      whole.frames[j]={pos,key,control.put(blob,fresh)};
      Pixels joined(full), scratch(tile);
      for (U id=0;id<T;++id) {
        const Block block=item.blocks[id];
        const bool patch=block.offset&patchBit;
        need(patch==(edit && item.support[id]),"wrong region provenance");
        colour.get(patch ? delta : old,block,scratch);
        (patch ? replaced : inherited)+=block.size;
        for (U row=0;row<Y;++row)
          std::memcpy(joined.data()+pixel(id,row),scratch.data()+row*X,X*4);
        b.rejoin+=tile*4;
      }
      need(joined==fresh,"sparse output differs from fresh");
      std::cout<<"verified_position="<<pos<<" rgba_blake3="<<truth[j].hex()<<'\n';
      if (edit) negative(j,omitted[j],prior.frames[j],item,old,reject,joined,fresh,b);
      continue;
    }
    Pixels words, rgba;
    if (cold) {
      item.position=pos;
      item.key=key;
      rgba=dense(in,pool,&words);
      item.proof=digest(words);
      b.support_hash+=words.size()*4;
      dir[j]={meta.put(support,words),U(words.size())};
    } else {
      need(item.key.hex()==keys[N+j] && dir[j].words*4ull==sizeof(Header)+sizeof(Slot)*n,
           "source key or support size");
      words.resize(dir[j].words);
      meta.get(witness,dir[j].block,words);
      rgba=revise(in,pool,item,words,old,colour,omitted[j]);
    }
    Pixels scratch(cold ? tile : 0);
    size_t cursor=0;
    for (U id=0;id<T;++id) {
      Block& block=item.blocks[id];
      if (cold) {
        for (U y=0;y<Y;++y)
          std::memcpy(scratch.data()+y*X,rgba.data()+pixel(id,y),X*4);
        b.gather+=tile*4;
        block=colour.put(blob,scratch);
      } else if (item.support[id]) {
        obsolete+=block.size;
        block=colour.put(blob,std::span<const U>(rgba).subspan(cursor,tile));
        block.offset|=patchBit;
        cursor+=tile;
      }
    }
    need(cold || cursor==rgba.size(),"unassigned output");
  }
  blob.close();
  need(bool(blob),"payload close");
  if (!check) {
    save(index,idx);
    if (cold) {
      support.close();
      need(bool(support),"support close");
      save("old.directory",dir);
    } else {
      need(b.departure && b.arrival && colour.reads==obsolete && colour.decoded==colour.inputs &&
           colour.calls==colour.decodes,"invalid repair extent");
      save("omitted.test",omitted);
    }
    need(std::filesystem::file_size(payload)==colour.payload &&
         std::filesystem::file_size("old.support")==meta.payload+meta.reads,"file size");
    report(mode,b,colour,meta,repair ? sizeof(idx)+sizeof(dir)+meta.reads+colour.reads : 0,
           sizeof(idx)+colour.payload+(cold ? sizeof(dir)+meta.payload : 0),obsolete);
    return;
  }
  need(std::filesystem::file_size(file)==control.payload && colour.decoded==4ull*full*N &&
       colour.decodes==N*T && (edit ? replaced==std::filesystem::file_size(payload) && b.wrong :
                                        inherited==std::filesystem::file_size("old.tiles")),"rejoin extent/control");
  save(file+".idx",whole);
  const Whole manifest=load<Whole>(file+".idx");
  need(!std::memcmp(&manifest,&whole,sizeof(whole)),"whole directory");
  Reader source(file.c_str());
  Pixels picture(full);
  for (U j=0;j<N;++j) {
    const auto& r=manifest.frames[j];
    need(r.pos==A+j && r.key.hex()==keys[j],"whole order");
    control.get(source,r.block,picture);
    need(digest(picture)==truth[j],"whole decode");
  }
  need(control.reads==control.payload && control.calls==N && control.decodes==N,"whole coverage");
  std::cout<<"control inherited_B="<<inherited<<" replacement_B="<<replaced
           <<" whole_input_B="<<control.inputs<<" whole_written_B="<<sizeof(whole)+control.payload
           <<" whole_read_B="<<sizeof(whole)+control.reads<<" whole_decode_B="<<control.decoded
           <<" negative_read_B="<<reject.reads+(edit ? sizeof(omitted)+sizeof(prior) : 0)
           <<" negative_decode_B="<<reject.decoded<<'\n';
  report(mode,b,colour,meta,sizeof(idx)+colour.reads,0,0);
}
} // namespace

int main(int argc,char** argv) try {
  need(argc>1 && argc==int(4+N+(std::string_view(argv[1])=="repair" ? N : 0)),"mode package hash keys [source keys]");
  std::string error;
  auto bytes=palladion::ir::read_file(argv[2],error);
  if (!bytes) throw std::runtime_error(error);
  palladion::ir::Diagnostics diag;
  auto pkg=palladion::ir::parse_container(*bytes,palladion::ir::Verify::Full,diag);
  need(pkg && pkg->built() && pkg->package_hash.hex()==argv[3],"wrong package");
  auto eval=palladion::eval::SceneEvaluator::create(*pkg,diag);
  need(eval && eval->duration()==360 && eval->grid().num()==60*eval->grid().den(),"wrong clock");
  trial(argv[1],*eval,argv+4);
  return 0;
} catch (const std::exception& e) {
  std::cerr<<"geometry_rows: "<<e.what()<<'\n';
  return 1;
}
