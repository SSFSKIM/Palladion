#include <climits>
// N5 isolated group study. Not part of the renderer. See probe.sh.
#include <algorithm>
#include <bit>
#include <cassert>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include "model.h"
#include "pdl.h"
namespace tier0n::judge {
#include "quantize.inc"
}
static bool ordinary=false;
static void record(unsigned,int,int,bool,unsigned,uint64_t);
#include "instrument.inc"

using namespace std;
namespace t=palladion::render::tier0;
namespace cv=palladion::curve;
namespace g=tier0n::g2;
using C=g::C4;
using F=array<float,4>;
using M=uint64_t;
constexpr unsigned U=t::kFixedOne;
constexpr M full=~M{};
enum Mode { Unlimited, Always, Selective, Flat };
int W,H,frameNo,zoom;
pdl::DisplayList file;
void require(bool ok,const char* why){ if(!ok)throw runtime_error(why); }
struct Rect {
    int x0=INT_MAX,y0=INT_MAX,x1=0,y1=0;
    int width()const{return max(0,x1-x0);}
    int size()const{return width()*max(0,y1-y0);}
    void point(int x,int y){
        x0=min(x0,x);y0=min(y0,y);x1=max(x1,x+1);y1=max(y1,y+1);
    }
    void add(Rect b){if(b.size()){point(b.x0,b.y0);point(b.x1-1,b.y1-1);}}
    int offset(int p)const{return (p/W-y0)*width()+p%W-x0;}
    template<class Fn> void each(Fn fn)const{
        for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)fn(y*W+x);
    }
};
struct Edge {M mask;int p;unsigned cov;};
struct Run {int start,end;};
struct Shape {
    Rect box;
    vector<Run> runs;
    vector<Edge> edges;
    pdl::Node node{};
    pdl::Affine map;
    bool clip=false;
};
vector<Shape> shapes;
static void record(unsigned i,int x,int y,bool edge,unsigned cov,M m){
    auto& s=shapes.at(i);
    int p=y*W+x;
    s.box.point(x,y);
    if(edge)s.edges.push_back({m,p,cov});
    else if(!s.runs.empty()&&s.runs.back().end==p)++s.runs.back().end;
    else s.runs.push_back({p,p+1});
}
struct Layer {
    pdl::Node op{};
    vector<int> entries; // draw or -(child+1)
    int clip=-1,domain=0;
    Rect src,out;
    vector<uint16_t> local;
    bool blur()const{return op.filter==pdl::Blur;}
    bool shadow()const{return op.filter==pdl::DropShadow;}
    int radius()const{return int(ceil(3*op.sigma*zoom));}
    int dx()const{return int(op.dx*zoom);}
    int dy()const{return int(op.dy*zoom);}
};
vector<Layer> tree;
vector<uint8_t> boundary;
struct Geometry {
    long clipFull=0,clipEdge=0,localSimple=0,promote=0,childSimple=0,childPromote=0;
    long layers=0,blurs=0,shadows=0,clips=0,gradients=0;
} bill;
void measure(int id,int domain){
    Layer& a=tree[id];
    if(id){++bill.layers;bill.blurs+=a.blur();bill.shadows+=a.shadow();}
    a.domain=a.blur()?id:domain;
    for(int e:a.entries){
        if(e>=0)a.src.add(shapes[e].box);
        else {measure(~e,a.domain);a.src.add(tree[~e].out);}
    }
    if(!id){a.src={0,0,W,H};}
    a.out=a.src;
    if(a.op.filter&&a.src.size()){
        require(a.dx()==a.op.dx*zoom&&a.dy()==a.op.dy*zoom,"fractional shadow offset");
        int r=a.radius();
        a.out.add({max(0,a.src.x0+a.dx()-r),max(0,a.src.y0+a.dy()-r),
                   min(W,a.src.x1+a.dx()+r),min(H,a.src.y1+a.dy()+r)});
    }
    a.local.resize(a.out.size());
    auto touch=[&](int p,int n){
        auto& c=a.local.at(a.out.offset(p));
        require(c+n<65536,"edge count");
        c+=n;
        if(id&&!a.blur())boundary[p]=1;
    };
    for(int e:a.entries){
        if(e>=0){for(auto d:shapes[e].edges)touch(d.p,1);}
        else if(const Layer& b=tree[~e];!b.blur()){
            b.out.each([&](int p){int k=b.local[b.out.offset(p)];if(k)touch(p,k);});
        }
    }
    if(a.clip>=0){
        require(!a.op.filter,"combined clip/filter outside fixture");
        auto& clip=shapes[a.clip];
        ++bill.clips;
        for(auto r:clip.runs)bill.clipFull+=r.end-r.start;
        bill.clipEdge+=clip.edges.size();
        for(auto d:clip.edges){
            int x=d.p%W,y=d.p/W;
            if(x>=a.src.x0&&x<a.src.x1&&y>=a.src.y0&&y<a.src.y1)touch(d.p,2);
        }
    }
}
int demand(const Layer& a,int p){
    const Layer& d=tree[a.domain];
    return d.local[d.out.offset(p)];
}
void price(){
    for(auto& a:tree)for(int i:a.entries)if(i>=0)for(auto e:shapes[i].edges){
        if(a.local[a.out.offset(e.p)]==1){
            ++bill.localSimple;
            bool prom=demand(a,e.p)>=2;
            bill.promote+=prom;
            if(&a!=&tree[0]&&!a.blur()){++bill.childSimple;bill.childPromote+=prom;}
        }
    }
}
void prepare(bool abut){
    vector<cv::Path> paths;
    for(auto b:file.paths){
        vector<cv::Verb> vs;
        vector<cv::Point> ps;
        for(unsigned i=0;i<b.verb_count;++i)vs.push_back(cv::Verb(file.verbs[b.verb_start+i]));
        for(unsigned i=0;i<b.point_count;++i){
            auto k=2*(b.point_start+i);
            ps.push_back({file.points[k],file.points[k+1]});
        }
        paths.push_back(cv::Path::from(vs,ps));
    }
    t::DisplayList dl{W,H,{}};
    auto path=[&](pdl::Node n,bool clip){
        unsigned ix=clip?n.clip_path:n.path,rule=clip?n.clip_rule:n.fill_rule;
        auto m=file.device(frameNo,zoom,n.group,clip?n.clip_local:n.local);
        int i=int(shapes.size());
        Shape s;
        s.node=n;s.map=m;s.clip=clip;
        shapes.push_back(std::move(s));
        dl.draws.push_back({&paths.at(ix),{m.a,m.b,m.c,m.d,m.e,m.f},{0,0,0,.5f},rule?t::FillRule::EvenOdd:t::FillRule::NonZero,0});
        return i;
    };
    vector<int> stack{0};
    tree.emplace_back();
    auto push=[&](pdl::Node n){
        int id=int(tree.size());
        tree[stack.back()].entries.push_back(~id);
        tree.emplace_back();stack.push_back(id);
        tree[id].op=n;
        if(n.clip_path!=pdl::kNoClip)tree[id].clip=path(n,true);
    };
    int nd=0;
    for(auto n:file.nodes){
        if(n.type==pdl::Draw){
            bool isolate=abut&&(nd%2==0);
            if(isolate){
                pdl::Node a{};a.layer_opacity=1;a.clip_path=pdl::kNoClip;
                push(a);
            }
            bill.gradients+=file.paints.at(n.paint).kind!=0;
            tree[stack.back()].entries.push_back(path(n,false));
            if(isolate)stack.pop_back();
            ++nd;
        }else if(n.type==pdl::PushLayer)push(n);
        else {require(stack.size()>1,"pop");stack.pop_back();}
    }
    require(stack.size()==1,"unclosed");
    t::ThreadPool pool(1);
    g::Model model(pool);
    g::Output dummy;
    model.render(dl,{0,0,0,1},dummy);
    boundary.resize(W*H);
    measure(0,0);price();
    cout<<"geometry paths="<<nd<<" layers="<<bill.layers<<" blur="<<bill.blurs<<" shadow="<<bill.shadows
        <<" gradients="<<bill.gradients<<" clips="<<bill.clips<<" clipFull="<<bill.clipFull
        <<" clipEdge="<<bill.clipEdge<<" localSimple="<<bill.localSimple<<" promote="<<bill.promote
        <<" childSimple="<<bill.childSimple<<" childPromote="<<bill.childPromote<<endl;
}

