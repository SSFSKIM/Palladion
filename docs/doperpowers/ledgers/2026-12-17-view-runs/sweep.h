#pragma once
#include "consume.h"
#include <map>
#include <memory>

// One y scheduler per view or batch. key = face ordinal * 8 + local view.
// Equal ordinals need not represent the same surface or even exist at all steps.
struct Schedule {
    vector<vector<int>> start,stop;
    map<int,Walker> live;
    Schedule(const Views& views,int h,int t,int n):start(h+1),stop(h+1){
        for(int i=0;i<n;i++) for(int f=0;f<int(views[t+i].size());f++){
            auto& p=views[t+i][f];
            if(!p.area()) continue;
            int l=firstRow(min({p.a.y,p.b.y,p.c.y}))/4;
            int r=(firstRow(max({p.a.y,p.b.y,p.c.y}))+3)/4;
            if(l>=r) continue;
            start[l].push_back(f*T+i);
            stop[r].push_back(f*T+i);
        }
    }
    void begin(const Views& views,int y,int t,Work& w) {
        for(int k:stop[y]) live.erase(k);
        for(int k:start[y]) live.try_emplace(k,views[t+k%T][k/T],w);
        w.peakActive=max(w.peakActive,I(live.size()));
    }
};
struct Small {
    H next,bits;
    int face() const { return bits>>4; }
    U mask() const { return bits&15; }
    void add(U m){ bits|=m; }
    Small(H link,int f,U m):next(link),bits(H(f*16+m)){ assert(f<4096 && m<=15); }
};
struct Wide {
    H next,id;
    U bits;
    int face() const { return id; }
    U mask() const { return bits; }
    void add(U m){ bits|=m; }
    Wide(H link,int f,U m):next(link),id(f),bits(m){ assert(f<65536); }
};
static_assert(sizeof(Small)==4 && sizeof(Wide)==8);
struct Overflow {};
template<typename Entry> struct Bins {
    vector<H> head;
    vector<Entry> pool;
    vector<U> occupied;
    int cap;
    Work& w;
    Bins(int width,int limit,Work& count)
      :head(width+1),occupied(width/32+1),cap(limit),w(count){ assert(cap<65536); }
    void put(int x,int f,U bit){
        ++w.touches;
        auto& h=head.at(x);
        if(h && pool[h-1].face()==f){
            pool[h-1].add(bit);
            return;
        }
        if(int(pool.size())==cap){ ++w.refused; w.wasted+=pool.size(); throw Overflow{}; }
        if(!h) occupied[x/32]|=1u<<(x%32);
        pool.emplace_back(h,f,bit);
        h=pool.size();
        ++w.events;
        w.bytes+=sizeof(Entry);
    }
    template<int N> void consume(array<vector<Result>,T>& out,int t,
                                 array<unique_ptr<Shader>,N>& consumer){
        w.peak=max(w.peak,I(pool.size()));
        w.highBytes=max(w.highBytes,I(pool.size()*sizeof(Entry)+head.size()*2+occupied.size()*4));
        w.dirs+=occupied.size();
        array<int,N> last{};
        array<List,N> active;
        int nonempty=0;
        for(int b=0;b<int(occupied.size());b++){
            for(U bits=occupied[b];bits;bits&=bits-1){
                ++w.buckets;
                int x=b*32+countr_zero(bits);
                w.naiveRuns+=nonempty;
                for(H link=head[x];link;){
                    auto e=pool[link-1];
                    link=e.next;
                    U delta=e.mask();
                    while(delta){
                        int i=countr_zero(delta)/4;
                        U m=(delta>>(4*i))&15;
                        delta&=~(15u<<(4*i));
                        ++w.updates;
                        auto& a=active[i];
                        // Lazy: a boundary in a different view does not split this run.
                        if(x>last[i]){
                            consumer[i]->run(out[t+i],a,last[i],x);
                            last[i]=x;
                        }
                        nonempty-=!a.empty();
                        auto it=find_if(a.begin(),a.end(),[&](Item j){ return j.face==e.face(); });
                        if(it==a.end()) a.push_back({e.face(),m});
                        else if(!(it->mask^=m)){ *it=a.back(); a.pop_back(); }
                        nonempty+=!a.empty();
                    }
                }
                head[x]=0;
            }
            occupied[b]=0;
        }
        assert(!nonempty);
        pool.clear();
    }
};
using Stripe=array<vector<Result>,T>;
template<int N> struct Sweep {
    vector<Schedule> sched;
    Bins<conditional_t<N==1,Small,Wide>> bins;
    Work& w;
    Sweep(const Views& v,const Case& c,Work& count,int cap=65534)
        :bins(c.width(),cap,count),w(count){
        for(int t=0;t<T;t+=N) sched.emplace_back(v,c.h,t,N);
    }
    void process(Stripe& out,const Views& v,const Case& c,int y){
        for(int t=0;t<T;t+=N){
            auto& s=sched[t/N];
            s.begin(v,y,t,w);
            for(auto& [key,walker]:s.live){
                walker.row(y,w,[&](int l,int h,int lane){
                    U bit=1u<<((key%T)*4+lane);
                    bins.put(l,key/T,bit);
                    bins.put(h,key/T,bit);
                });
            }
            if(bins.pool.empty()) continue;
            array<unique_ptr<Shader>,N> consumer;
            for(int i=0;i<N;i++) consumer[i]=make_unique<Shader>(v[t+i],c,t+i,y,w);
            bins.template consume<N>(out,t,consumer);
        }
    }
};

