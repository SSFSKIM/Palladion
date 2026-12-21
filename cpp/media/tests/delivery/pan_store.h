#pragma once
// Post-seal only. Keep the unmodified self-contained site blocks from
// each received delta. Ordered delivery; one stream per exposure. No SDK,
// geometry, playback feedback or previous-frame lookup in this receiver.
namespace pan_trial::packed {
using View=std::span<const uint8_t>;

struct Reads {
  size_t sites=0,payload=0,edges=0,literals=0,refs=0;
};
struct Scratch {
  Block b{};
  void decode(tape::Reader& r,Reads& cost) {
    // readBlock expects zero predictors and empty fan lists on entry.
    // The codec sets all types and owners; edge capacity can survive.
    for (auto& a:b) { a.raw={}; a.edges.clear(); }
    const auto n=r.data.size(),literal=r.cost.literals,ref=r.cost.refs;
    pqbeam::repair::readBlock(r,b.data());
    ++cost.sites;
    cost.payload+=n-r.data.size();
    cost.literals+=r.cost.literals-literal;
    cost.refs+=r.cost.refs-ref;
    for (auto& a:b) cost.edges+=a.edges.size();
  }
  size_t storage() const {
    size_t n=sizeof(*this);
    for (const auto& a:b) n+=bytes(a.edges);
    return n;
  }
};

class Store {
  struct Tile { U id; std::array<U,256> slots; };
  struct Chunk {
    Bytes packet;
    std::vector<U> starts,owners;
    View span(size_t k) const {
      const auto a=starts.at(k),b=starts.at(k+1);
      need(a<b && b<=packet.size()-32,"bad block extent");
      return View(packet).subspan(a,b-a);
    }
  };
  std::vector<Chunk> chunks;
  std::vector<Tile> index;
  Receipt receipt;
  bool mid;
  size_t installed=0;
  Reads fresh,revisit;
  size_t transient=0,blockPeak=0,moved=0;

  static U tile(int x,int y) {return U((y/4)*30+x/64);}
  static U lane(int x,int y) {return U((y%4)*64+x%64);}
  auto find(U id) const {
    return std::lower_bound(index.begin(),index.end(),id,[](const Tile& t,U k){return t.id<k;});
  }
  U slot(int x,int y) const {
    const U id=tile(x,y);
    const auto i=find(id);
    return i==index.end() || i->id!=id ? 0 : i->slots[lane(x,y)];
  }
  const Chunk& page(U s) const {
    need(s!=0,"unpaid site");
    return chunks.at((s>>16)-1);
  }
  void publish(Chunk&& c,std::span<const Addr> xy) {
    if (xy.empty()) return;
    need(chunks.size()<65535 && xy.size()<=65536,"chunk addressing");
    if (chunks.size()==chunks.capacity()) moved+=bytes(chunks);
    chunks.push_back(std::move(c));
    for (U k=0;k<xy.size();++k) {
      const auto [x,y]=xy[k];
      const auto id=tile(x,y);
      auto it=find(id);
      if (it==index.end() || it->id!=id) {
        moved+=index.size()==index.capacity() ? bytes(index) : size_t(index.cend()-it)*sizeof(Tile);
        it=index.insert(it,Tile{id,{}});
      }
      index[size_t(it-index.cbegin())].slots[lane(x,y)]=(U(chunks.size())<<16)|k;
    }
    installed+=xy.size();
  }
  // The decoded control uses vector capacity and a cached sum of edge
  // capacity. Deep-copy once to measure the tight alternative too. Its
  // copied scalar is the OLD sum, so replace with actual new capacities.
  size_t compact(const Reader& src) const {
    const Reader copy(src);
    size_t oldEdges=0,newEdges=0;
    for (const auto& t:index) for (U i=0;i<256;++i) if (t.slots[i]) {
      const int x=int(t.id%30)*64+int(i%64),y=int(t.id/30)*4+int(i/64);
      for (const auto& rec:src.at(x,y).block) oldEdges+=bytes(rec.edges);
      for (const auto& rec:copy.at(x,y).block) newEdges+=bytes(rec.edges);
    }
    return copy.retained()-oldEdges+newEdges;
  }
 public:
  Store(ir::Hash key,bool m):receipt{key},mid(m) {}
  size_t size() const { return installed; }
  U pick(int x,int y) const {
    const auto s=slot(x,y);
    return page(s).owners.at(s&65535);
  }