C fix(F x){
    C c{};
    for(int k=0;k<4;++k)c[k]=t::to_fixed(clamp(x[k],0.f,1.f));
    return c;
}
F premul(const uint8_t* bytes,float opacity=1){
    float a=bytes[3]/255.f*opacity;
    return {bytes[0]/255.f*a,bytes[1]/255.f*a,bytes[2]/255.f*a,a};
}
C attenuate(C c,unsigned a){
    for(auto& k:c)k=t::mul_fixed(k,a);
    return c;
}
// S1 PDL: straight input stops, premultiplied interpolation at screen
// centres. Use the last non-negative-radius solution of the cone.
C paint(const Shape& s,int pos){
    const auto& n=s.node;
    const auto& p=file.paints[n.paint];
    float opacity=n.opacity*file.group(frameNo,n.group).opacity;
    if(!p.kind)return fix(premul(p.rgba,opacity));
    auto m=s.map*p.xform;
    double dx=pos%W+.5-m.e,dy=pos/W+.5-m.f;
    double det=double(m.a)*m.d-double(m.b)*m.c;
    require(det!=0&&p.stop_count>0,"bad gradient");
    double x=(dx*m.d-dy*m.c)/det,y=(dy*m.a-dx*m.b)/det;
    auto h=p.geom;
    double a=h[0],b=h[1],v;
    if(p.kind==pdl::Linear){
        double u=h[2]-a,w=h[3]-b;
        v=((x-a)*u+(y-b)*w)/(u*u+w*w);
    }else{
        double u=a-h[3],w=b-h[4],r=h[5],dr=h[2]-r;
        x-=h[3];y-=h[4];
        double A=u*u+w*w-dr*dr,B=u*x+w*y+r*dr,D=x*x+y*y-r*r;
        if(A==0){if(!B)return {};v=D/(2*B);}
        else{
            double disc=B*B-A*D;
            if(disc<0)return {};
            double f=sqrt(disc);
            v=max((B+f)/A,(B-f)/A);
            if(r+v*dr<0)v=min((B+f)/A,(B-f)/A);
        }
        if(r+v*dr<0)return {};
    }
    if(p.spread==1)v=1-abs(1-(v-2*floor(v/2)));
    else if(p.spread==2)v-=floor(v);
    require(isfinite(v),"gradient value");
    const auto* stop=file.stops.data()+p.stop_start;
    unsigned j=0;
    while(j+1<p.stop_count&&v>=stop[j+1].offset)++j;
    F l=premul(stop[j].rgba);
    if(j+1<p.stop_count&&v>stop[j].offset){
        F r=premul(stop[j+1].rgba);
        float w=float((v-stop[j].offset)/(stop[j+1].offset-stop[j].offset));
        for(int k=0;k<4;++k)l[k]+=w*(r[k]-l[k]);
    }
    for(auto& k:l)k*=opacity;
    return fix(l);
}

