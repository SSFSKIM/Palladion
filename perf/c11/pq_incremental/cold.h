// Included inside the private point driver, no access to prior strips.
// Private copy up to and including the stock make_pieces.
#include "pq-pieces.inc"
struct Cold {
  N queries=0,draws=0,controls=0,flattened=0,segments=0,pieces=0,edge=0,gap=0,near=0,far=0;
  U query(const DisplayList& list,Config cfg,ThreadPool& pool,int x,int y) {
    ++queries;
    if(x<0 || x>=list.width || y<0 || y>=list.height || cfg.mode==Mode::Analytic)
      throw std::invalid_argument("unsupported cold point");
    Probe probe(pool);
    auto& sp=cfg.pattern?*cfg.pattern:standard_pattern();
    probe.set_pattern(sp);
    const int k=sp.bits[0],R=y/4,xt=x&~3;
    const int wa=probe.WA=(list.width+cfg.wide_w-1)/cfg.wide_w*cfg.wide_w;
    const int ha=probe.HA=(list.height+3)/4*4;
    const curve::Bounds view{-1,-1,float(wa+1),float(ha+1)};
    Item it;
    it.row0=R;
    it.bucket_off.resize(2);
    Scratch scratch;
    for(auto j=list.draws.rbegin();j!=list.draws.rend();++j) {
      ++draws;
      if(j->color[3]==0 || j->path->empty()) continue;
      // Stock bucket_all clips row membership to the control box
      // accumulated during flatten. Test the identical box ahead.
      curve::Bounds bb;
      for(auto p:j->path->points()) {
        auto q=j->transform.apply(p);
        bb.add(q.x,q.y); ++controls;
      }
      if((floor_clamped(bb.y0,-1,ha)>>2)>R || (floor_clamped(bb.y1,-1,ha)>>2)<R) continue;
      ++flattened;
      it.segs.clear();
      curve::flatten(*j->path,j->transform,cfg.tolerance,it.segs,{nullptr,&view,nullptr});
      segments+=it.segs.size();
      it.bucket.clear();
      for(size_t z=0;z<it.segs.size();++z) {
        auto& g=it.segs[z];
        if((floor_clamped(std::min(g.y0,g.y1),-1,ha)>>2)<=R &&
           (floor_clamped(std::max(g.y0,g.y1),-1,ha)>>2)>=R) it.bucket.push_back(U(z));
      }
      if(it.bucket.empty()) continue;
      it.bucket_off[1]=U(it.bucket.size());
      scratch.pieces.clear();
      probe.make_pieces(it,R,scratch);
      pieces+=scratch.pieces.size();
      bool touched=false;
      U w=0,gap_w=0; // unsigned wrap, as in Winding<32>
      for(auto& p:scratch.pieces) {
        touched|=p.j0<=xt+3 && p.j1>=xt;
        if(!p.dir) continue;
        // Hybrid64 and Mask64 both take an empty tile run from
        // pixel row zero's mask bit zero, NOT position zero.
        if(!p.r && p.j1<xt && !p.k0 && p.k1) gap_w+=U(p.dir);
        if(p.r!=(y&3) || p.j0>x || k<p.k0 || k>=p.k1) continue;
        if(p.j1<x) { w+=U(p.dir); continue; }
        p.near?++near:++far;
        const auto& pat=probe.pat;
        float t=p.near?(p.x0f+(pat.sy[k]-p.la)*p.slopef)-pat.sx[k]
                      :float(p.x0+(double(pat.sy[k])-double(p.la))*p.slope)-pat.sx[k];
        if(t<float(x)) w+=U(p.dir);
      }
      touched?++edge:++gap;
      U value=touched?w:gap_w;
      if(j->rule==FillRule::EvenOdd ? (value&1) : value) return j->entity;
    }
    return 0;
  }
  void print(const char* name,const StripBuffer& b) const {
    std::cout<<"cold\t"<<name<<'\t'<<mode_name(b.mode)<<'\t'<<b.wide_w<<'\t'<<(b.sample_bits&255)
             <<'\t'<<b.stats.segments<<'\t'<<b.commands.size()/2;
    for(auto n:{queries,draws,controls,flattened,segments,pieces,edge,gap,near,far}) std::cout<<'\t'<<n;
    std::cout<<std::endl;
  }
};