  // Combine first display with validation/indexing. The observer here
  // only compares ephemeral samples; a partially validated request must
  // never publish its outputs or advance the dependency.
  void view(Crop p,Bytes packet,auto compare) {
    const View data=packet;
    need(data.size()>=75 && data.size()<(1u<<26),"request size");
    tape::Reader tail{data.last(32),{}},r{data.first(data.size()-32),{}};
    const auto chain=getHash(tail);
    need(chain==ir::blake3(r.data) && getHash(r)==receipt.chain && r.get(4)==receipt.serial &&
         r.get(1)==mid && r.get(2)==U(p.x) && r.get(2)==U(p.y),"wrong pan or dependency");
    const size_t n=r.get(2);
    need(n<=side*side,"site count");
    Chunk c;
    if (n) {
      c.starts.reserve(n+1);
      c.owners.reserve(n);
    }
    if (mid) while (c.owners.size()<n) {
      const U count=r.var(),owner=r.var();
      need(count && count<=n-c.owners.size(),"bad label run");
      c.owners.insert(c.owners.end(),count,owner);
    }
    std::vector<Addr> locations;
    locations.reserve(n);
    Scratch tmp;
    Reads incoming{},hits{};
    for (int x=p.x;x<p.x+side;++x) for (int y=p.y;y<p.y+side;++y) {
      const U s=slot(x,y);
      if (s) {
        const auto& saved=page(s);
        const auto k=s&65535;
        tape::Reader history{saved.span(k),{}};
        tmp.decode(history,hits);
        need(history.data.empty(),"block overhang");
        compare(x,y,tmp.b,saved.owners.at(k));
      } else {
        const auto i=locations.size();
        need(i<n,"missing site");
        locations.push_back({x,y});
        c.starts.push_back(U(r.data.data()-data.data()));
        tmp.decode(r,incoming);
        if (!mid) c.owners.push_back(tmp.b[0].owner);
        compare(x,y,tmp.b,c.owners.at(i));
      }
    }
    need(locations.size()==n && r.data.empty(),"extra site or payload");
    if (n) {
      c.starts.push_back(U(data.size()-32));
      const auto* ptr=data.data();
      c.packet=std::move(packet);
      need(ptr==c.packet.data(),"packet copy");
    }
    publish(std::move(c),locations);
    receipt.chain=chain;
    ++receipt.serial;
    fresh=incoming; revisit=hits;
    blockPeak=tmp.storage();
    transient=bytes(locations)+blockPeak+sizeof(Chunk)+3*sizeof(tape::Reader)+
              sizeof(tape::Fans)+sizeof(tape::Words)+(n ? 0 : bytes(packet));
  }