struct Part { M mask; C c; };
struct Exact {
    vector<Part> parts{{full,{}}};
    void apply(M mask,C c){
        // No merge. Each split makes another disjoint nonempty set of
        // lanes; at most 64, with the ordinary fixed over on each.
        for(size_t k=0,n=parts.size();k<n;++k){
            auto& p=parts[k];
            M in=p.mask&mask;
            if(!in)continue;
            auto color=g::over(p.c,c);
            if(in==p.mask)p.c=color;
            else {p.mask^=in;parts.push_back({in,color});}
        }
    }
    C mean()const{
        array<uint64_t,4> acc{};
        M covered=0;
        for(auto p:parts){
            require(p.mask&&!(p.mask&covered),"reference partition");
            covered|=p.mask;
            for(int k=0;k<4;++k)acc[k]+=uint64_t(popcount(p.mask))*p.c[k];
        }
        require(covered==full,"missing lane");
        C c;
        for(int k=0;k<4;++k)c[k]=(acc[k]+32)/64;
        return c;
    }
};

struct Stats5 {
    long pixels=0,rich=0,slots=0,overflow=0,tiles=0,mixedTiles=0;
    void print(int m)const{
        cout<<"arm="<<m<<" boxPixels="<<pixels<<" rich="<<rich<<" liveSlots="<<slots
            <<" fixedBytes="<<pixels*16+rich*128<<" packedBytes="<<(pixels-rich)*16+slots*24
            <<" overflows="<<overflow<<" occupancyTiles="<<tiles<<" mixedTiles="<<mixedTiles
            <<" dirBytes="<<(4*tiles+128*mixedTiles)<<endl;
    }
};
struct Surface {
    Rect box;
    Mode mode;
    vector<C> mean;
    vector<unsigned> at;
    vector<Exact> exact;
    vector<g::Frags> capped;
    Surface(Rect bounds,Mode m):box(bounds),mode(m),mean(box.size()),at(box.size()){}
    void apply(int j,M mask,C c,bool rich) {
        if(!mask||!c[3])return;
        if(!rich){
            require(!at[j]&&mask==full,"simple state");
            mean[j]=g::over(mean[j],c);
            return;
        }
        auto& n=at[j];
        if(mode==Unlimited){
            if(!n){
                exact.emplace_back();n=exact.size();
                exact.back().parts[0].c=mean[j];
            }
            exact[n-1].apply(mask,c);
        }else{
            if(!n){
                capped.emplace_back();n=capped.size();
                capped.back().reset();capped.back().fc[0]=mean[j];
            }
            auto& f=capped[n-1];
            if(mask==full)f.apply_all(c,c[3]==U);
            else f.apply_mask(mask,c,c[3]==U);
        }
    }
    void resolve(Stats5& s){
        for(int i=0;i<box.size();++i)if(auto n=at[i]){
            if(mode==Unlimited)mean[i]=exact[n-1].mean();
            else{auto& f=capped[n-1];mean[i]=f.mean();s.overflow+=f.overflows;}
        }
    }
    template<class Fn> void visit(int i,Fn fn)const{
        if(!at[i]){fn(full,mean[i]);return;}
        if(mode==Unlimited){
            for(auto p:exact[at[i]-1].parts)fn(p.mask,p.c);
        }else{
            const auto& f=capped[at[i]-1];
            for(int k=0;k<g::kFragments;++k)if(f.fm[k])fn(f.fm[k],f.fc[k]);
        }
    }
};
// PDL separable finite Gaussian. Shadow blurs only the resolved alpha;
// its source still has a sharp edge and stays separate until under.
template<int N> vector<C> effect(const Layer& a,const Surface& src){
    using Pixel=array<float,N>;
    int r=a.radius(),w=a.out.width(),h=a.out.y1-a.out.y0;
    float sigma=a.op.sigma*zoom,total=0;
    vector<float> weights(2*r+1);
    for(int j=-r;j<=r;++j)total+=(weights[j+r]=exp(-float(j*j)/(2*sigma*sigma)));
    for(auto& x:weights)x/=total;
    vector<Pixel> data(w*h),tmp(w*h);
    for(int i=0;i<w*h;++i)for(int k=0;k<N;++k)data[i][k]=src.mean[i][N==1?3:k]*0x1p-24f;
    // The intermediate lives at source coordinates. The union of the
    // source and shifted support need not contain the *unshifted* halo.
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        int u=x-a.dx();
        Pixel out{};
        for(int j=max(0,u-r);j<=min(w-1,u+r);++j)
            for(int k=0;k<N;++k)out[k]+=data[y*w+j][k]*weights[j-u+r];
        tmp[y*w+x]=out;
    }
    vector<C> result(w*h);
    auto tint=premul(a.op.shadow_rgba);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        int u=y-a.dy();
        Pixel out{};
        for(int j=max(0,u-r);j<=min(h-1,u+r);++j)
            for(int k=0;k<N;++k)out[k]+=tmp[j*w+x][k]*weights[j-u+r];
        F v{};
        if constexpr(N==4)v=out;
        else for(int k=0;k<4;++k)v[k]=tint[k]*out[0];
        result[y*w+x]=fix(v);
    }
    return result;
}
bool send(Mode mode,bool complex,bool outside){
    return complex&&(mode==Unlimited||mode==Always||(mode==Selective&&outside));
}
vector<C> render(int id,Mode m,Stats5& stats,Surface* parent=nullptr){
    auto& a=tree[id];
    Surface s(a.out,m);
    for(int e:a.entries){
        if(e<0){render(~e,m,stats,&s);continue;}
        auto& shape=shapes[e];
        for(auto r:shape.runs)for(int p=r.start;p<r.end;++p){
            int j=a.out.offset(p);
            s.apply(j,full,paint(shape,p),s.at[j]!=0);
        }
        for(auto d:shape.edges){
            int j=a.out.offset(d.p);
            C c=paint(shape,d.p);
            if(demand(a,d.p)>=2)s.apply(j,d.mask,c,true);
            else s.apply(j,full,g::scale(c,d.cov),false);
        }
    }
    s.resolve(stats);
    if(!parent)return std::move(s.mean);
    if(!s.box.size())return {};
    vector<C> fx;
    if(a.shadow())fx=effect<1>(a,s);
    if(a.blur())fx=effect<4>(a,s);
    vector<M> clip;
    if(a.clip>=0){
        auto& mask=shapes[a.clip];
        clip.resize(s.box.size());
        auto set=[&](int p,M z){
            int x=p%W,y=p/W;
            if(x>=s.box.x0&&x<s.box.x1&&y>=s.box.y0&&y<s.box.y1)clip[s.box.offset(p)]=z;
        };
        for(auto r:mask.runs)for(int p=r.start;p<r.end;++p)set(p,full);
        for(auto d:mask.edges)set(d.p,d.mask);
    }
    const unsigned opacity=t::to_fixed(a.op.layer_opacity*file.group(frameNo,a.op.group).opacity);
    stats.pixels+=a.out.size();
    const int tx=(s.box.width()+15)/16;
    vector<uint8_t> mixed(tx*((s.box.y1-s.box.y0+15)/16));
    stats.tiles+=mixed.size();
    a.out.each([&](int p){
        const int j=s.box.offset(p),k=parent->box.offset(p);
        const M keep=clip.empty()?full:clip[j];
        const int local=a.local[j],global=demand(a,p);
        bool rich=!a.blur()&&local&&global>=2;
        bool emit=send(m,rich,global>local);
        stats.rich+=emit;
        if(emit)mixed[(p/W-s.box.y0)/16*tx+(p%W-s.box.x0)/16]=1;
        C under=a.shadow()?fx[j]:C{};
        auto layer=[&](C c){return attenuate(g::over(under,c),opacity);};
        auto push=[&](M bits,C c){
            if(!bits)return;
            ++stats.slots;
            parent->apply(k,bits,c,emit||parent->at[k]);
        };
        if(emit){
            s.visit(j,[&](M mask,C c){push(mask&keep,layer(c));});
            // Clip rejects are transparent. Omit them instead of
            // spending a seventh slot on a zero-alpha fragment.
        }else{
            C c=a.blur()?attenuate(fx[j],opacity):layer(s.mean[j]);
            if(keep!=full){
                if(!keep)c={};
                else{
                    array<uint64_t,4> total{};
                    s.visit(j,[&](M mask,C x){
                        for(int l=0;l<4;++l)total[l]+=uint64_t(x[l])*popcount(mask&keep);
                    });
                    for(int l=0;l<4;++l)c[l]=(total[l]+32)/64;
                    c=attenuate(c,opacity);
                }
            }
            parent->apply(k,full,c,parent->at[k]!=0);
        }
    });
    stats.mixedTiles+=count(mixed.begin(),mixed.end(),1);
    return {};
}

