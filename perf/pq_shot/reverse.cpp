// W-illus f51 ONLY: pin checked by the runner. No claim for arbitrary scenes.
#define PUSH_STUDY
#include "support.cpp"
namespace experiment {
constexpr int cx=420,cy=340,rad=260,R=78,pose=51;
constexpr int stars=1,air=3,globe=4;
using Words=array<U,4>;
L digest(const Dense& p) {
  L a=1469598103934665603ull;
  for(auto v:p) for(float c:v) a=(a^bit_cast<U>(c))*1099511628211ull;
  return a;
}
L differences(const Dense& a,const Dense& b,const char* name) {
  assert(a.size()==b.size());
  L changed=0,byte=0; float worst=0;
  for(size_t i=0;i<a.size();++i) {
    if(bit_cast<Words>(a[i])==bit_cast<Words>(b[i])) continue;
    ++changed; bool diff=false;
    for(int j=0;j<4;++j) {
      float v=a[i][j],w=b[i][j];
      assert(isfinite(v)&&isfinite(w));
      worst=max(worst,abs(v-w));
      auto code=[](float x){return lround(clamp(double(x),0.,1.)*255);};
      diff|=code(v)!=code(w);
    }
    byte+=diff;
  }
  cout<<name<<" sites "<<a.size()<<" unequal "<<changed<<" rgba8 "<<byte
      <<" peak "<<worst<<" hash "<<digest(b)<<'\n';
  return changed;
}
struct Bill {
  L source=0,h=0,v=0,tH=0,tV=0,flatH=0,flatV=0,rangeTests=0,transpose=0,maskRuns=0;
  void print(const char* tag) const {
    cout<<tag<<" source "<<source<<" h "<<h<<" v "<<v<<" constantHV "<<flatH<<"/"<<flatV
      <<" channelTermsHV "<<3*tH<<"/"<<3*tV<<" total "<<3*(tH+tV)
      <<" rangeTests "<<rangeTests<<" transpose "<<transpose<<" maskRuns "<<maskRuns<<'\n';
  }
};
enum Arm {Fresh,Reverse,Wrong};
using Result=pair<Image,Bill>;
struct Band;
Result atmosphere(Execute&,Arm,int target=air,const vector<Band>* terminal=nullptr);
pdl::DisplayList prune(const pdl::DisplayList&);

Dense root(Execute& e) {
  e.outputs[0]=Image(e.h); e.layer(0);
  assert(e.outputs[0].values.size()==size_t(e.w*e.h));
  return move(e.outputs[0].values);
}
void compareStudy(const pdl::DisplayList& d) {
  auto reduced=prune(d);
  auto original=Execute(d,pose,Span).run("whole");
  assert(original.size()==53 && digest(original[0].values)==5693529382174023232ull);
  auto expected=move(original[0].values);
  auto oldAir=move(original[air]),oldStars=move(original[stars]);
  original.clear();
  Execute e(reduced,pose,Span);
  for(int i=int(e.outputs.size());i-->1;) if(i!=air) e.layer(i);
  e.s.print("withoutAirAndRoot");
  // Audit the producer certificate independently of its use for pruning.
  L opaque=0;
  auto& cover=e.outputs[globe];
  for(int y=0;y<e.h;++y) for(auto z:cover.plane.rows[y])
    for(int x=z.a;x<z.b;++x) if((x-cx)*(x-cx)+(y-cy)*(y-cy)<=rad*rad) {
      assert(cover.values[z.offset+x-z.a][3]==1.f); ++opaque;
    }
  cout<<"verified opaque "<<opaque<<'\n'; assert(opaque==212357);
  auto [base,f]=atmosphere(e,Fresh);
  equal(base,oldAir,e.w,e.h); f.print("fresh");
  auto [cut,r]=atmosphere(e,Reverse); r.print("reverse");
  auto [bad,b]=atmosphere(e,Wrong);
  e.outputs[air]=move(bad);
  assert(differences(expected,root(e),"wrong_no_source_halo")>0);
  e.outputs[air]=move(cut);
  auto actual=root(e);
  assert(!differences(expected,actual,"correct"));
  cout<<"saved IHV "<<f.source-r.source<<"/"<<f.h-r.h<<"/"<<f.v-r.v
      <<" terms "<<3*((f.tH-r.tH)+(f.tV-r.tV))<<'\n';
  assert(f.source-r.source==76957 && f.h-r.h==132489 && f.v-r.v==212357);
  assert(f.tH>=r.tH+882330 && f.tV>=r.tV+15196458);
  // A post-filter opacity edit makes a stale certificate unsound.
  for(auto& p:cover.values) for(auto& c:p) c*=.5f;
  auto stale=root(e);
  e.outputs[air]=move(oldAir); e.outputs[stars]=move(oldStars);
  assert(differences(root(e),stale,"stale_after_reveal")>0);
}

struct Band {
  int a=0,b=0; // [a,b)
  bool empty() const {return a>=b;}
  bool has(int x) const {return a<=x && x<b;}
  void include(int lo,int hi) {
    if(empty()) {a=lo;b=hi;}
    else {assert(lo==b);b=hi;} // this one convex source only
  }
};
// Analytic overwriter validated in demand.md for these pinned paths and stops.
// Read actual transformed control boxes, not a baked skip list or a past image.
pdl::DisplayList prune(const pdl::DisplayList& d) {
  Scene s(d);
  auto layer=[&](int l)->const auto& {return d.nodes.at(s.layers.at(l).node);};
  assert(d.width==1920 && d.height==1080 && s.layers.size()==53);
  auto& order=s.layers[0].items;
  assert(order.at(1).layer==stars && order.at(4).layer==air && order.at(5).layer==globe);
  assert(layer(stars).filter==pdl::DropShadow && layer(stars).sigma==3 &&
         !layer(stars).dx && !layer(stars).dy);
  assert(layer(air).filter==pdl::Blur && layer(air).sigma==26 && layer(air).layer_opacity==1);
  assert(layer(globe).filter==pdl::DropShadow && layer(globe).layer_opacity==1 &&
         s.layers[globe].items.size()==1 && s.layers[globe].items[0].layer==globe+1);
  assert(layer(globe+1).clip_path!=pdl::kNoClip && layer(globe+1).layer_opacity==1);
  auto& sky=s.layers[stars].items;
  assert(sky.size()==254);
  vector<bool> omit(d.nodes.size()); L count=0,points=0;
  cout<<"omitted";
  for(size_t k=0;k<sky.size();++k) {
    int i=sky[k].draw; auto& n=d.nodes.at(i); auto& p=d.paths.at(n.path);
    auto m=device(d,pose,1,n.group,n.local);
    assert(m.a==m.d && m.a>0 && !m.b && !m.c);
    for(U j=p.point_start;j<p.point_start+p.point_count;++j) {
      float x=d.points[2*j],y=d.points[2*j+1];
      assert(p.bbox[0]<=x && x<=p.bbox[2] && p.bbox[1]<=y && y<=p.bbox[3]);
      ++points;
    }
    double a,b,c,l;
    m.apply(p.bbox[0],p.bbox[1],a,b); m.apply(p.bbox[2],p.bbox[3],c,l);
    int pad=int(ceil(max(c-a,l-b)/2+.01))+1+9;
    int u=int(ceil(abs((a+c)/2-cx)))+pad,v=int(ceil(abs((b+l)/2-cy)))+pad;
    if(u*u+v*v<=rad*rad) {omit[i]=true; ++count; cout<<" "<<k;}
  }
  cout<<" draws "<<count<<" pointsChecked "<<points<<'\n';
  assert(count==29);
  auto out=d; out.nodes.clear();
  for(size_t i=0;i<d.nodes.size();++i) if(!omit[i]) out.nodes.push_back(d.nodes[i]);
  return out;
}

Result atmosphere(Execute& e,Arm arm,int target,const vector<Band>* terminal) {
  Bill bill;
  auto& list=e.scene.layers[target].items;
  assert(list.size()==1);
  const int i=list[0].draw,w=e.w,h=e.h;
  auto& paint=e.data.at(i).paint;
  assert(paint.kind==pdl::Solid);
  Pixel ink=bit_cast<Pixel>(paint.solid);
  assert(ink[2]==ink[3] && ink[3]>.8f);
  const auto kernel=gauss_kernel(26);
  assert(kernel.size()==2*R+1);
  // Charge one ordered 3-channel dot per axis for a constant footprint.
  auto uniform=[&](Pixel p) {
    Pixel z{};
    for(int c=0;c<3;++c) {
      double sum=0; for(double k:kernel) sum+=k*p[c]; z[c]=float(sum);
    }
    z[3]=z[2]; return z;
  };
  auto flatH=uniform(ink),flatV=uniform(flatH);
  bill.tH=bill.tV=kernel.size();
  array<int16_t,2*rad+1> halfWidth{};
  if(arm!=Fresh)
    for(int y=-rad;y<=rad;++y) halfWidth[y+rad]=int(sqrt(rad*rad-y*y));
  auto hole=[&](int y,int stage)->Band {
    if(arm==Fresh) return terminal && stage==2?terminal->at(y):Band{};
    int v=abs(y-cy)+(stage==2 || (stage==0 && arm==Wrong)?0:R);
    if(v>rad) return {};
    int u=halfWidth[v+rad]-(stage==0 && arm==Reverse?R:0);
    if(u<0) return {};
    return {cx-u,cx+u+1};
  };
  auto outside=[&](Band z,Band cut,auto fn) {
    ++bill.rangeTests;
    if(cut.empty() || cut.a>=z.b || cut.b<=z.a) fn(z.a,z.b);
    else {
      if(z.a<cut.a) fn(z.a,cut.a);
      if(z.b>cut.b) fn(cut.b,z.b);
    }
  };
  // Poison only for verification. Never read a removed source or H dot.
  Pixel poison; poison.fill(numeric_limits<float>::quiet_NaN());
  for(auto p:{&e.content,&e.hor,&e.vert}) fill(p->begin(),p->end(),poison);
  vector<Band> src(h),solid(h),hCol(w),vRows(h),vFlat(h);
  auto bounds=e.data[i].path.pix() & IRect{0,0,w,h};
  for(int y=bounds.y0;y<bounds.y1;++y) {
    Band miss=hole(y,0);
    e.runs(i,y,e.dl.nodes[i].fill_rule,0,w,[&](int a,int b,Mask mask) {
      ++bill.maskRuns;
      src[y].include(a,b);
      if(mask==full) solid[y].include(a,b);
      outside({a,b},miss,[&](int x0,int x1) {
        int n=0; for(auto word:mask) n+=popcount(word);
        Pixel v{}; for(int c=0;c<4;++c) v[c]=float(double(ink[c])*n/NS);
        // A single solid on transparent; the double sum is exact.
        fill(e.content.begin()+y*w+x0,e.content.begin()+y*w+x1,v);
        bill.source+=x1-x0;
      });
    });
    if(src[y].empty()) continue;
    Band span{max(0,src[y].a-R),min(w,src[y].b+R)};
    Band plateau{solid[y].a+R,solid[y].b-R};
    for(int x=span.a;x<span.b;++x) {hCol[x].include(y,y+1); ++bill.transpose;}
    outside(span,hole(y,1),[&](int a,int b) {
      for(int x=a;x<b;++x) {
        ++bill.h;
        Pixel& out=e.hor[y*w+x];
        if(plateau.has(x) && arm!=Wrong) {out=flatH;++bill.flatH;continue;}
        array<double,3> sum{};
        int lo=max(x-R,src[y].a),hi=min(x+R+1,src[y].b);
        for(int j=lo;j<hi;++j) {
          if(arm==Wrong && miss.has(j)) continue;
          for(int c=0;c<3;++c) sum[c]+=kernel[j-x+R]*e.content[y*w+j][c];
          ++bill.tH;
        }
        for(int c=0;c<3;++c) out[c]=float(sum[c]);
        out[3]=out[2]; assert(isfinite(out[3]));
      }
    });
  }
  // Intersect the horizontal constant runs across each vertical footprint.
  for(int y=0;y<h;++y) {
    Band all{0,w};
    for(int j=y-R;j<=y+R;++j) {
      ++bill.rangeTests;
      if(j<0 || j>=h || solid[j].empty()) {all={};break;}
      all.a=max(all.a,solid[j].a+R);
      all.b=min(all.b,solid[j].b-R);
      if(all.empty()) break;
    }
    vFlat[y]=all;
  }
  for(int x=0;x<w;++x) {
    auto z=hCol[x]; if(z.empty()) continue;
    for(int y=max(0,z.a-R);y<min(h,z.b+R);++y) {
      ++bill.transpose; vRows[y].include(x,x+1);
    }
  }
  Image image(h);
  for(int y=0;y<h;++y) {
    if(vRows[y].empty()) continue;
    outside(vRows[y],hole(y,2),[&](int a,int b) {
      image.plane.add(Span,e.s,y,a,b);
      for(int x=a;x<b;++x) {
        ++bill.v;
        if(vFlat[y].has(x) && arm!=Wrong) {image.values.push_back(flatV); ++bill.flatV;continue;}
        array<double,3> sum{};
        int lo=max(y-R,hCol[x].a),hi=min(y+R+1,hCol[x].b);
        for(int j=lo;j<hi;++j)
          for(int c=0;c<3;++c) sum[c]+=kernel[j-y+R]*e.hor[j*w+x][c];
        bill.tV+=hi-lo;
        Pixel p{}; for(int c=0;c<3;++c) p[c]=float(sum[c]);
        p[3]=p[2]; assert(isfinite(p[3])); image.values.push_back(p);
      }
    });
    image.plane.box=image.plane.box|IRect{vRows[y].a,y,vRows[y].b,y+1};
  }
  image.plane.finish(Span,e.s,w);
  assert(size_t(image.plane.count)==image.values.size());
  return {move(image),bill};
}
}
#ifndef TERMINAL_STUDY
int main(int argc,char** argv) {
  using namespace experiment;
  assert(argc==2 && nthreads()==1);
  cout<<unitbuf;
  compareStudy(pdl::load(argv[1]));
}
#endif
