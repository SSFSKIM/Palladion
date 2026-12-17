// Child emission directly into an in-progress root. Only root edges need
// divergent state if a child always returns a resolved image pixel.
#define PUSH_STUDY
#include "support.cpp"
namespace experiment {
struct Part {
  Mask mask;
  Pixel p;
};
using Parts=vector<Part>;
struct EdgeCell {
  int i;
  Parts parts;
};
struct Page {array<int,64> id{};};
struct Root {
  int w,h,nx;
  vector<Pixel> out,early;
  vector<int> index;
  vector<Page> pages;
  vector<EdgeCell> edges;
  L lookups=0,indirect=0,writes=0,partVisits=0,splits=0,visits=0,opaque=0;
  L peakParts=0,survivors=0,maxCorner=0;
  Root(int width,int height,Pixel bg):w(width),h(height),nx((w+7)/8),
      out(w*h,bg),early(out),index(nx*((h+7)/8)) {}
  static void overP(Pixel& p,Pixel v){over(p.data(),bit_cast<C4>(v));}
  void feed(int x,int y,Pixel v,Mask mask) {
    ++visits;
    if(v==zero) return;
    int i=y*w+x;
    // Losing low-state control: replace every incoming partial coverage
    // by its mean before blending. No decision uses its output.
    Pixel approx=v;
    if(mask!=full) {
      int count=0; for(auto a:mask) count+=popcount(a);
      for(float& t:approx) t*=float(count)/NS;
    }
    overP(early[i],approx);
    ++lookups;
    int& slot=index[(y/8)*nx+x/8];
    if(!slot && mask==full) {overP(out[i],v);++writes;return;}
    if(!slot) {pages.emplace_back();slot=pages.size();}
    ++indirect;
    int& p=pages[slot-1].id[(y%8)*8+x%8];
    if(!p && mask==full) {overP(out[i],v);++writes;return;}
    if(!p) {
      edges.push_back({i,{{full,out[i]}}});
      p=edges.size();
    }
    auto& e=edges[p-1].parts;
    if(mask==full && v[3]==1) {
      ++opaque; e.resize(1); e.front()={full,v}; return;
    }
    size_t n=e.size();
    for(size_t j=0;j<n;++j) {
      ++partVisits;
      Part hit=e[j];
      for(int k=0;k<4;++k) hit.mask[k]&=mask[k];
      if(hit.mask==Mask{}) continue;
      overP(hit.p,v);
      if(hit.mask==e[j].mask) e[j]=hit;
      else {
        for(int k=0;k<4;++k) e[j].mask[k]^=hit.mask[k];
        e.push_back(hit); ++splits;
      }
    }
    maxCorner=max<L>(maxCorner,e.size());
    assert(e.size()<=NS);
  }
  void finish() {
    array<Pixel,NS> lane;
    for(auto& e:edges) {
      Mask seen{};
      survivors+=e.parts.size();
      peakParts+=e.parts.capacity()*sizeof(Part);
      for(auto& part:e.parts) {
        for(int j=0;j<4;++j) {
          assert(!(seen[j]&part.mask[j])); seen[j]|=part.mask[j];
          for(L bits=part.mask[j];bits;bits&=bits-1) lane[64*j+countr_zero(bits)]=part.p;
        }
      }
      assert(seen==full);
      for(int c=0;c<4;++c) {
        double a=0; for(auto v:lane) a+=v[c]; out[e.i][c]=float(a/NS);
      }
    }
  }
  void report() const {
    L diff=0,bytes=0;
    for(int i=0;i<w*h;++i) {
      diff+=early[i]!=out[i];
      bool changed=false;
      for(int c=0;c<4;++c) changed|=lround(double(early[i][c])*255)!=lround(double(out[i][c])*255);
      bytes+=changed;
    }
    L table=index.capacity()*sizeof(int)+pages.capacity()*sizeof(Page);
    L state=table+edges.capacity()*sizeof(EdgeCell)+peakParts;
    cout<<"root visits "<<visits<<" lookups "<<lookups<<" indirect "<<indirect<<" baseWrites "<<writes
        <<" partVisits "<<partVisits<<" splits "<<splits<<" reset "<<opaque<<" cells "<<edges.size()
        <<" maxParts "<<maxCorner<<" parts "<<survivors<<" tableB "<<table<<" stateB "<<state
        <<" fullLanesB "<<edges.size()*NS*sizeof(Pixel)<<" outB "<<out.size()*sizeof(Pixel)
        <<" earlyFloat "<<diff<<" earlyCodes "<<bytes<<'\n';
  }
};

void paintRoot(Execute& e,Root& root,const vector<Image>* swapControl=nullptr) {
  auto order=e.scene.layers[0].items;
  if(swapControl) {
    bool swapped=false;
    for(size_t q=1;q<order.size();++q) {
      int a=order[q-1].layer,b=order[q].layer;
      if(a<0 || b<0) continue;
      auto& n=e.dl.nodes[e.scene.layers[a].node];
      auto& m=e.dl.nodes[e.scene.layers[b].node];
      if(n.group==4 && m.group==4 && n.filter==1 && m.filter==2) {
        swap(order[q-1],order[q]); swapped=true; break;
      }
    }
    assert(swapped);
  }
  for(auto it:order) {
    if(it.draw>=0) {
      int i=it.draw;
      auto& d=e.data[i];
      if(d.paint.transparent()) continue;
      for(int y=d.path.row0;y<d.path.row1;++y)
        e.runs(i,y,e.dl.nodes[i].fill_rule,0,e.w,[&](int a,int b,Mask mask) {
          for(int x=a;x<b;++x) root.feed(x,y,bit_cast<Pixel>(d.paint.at(x+.5,y+.5)),mask);
        });
      continue;
    }
    // Materialize only nested children. All W-illus depth-two groups
    // are leaves, so a direct implementation suffices.
    int i=it.layer;
    if(swapControl) {
      auto& im=swapControl->at(i);
      for(int y=0;y<e.h;++y) for(auto z:im.plane.rows[y])
        for(int x=z.a;x<z.b;++x) root.feed(x,y,im.values[z.offset+x-z.a],full);
      continue;
    }
    for(auto child:e.scene.layers[i].items) if(child.layer>=0) {
      for(auto t:e.scene.layers[child.layer].items) assert(t.draw>=0);
      e.outputs[child.layer]=Image(e.h);
      e.layer(child.layer);
    }
    e.outputs[i]=Image(e.h);
    e.emit=[&](int x,int y,Pixel p){root.feed(x,y,p,full);};
    e.layer(i);
    e.emit={};
    assert(e.outputs[i].values.empty());
    e.outputs[i]=Image(0);
    for(auto child:e.scene.layers[i].items)
      if(child.layer>=0) e.outputs[child.layer]=Image(0);
  }
  root.finish();
}

void trial(const char* tag,const pdl::DisplayList& dl,int f,bool lose=false) {
  cout<<"case "<<tag<<" pose "<<f<<'\n';
  Dense expected;
  L childB=0,childMax=0,active=0,parentMax=0,nestedMax=0;
  {
    Execute e(dl,f,Span);
    auto images=e.run("pull");
    auto mem=[&](int l){auto& im=images[l];return im.plane.bytes()+sizeof(Pixel)*im.values.capacity();};
    for(auto child:e.scene.layers[0].items) if(child.layer>=0) {
      L n=mem(child.layer),nest=0;
      for(auto branch:e.scene.layers[child.layer].items)
        if(branch.layer>=0) nest+=mem(branch.layer);
      childB+=n; childMax=max(childMax,n);
      nestedMax=max(nestedMax,nest);
      parentMax=max(parentMax,images[child.layer].plane.bytes()+nest);
      active+=images[child.layer].values.size();
    }
    expected=move(images[0].values);
    if(dl.frame_count==60) {
      Root wrong(e.w,e.h,bit_cast<Pixel>(premul8(dl.background)));
      paintRoot(e,wrong,&images);
      L changed=0,code=0;
      for(size_t i=0;i<expected.size();++i) {
        changed+=wrong.out[i]!=expected[i];
        bool diff=false;
        for(int c=0;c<3;++c)
          diff|=lround(double(wrong.out[i][c])*255)!=lround(double(expected[i][c])*255);
        code+=diff;
      }
      assert(code);
      cout<<"swappedGlowShadow float "<<changed<<" packed "<<code<<'\n';
    }
  }
  Execute e(dl,f,Span,true);
  Root root(e.w,e.h,bit_cast<Pixel>(premul8(dl.background)));
  paintRoot(e,root);
  assert(expected.size()==root.out.size());
  assert(memcmp(expected.data(),root.out.data(),expected.size()*sizeof(Pixel))==0);
  cout<<"matched "<<expected.size()<<" rootChildSites "<<active<<" simultaneousB "<<childB
      <<" largestB "<<childMax<<" maxInnerB "<<nestedMax<<" maxPendingB "<<parentMax
      <<" taps "<<e.s.taps<<" sampleRays "<<e.s.rays<<" endpoints "<<e.s.endpoints<<'\n';
  root.report();
  if(lose) {
    assert(root.edges.size()==expected.size() && root.maxCorner>=2);
    assert(root.early!=root.out);
  }
}
pdl::DisplayList stress() {
  // 384 disjoint vertical half-pixel slits at root, again after the
  // same grid's isolated shadow output. Every pixel divergent.
  auto d=fixture(4);
  vector<pdl::Node> direct(d.nodes.begin()+1,d.nodes.end()-1);
  d.nodes.insert(d.nodes.begin(),direct.begin(),direct.end());
  for(auto& n:direct) n.local.e=.125f;
  d.nodes.insert(d.nodes.end(),direct.begin(),direct.end());
  return d;
}
}
int main(int argc,char** argv) {
  using namespace experiment;
  assert(argc==3 && nthreads()==1);
  std::cout<<std::unitbuf;
  trial("nested",fixture(0),0);
  trial("slits",stress(),0,true);
  trial("original",pdl::load(argv[2]),51);
}
