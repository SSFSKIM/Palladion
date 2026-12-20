#pragma once
// Private donor-free PATCH sender, after beam_lanes.h and beam_patch.h.
// Reuse the original BPR1 block writer. Transpose one exposure at a
// time without keeping either the full pixels or their decoded records.
#include <cstdio>
#include <memory>
#include <string>

namespace pqbeam {
namespace stream_detail {
using namespace history_detail;
using Bytes=repair::Bytes;
using Address=src::Address;
struct Meter {
  size_t live=0,peak=0,pages=0,written=0;
};

// Append, then drain once. No geometric growth copy; release each
// consumed page before requesting further output pages.
class Pages {
  static constexpr size_t capacity=8192;
  struct Page {
    uint8_t data[capacity];
    std::unique_ptr<Page> next;
  };
  std::unique_ptr<Page> head;
  Page* tail=nullptr;
  size_t start=0,end=0;
 public:
  size_t remaining=0;
  void put(Meter& m,const void* p,size_t n) {
    auto data=static_cast<const uint8_t*>(p);
    remaining+=n;
    m.written+=n;
    while (n) {
      if (!tail || end==capacity) {
        auto& link=tail ? tail->next : head;
        link.reset(new Page);
        tail=link.get();
        end=0;
        ++m.pages;
        m.live+=sizeof(Page);
        m.peak=std::max(m.peak,m.live);
      }
      const size_t count=std::min(capacity-end,n);
      std::memcpy(tail->data+end,data,count);
      end+=count; data+=count; n-=count;
    }
  }
  void take(Meter& m,size_t n,auto sink) {
    demand(n<=remaining);
    remaining-=n;
    while (n) {
      const auto limit=head.get()==tail ? end : capacity;
      const auto count=std::min(limit-start,n);
      sink(head->data+start,count);
      n-=count; start+=count;
      if (start==limit) {
        auto old=std::move(head);
        head=std::move(old->next);
        if (!head) tail=nullptr;
        start=0;
        m.live-=sizeof(Page);
      }
    }
  }
  void get(Meter& m,void* p,size_t n) {
    auto dst=static_cast<uint8_t*>(p);
    take(m,n,[&](auto data,size_t count) {
      std::memcpy(dst,data,count);
      dst+=count;
    });
  }
};

// Per-pose predictor restarts at zero, follows the x-major sample
// order. The control byte holds type, owner/raw updates, fan count.
// Coefficients stay literal, including signed zero coordinates.
struct Pose {
  Pages data;
  std::array<uint16_t,8> raw{};
  U owner=0;
  void append(Meter& m,const Record& r) {
    repair::valid(r);
    uint8_t mask=0;
    for (U k=0;k<8;++k) if (raw[k]!=r.raw[k]) mask|=1u<<k;
    demand(r.edges.size()<=UINT32_MAX);
    const U count=U(r.edges.size());
    const uint8_t tag=uint8_t(r.type)|(owner!=r.owner ? 4 : 0)|(mask ? 8 : 0)|
                      (std::min(15u,count)<<4);
    data.put(m,&tag,1);
    if (mask) {
      data.put(m,&mask,1);
      for (U k=0;k<8;++k) if (mask&(1u<<k)) data.put(m,&r.raw[k],2);
      raw=r.raw;
    }
    if (tag&4) { owner=r.owner; data.put(m,&owner,4); }
    if (count>=15) data.put(m,&count,4);
    if (count) data.put(m,r.edges.data(),count*sizeof(Edge));
  }
  // The slot itself is the predictor for the following address.
  void pop(Meter& m,Record& r) {
    uint8_t tag;
    data.get(m,&tag,1);
    r.type=Type(tag&3);
    if (tag&8) {
      uint8_t mask;
      data.get(m,&mask,1);
      for (U k=0;k<8;++k) if (mask&(1u<<k)) data.get(m,&r.raw[k],2);
    }
    if (tag&4) data.get(m,&r.owner,4);
    U count=tag>>4;
    if (count==15) data.get(m,&count,4);
    demand(count<=data.remaining/sizeof(Edge));
    r.edges.resize(count);
    if (count) data.get(m,r.edges.data(),count*sizeof(Edge));
  }
};

class Weave {
  std::string path;
  Bytes* control=nullptr;
  std::array<char,16384> buffer;
  std::unique_ptr<std::FILE,decltype(&std::fclose)> file{nullptr,&std::fclose};
  std::array<Pose,7> poses;
  std::array<Record,8> block;
  Pages first;
  tape::Writer writer;
  U next=0,previous=0;
  size_t cursor=0,submitted=0,unionCount=0;

