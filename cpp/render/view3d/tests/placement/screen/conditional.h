#pragma once
#include "classes.h"
struct Plan32 {
    array<array<int,4>,8> ids{};
    int clear=0;
    void check(uint64_t mask)const {
        for(auto slots:ids) {
            uint64_t seen=0;
            for(int i=0;i<4;i++) {
                uint64_t bit=uint64_t(1)<<slots[i];
                if(seen&bit || bool(mask&bit)!=(i>=clear))
                    throw runtime_error("inconsistent active alpha field");
                seen|=bit;
            }
        }
    }
};
struct Builder {
    const Layout& l;
    array<array<double,64>,64> distance{};
    I lookups=0,options=0;
    explicit Builder(const Layout& layout):l(layout) {
        auto& s=l.samples[0];
        for(int i=0;i<64;++i) for(int j=0;j<64;++j)
            distance[i][j]=hypot(s.x[i]-s.x[j],s.y[i]-s.y[j]);
    }
    // Build one schedule per mask. Keep raster positions first; fill
    // holes by greedy spatial energy distance to each conditional set.
    Plan32 make(uint64_t mask,double opacity,bool full) {
        Plan32 p;
        int m=popcount(~mask);
        if(!m || m==64) {
            // No information for conditioning. Preserve the original
            // projection even when geometric coverage was partial.
            p.clear=m?4:0;
            for(int j=0;j<8;++j) for(int i=0;i<4;++i) p.ids[j][i]=l.bit(j,i);
            p.check(mask);
            return p;
        }
        array<uint64_t,8> old{};
        array<int,8> visible{};
        for(int j=0;j<8;++j) {
            for(int i=0;i<4;++i) old[j]|=uint64_t(1)<<l.bit(j,i);
            visible[j]=popcount(old[j]&~mask);
        }
        sort(visible.begin(),visible.end());
        if(opacity==1) p.clear=full?min(4,m):max(1,visible[4]);
        else {
            // Quantize the target total uncovered share, not an
            // independent mixture of the two colours.
            auto share=[&](int k,int n){return k/(k+(n-k)*(1-opacity));};
            double best=1e9;
            for(int k=max(0,4-(64-m));k<=min(m,4);++k) {
                double e=abs(share(k,4)-share(m,64));
                if(e<best) {p.clear=k;best=e;}
            }
        }
        for(int group:{0,1}) {
            int count=group?4-p.clear:p.clear;
            if(!count) continue;
            uint64_t eligible=group?mask:~mask;
            array<double,64> avg{},history{};
            for(auto r=eligible;r;r&=r-1) {
                int i=countr_zero(r);
                for(auto t=eligible;t;t&=t-1) {avg[i]+=distance[i][countr_zero(t)];++lookups;}
                avg[i]/=popcount(eligible);
            }
            int placed=0;
            for(int j:{0,4,2,6,1,5,3,7}) {
                uint64_t avail=eligible;
                array<double,64> local{};
                for(int k=0;k<count;k++) {
                    uint64_t pool=avail&old[j];
                    if(!pool) pool=avail;
                    double best=1e9;
                    int next=-1;
                    for(auto t=pool;t;t&=t-1) {
                        int i=countr_zero(t);++options;
                        double e=avg[i]-history[i]/(placed+1)+.5*(avg[i]-local[i]/(k+1));
                        if(e<best){best=e;next=i;}
                    }
                    assert(next>=0);
                    p.ids[j][group?p.clear+k:k]=next;
                    ++placed;
                    avail&=~(uint64_t(1)<<next);
                    for(auto r=eligible;r;r&=r-1) {
                        int i=countr_zero(r);
                        local[i]+=distance[i][next];history[i]+=distance[i][next];++lookups;
                    }
                }
            }
        }
        p.check(mask);
        return p;
    }
};
void testPlan(const Layout& shared,const Shot& s,bool full);
void conditional() {
    Layout shared(choose(),true);
    Builder builder(shared);
    for(int k=1;k<64;k++) {
        auto m=(uint64_t(1)<<k)-1;
        auto p=builder.make(m,1,true);
        p.check(m);
        if(p.clear!=min(4,64-k)) throw runtime_error("failed to expose available rays");
    }
    cout<<"all 63 nontrivial prefix lengths retained"<<endl;
    for(Shot s:{Shot{"slow",.101,0,1.35,1,1,0},Shot{"hdr",.61,.417,1.35,12,1,0},
                Shot{"fade",.61,.417,1.35,12,.75,0},Shot{"fast",2.18,-.75,2.7,12,1,0},
                Shot{"new",.38,.233,3.925,8,1,0}})
        for(bool full:{false,true}) if(!full || s.opacity==1) testPlan(shared,s,full);
}

void testPlan(const Layout& shared,const Shot& s,bool full) {
    Builder builder(shared);
    auto& pattern=shared.samples[0];
    I edge=0,reuse=0,extra=0,opaque=0,patched=0,reread=0,flat=0;
    Bill cost;
    Measure metric[4];
    Spectrum temporal[4];
    for(int y=0;y<H;++y) for(int x=0;x<W;++x) {
        auto ink=s.ink(x,y,0);
        if(ink.area<1e-8 || ink.area>1-1e-8) continue;
        auto mask=raster(ink,pattern);
        flat+=!mask || !~mask;
        Plan32 p=builder.make(mask,s.opacity,full);
        ++edge;
        Field key{};
        auto saved=cache(ink,shared);
        key.fill(saved.labels);
        for(int f=0;f<frames;++f) {
            auto q=fresh(shared,s,x,y,f,0,&saved);
            Jobs a{};
            for(int j=0;j<8;++j) {
                a[j].n=saved.count;
                bool repair=false;
                for(int i=0;i<4;++i) {
                    int k=p.ids[j][i];
                    bool covered=(mask>>k)&1;
                    if(covered) a[j].b|=1u<<i;
                    if(covered && s.opacity==1) {++opaque;continue;}
                    int native=-1;
                    for(int r=0;r<4;r++) if(shared.bit(j,r)==k) native=r;
                    bool blocked;
                    if(native>=0) {++reuse;blocked=(q[j].d>>native)&1;}
                    else {
                        ++extra;repair=true;
                        blocked=s.blocked(x+double(pattern.x[k]),y+double(pattern.y[k]),f+j/16.);
                    }
                    if(blocked) a[j].d|=1u<<i;
                }
                patched+=repair;
                reread+=q[j].d!=0 && q[j].d!=15;
            }
            auto ref=255*enc(reference(s,x,y,f));
            double result[]={resolve(s,q),fieldCode(s,q,key),resolve(s,a,Exact,&cost),resolve(s,q,Mass)};
            for(int i=0;i<4;++i) {
                metric[i].add(f,true,result[i]-ref);
                temporal[i].add(f,result[i]-ref);
            }
        }
    }
    if(cost.runs!=edge*frames || reuse+extra+opaque!=edge*frames*32) throw runtime_error("not one run");
    cout<<"shot="<<s.name<<" full="<<full<<" edge="<<edge<<" flat="<<flat<<" options="<<builder.options
        <<" lookups="<<builder.lookups<<" reused="<<reuse<<" extra="<<extra<<" opaque="<<opaque
        <<" repaired="<<patched<<" mixedNative="<<reread<<" runs="<<cost.runs<<endl;
    const char* names[]={"active","field","conditional","mass"};
    for(int i=0;i<4;++i) {metric[i].report(names[i]);temporal[i].log(names[i]);}
}
