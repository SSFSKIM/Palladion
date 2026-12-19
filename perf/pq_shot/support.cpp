// Scratch traversal under original PDL layer order. No renderer target or GPU.
#include <cassert>
#include <bit>
#include <iostream>
#include <limits>
#include "sample.h"
namespace experiment {
using namespace std;
using namespace ::ref;
using U=uint32_t;
using L=uint64_t;
using Pixel=array<float,4>;
using Mask=array<L,4>;
constexpr Mask full{~0ULL,~0ULL,~0ULL,~0ULL};
constexpr Pixel zero{};
static_assert(NS==256);
enum Mode {Canvas,Rect,Boxes,Hull,Span};
struct Stats {
  L paths=0,points=0,segments=0,itemRows=0,rays=0,endpoints=0,sorted=0,cmds=0,cmdBytes=0;
  L candidates=0,comparisons=0,merged=0,lists=0,emptyLists=0,mem=0;
  L clear=0,root=0,resolve=0,paint=0,child=0,skip=0,multisample=0,lanes=0;
  L h=0,v=0,zeroD=0,taps=0,blocks=0,lookups=0,out=0,occupied=0,clip=0;
  void print(const char* tag) const {
    cout<<tag<<" paths "<<paths<<" points "<<points<<" segments "<<segments<<" itemRows "<<itemRows
      <<" rays "<<rays<<" endpoints "<<endpoints<<" sort "<<sorted<<" cmds "<<cmds<<" peakCmdB "<<cmdBytes
      <<" offers "<<candidates<<" cmp "<<comparisons<<" merged "<<merged<<" lists "<<lists
      <<" empty "<<emptyLists<<" retainedB "<<mem<<'\n';
    cout<<tag<<" init "<<clear<<" root "<<root<<" resolve "<<resolve<<" paint "<<paint<<" child "<<child
      <<" skip "<<skip<<" expanded "<<multisample<<" lanes "<<lanes<<" H "<<h<<" V "<<v
      <<" accZero "<<zeroD<<" taps "<<taps<<" blocks "<<blocks<<" srcRows "<<lookups
      <<" out "<<out<<" occupied "<<occupied<<" clip "<<clip<<'\n';
  }
};
struct Range {int a,b,offset;};
using Row=vector<Range>;
struct Plane {
  vector<Row> rows;
  IRect box;
  int count=0;
  explicit Plane(int h):rows(h){}
  void add(Mode mode,Stats& s,int y,int a,int b) {
    if(a>=b) return;
    ++s.candidates;
    if(mode==Rect || mode==Canvas) {box=box|IRect{a,y,b,y+1}; return;}
    auto& row=rows[y];
    if(mode==Hull && !row.empty()) {
      row[0].a=min(row[0].a,a); row[0].b=max(row[0].b,b);
    } else row.push_back({a,b,0});
  }
  void seal(Mode mode,Stats& s,int y) {
    auto& row=rows[y];
    if(mode==Rect || mode==Canvas) {
      if(y>=box.y0 && y<box.y1) row.push_back({box.x0,box.x1,0});
    } else if(row.size()>1) {
      sort(row.begin(),row.end(),[&](auto a,auto b){++s.comparisons;return a.a<b.a;});
      int n=0;
      for(auto z:row) {
        if(n && row[n-1].b>=z.a) row[n-1].b=max(z.b,row[n-1].b);
        else row[n++]=z;
      }
      row.resize(n);
    }
    ++s.lists; s.emptyLists+=row.empty(); s.merged+=row.size();
    for(auto& z:row) {z.offset=count; count+=z.b-z.a;}
  }
  void finish(Mode mode,Stats& s,int w) {
    if(mode==Canvas) box={0,0,w,int(rows.size())};
    for(int y=0;y<int(rows.size());++y) seal(mode,s,y);
  }
  L bytes() const {
    L b=rows.capacity()*sizeof(Row);
    for(auto& r:rows) b+=r.capacity()*sizeof(Range);
    return b;
  }
};
struct Image {
  Plane plane;
  vector<Pixel> values;
  explicit Image(int h):plane(h){}
};
struct Op {int item,a,b,base; Mask mask;};
struct PathData {DevPath path; PaintEv paint;};
struct Execute {
  const pdl::DisplayList& dl;
  const Scene scene;
  int f,w,h;
  Mode mode;
  Stats s;
  vector<PathData> data;
  vector<Image> outputs;
  function<void(int,int,Pixel)> emit;
#ifdef TERMINAL_STUDY
  int watchFill=-1,watchClip=-1;
  function<void(int,int,int,int,const Mask&)> watch;
#endif
  vector<Pixel> content,hor,vert,lanes,row;
  vector<unsigned char> many;
  vector<Mask> flips;
  vector<int> touched;
  vector<Op> cmds;
  vector<float> alpha;
  vector<array<double,4>> acc;
  Xings xs;
  Execute(const pdl::DisplayList& d,int frame,Mode arm,bool lazy=false):dl(d),scene(dl),f(frame),w(dl.width),h(dl.height),
      mode(arm),data(dl.nodes.size()),content(w*h),hor(w*h),vert(w*h),lanes(w*NS),row(w),
      many(w),flips(w+1),alpha(w),acc(w) {
    // Deliberately dirty once; never blanket-reset per layer.
    Pixel poison; poison.fill(numeric_limits<float>::quiet_NaN());
    for(auto buf:{&content,&hor,&vert,&row,&lanes}) fill(buf->begin(),buf->end(),poison);
    fill(alpha.begin(),alpha.end(),poison[0]);
    for(auto& a:acc) a.fill(poison[0]);
    for(size_t i=0;i<scene.layers.size();++i) outputs.emplace_back(lazy?0:h);
    for(size_t i=0;i<data.size();++i) {
      auto& n=dl.nodes[i];
      bool draw=n.type==pdl::Draw;
      if(!draw && (n.type!=pdl::PushLayer || n.clip_path==pdl::kNoClip)) continue;
      auto m=device(dl,f,1,n.group,draw?n.local:n.clip_local);
      auto p=draw?n.path:n.clip_path;
      data[i].path=build_path(dl,p,m,h);
      ++s.paths; s.points+=dl.paths[p].point_count; s.segments+=data[i].path.n_segments;
      if(draw) data[i].paint=make_paint(dl,n.paint,n.opacity*dl.group(f,n.group).opacity,m);
    }
  }
  // Emit ranges of identical 256-lane masks directly from the transformed input.
  // No per-draw dense mask image, and no scanning the gap between two endpoints.
  template<class Emit> void runs(int i,int y,U rule,int lo,int hi,Emit emit) {
    auto& d=data[i].path;
    if(y<d.row0 || y>=d.row1 || d.empty) return;
    touched.clear(); s.rays+=NS;
#ifdef TERMINAL_STUDY
    const bool observe=i==watchFill || i==watchClip;
#endif
    for(int k=0;k<NS;++k) sample_runs(d,rule,y,k,xs,[&](int a,int b) {
      a=max(a,lo); b=min(b,hi);
      if(a>=b) return;
      for(int x:{a,b}) {
        auto& mask=flips[x];
        if(mask==Mask{}) touched.push_back(x);
        mask[k>>6]^=L(1)<<(k&63); ++s.endpoints;
      }
    });
    sort(touched.begin(),touched.end(),[&](int a,int b){++s.sorted;return a<b;});
    Mask mask{}; int last=0;
    for(int x:touched) {
      if(last<x && mask!=Mask{}) {
#ifdef TERMINAL_STUDY
        if(observe) watch(i,y,last,x,mask);
#endif
        emit(last,x,mask);
      }
      for(int k=0;k<4;++k) mask[k]^=flips[x][k];
      flips[x]={}; last=x;
    }
    assert(mask==Mask{});
  }
  void blend(int x,Pixel color,const Mask& mask) {
    if(mask==full && !many[x]) {
      over(row[x].data(),bit_cast<C4>(color)); return;
    }
    auto p=lanes.data()+x*NS;
    if(!many[x]) {
      many[x]=1; fill_n(p,NS,row[x]); ++s.multisample;
    }
    for(int k=0;k<4;++k) for(L bits=mask[k];bits;bits&=bits-1) {
      over(p[64*k+countr_zero(bits)].data(),bit_cast<C4>(color)); ++s.lanes;
    }
  }
  void renderRow(int layer,int y,const Row& sites,Pixel init) {
    for(auto z:sites) {
      fill(row.begin()+z.a,row.begin()+z.b,init);
      fill(many.begin()+z.a,many.begin()+z.b,0);
      s.clear+=z.b-z.a;
      if(!layer) s.root+=z.b-z.a;
    }
    for(auto& op:cmds) {
      if(op.item>=0) {
        auto& p=data[op.item].paint;
        s.paint+=op.b-op.a;
        for(int x=op.a;x<op.b;++x) blend(x,bit_cast<Pixel>(p.at(x+.5,y+.5)),op.mask);
      } else {
        auto& child=outputs[-op.item].values;
        s.child+=op.b-op.a;
        for(int x=op.a;x<op.b;++x) {
          Pixel col=child[op.base+x-op.a];
          if(col==zero) {++s.skip;continue;}
          blend(x,col,full);
        }
      }
    }
    for(auto z:sites) for(int x=z.a;x<z.b;++x) {
      Pixel p=row[x];
      if(many[x]) {
        array<double,4> sum{};
        for(int j=0;j<NS;++j) for(int k=0;k<4;++k) sum[k]+=lanes[x*NS+j][k];
        for(int k=0;k<4;++k) p[k]=float(sum[k]/NS);
      }
      content[y*w+x]=p; ++s.resolve;
    }
  }

