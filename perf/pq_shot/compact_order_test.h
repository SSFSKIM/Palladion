#pragma once
// Private post-seal controls. Check the actual plans, not just the
// picture: wrong ties and contacts can be silent in a final image.
namespace pqcompact {
inline void controls() {
  auto check=[](bool ok){if (!ok) throw std::runtime_error("strip order control");};
  struct Item {
    palladion::curve::Bounds bb{0,4,30,11};
    int row0=0,row1=-1;
    std::vector<palladion::curve::Segment> segs;
    std::vector<uint32_t> bucket_off,bucket;
  } it;
  Bill bill;
  bill.temporal=true;
  Plan plan;
  it.segs={{1,5,4,9},{4,9,6,10},{6,10,1,5}};
  // Inclusive row membership and stable segment indices, computed
  // independently of the compact key widths and retained order.
  auto bucket=[&](int top,int bottom){
    check(plan.bucket(it,1080,bill) && it.row0==top && it.row1==bottom);
    std::vector<U> off{0},indices;
    for(int r=top;r<=bottom;++r){
      for(U i=0;i<it.segs.size();++i){
        const auto& g=it.segs[i];
        if(std::min(g.y0,g.y1)<4*(r+1) && std::max(g.y0,g.y1)>=4*r)indices.push_back(i);
      }
      off.push_back(U(indices.size()));
    }
    check(off==it.bucket_off && indices==it.bucket);
  };
  bucket(1,2);
  it.segs[0]={41,10.75f,17,4.25f}; // reverse direction, different Y bits
  bucket(1,2);
  check(bill.bucket_hits==1);
  std::swap(it.segs[0],it.segs[1]); // equal row counts, different segments
  bucket(1,2);
  check(bill.bucket_hits==1);
  it.bb.y0+=4; it.bb.y1+=4;
  for(auto& g:it.segs){g.y0+=4; g.y1+=4;}
  bucket(2,3);
  check(bill.bucket_hits==2);
  it.bb.y0=0;
  it.segs={{0,-1,1,-1},{0,0,1,0},{1,4,2,4},{0,-2,1,1080},{0,1079,1,1080}};
  for(int n:{16,17,256,257,270,16}){
    it.bb.y1=float(4*n-1);
    bucket(0,n-1); bucket(0,n-1);
  }
  it.bb.y1=-1;
  check(!plan.bucket(it,1080,bill));
  it.segs.clear();
  check(!plan.bucket(it,1080,bill));

  struct Piece {
    int j0,j1,dir,r,k0,k1,k40,k41;
    float la,lb;
  };
  struct Delta {
    int col,r,dir,k0,k1,k40,k41;
    float h;
    bool operator==(const Delta&) const=default;
  };
  struct Scratch {
    View pt;
    std::vector<Piece> pieces;
    std::vector<Delta> deltas;
  } s;
  // Independent stock clipping and stable ordering. Vary the absolute
  // piece base, current winding direction, tap intervals and edge height.
  auto verify=[&](Row& row,int base,std::vector<Piece> pieces) {
    s.pieces.assign(size_t(base),Piece{});
    s.pieces.insert(s.pieces.end(),pieces.begin(),pieces.end());
    std::vector<std::pair<int,int>> links;
    std::vector<Delta> deltas;
    std::vector<uint8_t> counts(480),expected(480);
    counts[1]=expected[1]=255;
    for (int i=base;i<int(s.pieces.size());++i) {
      const auto& p=s.pieces[i];
      if (p.j0>=1920) continue;
      if (p.dir) deltas.push_back({p.j1+1,p.r,p.dir,p.k0,p.k1,p.k40,p.k41,p.lb-p.la});
      for (int t=std::max(0,p.j0>>2);t<=std::min(479,p.j1>>2);++t) {
        links.emplace_back(t,i);
        if (t!=1) expected[t]=1;
      }
    }
    std::sort(links.begin(),links.end());
    std::stable_sort(deltas.begin(),deltas.end(),[](const auto& a,const auto& b){return a.col<b.col;});
    row.bind(s.pieces,base,int(s.pieces.size()),1920,counts,bill);
    row.emit(s,base);
    check(counts==expected && s.deltas==deltas && s.pt.size()==links.size());
    for (size_t i=0;i<links.size();++i) check(s.pt[i]==links[i]);
  };
  Row row;
  Piece a{2,6,1,0,1,4,0,1,0,.5f},b{4,5,-1,3,3,12,1,3,.125f,.75f};
  Piece horizontal{7,15,0,0,0,0,0,0,0,0},left{-1,-1,1,1,0,64,0,4,0,1};
  Piece right{1920,1921,-1,2,12,64,1,4,.25f,1};
  verify(row,0,{a,b,horizontal,left,right});
  a.dir=-1; a.k1=35; a.lb=.875f;
  verify(row,17,{a,b,horizontal,left,right});
  check(bill.link_hits==1 && bill.delta_hits==1);
  b.j1=6; // old order [left,b,a] now violates stable tie at column 7
  verify(row,1,{a,b,horizontal,left,right});
  check(bill.link_hits==2 && bill.delta_hits==1);
  horizontal.j0+=4; horizontal.j1+=4; // same cardinality, different columns
  verify(row,2,{a,b,horizontal,left,right});
  check(bill.link_hits==2 && bill.delta_hits==2);
  verify(row,3,{a,b,horizontal,right,left}); // offscreen delta moved index
  check(bill.link_hits==3 && bill.delta_hits==2);
  verify(row,4,{left,a,b,horizontal}); // old index 4 out of range
  verify(row,0,{});
  verify(row,0,{horizontal});

  // A four-pixel translation exact in binary32 does NOT preserve the
  // guard floor: the half-ULP below 64 is smaller than the one at 68.
  const float x=64.f-1311*0x1p-17f;
  check(int(std::floor(x+.01f))==63 && int(std::floor((x+4)+.01f))==68);
  a.j0=a.j1=63; verify(row,0,{a});
  const auto hits=bill.link_hits;
  a.j0=67; a.j1=68; verify(row,0,{a});
  check(bill.link_hits==hits && s.pt.size()==2);
  // A changed first tile is legal if every shifted member still
  // belongs. One shifted member alone must trigger a rebuild.
  a.j0=0; a.j1=7; b.j0=10; b.j1=11;
  verify(row,2,{a,b});
  const auto oldHits=bill.link_hits;
  a.j0+=1908; a.j1+=1908; b.j0+=1908; b.j1+=1908;
  verify(row,1,{a,b});
  check(bill.link_hits==oldHits+1 && s.pt[2].first==479);
  a.j0-=4; a.j1-=4;
  verify(row,1,{a,b});
  check(bill.link_hits==oldHits+1);

  // Grow through all word widths, reuse after a shrink, and force
  // changes of both link breadth and equal-column delta tie order.
  for(int n:{1,2,128,256,257,65537,2,257}){
    std::vector<Piece> many(n,b);
    many.front().j0=0;
    verify(row,7,many);
    many.back().j1=1918;
    verify(row,3,many);
  }
  check(bill.recycles && bill.live==plan.bytes()+bill.bytes());
  bill.temporal=false;
  const auto before=bill.link_checks+bill.delta_checks;
  verify(row,1,{b,a}); verify(row,2,{b,a});
  it.segs={{1,0,2,4}}; it.bb.y1=7;
  const auto cold=bill.bucket_hits;
  bucket(0,1); bucket(0,1);
  check(bill.bucket_hits==cold);
  check(bill.link_checks+bill.delta_checks==before);
  bool refused=false;
  try { Bill limited; limited.live=Bill::budget; std::vector<uint32_t> v; limited.grow(v,1); }
  catch (const std::length_error&) { refused=true; }
  check(refused);
  std::cout<<"compactOrderControls bucket_swap=1 rebase=1 stable_tie=1 membership=1"
             " clipped=1 horizontal=1 saturation=1 guard_shift=1 budget=1 tile_shift=1 widths=1 recycle=1 cold=1 exact=1\n";
}
} // namespace pqcompact
