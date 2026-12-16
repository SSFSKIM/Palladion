// Independent direct eight evaluations vs a row consumer. Shared projection,
// depth and output functions; neither uses hardware coverage or GPU rounding.
struct Hit {
    float z;
    U id;
    bool operator==(const Hit&) const = default;
    bool operator<(const Hit& o) const { return z==o.z?id<o.id:z>o.z; }
};
using Layer=vector<Hit>;
Hit hit(const Tri& t,P q,U id) {
    double z=0;
    for(int i=0;i<3;i++) z+=t[i].iz*edge(t[(i+1)%3],t[(i+2)%3],q);
    return {float(z/edge(t[0],t[1],t[2])),id};
}
struct Output {
    array<float,4> linear{};
    U pick=0,rgba=0;
    bool operator==(const Output&) const = default;
};
using Colour=array<float,3>;
// Depth tint makes reusing stale depth visible. Not an illumination model.
Colour shade(const Scene& s,Hit h) {
    auto m=s.materials[s.faces[h.id].draw];
    return {m.base[0],m.base[1],m.base[2]/(1+h.z)};
}
Colour blend(const Scene& s,const Layer& hits) {
    Colour c{};
    float w=1;
    for(auto h:hits) {
        auto rgb=shade(s,h);
        float a=s.materials[s.faces[h.id].draw].base[3];
        for(int i=0;i<3;i++) c[i]+=w*a*rgb[i];
        w*=1-a;
        if(!w) break;
    }
    return c;
}
void finish(Output& o) {
    o.linear[3]=1;
    o.rgba=0xff000000;
    for(int i=0;i<3;i++) {
        double a=clamp(o.linear[i],0.f,1.f);
        double e=a<=.0031308?12.92*a:1.055*pow(a,1./2.4)-.055;
        o.rgba|=U(floor(e*255+.5))<<(8*i);
    }
}
U pick(const Scene& s,const Layer& hits) {
    return hits.empty()?0:s.faces[hits.front().id].draw+1;
}
struct Direct {
    vector<Layer> lanes;
    I tested=0, runs=0;
    Direct(const Scene& s,int step):lanes(4*s.width*s.height) {
        for(U id=0;id<s.faces.size();id++) {
            Tri t=s.triangle(id,step);
            if(!edge(t[0],t[1],t[2])) continue;
            I x0=s.width,x1=-1,y0=s.height,y1=-1;
            for(P p:t) {
                x0=min(x0,down(p.x,unit)); x1=max(x1,down(p.x,unit));
                y0=min(y0,down(p.y,unit)); y1=max(y1,down(p.y,unit));
            }
            for(int y=max(I(0),y0);y<=min(I(s.height-1),y1);y++) for(int k=0;k<4;k++){
                bool inside=false;
                for(int x=max(I(0),x0);x<=min(I(s.width-1),x1);x++) {
                    P q{x*unit+dx[k],y*unit+dy[k],0};
                    tested++;
                    if(covers(t,q)){
                        lanes[(y*s.width+x)*4+k].push_back(hit(t,q,id));
                        runs+=!inside;
                        inside=true;
                    } else inside=false;
                }
            }
        }
        for(auto& a:lanes) sort(a.begin(),a.end());
    }
};
// One word per (sample lane, primitive) with a bit per covered time.
// Never reuse a depth or tint merely because coverage is stable.
using Words=vector<vector<U>>;
constexpr U faceMask=(1u<<20)-1;
#include "floor.h"