  Plane raster(int l,IRect limit) {
    const auto& list=scene.layers[l].items;
    Plane c(h);
    vector<vector<int>> active(h);
    for(int j=0;j<int(list.size());++j) {
      auto [i,ch]=list[j];
      IRect b;
      if(i>=0) {
        if(data[i].paint.transparent()) continue;
        b=data[i].path.pix() & limit;
      } else {
        auto& p=outputs[ch].plane;
        b=p.box & limit;
      }
      if(b.empty()) continue;
      c.box=c.box|b;
      for(int y=b.y0;y<b.y1;++y) {active[y].push_back(j); ++s.itemRows;}
    }
    Pixel init{};
    if(!l || mode==Canvas) c.box={0,0,w,h};
    if(!l) init=bit_cast<Pixel>(premul8(dl.background));
    for(int y=c.box.y0;y<c.box.y1;++y) {
      cmds.clear();
      if(!l) c.add(mode,s,y,0,w);
      for(int j:active[y]) {
        auto [i,ch]=list[j];
        if(i>=0) {
          if(l && mode==Boxes) {
            IRect z=data[i].path.pix() & limit;
            c.add(mode,s,y,z.x0,z.x1);
          }
          runs(i,y,dl.nodes[i].fill_rule,limit.x0,limit.x1,[&](int a,int b,Mask m) {
            cmds.push_back({i,a,b,0,m});
            if(l && (mode==Span || mode==Hull)) c.add(mode,s,y,a,b);
          });
        } else {
          for(auto z:outputs[ch].plane.rows[y]) {
            int a=max(z.a,limit.x0),b=min(z.b,limit.x1);
            if(a>=b) continue;
            cmds.push_back({-ch,a,b,z.offset+a-z.a,full});
            if(l && mode!=Rect && mode!=Canvas) c.add(mode,s,y,a,b);
          }
        }
      }
      s.cmds+=cmds.size(); s.cmdBytes=max<L>(s.cmdBytes,cmds.capacity()*sizeof(Op));
      c.seal(mode,s,y);
      renderRow(l,y,c.rows[y],init);
    }
    return c;
  }

