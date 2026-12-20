// Private 1080p colour intermediate. See ink_regions.py. No sinks or GPU.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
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

namespace {
using namespace palladion;
namespace t = render::tier0;
namespace f = no_view_fold;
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
  ir::Hash key, snapshot;
  std::array<uint8_t,T+1> support;
  std::array<Block,T> blocks;
};
struct Index {
  U magic, version, width, height, tw, th, first, count;
  std::array<Frame,N> frames;
};
constexpr U magic=0x314b4e49;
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

struct Cost {
  uint64_t snapshots=0, normals=0, draws=0, resource=0, expanded=0, strip=0;
  uint64_t discovery=0, marked=0, sites=0, packed=0, rejoined=0;
  uint64_t extract=0, compact=0, cells=0, patched=0, program_hash=0, scatter=0;
  size_t peak_wire=0;
  size_t peak_strips=0, peak_resolve=0, peak_picture=0;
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

// Union across the entire shutter, not just poses where this cell is inked.
constexpr U C=8, area=C*4, lanes=64/C, wide=W/64*H/4;
using Union = std::array<uint8_t,wide>;
using Shutter = std::array<t::StripBuffer,S>;
bool orange(const float* c) {
  return c[0]==1.f && c[1]==105.f/255 && c[2]==45.f/255 && c[3]==1.f;
}

// Geometry, opacity, z-order and all other paints MUST survive the
// normalized snapshot test. Nothing depends on observed final pixels.
void discover(const t::StripBuffer& s, Frame& frame, Union& active, Cost& cost) {
  std::vector<uint8_t> ink(s.paints.size());
  U hits=0;
  for (size_t i=0; i<s.paints.size(); ++i) {
    ink[i]=orange(s.paints[i].color);
    hits+=ink[i];
  }
  need(hits==4,"not four visible orange fills");
  cost.discovery+=s.paints.size()*16; // selected scalar fields, not cache-line estimates
  for (U t=0;t<W/64*H/4;++t) {
    const U* h=s.tiles.data()+4*t;
    cost.discovery+=8;
    for (U j=0;j<h[1];++j) {
      const U word=s.commands.at(2*(h[0]+j));
      cost.discovery+=5; // one command word + paint membership byte
      if (!ink.at(word>>16)) continue;
      // Storage regions contain whole 64x4 headers. Even pixels whose
      // final colour cancels must remain in the conservative repair set.
      frame.support[(t/(W/64)/(Y/4))*NX + (t%(W/64))/(X/64)]=1;
      for (U lane=((word>>4)&63)/C;lane<=((word>>10)&63)/C;++lane)
        active[t]|=uint8_t(1u<<lane);
      ++cost.marked;
    }
  }
}

template<class V> size_t capacity(const V& v) { return v.capacity()*sizeof(v.front()); }

size_t strip_capacity(const t::StripBuffer& s) {
  return capacity(s.tiles)+capacity(s.commands)+capacity(s.data)+capacity(s.simple)+
         capacity(s.complex)+capacity(s.paints)+capacity(s.positions);
}

// Private, same-executable stream. Only offsets, never host pointers.
// One checksummed Zstd frame per exposure, one shared cell list then S poses.
// No dependency on paint numbers, commands or data *outside* this file.
struct Record { Block block; U words; ir::Hash hash; };
using Table = std::array<Record,N>;
static_assert(sizeof(Table)==N*44 && std::is_trivially_copyable_v<Table>);
static_assert(sizeof(t::Paint)==48 && std::is_trivially_copyable_v<t::Paint>);
constexpr U paintWords=sizeof(t::Paint)/4;
struct Bank {
  Codec codec;
  Table table{};
  std::ofstream out;
  Reader source, old;
  explicit Bank(bool repair) : source(repair ? "ink.programs" : nullptr),
                                old(repair ? "old.tiles" : nullptr) {
    need(codec.enc && codec.dec,"bank codec");
    if (!repair) out.open("ink.programs",std::ios::binary);
    else {
      std::ifstream in("ink.idx",std::ios::binary);
      in.read(reinterpret_cast<char*>(&table),sizeof(table));
      need(in && in.peek()==EOF,"program directory");
    }
  }
};

U stride(U op) {
  need(op==t::kOpMask || op==t::kOpAlpha || op==t::kOpFill,"bad op");
  return op==t::kOpMask ? 8 : op==t::kOpAlpha ? 2 : 0;
}
ir::Hash program_hash(const Pixels& buf, Cost& bill) {
  bill.program_hash+=4*buf.size();
  return ir::blake3({reinterpret_cast<const uint8_t*>(buf.data()),4*buf.size()});
}

// The cell is aligned to two complete 4x4 complexity domains. Retain paint
// order and clip column-local data, *not* the underlying geometry. A last
// opaque fill spanning the entire cell resets all fragments and point taps.
void pack_pose(const t::StripBuffer& s, const Pixels& cells, Pixels& wire, Cost& bill) {
  Pixels local(s.paints.size(),~0u);
  std::vector<t::Paint> paints;
  wire.push_back(s.sample_bits);
  const size_t count=wire.size();
  wire.push_back(0);
  for (U cell:cells) {
    const U left=cell%lanes*C, right=left+C-1;
    const auto* h=s.tiles.data()+4*(cell/lanes);
    bill.extract+=16;
    U first=h[0], end=first+h[1];
    for (U i=end;i>first;--i) {
      const U w=s.commands.at(2*(i-1));
      bill.extract+=4;
      if ((w&15)!=t::kOpFill || ((w>>4)&63)>left || ((w>>10)&63)<right) continue;
      bill.extract+=4;
      if (s.paints.at(w>>16).flags&t::kPaintOpaque) { first=i-1; break; }
    }
    const size_t header=wire.size();
    wire.push_back((h[3]>>(left/4))&3);
    for (U i=first;i<end;++i) {
      const U w=s.commands.at(2*i), a=(w>>4)&63, b=(w>>10)&63;
      bill.extract+=4;
      if (a>right || b<left) continue;
      const U x=std::max(a,left), y=std::min(b,right), p=w>>16;
      auto& id=local.at(p);
      if (id==~0u) {
        id=U(paints.size());
        paints.push_back(s.paints.at(p));
        bill.extract+=sizeof(t::Paint);
      }
      wire[header]+=4;
      wire.push_back(t::command_word(w&15,x-left,y-left,id));
      if (const U words=stride(w&15)) {
        const size_t base=size_t(h[2])+s.commands.at(2*i+1)+(x-a)*words;
        const size_t n=(y-x+1)*words;
        need(base+n<=s.data.size(),"short coverage source");
        wire.insert(wire.end(),s.data.begin()+base,s.data.begin()+base+n);
        bill.extract+=4+4*n;
      }
    }
  }
  wire[count]=U(paints.size());
  const size_t start=wire.size();
  wire.resize(start+paints.size()*paintWords);
  if (!paints.empty()) std::memcpy(wire.data()+start,paints.data(),paints.size()*sizeof(t::Paint));
}

void archive(Bank& bank, const Frame& frame, const Shutter& poses, const Union& active, Cost& bill) {
  Pixels cells;
  for (U h=0;h<wide;++h)
    for (U lane=0;lane<lanes;++lane) if ((active[h]>>lane)&1) cells.push_back(h*lanes+lane);
  bill.extract+=active.size();
  bill.cells+=cells.size();
  Pixels wire{frame.position,U(cells.size())};
  wire.resize(10);
  std::memcpy(wire.data()+2,frame.snapshot.bytes.data(),32);
  wire.insert(wire.end(),cells.begin(),cells.end());
  for (const auto& s:poses) pack_pose(s,cells,wire,bill);
  bill.peak_wire=std::max(bill.peak_wire,capacity(wire));
  bank.table.at(frame.position-A)={bank.codec.put(bank.out,wire),U(wire.size()),program_hash(wire,bill)};
}

struct Cursor {
  std::span<const U> rest;
  std::span<const U> take(size_t n) {
    need(n<=rest.size(),"short program");
    auto part=rest.first(n);
    rest=rest.subspan(n);
    return part;
  }
  U word() { return take(1)[0]; }
};

void unpack_pose(Cursor& src, U cells, t::StripBuffer& s, Cost& bill) {
  s.width=s.wide_w=C; s.tiles_x=1; s.tiles_y=int(cells); s.height=4*s.tiles_y;
  s.sample_bits=src.word();
  for (U i=0;i<4;++i) need(((s.sample_bits>>(8*i))&255)<64,"sample bit");
  const U np=src.word();
  need(np<=t::kMaxPaints,"palette");
  s.tiles.clear(); s.commands.clear(); s.data.clear();
  for (U i=0;i<cells;++i) {
    const U h=src.word();
    s.tiles.insert(s.tiles.end(),{U(s.commands.size()/2),h>>2,0,h&3});
    for (U j=0;j<(h>>2);++j) {
      const U w=src.word(), x=(w>>4)&63, y=(w>>10)&63;
      need(x<=y && y<C && (w>>16)<np,"cell command");
      auto data=src.take(stride(w&15)*(y-x+1));
      s.commands.insert(s.commands.end(),{w,U(s.data.size())});
      s.data.insert(s.data.end(),data.begin(),data.end());
    }
  }
  auto palette=src.take(np*paintWords);
  s.paints.resize(np);
  if (np) std::memcpy(static_cast<void*>(s.paints.data()),palette.data(),palette.size_bytes());
  bill.discovery+=np*16;
  for (auto& p:s.paints) if (orange(p.color)) {
    need(p.flags==t::kPaintOpaque,"unsupported pigment");
    p.color[0]=0; p.color[1]=206.f/255; p.color[2]=209.f/255;
    for (U i=0;i<3;++i) p.fixed[i]=t::to_fixed(p.color[i]);
    ++bill.patched;
  }
  bill.compact+=4*(s.tiles.size()+s.commands.size()+s.data.size())+palette.size_bytes();
  bill.peak_strips=std::max(bill.peak_strips,strip_capacity(s));
}

bool bound(const Pixels& wire, const Frame& frame) {
  return wire.size()>=10 && wire[0]==frame.position &&
         !std::memcmp(wire.data()+2,frame.snapshot.bytes.data(),32);
}


// Produce offsets into the same ascending region order as the repair encoder.
// Open exactly the old records intersected by the command-support union.
Pixels donor(Bank& bank, const Frame& entry, Codec& reads, std::span<const U> cells, Pixels& offsets) {
  std::array<U,T> base{};
  U n=0;
  for (U id=0;id<T;++id) if (entry.support[id]) { base[id]=n; n+=tile; }
  need(n && n<full && !cells.empty() && cells.size()*area<n,"no spatial reduction");
  std::array<bool,T> covered{};
  for (size_t i=0;i<cells.size();++i) {
    const U cell=cells[i];
    need(cell<wide*lanes && (!i || cells[i-1]<cell),"bad cell order");
    const U x=cell%(W/C)*C, y=cell/(W/C)*4, id=y/Y*NX+x/X;
    need(entry.support[id],"missing region");
    covered[id]=true;
    offsets.push_back(base[id]+y%Y*X+x%X);
  }
  Pixels out(n);
  for (U id=0;id<T;++id) if (entry.support[id]) {
    need(covered[id] && !(entry.blocks[id].offset&patchBit),"wrong donor");
    reads.get(bank.old,entry.blocks[id],std::span<U>(out).subspan(base[id],tile));
  }
  return out;
}

Pixels render(eval::SceneEvaluator& evaluator, U pos, Frame& entry, bool repair, bool cold,
              const std::string& expected, Cost& bill, Bank* bank=nullptr, Codec* reads=nullptr,
              const Frame* other=nullptr) {
  ir::Diagnostics diag;
  auto bytes=evaluator.snapshot(pos,S,diag);
  need(bytes && !diag.has_errors() && !ir::validate_snapshot(*bytes,S).has_errors(),"bad snapshot");
  const auto& snap=*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes->data());
  const auto key=ir::frame_key(snap);
  need(key.hex()==expected && (cold || entry.position==pos),"SDK order/key mismatch");
  bill.snapshots+=bytes->size();
  auto any=[](const auto* v){ return v && v->size(); };
  need(!any(snap.tier1()->draws()) && !any(snap.tier1()->cards()),"3D not supported");
  const auto& b=*snap.view()->background();
  const f::RGB bg{upload(b.x()),upload(b.y()),upload(b.z())};
  t::OverlayLists lists;
  if (!repair) {
    t::overlay_lists(snap,W,H,[&](const schema::Hash256& h) {
      ir::Hash hash;
      std::memcpy(hash.bytes.data(),h.bytes()->data(),32);
      auto data=evaluator.resource(hash).value();
      bill.resource+=data.size();
      return data;
    },t::kFlattenTolerance,lists);
    need(lists.steps.size()==S,"expected eight moving poses");
    for (const auto& p:lists.paths)
      bill.expanded+=p.points().size()*sizeof(curve::Point)+p.verbs().size()*sizeof(curve::Verb);
    for (const auto& list:lists.steps) {
      bill.draws+=list.draws.size();
      bill.expanded+=list.draws.size()*sizeof(t::Draw);
    }
  }
  if (cold) {
    entry.position=pos;
    entry.key=key;
    entry.snapshot=ir::blake3(*bytes);
    bill.normals+=bytes->size();
  } else if (repair) {
    need(key!=entry.key,"whole frame still hits");
    // Normalize just the 32 inline RGB triples in our private evaluator
    // buffer; hash every byte, including draw order and resource hashes.
    need(snap.overlay() && snap.overlay()->steps() && snap.overlay()->steps()->size()==S,"poses");
    for (const auto* step:*snap.overlay()->steps()) {
      need(step && step->draws(),"draws");
      U changed=0;
      for (const auto* draw:*step->draws()) {
        const auto* paint=draw->paint_as_SolidPaint();
        need(paint && paint->color(),"solid paint");
        const auto* c=paint->color();
        bill.discovery+=12;
        if (c->x()!=0 || c->y()!=206.f/255 || c->z()!=209.f/255) continue;
        need(!draw->stroke() && c->w()==1 && draw->opacity()==1,"not an opaque wing fill");
        const auto offset=reinterpret_cast<const uint8_t*>(c)-bytes->data();
        const schema::Vec4f original(1,105.f/255,45.f/255,1);
        static_assert(sizeof(original)==16);
        std::memcpy(bytes->data()+offset,&original,16);
        ++changed;
      }
      need(changed==4,"unexpected recolour cardinality");
    }
    bill.normals+=bytes->size();
    need(ir::blake3(*bytes)==entry.snapshot,"edit exceeds stored colour support");
    entry.key=key;
  } else need(key==entry.key,"wrong fresh frame");