// Gold uses separate pixel masks per face, NOT lists of hits per sample.
// Check every generated sample and independently count all filled lattice points.
I halfspaces(const Views& v){
    I hits=0;
    for(auto& view:v) for(auto& f:view) if(f.area()){
        int xl=min({f.a.x,f.b.x,f.c.x}),xh=max({f.a.x,f.b.x,f.c.x});
        int yl=min({f.a.y,f.b.y,f.c.y}),yh=max({f.a.y,f.b.y,f.c.y});
        for(int r=firstRow(yl);ordinate(r)<=yh;r++)
            for(int x=up(xl-xs[r%4],S);x*S+xs[r%4]<=xh;x++)
                hits+=covers(f,x,r/4,r%4);
    }
    return hits;
}
struct Direct {
    vector<Schedule> sched;
    Work& w;
    I exposed=0;
    Direct(const Views& v,const Case& c,Work& count):w(count){
        for(int t=0;t<T;t++) sched.emplace_back(v,c.h,t,1);
    }
    void process(Stripe& out,const Views& v,const Case& c,int y){
        vector<List> data(c.width()),opening;
        for(int t=0;t<T;t++){
            auto& a=sched[t];
            a.begin(v,y,t,w);
            if(a.live.empty()) continue;
            I records=0;
            for(auto& [key,walker]:a.live) {
                int f=key/T;
                walker.row(y,w,[&](int l,int h,int lane){
                    for(int x=l;x<h;x++){
                        assert(covers(v[t][f],x,y,lane));
                        auto& p=data[x];
                        ++w.touches;
                        if(p.empty() || p.back().face!=f){ p.push_back({f,0}); ++records; }
                        assert(!(p.back().mask&(1u<<lane)));
                        p.back().mask|=1u<<lane;
                    }
                });
            }
            w.events+=records;
            w.peak=max(w.peak,records);
            Shader shader(v[t],c,t,y,w);
            for(int x=0;x<c.width();x++) if(!data[x].empty()){
                shader.point(out[t][x],data[x],x);
                // Count lane-zero faces already covered but formerly behind opaque.
                if(t && !opening.empty() && out[0][x].depth>0){
                    for(int f:shader.stacks[0]) for(auto p:opening[x])
                        if(f==p.face && (p.mask&1) && v[0][f].z.sample(x,y,0)<out[0][x].depth) ++exposed;
                }
            }
            if(!t) opening=data;
            for(auto& p:data) p.clear();
        }
    }
};
