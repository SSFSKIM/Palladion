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
struct Masked { Hit h; U mask; };
struct Consumer {
    vector<vector<Masked>> lanes;
    I packets=0, rows=0, nonempty=0, events=0, segments=0, depth=0, maxLocal=0, clipped=0;
    I writes=0, deadPackets=0, sortMoves=0, liveRuns=0;
    Consumer(const Scene& s,const Bins& b):lanes(s.width*s.height*4) {
        // One invocation per packed row interval, not per tile or hit.
        // For a fixed y and lane, XOR start/end events into an 8-bit
        // coverage mask. No materialized per-step endpoint streams.
        for(int row=0;row<s.rows;row++) for(U word:b.stream[row]) {
            U id=word&0xfffff;
            int l=((word>>20)&511)*tile,r=l+tile*(1+(word>>29));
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
            packets++;
            I before=writes;
            for(int y=ymin;y<ymax;y++) for(int k=0;k<4;k++){
                struct Event { int x; U mask; };
                Event e[16];
                int size=0;
                auto insert=[&](int x,U m) {
                    int j=size++;
                    for(; j>0 && e[j-1].x>x; j--) { e[j]=e[j-1]; sortMoves++; }
                    e[j]={x,m};
                };
                for(int j=0;j<n;j++){
                    if(y<first[j] || y>=last[j]) continue;
                    rows++;
                    auto run=scan(t[j],y,k,s.width);
                    int a=max(l,run.l),z=min(r,run.r);
                    if(a>=z) continue;
                    nonempty++;
                    U m=moving?1u<<j:255;
                    insert(a,m); insert(z,m);
                }
                events+=size;
                U mask=0;
                for(int j=0;j<size;) {
                    int x=e[j].x;
                    do mask^=e[j++].mask; while(j<size && e[j].x==x);
                    if(!mask) continue;
                    assert(j<size);
                    segments++;
                    bool any=false;
                    for(;x<e[j].x;x++) {
                        if(b.fan[row*s.cols+x/tile]<0) continue;
                        any=true;
                        P q{x*unit+dx[k],y*unit+dy[k],0};
                        auto& a=lanes[4*(y*s.width+x)+k];
                        for(U bits=moving?mask:1;bits;bits&=bits-1) {
                            int step=countr_zero(bits);
                            a.push_back({hit(t[step],q,id),moving?1u<<step:255u});
                            depth++; writes++;
                        }
                        maxLocal=max(maxLocal,I(a.size()));
                    }
                    liveRuns+=any;
                }
                assert(!mask);
            }
            deadPackets+=before==writes;
        }
        assert(packets==b.packets);
    }
};
void compare(const Scene& s,const Bins& bins,int frame) {
    Consumer c(s,bins);
    int n=s.width*s.height;
    vector<Output> fresh(n),fused(n),frozen(n);
    I hits=0,used=0,activeHits=0,dynamicHits=0,late=0,interleave=0,runs=0,box=0;
    I maxLayers=0,changedDepth=0,staticSort=0;
    vector<Layer> opening(4*n);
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
                    for(auto h:c.lanes[i]) if(h.mask&(1u<<j)) got.push_back(h.h);
                    sort(got.begin(),got.end());
                    activeHits+=got.size();
                } else got=opening[i];
                assert(got==expect);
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
    cout<<"check "<<frame<<" samples="<<n*32<<" box="<<box<<" U8runs="<<runs
        <<" raw="<<hits<<" visible="<<used<<" maxLayers="<<maxLayers
        <<" activeRaw="<<activeHits<<" visibleDynamic="<<dynamicHits<<" mixed="<<interleave
        <<" frontDepth="<<changedDepth<<" latePicks="<<late<<" frozen="<<changed<<"/"<<codes
        <<" packets="<<c.packets<<" laneRows="<<c.rows<<" nonempty="<<c.nonempty
        <<" endpoints="<<c.events<<" masked="<<c.segments<<" depths="<<c.depth
        <<" maxLocal="<<c.maxLocal<<" repeatNoMover="<<staticSort
        <<" dead="<<c.deadPackets<<" eventShifts="<<c.sortMoves<<" liveRuns="<<c.liveRuns<<endl;
}