  Pixels wire, offsets, rgba;
  Cursor cursor{};
  U n=full;
  if (repair) {
    const Record& rec=bank->table.at(pos-A);
    need(rec.words && rec.words<=32u*1024*1024,"bank length");
    wire.resize(rec.words);
    bank->codec.get(bank->source,rec.block,wire);
    bill.peak_wire=std::max(bill.peak_wire,capacity(wire));
    need(program_hash(wire,bill)==rec.hash && bound(wire,entry),"wrong program");
    if (pos==A) {
      // Valid program, retagged with the next position: reject on snapshot alone.
      wire[0]=other->position;
      need(!bound(wire,*other),"accepted stale program");
      wire[0]=pos;
      std::cout<<"REFUSED stale program at position="<<other->position<<'\n';
    }
    cursor.rest=std::span<const U>(wire).subspan(10);
    rgba=donor(*bank,entry,*reads,cursor.take(wire[1]),offsets);
    bill.cells+=offsets.size();
    n=U(offsets.size())*area;
  } else rgba.resize(full);
  std::vector<Run> runs(n);
  t::ThreadPool pool(1);
  t::Overlay o;
  Shutter poses;
  Union active{};
  size_t staged=0;
  std::unique_ptr<t::StripBuilder> builder;
  if (!repair) builder=std::make_unique<t::StripBuilder>(pool);
  for (U k=0;k<S;++k) {
    auto& strips=poses[cold ? k : 0];
    if (repair) unpack_pose(cursor,n/area,strips,bill);
    else {
      builder->build(lists.steps[k],{},strips);
      need(strips.width==int(W) && strips.height==int(H) && strips.wide_w==64 &&
           strips.tiles_x==int(W/64) && strips.tiles_y==int(H/4) &&
           strips.stats.gap_violations==0,"unexpected strip layout");
      bill.strip+=4*(strips.tiles.size()+strips.commands.size()+strips.data.size()+
                     strips.simple.size()+strips.complex.size())+sizeof(t::Paint)*strips.paints.size();
      staged=(cold ? staged : 0)+strip_capacity(strips);
      bill.peak_strips=std::max(bill.peak_strips,staged);
      if (cold) discover(strips,entry,active,bill);
    }
    t::resolve(strips,pool,o);
    bill.sites+=n;
    need(o.entity.size()==n,"bad output size");
    bill.peak_resolve=std::max(bill.peak_resolve,capacity(runs)+capacity(o.rgba)+
       capacity(o.alpha_at)+capacity(o.entity));
    for (U p=0;p<n;++p) runs[p].add(o,p,k,bg);
  }