struct Work {
    I packets=0, rows=0, nonempty=0, events=0, segments=0, poses=0;
    I visits=0, dead=0, shifts=0, dynamicPackets=0, dynamicRows=0;
    void report(string mode,int w,int f) const {
        cout<<mode<<" "<<f<<" "<<w<<" packets="<<packets<<" dynamic="<<dynamicPackets
            <<" dead="<<dead<<" poses="<<poses<<" laneRows="<<rows<<" dynamicRows="<<dynamicRows
            <<" nonempty="<<nonempty<<" events="<<events<<" shifts="<<shifts
            <<" intervals="<<segments<<" visits="<<visits<<endl;
    }
};
// Same scan conversion and per-lane consumer for all three. 'fresh'
// immediately deposits each mask, 'events' first groups overlaps along x.
void consume(const Scene& s,const Bins& b,int row,U id,int l,int r,
             Words& lanes,Work& w,bool events) {
    bool moving=s.materials[s.faces[id].draw].dynamic;
    int n=moving?8:1;
    Tri t[8];
    int first[8],last[8];
    int lo=row*tile,hi=min(s.height,lo+tile);
    int ymin=hi,ymax=lo;
    for(int j=0;j<n;j++) {
        t[j]=s.triangle(id,j);
        auto a=t[j];
        first[j]=max(I(lo),down(min({a[0].y,a[1].y,a[2].y}),unit));
        last[j]=min(I(hi),down(max({a[0].y,a[1].y,a[2].y}),unit)+1);
        ymin=min(ymin,first[j]); ymax=max(ymax,last[j]);
    }
    w.packets++; w.poses+=n; w.dynamicPackets+=moving;
    I before=w.visits;
    for(int y=ymin;y<ymax;y++) for(int k=0;k<4;k++){
        struct Event { int x; U mask; };
        Event e[16];
        int size=0;
        auto insert=[&](int x,U m) {
            int j=size++;
            for(; j>0 && e[j-1].x>x; j--) { e[j]=e[j-1]; w.shifts++; }
            e[j]={x,m};
        };
        auto deposit=[&](int x,int end,U mask){
            w.segments++;
            for(;x<end;x++){
                if(b.fan[row*s.cols+x/tile]<0) continue;
                auto& a=lanes[4*((y-lo)*s.width+x)+k];
                if(!a.empty() && (a.back()&faceMask)==id) {
                    assert(!(a.back()>>20 & mask));
                    a.back()|=mask<<20;
                } else {
                    assert(a.empty() || (a.back()&faceMask)<id);
                    a.push_back(id|(mask<<20));
                }
                w.visits++;
            }
        };
        for(int j=0;j<n;j++){
            if(y<first[j] || y>=last[j]) continue;
            w.rows++; w.dynamicRows+=moving;
            auto run=scan(t[j],y,k,s.width);
            int a=max(l,run.l),z=min(r,run.r);
            if(a>=z) continue;
            w.nonempty++;
            U mask=moving?1u<<j:255;
            if(!events || !moving) deposit(a,z,mask);
            else { insert(a,mask); insert(z,mask); }
        }
        w.events+=size;
        U mask=0;
        for(int j=0;j<size;) {
            int x=e[j].x;
            do mask^=e[j++].mask; while(j<size && e[j].x==x);
            if(!mask) continue;
            assert(j<size);
            deposit(x,e[j].x,mask);
        }
        assert(!mask);
    }
    w.dead+=before==w.visits;
}
struct Consumer {
    Words saved;
    I rowPeak=0,total=0,raw=0,deep=0,spill=0,depth=0,staticHits=0,maxLocal=0;
    Consumer(const Scene& s,const Bins& b,int frame,bool keep) {
        Work expanded,fresh,events;
        Pixel pixels;
        Untiled scatter(s,b,frame);
        for(int row=0;row<s.rows;row++) {
            int n=4*s.width*min(tile,s.height-row*tile);
            Words a(n),c(n),e(n);
            for(auto [id,l,r]:b.strips[row]) for(int x=l;x<r;x++)
                if(b.fan[row*s.cols+x]>=0)
                    consume(s,b,row,id,x*tile,(x+1)*tile,a,expanded,false);
            for(U word:b.stream[row]) {
                U id=word&faceMask;
                int l=((word>>20)&511)*tile,r=l+tile*(1+(word>>29));
                consume(s,b,row,id,l,r,c,fresh,false);
                consume(s,b,row,id,l,r,e,events,true);
            }
            assert(a==c && c==e);
            pixels.add(c);
            I words=0;
            for(auto& v:c) {
                maxLocal=max(maxLocal,I(v.size()));
                words+=v.size();
                deep+=v.size()>8;
                spill+=max(I(0),I(v.size())-8);
                for(U word:v) {
                    bool live=s.materials[s.faces[word&faceMask].draw].dynamic;
                    int count=popcount(word>>20);
                    assert(count && (live || count==8));
                    staticHits+=!live;
                    raw+=count;
                    depth+=live?count:1;
                }
                if(keep) saved.push_back(move(v));
            }
            rowPeak=max(rowPeak,words); total+=words;
        }
        assert(expanded.packets==b.sparse && fresh.packets==b.packets);
        assert(depth==scatter.live && raw+8*(scatter.hits-depth)==scatter.hits+7*scatter.staticHits);
        pixels.report(s.width,frame);
        assert(fresh.visits==depth && events.visits==total);
        expanded.report("expanded",s.width,frame);
        fresh.report("fresh",s.width,frame);
        events.report("events",s.width,frame);
        cout<<"consumer "<<frame<<" "<<s.width<<" raw="<<raw<<" staticOnce="<<staticHits
            <<" depths="<<depth<<" words="<<total<<" peakRowWords="<<rowPeak
            <<" peakLane="<<maxLocal<<" lanesOver8="<<deep<<" excess="<<spill<<endl;
    }
};
void compare(const Scene& s,const Bins& bins,int frame,const Consumer& c) {
    int n=s.width*s.height;
    vector<Output> fresh(n),fused(n),frozen(n);
    I hits=0,used=0,activeHits=0,dynamicHits=0,late=0,interleave=0,runs=0,box=0;
    I maxLayers=0,changedDepth=0,staticSort=0;
    vector<Layer> opening(4*n),fixed(4*n);
    I comparisons=0,openingHits=0,moverReads=0;
    for(int i=0;i<4*n;i++){
        int p=i/4,k=i%4;
        P q{(p%s.width)*unit+dx[k],(p/s.width)*unit+dy[k],0};
        for(U word:c.saved[i]) {
            U id=word&faceMask;
            if(!s.materials[s.faces[id].draw].dynamic)
                fixed[i].push_back(hit(s.triangle(id,0),q,id));
        }
        sort(fixed[i].begin(),fixed[i].end(),[&](Hit a,Hit b){ comparisons++; return a<b; });
    }
    for(int j=0;j<8;j++) {
        Direct ref(s,j);
        box+=ref.tested;
        runs+=ref.runs;
        for(int p=0;p<n;p++) {
            int y=p/s.width,x=p%s.width;
            bool live=bins.fan[(y/8)*s.cols+x/8]>=0;
            for(int k=0;k<4;k++) {
                int i=4*p+k;
                auto& expect=ref.lanes[i];
                if(!j) opening[i]=expect;
                Layer got;
                if(live) {
                    Layer movers;
                    for(U word:c.saved[i]){
                        U id=word&faceMask;
                        if(!(word&(1u<<(20+j))) || !s.materials[s.faces[id].draw].dynamic) continue;
                        P q{x*unit+dx[k],y*unit+dy[k],0};
                        movers.push_back(hit(s.triangle(id,j),q,id));
                        moverReads++;
                    }
                    auto less=[&](Hit a,Hit b){ comparisons++; return a<b; };
                    sort(movers.begin(),movers.end(),less);
                    merge(fixed[i].begin(),fixed[i].end(),movers.begin(),movers.end(),back_inserter(got),less);
                    activeHits+=got.size();
                } else got=opening[i];
                assert(got==expect);
                openingHits+=j==0?I(got.size()):0;
                hits+=got.size();
                maxLayers=max(maxLayers,I(got.size()));
                bool moving=false,stationary=false;
                for(auto h:got) {
                    bool dyn=s.materials[s.faces[h.id].draw].dynamic;
                    moving|=dyn; stationary|=!dyn;
                    dynamicHits+=dyn;
                    used++;
                    if(s.materials[s.faces[h.id].draw].base[3]==1) break;
                }
                if(live && !moving && j) staticSort+=got.size();
                interleave+=moving && stationary;
                if(j && !got.empty() && !opening[i].empty() &&
                   got.front().id==opening[i].front().id && got.front().z!=opening[i].front().z)
                    changedDepth++;
                if(!k) {
                    if(!j) {
                        fresh[p].pick=pick(s,expect);
                        fused[p].pick=pick(s,got);
                        frozen[p].pick=pick(s,opening[i]);
                    }
                    if(j==7) late+=pick(s,got)!=fresh[p].pick;
                }
                auto a=blend(s,expect),b=blend(s,got),z=blend(s,opening[i]);
                for(int l=0;l<3;l++){
                    fresh[p].linear[l]+=a[l]/32;
                    fused[p].linear[l]+=b[l]/32;
                    frozen[p].linear[l]+=z[l]/32;
                }
            }
        }
    }
    I changed=0,codes=0,ids=0;
    for(int p=0;p<n;p++) {
        finish(fresh[p]); finish(fused[p]); finish(frozen[p]);
        assert(fresh[p]==fused[p]);
        assert(frozen[p].pick==fresh[p].pick);
        ids+=fresh[p].pick!=0;
        changed+=fresh[p].linear!=frozen[p].linear;
        codes+=fresh[p].rgba!=frozen[p].rgba;
    }
    assert(ids && changed && codes && late && interleave);
    assert(activeHits==c.raw && c.staticHits+moverReads==c.depth);
    cout<<"check "<<frame<<" samples="<<n*32<<" box="<<box<<" U8runs="<<runs
        <<" raw="<<hits<<" visible="<<used<<" maxLayers="<<maxLayers
        <<" activeRaw="<<activeHits<<" visibleDynamic="<<dynamicHits<<" mixed="<<interleave
        <<" frontDepth="<<changedDepth<<" latePicks="<<late<<" frozen="<<changed<<"/"<<codes
        <<" openingHits="<<openingHits<<" comparisons="<<comparisons
        <<" repeatNoMover="<<staticSort<<endl;
}