  template<int Chan> Plane pass(const Plane& src,const vector<double>& kernel,bool vertical) {
    int r=kernel.size()/2;
    Plane dst(h);
    if(mode==Rect && !src.box.empty()) {
      auto b=src.box;
      dst.box=vertical?IRect{b.x0,max(0,b.y0-r),b.x1,min(h,b.y1+r)}
                      :IRect{max(0,b.x0-r),b.y0,min(w,b.x1+r),b.y1};
    } else if(mode!=Canvas) {
      for(int y=0;y<h;++y) for(auto z:src.rows[y]) {
        if(!vertical) dst.add(mode,s,y,max(0,z.a-r),min(w,z.b+r));
        else for(int j=max(0,y-r);j<=min(h-1,y+r);++j) dst.add(mode,s,j,z.a,z.b);
      }
    }
    dst.finish(mode,s,w);
    auto& in=vertical?hor:content;
    auto& out=vertical?vert:hor;
    for(int y=0;y<h;++y) {
      if(dst.rows[y].empty()) continue;
      for(auto z:dst.rows[y]) {
        s.zeroD+=Chan*(z.b-z.a);
        for(int x=z.a;x<z.b;++x) for(int c=4-Chan;c<4;++c) acc[x][c]=0;
      }
      // Only visit a tap when its input address is defined. Horizontal
      // splat from x+t to x and vertical gather in the same order as reference.
      for(int t=-r;t<=r;++t) {
        int j=vertical?y+t:y,dx=vertical?0:t;
        if(j<0 || j>=h) continue;
        ++s.lookups;
        for(auto z:src.rows[j]) {
          int a=max(0,z.a-dx),b=min(w,z.b-dx);
          ++s.blocks;
          if(a>=b) continue;
          s.taps+=Chan*(b-a);
          double k=kernel[t+r];
          for(int x=a;x<b;++x) for(int c=4-Chan;c<4;++c)
            acc[x][c]+=k*in[j*w+x+dx][c];
        }
      }
      for(auto z:dst.rows[y]) for(int x=z.a;x<z.b;++x)
        for(int c=4-Chan;c<4;++c) out[y*w+x][c]=float(acc[x][c]);
    }
    (vertical?s.v:s.h)+=dst.count;
    return dst;
  }