int code(C a,int k){
    return tier0n::judge::q(a[k]*0x1p-24f+(1.f-a[3]*0x1p-24f)*(file.background[k]/255.f));
}
void diff(const vector<C>& ref,const vector<C>& arm,int mode){
    long changed=0,words=0,total=0,large=0,edges=0;
    int peak=0,edgePeak=0,worst=-1;
    unsigned qmax=0;
    for(int p=0;p<W*H;++p){
        int d=0;
        for(int k=0;k<3;++k){
            d=max(d,abs(code(ref[p],k)-code(arm[p],k)));
            qmax=max(qmax,unsigned(abs(int(ref[p][k])-int(arm[p][k]))));
        }
        changed+=d!=0;large+=d>1;total+=d;peak=max(peak,d);
        words+=ref[p]!=arm[p];
        if(boundary[p]){
            edges+=d!=0;
            if(d>edgePeak){edgePeak=d;worst=p;}
        }
    }
    cout<<"diff="<<mode<<" fixed="<<words<<" fixedPeak="<<qmax<<" rgb="<<changed<<" peak="<<peak
        <<" sum="<<total<<" gt1="<<large<<" edge="<<edges<<" edgePeak="<<edgePeak;
    if(worst>=0){
        cout<<" xy="<<worst%W<<','<<worst/W;
        for(auto a:{ref[worst],arm[worst]})cout<<" rgb="<<code(a,0)<<','<<code(a,1)<<','<<code(a,2);
    }
    cout<<endl;
}
void sidecar(){
    int tx=(W+15)/16,ty=(H+15)/16;
    long tiles=0,fullCount=0,cnt=0,delta=0,changed=0,peak=0,all=0,clipTiles=0,cost=0,directory=0;
    for(auto& a:tree){
        vector<int> tally(tx*ty),need(tx*ty);
        for(int e:a.entries)if(e>=0)for(auto d:shapes[e].edges){
            int tile=d.p%W/16+d.p/W/16*tx;
            if(a.local[a.out.offset(d.p)]==1){
                ++tally[tile];
                if(demand(a,d.p)>1){
                    ++need[tile];++cnt;
                    long dist=abs(int(d.cov)-1024*popcount(d.mask));
                    peak=max(peak,dist);delta+=dist;changed+=dist>0;
                }
            }
        }
        if(any_of(need.begin(),need.end(),[](int v){return v!=0;}))
            directory+=4L*((a.out.x1+15)/16-a.out.x0/16)*((a.out.y1+15)/16-a.out.y0/16);
        for(int i=0;i<tx*ty;++i)if(need[i]){++tiles;fullCount+=tally[i];}
        if(a.clip>=0){
            vector<int> count(tx*ty);
            for(auto d:shapes[a.clip].edges)++count[d.p%W/16+d.p/W/16*tx];
            for(int k:count)if(k){++clipTiles;cost+=k*8+64;}
        }
        all+=a.local.size();
    }
    cout<<"sidecar tiles="<<tiles<<" masks="<<fullCount<<" requested="<<cnt<<" body="<<32*tiles+8*fullCount
        <<" directory="<<directory<<" areaChanged="<<changed<<" sum16="<<delta<<" max16="<<peak<<" clipTiles="<<clipTiles
        <<" clipDenseRows="<<cost<<" all="<<all<<endl;
}
array<int,4> halfCase(bool rounding){
    array<int,4> ans{};
    M left=0xffffffffu,right=~left;
    for(auto m:{Unlimited,Always,Selective,Flat}){
        Surface child({0,0,1,1},m),parent({0,0,1,1},m);
        Stats5 stats;
        child.apply(0,left,{rounding?1u:U,0,0,U},true);
        if(rounding)child.apply(0,right,{131583,0,0,U},true);
        else parent.apply(0,right,{U,0,0,U},true);
        child.resolve(stats);
        if(send(m,true,!rounding))child.visit(0,[&](M mask,C c){parent.apply(0,mask,c,true);});
        else parent.apply(0,full,child.mean[0],true);
        if(rounding)parent.apply(0,full,{0,0,0,U/2},true);
        parent.resolve(stats);
        ans[m]=tier0n::judge::q(parent.mean[0][0]*0x1p-24f);
    }
    return ans;
}
#include "check.inc"
// Negative control: a moving black shape drawn on black cannot
// change the true image, regardless of the white edge above it.
void motion(){
    constexpr int cols=128,rows=129;
    W=cols*4;H=rows*4;zoom=1;frameNo=0;
    file.groups.resize(1);file.groups[0].opacity=1;
    file.paints.resize(2);
    file.paints[0].rgba[3]=255;
    for(auto& b:file.paints[1].rgba)b=255;
    cv::Path stationary,moving;
    for(int j=0;j<rows;++j)for(int i=0;i<cols;++i){
        float x=4*i+1,y=4*j+1;
        float slope=(j-64)/64.f,base=y+(i+.5f)/cols;
        stationary.move_to({x-.25f,base-.75f*slope}).line_to({x+1.25f,base+.75f*slope})
            .line_to({x+1.25f,y+1.875f}).line_to({x-.25f,y+1.875f}).close();
    }
    for(int i=0;i<cols;++i){
        float x=4*i+1;
        moving.move_to({x-2,-1}).line_to({x,-1}).line_to({x,float(H+1)}).
          line_to({x-2,float(H+1)}).close();
    }
    t::ThreadPool pool(1);
    g::Model model(pool);
    vector<unsigned char> prev(W*H);
    int peak=0,peakAt=0,changes=0,flips=0,lastPeak=0;
    vector<int> old(W*H);
    for(int f=0;f<=36;++f){
        t::DisplayList dl{W,H,{}};
        dl.draws.push_back({&moving,cv::Affine::translate((f-2)/32.f,0),{0,0,0,1}});
        dl.draws.push_back({&stationary,{},{1,1,1,1}});
        g::Output stock;
        shapes.clear();shapes.resize(2);
        ordinary=true;
        model.render(dl,{0,0,0,1},stock);
        ordinary=false;
        // Capture child-alone analytic area and masks too.
        shapes.clear();shapes.resize(2);
        g::Output dummy;
        model.render(dl,{0,0,0,1},dummy);
        for(int k=0;k<2;++k){
            shapes[k].node.paint=k;shapes[k].node.opacity=1;
        }
        tree.clear();tree.resize(2);
        tree[0].entries={0,~1};tree[1].entries={1};
        tree[1].op.layer_opacity=1;
        boundary.assign(W*H,0);measure(0,0);
        Stats5 stats;
        auto isolated=render(0,Always,stats);
        int step=0,changed=0;
        for(int j=0;j<rows;++j)for(int i=0;i<cols;++i){
            int p=(4*j+1)*W+(4*i+1);
            int x=code(isolated[p],0),y=stock.rgba8[4*p];
            require(x==y,"group differs from ordinary promotion");
            if(f){
                int jump=abs(x-prev[p]);
                flips+=old[p]!=int(tree[0].local[p]>=2);
                if(jump){++changed;++changes;}
                step=max(step,jump);
                if(jump>peak){peak=jump;peakAt=p;lastPeak=f;}
            }
            prev[p]=x;old[p]=tree[0].local[p]>=2;
        }
        cout<<"step="<<f<<" changed="<<changed<<" peak="<<step<<'\n';
    }
    require(peak>0&&flips>0,"inert promotion");
    cout<<"motion frames=37 anchors="<<cols*rows<<" flips="<<flips<<" changes="<<changes
        <<" peak="<<peak<<" first="<<lastPeak<<" xy="<<peakAt%W<<','<<peakAt/W
        <<" mismatch=0\n";
}
int main(int argc,char** argv){
    if(argc==2&&string(argv[1])=="motion"){motion();return 0;}
    require(argc==4,"PDL FRAME ZOOM");
    controls();
    file=pdl::load(argv[1]);
    zoom=stoi(argv[3]);frameNo=stoi(argv[2]);
    W=int(file.width)*zoom;H=int(file.height)*zoom;
    require(unsigned(frameNo)<file.frame_count&&zoom>=1&&zoom<=2,"frame/scale");
    cout<<argv[1]<<" frame="<<frameNo<<" scale="<<zoom<<endl;
    prepare(string(argv[1]).find("abut")!=string::npos);
    sidecar();
    Stats5 oracle;
    auto ref=render(0,Unlimited,oracle);
    oracle.print(0);
    vector<C> base;
    for(auto m:{Always,Selective,Flat}){
        Stats5 stats;
        auto out=render(0,m,stats);
        stats.print(m);
        diff(ref,out,m);
        if(m==Always)base=std::move(out);else diff(base,out,10+m);
    }
}