  void send(const uint8_t* p,size_t n) {
    if (control) control->insert(control->end(),p,p+n);
    else demand(file && std::fwrite(p,1,n,file.get())==n);
    wire+=n;
  }
  static U key(Address a) {
    demand(a.x>=0 && a.x<int(W) && a.y>=0 && a.y<int(H));
    return U(a.x)*H+U(a.y);
  }
  void emit(U id,U mask) {
    demand(id>=previous && ++unionCount<=N);
    U code=((id-previous)<<2)|mask;
    previous=id+1;
    uint8_t header[5];
    size_t n=0;
    while (code>=128) { header[n++]=uint8_t(code|128); code>>=7; }
    header[n++]=uint8_t(code);
    send(header,n);
    prefix+=n;
    if (mask&1) {
      U len;
      first.get(meter,&len,4);
      first.take(meter,len,[&](auto p,size_t count){send(p,count);});
      ++cursor;
    }
    if (mask&2) send(writer.out.data(),writer.out.size());
  }
  void open() {
    if (!control) {
      file.reset(std::fopen(path.c_str(),"wbx"));
      demand(file && !std::setvbuf(file.get(),buffer.data(),_IOFBF,buffer.size()));
    }
    tape::Writer h;
    h.put(repair::magic,4);
    for (auto& a:xy) h.put(a.size(),2);
    send(h.out.data(),h.out.size());
  }
 public:
  std::array<std::vector<Address>,2> xy;
  Meter meter;
  size_t wire=0,prefix=0,firstBytes=0,poseBytes[2]{},peakEdges=0;
  explicit Weave(const char* name):path(name) { demand(!path.empty()); }
  explicit Weave(Bytes& bytes):control(&bytes) { demand(bytes.empty()); }