  if (cold) archive(*bank,entry,poses,active,bill);
  if (repair) {
    need(cursor.rest.empty(),"unconsumed program");
    bill.scatter+=4*n;
  }
  f::Traffic stats;
  for (U p=0;p<n;++p) {
    auto& r=runs[p];
    f::detail::emit(r.linear,r.raw,float(S-r.start),bg);
    const U dest=repair ? offsets[p/area]+(p%area)/C*X+p%C : p;
    rgba[dest]=f::detail::picture(r.linear,0,stats,p).rgba;
  }
  bill.peak_picture=std::max(bill.peak_picture,capacity(rgba)+capacity(offsets));
  std::cout<<"position="<<pos<<" key="<<key.hex()<<" output_sites="<<n
           <<" dirty="<<(repair ? rgba.size()/tile : 0)<<'\n';
  return rgba;
}

U pixel(U id, U row) { return (id/NX*Y+row)*W + id%NX*X; }

void scatter(Pixels& frame, U id, const Pixels& buf) {
  for (U row=0;row<Y;++row)
    std::memcpy(frame.data()+pixel(id,row),buf.data()+row*X,X*4);
}

struct Whole {
  U magic, version, width, height, first, count;
  struct Item { U pos; ir::Hash key; Block block; };
  std::array<Item,N> frames;
};
static_assert(sizeof(Whole)==24+44*N && std::is_trivially_copyable_v<Whole>);