  void layer(int l) {
    auto node=scene.layers[l].node;
    pdl::Node nd{};
    nd.clip_path=pdl::kNoClip;
    if(l) nd=dl.nodes[node];
    auto clip=nd.clip_path!=pdl::kNoClip;
    IRect canvas{0,0,w,h};
    IRect limit=clip && mode!=Canvas?data[node].path.pix() & canvas:canvas;
    bool blur=nd.filter==pdl::Blur,shadow=nd.filter==pdl::DropShadow;
    assert(nd.dx==trunc(nd.dx) && nd.dy==trunc(nd.dy));
    int dx=int(nd.dx),dy=int(nd.dy);
    float op=l?nd.layer_opacity*dl.group(f,nd.group).opacity:1.f;
    Plane c=raster(l,nd.filter?canvas:limit);
    Plane v(h);
    if(nd.filter) {
      assert(nd.sigma>0);
      auto k=gauss_kernel(nd.sigma);
      auto mid=blur?pass<4>(c,k,false):pass<1>(c,k,false);
      v=blur?pass<4>(mid,k,true):pass<1>(mid,k,true);
    }
    Image& image=outputs[l];
    auto& dest=image.plane;
    auto include=[&](const Plane& p,int ox,int oy) {
      for(int y=0;y<h;++y) {
        if(y+oy<limit.y0 || y+oy>=limit.y1) continue;
        for(auto z:p.rows[y]) dest.add(mode,s,y+oy,max(limit.x0,z.a+ox),min(limit.x1,z.b+ox));
      }
    };
    if(!blur) include(c,0,0);
    if(nd.filter) include(v,dx,dy);
    dest.finish(mode,s,w);
    if(!emit) image.values.reserve(dest.count);
    C4 tint=premul8(nd.shadow_rgba);
    Row empty;
    for(int y=0;y<h;++y) {
      auto& spans=dest.rows[y];
      if(spans.empty()) continue;
      dest.box=dest.box|IRect{spans.front().a,y,spans.back().b,y+1};
      if(clip) {
        fill_n(alpha.begin(),w,0.f); s.clip+=w;
        runs(node,y,nd.clip_rule,0,w,[&](int a,int b,Mask m) {
          int count=0; for(auto bits:m) count+=popcount(bits);
          fill(alpha.begin()+a,alpha.begin()+b,float(count)/NS);
          s.clip+=b-a;
        });
      }
      auto& rowC=c.rows[y];
      const Row& rowV=y-dy>=0 && y-dy<h?v.rows[y-dy]:empty;
      size_t ic=0,iv=0;
      auto present=[](const Row& a,size_t& k,int x) {
        while(k<a.size() && a[k].b<=x) ++k;
        return k<a.size() && a[k].a<=x;
      };
      for(auto z:spans) for(int x=z.a;x<z.b;++x) {
        Pixel p{};
        if(!blur && present(rowC,ic,x)) p=content[y*w+x];
        if(nd.filter && present(rowV,iv,x-dx)) {
          auto& q=vert[(y-dy)*w+x-dx];
          if(blur) p=q;
          if(shadow) {
            Pixel a=bit_cast<Pixel>(scale(tint,q[3]));
            float ia=1-p[3];
            for(int k=0;k<4;++k) p[k]+=ia*a[k];
          }
        }
        if(clip) for(float& value:p) value*=alpha[x];
        if(op!=1) for(float& value:p) value*=op;
        for(auto value:p) assert(isfinite(value));
        if(emit) emit(x,y,p);
        else image.values.push_back(p);
        ++s.out; s.occupied+=p!=zero;
      }
    }
    assert(image.values.size()==size_t(emit?0:dest.count));
    s.mem+=dest.bytes()+image.values.capacity()*sizeof(Pixel);
  }

