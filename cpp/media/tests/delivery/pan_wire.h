// Ordered, reliable stream within one immutable exposure. Previous
// receipt binds the exact dependency (also for a fully cached view).
#pragma once
namespace pan_trial {
namespace pn=pqbeam::pan;
namespace tape=pqbeam::tape;
using U=uint32_t;
using Addr=pqfilm::direct::Address;
using Block=std::array<pqbeam::Record,K>;
using pqbeam::history_detail::bytes;
constexpr int side=80;
struct Crop {
  int x,y;
  bool contains(int u,int v) const {
    return u>=x && u<x+side && v>=y && v<y+side;
  }
  int index(int u,int v) const {
    need(contains(u,v),"outside crop");
    return (u-x)*side+v-y;
  }
};
constexpr std::array<Crop,4> path{{{918,344},{919,344},{955,347},{918,344}}};
constexpr std::array<size_t,4> counts{6400,80,3012,0},tiles{40,0,23,0};
struct Query {
  std::vector<pn::Tile> missing;
  std::vector<U> virgin;
  std::vector<Addr> xy;
  size_t scratch() const { return sizeof(*this)+bytes(missing)+bytes(virgin)+bytes(xy); }
};

struct Plan {
  std::vector<pn::Tile> paid;
  Query take(Crop p) {
    Query q;
    for (int r=p.y/4;r<=(p.y+side-1)/4;++r) {
      for (int c=p.x/64;c<=(p.x+side-1)/64;++c) {
        const U id=U(r*30+c);
        auto t=std::lower_bound(paid.begin(),paid.end(),id,[](auto& a,U b){return a.id<b;});
        if (t==paid.end() || t->id!=id) {
          t=paid.insert(t,pn::Tile{id,{}});
          q.virgin.push_back(id);
        }
        pn::Tile m{id,{}};
        const int lo=std::max(0,p.x-64*c),hi=std::min(64,p.x+side-64*c);
        const uint64_t row=(UINT64_MAX<<lo)&(UINT64_MAX>>(64-hi));
        for (int j=0;j<4;++j) {
          if (4*r+j<p.y || 4*r+j>=p.y+side) continue;
          m.rows[j]=row&~t->rows[j];
          t->rows[j]|=row;
          for (auto bits=m.rows[j];bits;bits&=bits-1)
            q.xy.push_back({64*c+std::countr_zero(bits),4*r+j});
        }
        if (m.rows[0]|m.rows[1]|m.rows[2]|m.rows[3]) q.missing.push_back(m);
      }
    }
    std::sort(q.xy.begin(),q.xy.end(),[](auto a,auto b){
      return std::tie(a.x,a.y)<std::tie(b.x,b.y);
    });
    return q;
  }
};
struct Receipt { ir::Hash chain; U serial=0; };
struct Packet {
  Bytes bytes;
  size_t labels,blocks,peak;
};

void putHash(tape::Writer& w,const ir::Hash& h) { for (auto c:h.bytes) w.put(c,1); }
ir::Hash getHash(tape::Reader& r) {
  ir::Hash h; for (auto& c:h.bytes) c=uint8_t(r.get(1)); return h;
}
void runs(tape::Writer& w,std::span<const U> labels) {
  for (size_t i=0;i<labels.size();) {
    size_t j=i+1;
    while (j<labels.size() && labels[j]==labels[i]) ++j;
    w.var(U(j-i)); w.var(labels[i]);
    i=j;
  }
}
Packet encode(Receipt& state,Crop p,std::span<const Block> data,std::span<const U> labels,bool mid) {
  need(data.size()<=side*side && labels.size()==(mid ? data.size() : 0),"pan payload");
  tape::Writer w;
  putHash(w,state.chain);
  w.put(state.serial,4); w.put(mid,1); w.put(p.x,2); w.put(p.y,2); w.put(data.size(),2);
  const auto header=w.out.size();
  runs(w,labels);
  const auto fields=w.out.size();
  for (const auto& b:data) pqbeam::repair::writeBlock(w,b.data());
  const auto blockBytes=w.out.size()-fields;
  state.chain=ir::blake3(w.out);
  ++state.serial;
  putHash(w,state.chain);
  return {std::move(w.out),fields-header,blockBytes,w.cost.allocated};
}

void write(std::ofstream& out,std::span<const uint8_t> data) {
  need(data.size()<(1u<<26),"packet limit");
  const U n=U(data.size());
  out.write(reinterpret_cast<const char*>(&n),4);
  out.write(reinterpret_cast<const char*>(data.data()),n);
  need(bool(out),"write packet");
}
Bytes read(std::ifstream& in) {
  U n=0;
  in.read(reinterpret_cast<char*>(&n),4);
  need(in && n && n<(1u<<26),"packet size");
  Bytes data(n);
  in.read(reinterpret_cast<char*>(data.data()),n);
  need(bool(in),"truncated packet");
  return data;
}

struct Sample { Block block; U owner,encoded; };
class Reader {
  // No sender Plan or oracle. Resolve each request against local slot
  // presence; retain the decoded site once, never copy the overlap.
  struct Index { U id; std::array<U,256> slot; };
  std::vector<Index> index;
  std::vector<Sample> cache;
  Receipt state;
  bool mid;
  size_t edges=0;
  static U id(int x,int y){ return U(y/4*30+x/64); }
  static U offset(int x,int y){ return U(y%4*64+x%64); }
  auto find(U key) const {
    return std::lower_bound(index.begin(),index.end(),key,[](auto& a,U b){return a.id<b;});
  }
  U slot(int x,int y) const {
    auto i=find(id(x,y));
    return i==index.end() || i->id!=id(x,y) ? 0 : i->slot[offset(x,y)];
  }
 public:
  Reader(ir::Hash key,bool m):state{key},mid(m) {}
  size_t size() const { return cache.size(); }
  size_t retained() const { return sizeof(*this)+bytes(cache)+bytes(index)+edges; }
  const Sample& at(int x,int y) const { return cache.at(slot(x,y)-1); }
  void accept(Crop p,std::span<const uint8_t> data) {
    need(data.size()>=75,"short request");
    tape::Reader tail{data.last(32),{}},r{data.first(data.size()-32),{}};
    const auto chain=getHash(tail);
    need(chain==ir::blake3(r.data) && state.chain==getHash(r) && r.get(4)==state.serial &&
         r.get(1)==mid && r.get(2)==U(p.x) && r.get(2)==U(p.y),"stale dependency, crop or arm");
    const auto n=r.get(2);
    std::vector<Addr> fresh;
    for (int x=p.x;x<p.x+side;++x) for (int y=p.y;y<p.y+side;++y)
      if (!slot(x,y)) fresh.push_back({x,y});
    need(fresh.size()==n,"resident set mismatch");
    std::vector<U> labels;
    if (mid) while (labels.size()<n) {
      const auto k=r.var(),value=r.var();
      need(k && k<=n-labels.size(),"opening run");
      labels.insert(labels.end(),k,value);
    }
    // Invalid payload aborts this isolated receiver; never return a
    // partially installed request to the caller.
    size_t growth=0;
    for (size_t k=0;k<n;++k) {
      auto [x,y]=fresh[k];
      auto it=find(id(x,y));
      if (it==index.end() || it->id!=id(x,y)) it=index.insert(it,Index{id(x,y),{}});
      const auto pos=size_t(it-index.cbegin());
      if (cache.size()==cache.capacity()) growth+=bytes(cache);
      auto& item=cache.emplace_back();
      const size_t before=r.data.size();
      pqbeam::repair::readBlock(r,item.block.data());
      item.encoded=U(before-r.data.size());
      item.owner=mid ? labels[k] : item.block[0].owner;
      for (const auto& rec:item.block) edges+=bytes(rec.edges);
      index[pos].slot[offset(x,y)]=U(cache.size());
    }
    need(r.data.empty(),"trailing delta");
    state.chain=chain;
    // Counterfactual byte price only: the block resets per site, the
    // label RLE does not. No re-encoding of overlapping display records.
    std::vector<U> whole;
    size_t replay=4+75;
    for (int x=p.x;x<p.x+side;++x) for (int y=p.y;y<p.y+side;++y) {
      const auto& a=at(x,y);
      replay+=a.encoded;
      if (mid) whole.push_back(a.owner);
    }
    tape::Writer cost;
    runs(cost,whole);
    std::cout<<"panReceive seq="<<state.serial++<<" new_sites="<<n<<" cumulative="<<size()
             <<" wire_B="<<4+data.size()<<" full_request_B="<<replay+cost.out.size()
             <<" retained_B="<<retained()<<" index_B="<<bytes(index)
             <<" decoded_B="<<bytes(cache)<<" edges_B="<<edges<<" growth_moved_B="<<growth
             <<" input_B="<<data.size()<<" delta_scratch_B="<<bytes(fresh)+bytes(labels)
             <<" replay_scratch_B="<<bytes(whole)+cost.cost.allocated<<'\n';
  }
};
inline Bytes header(const Keys& keys,bool mid) {
  tape::Writer w;
  w.put(0x314e4150,4); w.put(mid,1);
  putHash(w,keys.join);
  w.put(keys.clock.opening,8);
  for (auto t:keys.clock.ticks) w.put(t,8);
  return std::move(w.out);
}
void readFrame(std::ifstream& in,const Keys& keys,bool mid,Reader& r) {
  need(read(in)==header(keys,mid),"wrong clock, frame, package or view");
  for (size_t i=0;i<path.size();++i) {
    const auto before=r.size();
    r.accept(path[i],read(in));
    need(r.size()==before+counts[i],"wrong recipient coverage");
  }
}
} // namespace pan_trial