  void begin(U f,U j) {
    demand(f<2 && j<8 && next==8*f+j && xy[f].size()<=N);
    submitted=0;
    if (j==7) {
      for (auto& b:block) { b.raw={}; b.owner=0; b.edges.clear(); }
      for (auto& p:poses) poseBytes[f]+=p.data.remaining;
      if (f) open();
    }
  }
  void put(U f,U j,size_t i,Record&& r) {
    demand(i==submitted++ && i<xy[f].size());
    if (j<7) { poses[j].append(meter,r); return; }
    const U id=key(xy[f][i]);
    demand(!i || key(xy[f][i-1])<id);
    for (U k=0;k<7;++k) poses[k].pop(meter,block[k]);
    block[7]=std::move(r);
    size_t cap=0;
    for (const auto& b:block) cap+=bytes(b.edges);
    peakEdges=std::max(peakEdges,cap);
    writer.out.clear();
    repair::writeBlock(writer,block.data());
    if (!f) {
      demand(writer.out.size()<=UINT32_MAX);
      const U len=U(writer.out.size());
      first.put(meter,&len,4);
      first.put(meter,writer.out.data(),len);
      firstBytes+=len+4;
    } else {
      while (cursor<xy[0].size() && key(xy[0][cursor])<id) emit(key(xy[0][cursor]),1);
      emit(id,cursor<xy[0].size() && key(xy[0][cursor])==id ? 3 : 2);
    }
  }
  void end(U f,U j) {
    demand(submitted==xy[f].size());
    if (j==7) {
      for (auto& p:poses) {
        demand(!p.data.remaining);
        p.raw={}; p.owner=0;
      }
      if (f) while (cursor<xy[0].size()) emit(key(xy[0][cursor]),1);
    }
    ++next;
  }
  void close() {
    demand(next==16 && !first.remaining && !meter.live);
    if (!control) demand(file && std::fclose(file.release())==0);
    const auto& c=writer.cost;
    demand(wire==8+prefix+c.stock+c.owners+c.tags+c.geometry);
    ++next;
  }
  void report(size_t state) const {
    const auto& c=writer.cost;
    const size_t addresses=bytes(xy[0])+bytes(xy[1]);
    std::cout<<"streamBPR1 first_sites="<<xy[0].size()<<" second_sites="<<xy[1].size()
             <<" union_sites="<<unionCount<<" bytes="<<wire<<" header_B=8 address_presence_B="<<prefix
             <<" raw_B="<<c.stock<<" owner_B="<<c.owners<<" types_B="<<c.tags
             <<" geometry_B="<<c.geometry<<" fans="<<c.fans<<" copied_fans="<<c.copied
             <<" tape_B="<<poseBytes[0]<<','<<poseBytes[1]<<" first_blocks_B="<<firstBytes
             <<" tape_written_B="<<meter.written<<" pages="<<meter.pages<<" peak_pages_B="<<meter.peak
             <<" xy_B="<<addresses<<" state_B="<<state<<" block_edges_B="<<peakEdges
             <<" writer_peak_B="<<c.allocated<<" writer_growth_B="<<c.moved
             <<" staging_capacity_B="<<state+addresses+meter.peak+peakEdges+c.allocated+path.capacity()+1
             <<std::endl;
  }
};

// Preserve paint and original segment order within each requested
// pixel row. Geometry is borrowed for one pose. The transpose changes
// which loop is outermost: no Pixel[] and no second flatten or solve.
struct PaintRow {
  const t::Draw* draw;
  float left,right;
  std::vector<Seg> segs;
};
template<class Assembly,class Visit>
void transpose(const t::DisplayList& list,const Assembly& assembly,
               std::span<const Query> q,Bill& bill,Visit visit) {
  if (q.empty()) return;
  std::array<int,H+1> next;
  next.fill(int(H));
  for (auto p:q) next[p.y]=p.y;
  for (int y=int(H)-1;y>=0;--y) next[y]=std::min(next[y],next[y+1]);
  std::vector<std::vector<PaintRow>> rows(H);
  const auto& engine=assembly.engine;
  auto& w=bill.work;
  size_t active=0;
  auto clamp=[](float y){return int(std::clamp(y,0.f,float(H-1)));};
  for (const auto& d:list.draws) {
    if (!d.color[3] || d.path->empty()) continue;
    demand(active<engine.n_items);
    const auto& item=engine.items.at(active);
    demand(item.draw==&d && item.paint==active);
    ++active; ++w.draws;
    const auto& b=item.bb;
    if (item.segs.empty() || b.y1<=0 || b.y0>=H || b.x1<=0 || b.x0>=W) continue;
    w.segments+=item.segs.size();
    for (const auto& s:item.segs) {
      const int start=next[clamp(std::min(s.y0,s.y1))],end=clamp(std::max(s.y0,s.y1));
      for (int y=start;y<=end;y=next[y+1]) {
        auto& row=rows[y];
        if (row.empty() || row.back().draw!=&d) row.push_back({&d,b.x0,b.x1,{}});
        row.back().segs.push_back(s);
        ++w.entries;
      }
    }
  }
  demand(active==engine.n_items);
  size_t storage=sizeof(next)+bytes(rows);
  for (const auto& row:rows) {
    storage+=bytes(row);
    for (const auto& layer:row) storage+=bytes(layer.segs);
  }
  bill.peakBins=std::max(bill.peakBins,storage);
  for (size_t i=0;i<q.size();++i) {
    const auto [x,y,at]=q[i];
    src::Pixel p;
    for (const auto& layer:rows[y]) {
      ++w.boxTests;
      if (x+1<=layer.left || x>=layer.right) continue;
      p.add(layer.segs,layer.draw->color[3],layer.draw->rule,x,y);
    }
    p.finish(src::Fans::ChangesOnly);
    bill.peakPixels=std::max(bill.peakPixels,sizeof(p)+p.dynamicBytes());
    bill.visits+=p.cost.visits;
    bill.tests+=p.cost.tests;
    bill.legs+=p.cost.legs;
    bill.pairs+=p.cost.pairs;
    bill.atoms+=p.cost.atoms;
    visit(i,p,at);
  }
}
} // namespace stream_detail

class StreamHistory {
  using U=uint32_t;
  History h;
  stream_detail::Weave output;
 public:
  StreamHistory(History::Grid g,const char* path):h(g),output(path) {}
  StreamHistory(History::Grid g,repair::Bytes& bytes):h(g),output(bytes) {}

