#pragma once
// Post-seal only. The dense list contains draws absent during the
// first pan; a newly admitted source can precede an old one in paint
// order. A completed tile needs no payload, but remains known.
namespace pqbeam::pan {
inline void controls() {
  namespace src=pqfilm::direct;
  using Path=palladion::curve::Path;
  auto box=[](Path& p,float l,float top,float r,float bottom) {
    p.move_to({l,top}).line_to({r,top}).line_to({r,bottom}).line_to({l,bottom}).close();
  };
  Path before,field,edge,silent;
  box(before,970,340,975.25f,349);
  box(field,820,320,1020,380);
  box(edge,901,342,918.5f,351);
  silent.move_to({917,339}).line_to({917,360}).close();
  const Post a{5,{&before,{},{0,0,1,1},t::FillRule::NonZero,41}};
  const Post b{11,{&field,{},{0,.5f,0,.5f},t::FillRule::NonZero,71}};
  const Post c{12,{&edge,{},{.5f,0,0,.5f},t::FillRule::NonZero,0}};
  const Post d{17,{&silent,{},{0,0,1,1},t::FillRule::NonZero,91}};
  t::DisplayList list{1920,1080,{a.draw,b.draw,c.draw,d.draw}};
  t::ThreadPool pool{1};
  t::StripBuilder builder(pool);
  t::StripBuffer fb;
  t::Overlay image;
  builder.build(list,{},fb);
  t::resolve(fb,pool,image);
  src::Work work;
  const U left=86*30+14,right=left+1,blank=10;
  const uint64_t bits=7ull<<21;
  size_t checks=0;
  auto check=[&](int x,int y,const Record& r) {
    const src::Address point{x,y};
    const auto reference=src::sample(list,std::span(&point,1),work,src::Fans::ChangesOnly);
    const auto ref=history_detail::record(reference.front(),image,U(y*1920+x));
    demand(ref.owner==r.owner && r.raw==ref.raw && r.type==ref.type &&
           r.edges.size()==ref.edges.size());
    for (size_t i=0;i<r.edges.size();++i) {
      using Bits=std::array<uint64_t,5>;
      demand(std::bit_cast<Bits>(r.edges[i])==std::bit_cast<Bits>(ref.edges[i]));
    }
    ++checks;
  };
  for (bool retain:{false,true}) {
    Pose p(retain);
    auto rejects=[&](std::vector<Tile> q,std::vector<Post> source) {
      try {
        p.gather(q,source,[](int,int,const Record&) {
          throw std::logic_error("invalid pan emitted a record");
        });
      } catch (const std::runtime_error&) { return; }
      throw std::logic_error("invalid pan accepted");
    };
    auto visit=[&](std::vector<Tile> q,std::vector<Post> source) {
      auto expected=q;
      p.gather(q,source,[&](int x,int y,const Record& r) {
        const U id=U(y/4*30+x/64);
        const uint64_t bit=1ull<<(x%64);
        auto at=std::find_if(expected.begin(),expected.end(),[&](auto& k){return k.id==id;});
        demand(at!=expected.end() && (at->rows[y%4]&bit));
        at->rows[y%4]&=~bit;
        check(x,y,r);
      });
      for (const auto& k:expected) for (auto row:k.rows) demand(!row);
    };
    visit({},{});
    demand(!p.known(left));
    visit({{blank,{1,0,0,0}},{left,{bits,0,0,0}}},{b,c,d});
    demand(p.known(blank) && p.known(left) && !p.known(right));
    visit({{left,{0,bits,0,0}}},{});
    visit({{left,{0,0,bits,0}},{right,{0,0,0,~0ull}}},{a,b});
    visit({{right,{~0ull,~0ull,~0ull,0}}},{});
    demand(p.known(right));
    visit({},{});
    rejects({{right,{1,0,0,0}}},{});
    rejects({{left,{0,0,bits,0}}},{});
    Post stale=b; stale.draw.entity=72;
    rejects({{left+30,{1,0,0,0}}},{stale});
    rejects({{left+30,{1,0,0,0}},{left+30,{0,1,0,0}}},{b});
  }
  demand(checks==532);
  std::cout<<"panControls exact="<<checks<<" stale=1 replay=1 retained=1 complete=1 empty=1\n";
}
} // namespace pqbeam::pan
