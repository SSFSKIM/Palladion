#pragma once
// Finite inverse, exact within this diagnostic. Discovery can change cost,
// never admission. No use of a cut when choosing observations.
namespace fit {
constexpr int side=81,truthId=66*side+9;
Power power(int id){return {double(id/side)/20,double(id%side)/20};}
using Candidates=vector<int>;
struct Point {
    Pixel p;
    long faces=0;
    bool flat=false;
    uint32_t target=0,other=0;
    double score=0;
};
using Shot=vector<Point>;
Shot capture(const World& w,int camera){
    auto cams=cameras(w,51,camera);
    Shot out;
    Count count;
    for(int y=3;y<180;y+=8)for(int x=0;x<320;x++){
        Point a;
        a.p.collect(cams,x,y,a.faces);
        count.faces+=a.faces;
        if(!a.p.refs)continue;
        assert(!a.p.tied);
        a.flat=floorOnly(a.p);
        count.hits+=a.p.factors.size();count.refs+=a.p.refs;++count.visible;
        out.push_back(std::move(a));
    }
    cout<<"capture "<<camera;count.print();
    return out;
}
struct Factors {
    struct Entry {many::Weight a,b;};
    vector<Entry> terms;
    vector<Words> words;
    void build(const Pixel& p,Pair l){
        terms.clear();
        for(auto& f:p.factors)terms.push_back({kernel(f,l.a),kernel(f,l.b)});
    }
    V predict(const Pixel& p,Power x){
        words.clear();
        V a=fp(scalar(x.a)),b=fp(scalar(x.b));
        for(size_t i=0;i<terms.size();i++){
            auto& f=p.factors[i];
            V sum=fp(fp(f.base+terms[i].a(a))+terms[i].b(b));
            words.push_back(packHalf(fp(sum*f.alpha),f.alpha));
        }
        return code(fold(p,words));
    }
};
uint32_t shuffleKey(uint32_t x){
    // Integer permutation for a fixed geometry-agnostic order.
    x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;return x^(x>>16);
}
struct Work {
    long evaluations=0,hits=0,refs=0,queries=0,uniqueHits=0,maxHere=0,faces=0;
    void add(const Point& a,long n){
        ++queries;faces+=a.faces;uniqueHits+=a.p.factors.size();
        evaluations+=n;hits+=long(a.p.factors.size())*n;refs+=a.p.refs*n;
        maxHere=max(maxHere,long(a.p.factors.size()));
    }
    void print()const{
        cout<<" queries "<<queries<<" activeFaces "<<faces<<" uniqueHits "<<uniqueHits<<" maxHere "<<maxHere
            <<" films "<<evaluations<<" hitSums "<<hits<<" foldRefs "<<refs;
    }
};
Candidates scan(const Shot& s,Pair l,bool flat,int order,bool offGrid=false){
    vector<int> ids;
    for(int i=0;i<int(s.size());i++)if(!flat||s[i].flat)ids.push_back(i);
    if(order)sort(ids.begin(),ids.end(),[&](int i,int j){
        if(order==2&&s[i].score!=s[j].score)return s[i].score>s[j].score;
        return shuffleKey(i)<shuffleKey(j);
    });
    Candidates candidates(side*side);iota(candidates.begin(),candidates.end(),0);
    Work w,first;
    bool decided=false;
    long afterOne=-1,afterSixteen=-1,denseRefs=0;
    for(int i:ids)denseRefs+=s[i].p.refs;
    Factors f;
    for(int i:ids){
        auto& a=s[i];
        uint32_t goal=offGrid?a.other:a.target;
        f.build(a.p,l);w.add(a,candidates.size());
        size_t kept=0;
        for(int id:candidates){
            auto v=f.predict(a.p,power(id));
            if(pack(v)==goal)candidates[kept++]=id;
        }
        candidates.resize(kept);
        if(w.queries==1)afterOne=kept;
        if(w.queries==16)afterSixteen=kept;
        if(!decided&&kept<=1){first=w;decided=true;}
        if(!kept)break; // never stop on just one: it can still be wrong
    }
    if(!offGrid)assert(binary_search(candidates.begin(),candidates.end(),truthId));
    cout<<"flat "<<flat<<" order "<<order<<" offGrid "<<offGrid
        <<" denseFilms "<<long(ids.size())*side*side<<" denseRefs "<<denseRefs*side*side
        <<" after1 "<<afterOne<<" after16 "<<afterSixteen<<" survivors "<<candidates.size();
    w.print();cout<<"\n";
    if(decided){cout<<" firstAtMostOne";first.print();cout<<"\n";}
    return candidates;
}
struct Solution {
    Pair l;
    Candidates all,flat;
    explicit Solution(double d):l(d){}
    void fit(Shot& rows){
        Count labels,basis;
        for(auto& a:rows){
            auto t=fresh(a.p,l,power(truthId),labels);
            a.target=pack(code(t));
            a.other=pack(code(fresh(a.p,l,{3.311,.472},labels)));
            auto b=acquire(a.p,l,t,basis).linear;
            a.score=dot2(b.a-b.b)/(1e-10+dot2(b.c+b.a+b.b));
        }
        cout<<"chord "<<sqrt(dot2(l.a-l.b))<<" rank";basis.print();
        for(bool floor:{false,true}){
            auto& result=floor?flat:all;
            result=scan(rows,l,floor,0);
            for(int mode:{1,2}){
                auto a=scan(rows,l,floor,mode);
                assert(result==a);
            }
            cout<<" survivors:";
            for(int id:result)cout<<" "<<id/side<<":"<<id%side;
            cout<<endl;
        }
        auto off=scan(rows,l,false,1,true);
        cout<<"offGrid survivors "<<off.size()<<endl;
    }
    // Re-shade every surviving assignment with fresh(), not the solver
    // table. Report the whole set diameter, not the best-looking member.
    void range(const Shot& cut)const{
        cout<<"reverse chord "<<sqrt(dot2(l.a-l.b))<<endl;
        for(auto candidates:{&all,&flat}){
            double diameter=0;
            long changed=0,over=0;
            Count c;
            for(auto& a:cut){
                V lo=scalar(256),hi{};
                for(int id:*candidates){
                    auto v=code(fresh(a.p,l,power(id),c));
                    lo={min(lo.x,v.x),min(lo.y,v.y),min(lo.z,v.z)};
                    hi={max(hi.x,v.x),max(hi.y,v.y),max(hi.z,v.z)};
                }
                diameter=max(diameter,peak(hi-lo));
                changed+=pack(lo)!=pack(hi);over+=peak(bytes(hi)-bytes(lo))>1;
            }
            cout<<"flat "<<(candidates==&flat)<<" n "<<candidates->size()<<" diameter "<<diameter
                <<" ambiguousPixels "<<changed<<" gt1 "<<over;
            c.print();
        }
    }
};
} // namespace fit
#if defined(EXPOSURE)
#include "exposure.h"
#elif defined(ACTIVE)
#include "active.h"
#else
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="palette")return 2;
    cout<<setprecision(9);
    World w;
    fit::Solution wide(.65),near(.0007);
    {
        auto s=fit::capture(w,51);wide.fit(s);near.fit(s);
    }
    auto cut=fit::capture(w,171);
    wide.range(cut);near.range(cut);
}
#endif