  void empty(U f) {
    h.empty(f);
    for (U j=0;j<8;++j) {
      output.begin(f,j);
      output.end(f,j);
    }
  }
  template<class Assembly,class Stock>
  void local(U f,U j,const palladion::render::tier0::DisplayList& list,
             std::span<const U> dirty,const Stock& image,const Assembly& assembly) {
    using namespace history_detail;
    h.locate(f,j,list,dirty,image);
    auto& xy=output.xy[f];
    if (!j) {
      xy.reserve(h.query.size());
      for (auto p:h.query) xy.push_back({p.x,p.y});
    }
    const size_t n=size_t(image.width)*image.height;
    if constexpr (std::is_same_v<Stock,t::Overlay>)
      demand(n==image.entity.size() && n*4==image.rgba.size() && n*4==image.alpha_at.size());
    auto& bill=h.bill;
    output.begin(f,j);
    stream_detail::transpose(list,assembly,h.query,bill,[&](size_t i,const src::Pixel& p,U at) {
      demand(at<n);
      auto r=record(p,image,at);
      ++bill.records;
      bill.boundary+=r.type==Type::Boundary;
      bill.zero+=r.type==Type::Zero;
      bill.fans+=r.edges.size();
      output.put(f,j,i,std::move(r));
    });
    output.end(f,j);
    ++h.next;
  }
  std::span<const pqfilm::direct::Address> addresses(U f) const {
    demand(f<2 && h.next>=8*(f+1));
    return output.xy[f];
  }
  void finish() {
    demand(h.next==16);
    output.close();
    if (output.wire>=1u<<28) throw std::runtime_error("oversized BPR1");
    const auto& b=h.bill;
    const auto& w=b.work;
    demand(b.records==8*(output.xy[0].size()+output.xy[1].size()));
    std::cout<<"beamStream records="<<b.records<<" zero="<<b.zero<<" boundary="<<b.boundary
             <<" fans="<<b.fans<<" tiles="<<b.tiles<<" probes="<<b.candidates
             <<" active="<<w.draws<<" segments="<<w.segments<<" extra_flatten=0 entries="<<w.entries
             <<" box_tests="<<w.boxTests<<" visits="<<b.visits<<" legs="<<b.legs
             <<" pairs="<<b.pairs<<" atoms="<<b.atoms<<" ray_tests="<<b.tests
             <<" peak_index_B="<<b.peakIndex<<" peak_local_bins_B="<<b.peakBins
             <<" peak_pixel_storage_B="<<b.peakPixels<<'\n';
    output.report(sizeof(*this)+history_detail::bytes(h.offset));
  }
};
} // namespace pqbeam
#include "beam_stream_test.h"
