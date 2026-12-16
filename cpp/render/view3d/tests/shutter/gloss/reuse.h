#pragma once
#include "transport.h"
#include <bit>
enum Strategy { Centre,Post,AllRaw,StaticRaw,PostFilter,RawFilter,HybridFilter,Split,Truth,NStrategies };
const char* names[]={"center","post","raw","hybrid","postD","rawD","hybridD","hotSplit","sample"};
struct Node {
    int draw,face;
    unsigned raw,seen=0;
    array<unsigned,8> admitted{};
    V base[2],filtered[2];
    unsigned split=0;
    array<V,4> perLane{};
};
struct CountsReuse {
    long long cached=0,never=0,late=0,changes=0,changesNonzero=0,part=0,active=0,rawSteps=0;
    long long repeated=0,hot=0,extra=0,maxExtra=0;
};
struct Bound {
    V lo{},hi{};
    V prefix{};
    void add(V error) {
        prefix=prefix+error;
        lo={min(lo.x,prefix.x),min(lo.y,prefix.y),min(lo.z,prefix.z)};
        hi={max(hi.x,prefix.x),max(hi.y,prefix.y),max(hi.z,prefix.z)};
    }
    void include(Bound lane) {
        lo=lo+lane.lo*.25;
        hi=hi+lane.hi*.25;
    }
    bool contains(V v) const{
        auto a=v-lo,b=hi-v;
        return min({a.x,a.y,a.z,b.x,b.y,b.z})>=-1e-9;
    }
    double radius() const { return max(peak(lo),peak(hi)); }
};
void prefixTest(){
    // A later layer can only receive less transmittance than an
    // earlier one. Its independent maximum is not generally attainable.
    Bound b;
    b.add({.5,-.5,0}); b.add({-.4,.4,0}); b.add({.3,-.3,0});
    assert(abs(b.radius()-.5)<1e-12 && !b.contains({.8,-.8,0}));
    for(int i=0;i<=10;i++) for(int j=0;j<=i;j++) for(int k=0;k<=j;k++){
        double f=.05*i-.04*j+.03*k;
        assert(b.contains({f,-f,0}));
    }
}
struct Exchange {
    Film out[2][NStrategies]{};
    vector<Node> cache;
    Bound bound[2][3]{};
    V observed[2][3]{};
    void step(const Inputs& in,const Camera& cam,int x,int y,int j,bool pin,bool wall,CountsReuse& c){
        // The synthetic opaque edge exposes progressively more lanes in x
        // and comes back. Other meshes and their camera are frozen here.
        constexpr unsigned reveal[]={0,2,10,11,15,11,10,2};
        unsigned admitted=wall?reveal[j]:15;
        double edge=1-.25*popcount(admitted);
        if(wall) for(auto& row:out) for(auto& dst:row)
            dst.add({V{.07,.07,.07},1},.125*edge);
        auto fixed=[&](const Face& f){
            return pin && f.draw->m.opacity<1 && (wall || f.draw->kind==Motion::Static);
        };
        auto lookup=[&](const Face& f)->Node* {
            for(auto& n:cache) if(n.face==f.index && n.draw==f.draw->id) return &n;
            return nullptr;
        };
        // Raw geometric coverage for all stationary translucent nodes,
        // including every fragment hidden by opaque at the opening.
        if(pin) for(size_t i=0;i<in.faces.size();i++){
            auto& f=in.faces[i];
            if(!in.raw[i] || !fixed(f)) continue;
            if(j==0) {cache.push_back({f.draw->id,f.index,in.raw[i],0,{},{},{}}); c.cached++;}
            auto e=lookup(f);
            assert(e && e->raw==in.raw[i]); e->seen|=1u<<j; c.rawSteps++;
        }
        auto interpolate=[&](const Face& f,unsigned mask,bool stress,Node* store=nullptr){
            Material m=material(f,stress);
            auto anchor=[&](int i,int j){int k=(i&1)+2*(j&1);return fields(f,cam,i+dx[k],j+dy[k]);};
            Quad q{anchor(x,y),anchor(x^1,y),anchor(x,y^1)};
            double u=0,v=0;
            int n=popcount(mask);
            assert(n);
            for(int k=0;k<4;k++) if(mask&(1u<<k)){u+=dx[k];v+=dy[k];}
            PairDir p=q.at(x+u/n,y+v/n,true);
            auto a=shade(m,p.n,p.v);
            double d=denom(m,p.n,p.v);
            V filtered=a.total();
            if(n>1 && m.rough<.2 && d<64*sq(sq(m.rough))) {
                double ratio=0;
                for(int k=0;k<4;k++) if(mask&(1u<<k)){
                    auto l=q.at(x+dx[k],y+dy[k],true);
                    ratio+=sq(d/denom(m,l.n,l.v));
                    if(store) {
                        store->perLane[k]=shade(m,l.n,l.v).total();
                        store->split|=1u<<k;
                    }
                }
                filtered=a.other+a.spec*(ratio/n);
            }
            return pair{a.total(),filtered};
        };
        if(pin && !j) for(size_t i=0;i<in.faces.size();i++){
            auto& f=in.faces[i];
            if(!in.raw[i] || !fixed(f)) continue;
            auto node=lookup(f);
            for(int stress:{0,1}) {
                auto [r,d]=interpolate(f,node->raw,stress,node);
                node->base[stress]=r;node->filtered[stress]=d;
            }
        }
        if(pin && !j) for(int k=0;k<4;k++) {
            // Bound the contribution of the cached colour approximation
            // under every monotone additional attenuation, not just this wall.
            Stack stack;
            stackAt(in.faces,cam.ray(x+dx[k],y+dy[k]),false,stack);
            Bound lane[2][3]{};
            double trans=1;
            for(auto h:stack){
                auto& f=in.faces[h.at];
                if(!fixed(f)) continue;
                auto node=lookup(f);
                assert(node && (node->raw&(1u<<k)));
                for(int stress:{0,1}){
                    V exact=shade(material(f,stress),h.normal,in.look[k]).total();
                    double scale=trans*f.draw->m.opacity;
                    lane[stress][0].add((node->base[stress]-exact)*scale);
                    lane[stress][1].add((node->filtered[stress]-exact)*scale);
                    V split=stress && node->split ? node->perLane[k] : node->filtered[stress];
                    lane[stress][2].add((split-exact)*scale);
                }
                trans*=1-f.draw->m.opacity;
            }
            for(int stress:{0,1}) for(int a=0;a<3;a++) bound[stress][a].include(lane[stress][a]);
        }
        for(auto& g:in.groups){
            auto& f=in.faces[g.face];
            unsigned live=0;
            double W=0;
            for(int k=0;k<4;k++) if(g.weight[k] && (admitted&(1u<<k))){
                live|=1u<<k; W+=g.weight[k];
            }
            if(!live) continue;
            unsigned raw=in.raw[g.face];
            auto e=fixed(f)?lookup(f):nullptr;
            if(e) {e->admitted[j]=live; c.repeated++;}
            bool trans=f.draw->m.opacity<1;
            c.active+=trans; c.part+=trans && raw!=live;
            for(int stress:{0,1}){
                auto m=material(f,stress);
                auto [r,rd]=interpolate(f,raw,stress);
                auto [p,pd]=trans && raw!=live?interpolate(f,live,stress):pair{r,rd};
                if(e) assert(peak(e->base[stress]-r)==0 && peak(e->filtered[stress]-rd)==0);
                V n;
                auto ray=cam.ray(x+.5,y+.5);
                assert(f.plane(ray,n,true));
                auto put=[&](Strategy s,V a){out[stress][s].add({a,1},W*.125);};
                put(Centre,shade(m,n,normalize(ray)*(-1)).total());
                put(Post,p);put(AllRaw,r);put(StaticRaw,e?e->base[stress]:p);
                put(PostFilter,pd);put(RawFilter,rd);put(HybridFilter,e?e->filtered[stress]:pd);
                V splitSignal=e?e->filtered[stress]:pd;
                if(stress && e && e->split){
                    assert((e->split&live)==live);
                    V subtotal{};
                    for(int k=0;k<4;k++) if(live&(1u<<k))
                        subtotal=subtotal+e->perLane[k]*g.weight[k];
                    splitSignal=subtotal/W;
                }
                put(Split,splitSignal);
                V correct{};
                for(int k=0;k<4;k++) if(live&(1u<<k))
                    correct=correct+shade(m,g.n[k],in.look[k]).total()*g.weight[k];
                put(Truth,correct/W);
                if(e){
                    int a=0;
                    for(auto value:{e->base[stress],e->filtered[stress],splitSignal}){
                        auto& v=observed[stress][a++];
                        v=v+(value*W-correct)*.125;
                    }
                }
            }
        }
    }
    void finish(CountsReuse& c){
        int extra=0;
        for(auto& e:cache){
            assert(e.seen==255);
            if(e.split) {
                assert(e.split==e.raw);
                extra+=popcount(e.split)-1; c.hot++;
            }
            unsigned sets=0;
            for(auto m:e.admitted) sets|=1u<<m;
            c.never+=sets==1;
            c.late+=e.admitted[0]==0 && sets!=1;
            c.changes+=popcount(sets)>1;
            c.changesNonzero+=popcount(sets&~1u)>1;
        }
        c.extra+=extra;c.maxExtra=max(c.maxExtra,(long long)extra);
    }
};
void reuse(const World& world,int width,int frame,int stride,bool pin,bool wall) {
    assert(!wall || pin);
    assert(stride>0 && width%stride==0 && (width*9/16)%stride==0);
    vector<Camera> cams;
    for(int j=0;j<8;j++) cams.emplace_back(world,width,frame+(wall?0:.5*j/8),pin?frame:-1);
    Errors stats[2][Truth+3];
    vector<double> bounds[2][3];
    CountsReuse c;
    Inputs in;
    for(int v=0;v<cams.front().height;v+=stride) for(int u=0;u<width;u+=stride){
        uint32_t r=(v*width+u+19u)*0x9e3779b1u;
        r^=r>>16; r*=0x85ebca6bu; r^=r>>13;
        int x=u+int(r%stride),y=v+int(r/stride%stride);
        Exchange acc;
        for(int j=0;j<8;j++){
            if(!wall || !j) in.collect(cams[j],x,y);
            acc.step(in,cams[j],x,y,j,pin,wall,c);
        }
        acc.finish(c);
        for(int k=0;k<2;k++){
            for(int j=0;j<3;j++){
                assert(acc.bound[k][j].contains(acc.observed[k][j]));
                bounds[k][j].push_back(acc.bound[k][j].radius());
            }
            auto p=acc.out[k];
            auto diff=[&](int j,Film a,Film b) {
                assert(abs(a.w-b.w)<1e-10);
                stats[k][j].add(a.code()-b.code(),a.L-b.L,x,y,-1);
            };
            for(int j=0;j<Truth;j++) diff(j,p[j],p[Truth]);
            diff(Truth,p[AllRaw],p[Post]);
            diff(Truth+1,p[StaticRaw],p[Post]);
            diff(Truth+2,p[HybridFilter],p[PostFilter]);
        }
    }
    if(pin) assert(c.cached>0 && c.cached*8==c.rawSteps);
    else assert(!c.cached);
    if(wall) assert(c.late && c.changesNonzero);
    cout<<"width="<<width<<" frame="<<frame<<" stride="<<stride<<" pin="<<pin<<" wall="<<wall
        <<" stationary="<<c.cached<<" never="<<c.never<<" late="<<c.late<<" maskChanges="<<c.changes
        <<" liveChanges="<<c.changesNonzero<<" visibleTrans="<<c.active<<" partialTrans="<<c.part<<endl;
    for(int k=0;k<2;k++) {
        cout<<"stress="<<k<<" staticRepeated="<<c.repeated<<" splitNodes="<<k*c.hot
            <<" extraRecords="<<k*c.extra<<" peakExtra="<<k*c.maxExtra<<endl;
        for(int j=0;j<3;j++){
            auto& a=bounds[k][j];
            sort(a.begin(),a.end());
            cout<<"bound"<<j<<" avg="<<accumulate(a.begin(),a.end(),0.)/a.size()
                <<" p999="<<a[(a.size()-1)*999/1000]<<" peak="<<a.back()<<endl;
        }
        for(int j=0;j<Truth;j++) stats[k][j].report(names[j]);
        stats[k][Truth].report("raw-post");stats[k][Truth+1].report("hybrid-post");
        stats[k][Truth+2].report("hybridD-postD");
    }
    cout<<flush;
}