  void report(const Reader& original,bool arm,int f,size_t seq) const {
    size_t body=0,offsets=0,owners=0;
    for (const auto& c:chunks) {
      body+=bytes(c.packet); offsets+=bytes(c.starts); owners+=bytes(c.owners);
    }
    const size_t resident=sizeof(*this)+bytes(chunks)+bytes(index)+body+offsets+owners;
    const auto tight=compact(original);
    need(fresh.sites==counts.at(seq) && fresh.sites+revisit.sites==side*side,"store usage");
    std::cout<<"panStore frame="<<f<<" mid="<<arm<<" seq="<<seq<<" sites="<<size()
             <<" chunks="<<chunks.size()<<" index_B="<<bytes(index)<<" packet_B="<<body
             <<" offsets_B="<<offsets<<" owners_B="<<owners
             <<" object_B="<<sizeof(*this)+bytes(chunks)<<" retained_B="<<resident
             <<" decoded_B="<<original.retained()<<" compact_decoded_B="<<tight
             <<" cumulative_dir_moved_B="<<moved<<" transient_parts_B="<<transient
             <<" reusable_block_B="<<blockPeak
             <<" first="<<fresh.sites<<" first_B="<<fresh.payload<<" first_edges="<<fresh.edges
             <<" first_literals="<<fresh.literals<<" first_refs="<<fresh.refs
             <<" extra="<<revisit.sites<<" extra_B="<<revisit.payload<<" extra_edges="<<revisit.edges
             <<" extra_literals="<<revisit.literals<<" extra_refs="<<revisit.refs
             <<" verified="<<K*(fresh.sites+revisit.sites)<<" direct_picks="<<side*side<<'\n';
  }
};

void controls() {
  // Signed zeros and repeated fans followed by blank records exercise
  // restart of *all* scratch fields. A zero pick is a resident pick.
  const auto rootKey=ir::blake3(Bytes{9,3,1});
  Receipt sender{rootKey};
  Store s(rootKey,true);
  std::vector<Block> blank(side*side);
  std::vector<U> labels(blank.size());
  labels[1]=UINT32_MAX;
  auto& first=blank[0];
  first[0].raw[0]=0x8000;
  first[0].owner=17;
  first[0].type=pqbeam::Type::Boundary;
  first[0].edges.push_back({{1,-0.},{1,1},-.125});
  first[1]=first[0];
  const auto a=encode(sender,path[0],blank,labels,true);
  const auto again=encode(sender,path[0],{},{},true);
  auto ignore=[](int,int,const Block&,U){};
  const auto p=path[0];
  auto compare=[&](int x,int y,const Block& block,U owner) {
    const int k=p.index(x,y);
    need(owner==labels[k],"synthetic pick");
    for (int j=0;j<K;++j) need(same(block[j],blank[k][j]),"stale scratch");
  };
  auto other=rootKey; other.bytes[0]^=1;
  refuse([&]{Store wrong(other,true); wrong.view(p,a.bytes,ignore);});
  refuse([&]{Store wrong(rootKey,false); wrong.view(p,a.bytes,ignore);});
  refuse([&]{s.view(path[1],a.bytes,ignore);});
  refuse([&]{s.view(p,again.bytes,ignore);});
  refuse([&]{s.pick(p.x,p.y);});
  auto corrupt=a.bytes;
  corrupt.back()^=1;
  refuse([&]{s.view(p,corrupt,ignore);});
  s.view(p,a.bytes,compare);
  need(!s.pick(p.x,p.y) && s.pick(p.x,p.y+1)==UINT32_MAX,"resident label");
  refuse([&]{s.view(p,a.bytes,ignore);});
  s.view(p,again.bytes,compare);
  // A truncated last block with a VALID outer digest must not install
  // the first 79 sites, increment the serial or replace the receipt.
  blank.resize(side); labels.resize(side);
  const auto b=encode(sender,path[1],blank,labels,true);
  auto bad=b.bytes;
  bad.resize(bad.size()-33);
  const auto digest=ir::blake3(bad);
  bad.insert(bad.end(),digest.bytes.begin(),digest.bytes.end());
  refuse([&]{s.view(path[1],bad,ignore);});
  refuse([&]{s.pick(p.x+side,p.y);});
  need(s.size()==side*side && s.pick(p.x,p.y+1)==UINT32_MAX,"partial publish");
  s.view(path[1],b.bytes,ignore);
  need(s.size()==side*(side+1) && s.pick(p.x+side,p.y+1)==UINT32_MAX,"retry");
  std::cout<<"storeControls zero=1 max=1 signed_zero=1 fans=1 stale=1 wrong_arm=1"
           <<" wrong_key=1 crop=1 skipped=1 digest=1 late_truncation=1 retry=1\n";
}

void check(const char* file,bool mid,char** joins) {
  std::ifstream in(file,std::ios::binary);
  for (int f=A;f<A+N;++f) {
    const auto h=read(in);
    tape::Reader r{h,{}};
    need(r.get(4)==0x314e4150 && r.get(1)==mid,"wrong store arm");
    const auto key=getHash(r);
    need(key.hex()==joins[f-A] && r.get(8)==uint64_t(f*F),"wrong exposure");
    for (int j=0;j<K;++j)
      need(r.get(8)==uint64_t(f*F+(2*j+int(mid))*(F/(2*K))),"wrong display schedule");
    need(r.data.empty(),"store header");
    Reader original(key,mid);
    Store store(key,mid);
    for (size_t i=0;i<path.size();++i) {
      auto packet=read(in);
      const auto crop=path[i];
      original.accept(crop,packet); // independent decoded oracle, billed separately
      size_t checked=0;
      auto compare=[&](int x,int y,const Block& block,U owner){
        const auto& want=original.at(x,y);
        need(owner==want.owner,"store pick during display");
        for (int j=0;j<K;++j) {
          need(same(block[j],want.block[j]),"store display");
          ++checked;
        }
      };
      const size_t before=store.size();
      store.view(crop,std::move(packet),compare);
      need(store.size()==before+counts[i] && store.size()==original.size() &&
           checked==side*side*K,"store extent");
      // Independent pick-only pass: not allowed a display decode.
      for (int x=crop.x;x<crop.x+side;++x) for (int y=crop.y;y<crop.y+side;++y)
        need(store.pick(x,y)==original.at(x,y).owner,"store direct opening");
      store.report(original,mid,f,i);
    }
  }
  need(in.peek()==EOF && !in.bad(),"extra exposure");
}
void audit(char** args) {
  check(args[0],true,args+2);
  check(args[1],false,args+4);
  controls();
  std::cout<<"PASS pan store\n";
}
} // namespace pan_trial::packed