  vector<Image> run(const char* name) {
    for(int i=int(outputs.size());i-->0;) layer(i);
    s.print(name);
    assert(outputs[0].plane.count==w*h);
    return move(outputs);
  }
};

// Independent dense materialization for small fixtures: raw sample array,
// literal Gaussian loops, no support metadata, no sparse reader.
using Dense=vector<Pixel>;
Dense oracle(const pdl::DisplayList& dl,const Scene& sc,int l) {
  int w=dl.width,h=dl.height,n=w*h;
  Dense samples(n*NS,l?Pixel{}:bit_cast<Pixel>(premul8(dl.background)));
  for(auto [i,ch]:sc.layers[l].items) {
    if(i<0) {
      auto child=oracle(dl,sc,ch);
      for(int p=0;p<n;++p) for(int k=0;k<NS;++k)
        over(samples[p*NS+k].data(),bit_cast<C4>(child[p]));
      continue;
    }
    auto& d=dl.nodes[i];
    auto m=device(dl,0,1,d.group,d.local);
    auto p=make_paint(dl,d.paint,d.opacity*dl.group(0,d.group).opacity,m);
    auto path=build_path(dl,d.path,m,h);
    Xings xs;
    for(int y=0;y<h;++y) for(int k=0;k<NS;++k) sample_runs(path,d.fill_rule,y,k,xs,[&](int a,int b) {
      for(int x=max(0,a);x<min(b,w);++x) over(samples[(y*w+x)*NS+k].data(),p.at(x+.5,y+.5));
    });
  }
  Dense out(n);
  for(int i=0;i<n;++i) for(int c=0;c<4;++c) {
    double sum=0; for(int k=0;k<NS;++k) sum+=samples[i*NS+k][c];
    out[i][c]=float(sum/NS);
  }
  if(!l) return out;
  auto& layer=dl.nodes[sc.layers[l].node];
  if(layer.filter) {
    vector<float> buf;
    for(auto p:out) buf.insert(buf.end(),p.begin(),p.end());
    if(layer.filter==1) {
      gauss_blur(buf,w,h,layer.sigma,0,4);
      for(int p=0;p<n;++p) copy_n(&buf[p*4],4,out[p].begin());
    } else {
      gauss_blur(buf,w,h,layer.sigma,3,1);
      for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
        int u=x-int(layer.dx),v=y-int(layer.dy);
        if(u<0 || v<0 || u>=w || v>=h) continue;
        Pixel shade=bit_cast<Pixel>(scale(premul8(layer.shadow_rgba),buf[(v*w+u)*4+3]));
        auto& dest=out[y*w+x];
        over(shade.data(),bit_cast<C4>(dest)); dest=shade;
      }
    }
  }
  if(layer.clip_path!=pdl::kNoClip) {
    vector<int> count(n);
    auto path=build_path(dl,layer.clip_path,device(dl,0,1,layer.group,layer.clip_local),h);
    Xings xs;
    for(int y=0;y<h;++y) for(int k=0;k<NS;++k) sample_runs(path,layer.clip_rule,y,k,xs,[&](int a,int b) {
      for(int x=max(0,a);x<min(b,w);++x) ++count[y*w+x];
    });
    for(int i=0;i<n;++i) for(float& v:out[i]) v*=float(count[i])/NS;
  }
  for(auto& p:out) for(float& v:p) v*=layer.layer_opacity*dl.group(0,layer.group).opacity;
  return out;
}