template<class T> void save(const std::string& name, const T& v) {
  std::ofstream out(name,std::ios::binary);
  out.write(reinterpret_cast<const char*>(&v),sizeof(v));
  out.close();
  need(bool(out),"index close");
}

void report(std::string_view mode, const Cost& b, const Codec& c) {
  struct rusage ru{};
  need(!getrusage(RUSAGE_SELF,&ru),"rusage");
  std::cout<<mode<<" snapshot_B="<<b.snapshots<<" proof_hash_B="<<b.normals<<" discovery_fields_B="<<b.discovery
    <<" marked_commands="<<b.marked<<" resource_fetch_B="<<b.resource<<" expanded_B="<<b.expanded
    <<" draws="<<b.draws<<" strip_B="<<b.strip<<" extract_fields_B="<<b.extract
    <<" replay_strip_B="<<b.compact<<" cells="<<b.cells<<" patched_paints="<<b.patched
    <<" program_hash_B="<<b.program_hash<<" wire_peak_B="<<b.peak_wire<<" scatter_B="<<b.scatter
    <<" resolved_pixel_poses="<<b.sites<<" pack_copy_B="<<b.packed<<" rejoin_copy_B="<<b.rejoined
    <<" encode_calls="<<c.calls<<" input_B="<<c.inputs<<" payload_B="<<c.payload
    <<" decode_calls="<<c.decodes<<" selected_read_B="<<c.reads<<" decode_B="<<c.decoded
    <<" strip_peak_B="<<b.peak_strips<<" overlay_run_peak_B="<<b.peak_resolve
    <<" picture_peak_B="<<b.peak_picture<<" codec_capacity_B="<<c.peak<<" compressed_scratch_B="<<capacity(c.scratch)
    <<" process_peak_KiB="<<ru.ru_maxrss<<'\n';
}

