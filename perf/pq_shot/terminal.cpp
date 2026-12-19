// Source-only integration fixture for W-illus f51. No caller outside
// this private single-reader pull tree may inherit its demand certificate.
#define TERMINAL_STUDY
#include "reverse.cpp"

namespace experiment {
struct Pair {
  int blur,shadow,clip,backing;
};

// Conditions for the private sampled arithmetic, not a general scene test.
// Use the actual alpha values *after* multiplying group and draw opacity.
bool opaque(const PaintEv& p) {
  if(p.kind==pdl::Solid) return p.solid.a==1;
  if(p.kind!=pdl::Radial || p.stops.empty() || p.opacity!=1 || p.spread!=0) return false;
  for(auto& s:p.stops) if(s.second.a!=1) return false;
  // A generic radial paint can return transparent where no root exists.
  // Restrict to a zero-radius focus strictly inside the outer circle.
  double r=p.g[2],x=p.g[0]-p.g[3],y=p.g[1]-p.g[4];
  return p.g[5]==0 && r>=1 && x*x+y*y<=.75*r*r;
}

vector<Pair> selectPairs(const Execute& e) {
  vector<Pair> found;
  auto& layers=e.scene.layers;
  auto& items=layers[0].items;
  auto layer=[&](int id)->const auto& {return e.dl.nodes.at(layers.at(id).node);};
  auto unit=[&](const pdl::Node& n) {
    return n.layer_opacity==1 && e.dl.group(e.f,n.group).opacity==1;
  };
  for(size_t j=1;j<items.size();++j) {
    int a=items[j-1].layer,b=items[j].layer;
    if(a<0 || b<0) continue;
    auto& glow=layer(a); auto& front=layer(b);
    // Group/adjacency are a cost hint. Neither establishes overwrite.
    if(glow.filter!=pdl::Blur || front.filter!=pdl::DropShadow ||
       glow.group!=front.group || !unit(glow) || !unit(front) ||
       glow.clip_path!=pdl::kNoClip || front.clip_path!=pdl::kNoClip ||
       layers[b].items.size()!=1) continue;
    int c=layers[b].items[0].layer;
    if(c<0 || layer(c).filter!=pdl::None || !unit(layer(c)) ||
       layer(c).clip_path==pdl::kNoClip || layers[c].items.empty()) continue;
    int i=layers[c].items[0].draw;
    if(i<0 || !opaque(e.data[i].paint)) continue;
    // Valid PDL source-over paints with alpha in [0,1] preserve unit alpha.
    if(any_of(layers[c].items.begin(),layers[c].items.end(),
              [](const Item& it){return it.layer>=0;})) continue;
    found.push_back({a,b,c,i});
  }
  return found;
}

// Observe two mask streams already needed for the clipped layer. One
// interval through the blur's centre column per row; never bridge a gap.
struct Reset {
  int anchor;
  vector<Band> fill,cut;
  L events=0,witnesses=0;
  Reset(int x,int h):anchor(x),fill(h),cut(h){}
  void see(bool clip,int y,int a,int b,const Mask& mask) {
    ++events;
    if(a>anchor || b<=anchor || mask!=full) return;
    ++witnesses;
    if(!clip) fill[y]={a,b};
    else if(fill[y].has(anchor)) cut[y]={max(fill[y].a,a),min(fill[y].b,b)};
  }
};

void study(pdl::DisplayList d) {
  // Unmodified whole-frame algorithm. Keep only root and the uncut blur.
  auto control=Execute(d,pose,Span).run("whole");
  auto expected=move(control[0].values);
  assert(digest(expected)==5693529382174023232ull);

  Execute e(d,pose,Span);
  const auto selected=selectPairs(e);
  assert(selected.size()==1);
  auto [target,front,child,back]=selected.at(0);
  auto old=move(control[target]);
  control.clear();
  // Fixture restrictions of reverse.cpp's three-lane comparator; the
  // candidate identities in the actual metadata test above use no ordinals.
  auto& layers=e.scene.layers;
  const auto& source=layers[target].items;
  assert(source.size()==1 && source[0].draw>=0 && d.nodes[layers[target].node].sigma==26);
  auto& path=e.data[source[0].draw].path;
  Reset watch(int(floor((path.bx0+path.bx1)/2)),e.h);
  cout<<"pairs "<<selected.size()<<" blur "<<target<<" front "<<front<<" child "<<child
      <<" anchor "<<watch.anchor<<'\n';
  for(int k=int(layers.size());k-->1;) {
    if(k==child) {
      int clip=layers[child].node;
      e.watchFill=back; e.watchClip=clip;
      e.watch=[&](int i,int y,int a,int b,const Mask& m){watch.see(i==clip,y,a,b,m);};
      e.layer(k);
      e.watch={}; e.watchFill=e.watchClip=-1;
    } else if(k==target) {
      auto [image,bill]=atmosphere(e,Fresh,k,&watch.cut);
      bill.print("terminal");
      assert(bill.source==261492 && bill.h==351348 && 3*bill.tH==42720171);
      assert(3*bill.tV<=66517173);
      e.outputs[k]=move(image);
    } else e.layer(k);
  }
  // Assertions below are post-hoc checks; no rendered foreground reads
  // participate in selecting the cut. Spot stale order/opacity/clip.
  auto& cover=e.outputs[front];
  L certified=0,verified=0;
  for(int y=0;y<e.h;++y) {
    auto band=watch.cut[y];
    if(band.empty()) continue;
    certified+=band.b-band.a;
    for(auto z:cover.plane.rows[y]) for(int x=max(z.a,band.a);x<min(z.b,band.b);++x) {
      assert(cover.values[z.offset+x-z.a][3]==1.f);
      ++verified;
    }
  }
  cout<<"maskRuns "<<watch.events<<" fullAnchorHits "<<watch.witnesses
      <<" certified "<<certified<<" verified "<<verified<<'\n';
  assert(certified>=212357 && verified==certified);
  assert(!differences(expected,root(e),"terminal_exact"));
  assert(e.s.rays==59168000);
  // Deliberately apply the old certificate after an opacity edit.
  for(auto& p:cover.values) for(float& c:p) c*=.5f;
  auto stale=root(e);
  e.outputs[target]=move(old);
  assert(differences(root(e),stale,"terminal_stale")>0);
  // The selector reads layer opacity directly, not from prepared paints.
  d.nodes[layers[front].node].layer_opacity=.5f;
  assert(selectPairs(e).empty());
}
}
int main(int argc,char** argv) {
  using namespace experiment;
  assert(argc==2 && nthreads()==1);
  cout<<unitbuf;
  Mask split=full; split[0]^=1;
  Reset t(7,4);
  for(int y=0;y<4;++y) t.see(false,y,2,15,y==1?split:full);
  t.see(true,0,4,18,full); t.see(true,1,4,18,full);
  t.see(true,2,1,7,full); t.see(true,2,8,13,full);
  t.see(true,3,4,18,split);
  assert(t.cut[0].a==4 && t.cut[0].b==15);
  for(int y=1;y<4;++y) assert(t.cut[y].empty());
  study(pdl::load(argv[1]));
}