void equal(const Image& a,const Image& b,int w,int h) {
  for(int y=0;y<h;++y) {
    auto& u=a.plane.rows[y]; auto& v=b.plane.rows[y];
    size_t p=0,q=0;
    auto get=[](const auto& image,const Row& r,size_t& j,int x) {
      while(j<r.size() && r[j].b<=x) ++j;
      return j<r.size() && r[j].a<=x ? image.values[r[j].offset+x-r[j].a] : zero;
    };
    for(int x=0;x<w;++x) {
      auto l=get(a,u,p,x),r=get(b,v,q,x);
      assert(memcmp(l.data(),r.data(),sizeof(Pixel))==0);
    }
  }
}

pdl::DisplayList fixture(int kind) {
  pdl::DisplayList d{};
  d.width=kind?384:47; d.height=kind?216:35;
  d.frame_count=d.n_groups=1; d.groups.push_back({pdl::Affine{},1.f});
  d.background[0]=9; d.background[1]=15; d.background[2]=37; d.background[3]=255;
  pdl::Paint p{}; p.rgba[0]=230; p.rgba[1]=140; p.rgba[2]=43; p.rgba[3]=210;
  d.paints.push_back(p);
  auto rect=[&](float x,float y,float w,float h) {
    pdl::Path path{U(d.verbs.size()),5,U(d.points.size()/2),4,{}};
    d.verbs.insert(d.verbs.end(),{0,1,1,1,4});
    d.points.insert(d.points.end(),{x,y,x+w,y,x+w,y+h,x,y+h});
    d.paths.push_back(path); return U(d.paths.size()-1);
  };
  auto draw=[&](float x,float y,float w,float h) {
    pdl::Node n{}; n.path=rect(x,y,w,h); n.opacity=.91f; d.nodes.push_back(n);
  };
  auto push=[&](U filter,float sigma,int dx,int dy,U clip=pdl::kNoClip) {
    pdl::Node n{}; n.type=1; n.layer_opacity=.875f; n.filter=filter; n.sigma=sigma;
    n.dx=dx; n.dy=dy; n.shadow_rgba[0]=80; n.shadow_rgba[1]=90;
    n.shadow_rgba[2]=130; n.shadow_rgba[3]=175; n.clip_path=clip;
    d.nodes.push_back(n);
  };
  auto pop=[&]() {pdl::Node n{}; n.type=2; d.nodes.push_back(n);};
  if(!kind) {
    draw(2.125f,4,24.25f,17);
    push(2,2,-5,4);
    push(1,1,0,0,rect(3.375f,0,38.25f,30.5f));
    draw(1.375f,-1,4,8); draw(37.25f,24,9,12); pop();
    draw(12.1f,22,2.5f,2.5f); pop();
    push(1,3,0,0); draw(-100,0,1,1); pop(); // must not revive stale data
    draw(43,1,2,3);
  } else {
    push(2,2,-3,5);
    if(kind==1) {
      for(float y:{0.f,105.f,215.f}) for(float x:{.25f,200.5f,383.f}) draw(x,y,1,1);
    } else if(kind==2) {
      for(int y=0;y<216;y+=5) for(int x=0;x<384;x+=5) draw(x+.25f,y+.25f,.5f,.5f);
    } else if(kind==3) {
      // A single path with two islands and a nearly canvas-sized bound.
      U a=rect(2,1,2,2); rect(381,214,2,2);
      d.paths[a].point_count*=2; d.paths[a].verb_count*=2;
      pdl::Node n{}; n.path=a; n.opacity=1; d.nodes.push_back(n);
    } else {
      // Disconnected subpixel islands touch every column; support cannot help.
      for(int x=0;x<384;++x) draw(x+.25f,0,.5f,216);
    }
    pop();
  }
  return d;
}
void compare(const char* label,const pdl::DisplayList& dl,int f,bool synthetic,bool tiny=false) {
  cout<<"case "<<label<<" pose "<<f<<'\n';
  auto control=Execute(dl,f,Rect).run("rect");
  Pixel bg=bit_cast<Pixel>(premul8(dl.background));
  assert(any_of(control[0].values.begin(),control[0].values.end(),[&](Pixel p){return p!=bg;}));
  assert(any_of(control[1].values.begin(),control[1].values.end(),[](Pixel p){return p[3]>0;}));
  if(tiny) {
    auto expected=oracle(dl,Scene(dl),0);
    assert(expected.size()==control[0].values.size());
    assert(memcmp(expected.data(),control[0].values.data(),expected.size()*sizeof(Pixel))==0);
    assert(control[0].values.back()==bit_cast<Pixel>(premul8(dl.background)));
    assert(control[2].values.size()>0 && control[3].values.empty());
    // Outside the direct fill, inside the blurred clipped halo; then
    // outside even the clip, inside the translated parent shadow.
    assert(expected[2*47+6]!=bg && expected[9*47]!=bg);
  }
  for(auto mode:{Canvas,Boxes,Hull,Span}) {
    if(!synthetic && mode==Canvas) continue;
    auto trial=Execute(dl,f,mode).run(mode==Canvas?"canvas":mode==Boxes?"boxes":mode==Hull?"hull":"span");
    assert(trial.size()==control.size());
    for(size_t i=0;i<control.size();++i) equal(trial[i],control[i],dl.width,dl.height);
  }
  L hash=1469598103934665603ull;
  for(auto p:control[0].values) for(float v:p)
    hash=(hash^bit_cast<U>(v))*1099511628211ull;
  cout<<"matched "<<control.size()<<" rootPixels "<<control[0].values.size()<<" hash "<<hash<<'\n';
}
}
#ifndef PUSH_STUDY
int main(int argc,char** argv) {
  using namespace experiment;
  assert(argc==3 && nthreads()==1);
  std::cout<<std::unitbuf;
  compare("nested",fixture(0),0,true,true);
  compare("islands",fixture(1),0,true);
  compare("crowded",fixture(2),0,true);
  compare("compound",fixture(3),0,true);
  compare("slits",fixture(4),0,true);
  auto d=pdl::load(argv[2]);
  compare("original",d,51,false);
}
#endif