void run(const std::string& mode, eval::SceneEvaluator& eval, char** keys) {
  const bool repair=mode=="repair", cold=mode=="cold";
  const bool edit=mode=="check-edit";
  need(cold || repair || edit || mode=="check-original","mode");
  const std::string prefix=(repair || edit) ? "edit" : "old";
  Cost bill;
  Codec codec;
  need(codec.enc && codec.dec,"codec setup");
  if (repair || cold) {
    Bank bank(repair);
    Index idx=cold ? Index{magic,0,W,H,X,Y,A,N,{}} : read_index("old.idx",0);
    idx.version=repair;
    std::ofstream blob(prefix+".tiles",std::ios::binary);
    Pixels scratch(cold ? tile : 0);
    size_t live=0, obsolete=0;
    for (U j=0;j<N;++j) {
      Frame& rec=idx.frames[j];
      const Pixels rgba=render(eval,A+j,rec,repair,cold,keys[j],bill,&bank,&codec,
                               &idx.frames[(j+1)%N]);
      size_t cursor=0;
      for (U id=0;id<T;++id) {
        auto& block=rec.blocks[id];
        if (cold) {
          for (U row=0;row<Y;++row)
            std::memcpy(scratch.data()+row*X,rgba.data()+pixel(id,row),X*4);
          bill.packed+=4*tile;
          block=codec.put(blob,scratch);
        } else if (rec.support[id]) {
          obsolete+=block.size;
          block=codec.put(blob,std::span<const U>(rgba).subspan(cursor,tile));
          block.offset|=patchBit;
          cursor+=tile;
        }
        live+=block.size;
      }
      need(cold || cursor==rgba.size(),"unassigned region");
    }
    blob.close();
    need(bool(blob) && std::filesystem::file_size(prefix+".tiles")==codec.payload,"tile file length");
    save(prefix+".idx",idx);
    if (cold) {
      bank.out.close();
      need(bool(bank.out),"bank close");
      save("ink.idx",bank.table);
    } else need(codec.reads==obsolete && codec.decoded==codec.inputs &&
                codec.decodes==codec.calls && bill.patched,"donor mismatch");
    const size_t programs=std::filesystem::file_size("ink.programs");
    need(programs==(cold ? bank.codec.payload : bank.codec.reads) &&
         std::filesystem::file_size("ink.idx")==sizeof(Table),"bank extent");
    std::cout<<mode<<" index_read_B="<<(repair ? sizeof(idx) : 0)<<" old_payload_read_B="<<codec.reads
      <<" written_B="<<codec.payload+sizeof(idx)<<" index_B="<<sizeof(idx)
      <<" live_payload_B="<<live<<" superseded_payload_B="<<obsolete<<" tile_scratch_B="<<capacity(scratch)
      <<" bank_index_B="<<sizeof(Table)<<" bank_backing_B="<<programs+sizeof(Table)
      <<" total_written_B="<<codec.payload+sizeof(idx)+(cold ? programs+sizeof(Table) : 0)
      <<" total_read_B="<<(repair ? programs+sizeof(Table)+sizeof(idx)+codec.reads : 0)<<'\n';
    report(mode,bill,codec);
    report(mode+"-bank",{},bank.codec);
    return;
  }

  // A fresh process on the rebuilt package produces the whole-picture
  // control and checks both independent decodes against the dense render.
  Index idx=read_index((prefix+".idx").c_str(),edit);
  Reader old("old.tiles"), delta(edit ? "edit.tiles" : nullptr);
  const size_t old_size=std::filesystem::file_size("old.tiles");
  const size_t edit_size=edit ? std::filesystem::file_size("edit.tiles") : 0;
  Codec whole, negative;
  need(whole.enc && whole.dec && negative.dec,"verification codec");
  Whole directory{magic,U(edit),W,H,A,N,{}};
  std::string file=prefix+".whole";
  std::ofstream payload(file,std::ios::binary);
  bool refused=false;
  size_t inherited=0, replacements=0;
  std::array<ir::Hash,N> truth{};
  for (U j=0;j<N;++j) {
    auto& rec=idx.frames[j];
    const Pixels fresh=render(eval,A+j,rec,false,false,keys[j],bill);
    truth[j]=ir::blake3({reinterpret_cast<const uint8_t*>(fresh.data()),4*full});
    directory.frames[j]={A+j,rec.key,whole.put(payload,fresh)};
    Pixels joined(full), scratch(tile);
    for (U id=0;id<T;++id) {
      Block b=rec.blocks[id];
      bool patch=b.offset & patchBit;
      need(patch==(edit && rec.support[id]) &&
        size_t(b.offset & ~patchBit)+b.size <= (patch ? edit_size : old_size),"bad region reference");
      codec.get(patch ? delta : old,b,scratch);
      scatter(joined,id,scratch);
      (patch ? replacements : inherited)+=b.size;
      bill.rejoined+=4*tile;
    }
    need(joined==fresh,"region rejoin differs from fresh RGBA");
    std::cout<<"verified_position="<<A+j<<" rgba_blake3="<<truth[j].hex()<<'\n';
    if (edit && !refused) {
      // Test-only donor read AFTER real rejoin. Substitute a well-formed
      // old record, never corrupt its checksum, length, position or tags.
      const auto prior=read_index("old.idx",0);
      for (U id=0;id<T && !refused;++id) if (rec.support[id]) {
        negative.get(old,prior.frames[j].blocks[id],scratch);
        scatter(joined,id,scratch);
        if (joined!=fresh) {
          refused=true;
          std::cout<<"REFUSED stale tile frame="<<A+j<<" tile="<<id<<'\n';
        }
      }
    }
  }
  need(!edit || refused,"missing stale-tile witness");
  need(replacements==edit_size && (edit || inherited==old_size),"unexpected backing extent");
  payload.close();
  need(bool(payload) && std::filesystem::file_size(file)==whole.payload,"whole file length");
  save(file+".idx",directory);

  Whole manifest{};
  std::ifstream meta(file+".idx",std::ios::binary);
  Reader source(file.c_str());
  meta.read(reinterpret_cast<char*>(&manifest),sizeof(manifest));
  need(meta && meta.peek()==EOF && !std::memcmp(&manifest,&directory,sizeof(manifest)),"whole index");
  Pixels picture(full);
  for (U j=0;j<N;++j) {
    const auto& item=manifest.frames[j];
    need(item.pos==A+j && item.key.hex()==keys[j],"whole order");
    whole.get(source,item.block,picture);
    need(ir::blake3({reinterpret_cast<const uint8_t*>(picture.data()),4*full})==truth[j],"whole decode");
  }
  need(whole.reads==whole.payload,"wrong whole extent");
  std::cout<<mode<<" region_index_read_B="<<sizeof(idx)<<" old_read_B="<<inherited
           <<" replacement_read_B="<<replacements<<" rejoin_buffers_B="<<(full+tile)*4
           <<" negative_reads_B="<<negative.reads<<" negative_decoded_B="<<negative.decoded
           <<" negative_index_B="<<(edit ? sizeof(idx) : 0)<<" whole_index_B="<<sizeof(manifest)
           <<" whole_file_B="<<sizeof(manifest)+whole.payload<<'\n';
  report(mode,bill,codec);
  report(prefix+"-whole",{},whole);
}
} // namespace

int main(int argc, char** argv) try {
  need(argc==int(4+N),"expected mode package package_hash key...");
  std::string error;
  auto bytes=palladion::ir::read_file(argv[2],error);
  if (!bytes) throw std::runtime_error(error);
  palladion::ir::Diagnostics diag;
  auto pkg=palladion::ir::parse_container(*bytes,palladion::ir::Verify::Full,diag);
  need(pkg && pkg->built() && pkg->package_hash.hex()==argv[3],"wrong package");
  auto eval=palladion::eval::SceneEvaluator::create(*pkg,diag);
  need(eval && eval->duration()==360 && eval->grid().num()==60*eval->grid().den(),"wrong clock");
  run(argv[1],*eval,argv+4);
  return 0;
} catch (const std::exception& e) {
  std::cerr<<"ink_regions: "<<e.what()<<'\n';
  return 1;
}
