#pragma once
// Frozen-order light edits: recover the actual half4, before any visibility fold.
namespace many {
struct Lamp {V l,e;};
using Rig=array<Lamp,8>;
Rig rig(bool flash){
    Rig r;
    r[0]={fp(sun),fp(E*(flash?1024.:1.))};
    for(int i=1;i<8;i++){
        double p=i*2.399963,level=.34+.19*(i%3);
        r[i]={fp(normalize({cos(p),sin(p),i%3?.6:-.45})),
              fp(V{.82+.17*cos(p),.75+.24*sin(p),.92}*level)};
    }
    return r;
}
struct Edit {const char* name;Rig next;unsigned change=0,rotate=0;};
vector<Edit> edits(Rig r,bool flash){
    Edit off{"off",r,1};off.next[0].e={};
    if(flash)return {off};
    Edit late{"late",r,128};late.next[7].e=fp({.5,2.2,6});
    Edit hue{"key",r,1};hue.next[0].e=fp({.2,5.2,1});
    Edit move{"rotatePair",r,9,9};
    move.next[0].l=fp(normalize({-.64,-.4,.8}));
    move.next[3].l=fp(normalize({.4,.2,.6}));
    Edit four{"four",r,85};
    for(int k:{0,2,4,6})four.next[k].e=fp(four.next[k].e*(k%4?.2:2.4));
    return {hue,late,move,four,off};
}
struct Weight {
    V brdf{};
    float nl=0;
    V operator()(V e)const{return fp(fp(brdf*e)*nl);}
};
Weight kernel(const Factor& f,V l){
    double nl=stored(dot(f.normal,l));
    if(nl<=0)return {};
    V h=normalize(f.eye+l);
    double vh=clamp(dot(f.eye,h),0.,1.),nh=clamp(dot(f.normal,h),0.,1.);
    double nv=max(1e-4,dot(f.normal,f.eye)),a=sq(max(.002,sq(f.material.rough)));
    double F=.04+.96*pow(1-vh,5),D=a/(kPi*sq(1+sq(nh)*(a-1)));
    double g=nl*sqrt(sq(nv)*(1-a)+a)+nv*sqrt(sq(nl)*(1-a)+a);
    V brdf=f.material.base*((1-F)/kPi)+scalar(F*D*.5/max(1e-7,g));
    return {fp(brdf),float(nl)};
}
Words packHalf(V t,float a){
    t=each(t,[](double x){return max(x,0.);});
    assert(isfinite(t.x+t.y+t.z));
    return {uint32_t(half_bits(a))<<16|half_bits(float(t.z)),
            uint32_t(half_bits(float(t.y)))<<16|half_bits(float(t.x))};
}
struct Cold {
    V total,withoutKey,prefix;
    array<Weight,8> table;
    unsigned lit=0;
    Cold(const Factor& f,const Rig& r):total(f.base),withoutKey(f.base){
        for(int k=0;k<8;k++){
            auto w=table[k]=kernel(f,r[k].l);
            if(w.nl>0)lit|=1u<<k;
            V x=w(r[k].e);
            total=fp(total+x);
            if(k)withoutKey=fp(withoutKey+x);
            if(k==3)prefix=total;
        }
    }
};
// Count 32-wide issued GGX slots after the nl test. Different light orders
// across lanes cannot share an instruction; take the union of lit masks.
struct Groups {
    long slots=0,groups=0,calls=0;
    unsigned mask=0;int lanes=0;
    void flush(){
        groups+=mask!=0;slots+=32*popcount(mask);mask=0;lanes=0;
    }
    void add(unsigned m){
        mask|=m;calls+=popcount(m);
        if(++lanes==32)flush();
    }
};
struct Trial {
    Groups patch,masked,compact;
    array<long,256> bin{};
    long failed=0,unchecked=0,covered=0,queueGroups=0,wrongFilm=0;
    void print(const char* name){
        patch.flush();masked.flush();compact.flush();
        long bucketSlots=0,buckets=0;
        for(unsigned m=0;m<bin.size();m++)if(bin[m]){
            ++buckets;bucketSlots+=32*((bin[m]+31)/32)*popcount(m);
        }
        cout<<" "<<name<<" patchCalls "<<patch.calls<<" slots "<<patch.slots
            <<" uncheckedHalf "<<unchecked<<" uncheckedFilm "<<wrongFilm<<" failed "<<failed<<" affectedPixels "<<covered
            <<" redoCalls "<<masked.calls<<" maskedGroups "<<queueGroups<<" redoSlots "
            <<masked.slots<<"/"<<compact.slots<<"/"<<bucketSlots<<" buckets "<<buckets<<"\n";
    }
    int pending=0;
    bool any=false;
    void record(bool redo,unsigned hit){
        any|=redo;
        if(++pending==32){queueGroups+=any;pending=0;any=false;}
        failed+=redo;
        masked.add(redo?hit:0);
        if(redo){++bin[hit];compact.add(hit);}
    }
};
struct Stats {
    Groups fresh,prefix,warm;
    array<Trial,2> t;
    long changed=0,changedPixels=0;
};
struct Proposed {Words word;bool pass;unsigned mask;};
Proposed update(const Factor& f,V seed,const Rig& r,const Edit& edit,bool omit){
    V p=seed,scale=seed;
    unsigned work=0;
    int count=0;
    for(unsigned k=0;k<8;k++){
        unsigned bit=1u<<k;
        bool missing=omit&&k==0;
        if(!missing&&!(edit.change&bit))continue;
        auto b=kernel(f,edit.next[k].l);
        if(b.nl>0)work|=bit;
        if(!missing){
            auto a=b;
            if(edit.rotate&bit){
                a=kernel(f,r[k].l);
                if(a.nl>0)work|=bit<<8;
            }
            p=fp(p-a(r[k].e));++count;
        }
        V z=b(edit.next[k].e);
        p=fp(p+z);scale=fp(scale+z);++count;
    }
    // Gamma_8 for each ordered accumulation; gamma_count for the
    // reconstruction. Include final premultiplication in both paths.
    auto guess=fp(p*f.alpha);
    if(!work)return {packHalf(guess,f.alpha),true,0};
    auto radius=scale*((20+count)*6e-8*f.alpha)+scalar(1e-30);
    auto lo=packHalf(guess-radius,f.alpha),hi=packHalf(guess+radius,f.alpha);
    return {packHalf(guess,f.alpha),lo==hi,work};
}
struct Series {
    Rig r;
    vector<Edit> jobs;
    vector<Stats> stats;
    long active=0,hits=0,refs=0,lit=0,visits=0;
    explicit Series(bool flash):r(rig(flash)),jobs(edits(r,flash)),stats(jobs.size()){}
    void pixel(const Pixel& p){
        ++active;hits+=p.factors.size();refs+=p.refs;
        vector<Cold> cold;cold.reserve(p.factors.size());
        for(auto& f:p.factors){
            cold.emplace_back(f,r);lit+=popcount(cold.back().lit);
        }
        for(int j=0;j<int(jobs.size());j++){
            auto& e=jobs[j];auto& s=stats[j];
            vector<Words> actual,old;
            array<vector<Words>,2> tested,unchecked;
            bool miss[2]={};
            for(size_t i=0;i<p.factors.size();i++){
                auto& f=p.factors[i];auto& c=cold[i];
                V full=f.base,tab=f.base;
                bool usePrefix=!(e.change&15);
                V start=usePrefix?c.prefix:f.base;
                unsigned hit=0;
                for(int k=0;k<8;k++){
                    unsigned bit=1u<<k;
                    auto b=kernel(f,e.next[k].l);
                    if(b.nl>0)hit|=bit;
                    auto term=b(e.next[k].e);
                    full=fp(full+term);
                    if(!usePrefix||k>=4)start=fp(start+term);
                    auto a=e.rotate&bit?b:c.table[k];
                    tab=fp(tab+a(e.next[k].e));
                }
                assert(!peak(tab-full)&&!peak(start-full));
                s.fresh.add(hit);s.prefix.add(hit&(usePrefix?240:255));s.warm.add(hit&e.rotate);
                auto target=packHalf(fp(full*f.alpha),f.alpha);
                actual.push_back(target);
                old.push_back(packHalf(fp(c.total*f.alpha),f.alpha));
                s.changed+=old.back()!=target;
                for(int m=0;m<2;m++){
                    auto q=update(f,m?c.withoutKey:c.total,r,e,m);
                    auto& a=s.t[m];a.patch.add(q.mask);a.record(!q.pass,hit);
                    a.unchecked+=q.word!=target;
                    if(q.pass)assert(q.word==target);
                    miss[m]|=!q.pass;
                    unchecked[m].push_back(q.word);
                    if(!q.pass){
                        V x=f.base;
                        for(auto lamp:e.next)x=fp(x+kernel(f,lamp.l)(lamp.e));
                        q.word=packHalf(fp(x*f.alpha),f.alpha);
                    }
                    assert(q.word==target);
                    tested[m].push_back(q.word);
                }
            }
            auto truth=fold(p,actual),before=fold(p,old);
            auto film=[](Result x){return pack(encode(x.env.o+view(x.s/x.env.w)*x.env.w));};
            s.changedPixels+=film(truth)!=film(before);
            for(int m=0;m<2;m++){
                s.t[m].covered+=miss[m];
                s.t[m].wrongFilm+=film(fold(p,unchecked[m]))!=film(truth);
                auto y=fold(p,tested[m]);
                assert(!peak(y.s-truth.s)&&y.env.w==truth.env.w&&!peak(y.env.o-truth.env.o));
                assert(film(y)==film(truth));
            }
        }
    }
    inline static const View view{};
    void print(){
        cout<<"active "<<active<<" hits "<<hits<<" refs "<<refs<<" visits "<<visits<<" coldKernels "<<lit
            <<" groupCount "<<(hits+31)/32<<" bytes input/summary/table "<<28*hits<<"/"<<40*hits<<"/"<<156*hits<<"\n";
        for(int j=0;j<int(jobs.size());j++){
            auto& s=stats[j];s.fresh.flush();s.prefix.flush();s.warm.flush();
            cout<<jobs[j].name<<" changedHalf "<<s.changed<<" changedRGB8 "<<s.changedPixels
                <<" fresh calls/slots "<<s.fresh.calls<<"/"<<s.fresh.slots<<" prefix "<<s.prefix.calls
                <<"/"<<s.prefix.slots<<" table "<<s.warm.calls<<"/"<<s.warm.slots<<"\n";
            for(auto& a:s.t){a.queueGroups+=a.any;a.print(&a==&s.t[0]?"total":"omitKey");}
        }
    }
};
void run(World& w,int frame,int width,int x0,int y0,int nx,int ny,bool flash){
    cout<<"f "<<frame<<" width "<<width<<" flash "<<flash<<endl;
    vector<Camera> cams;
    for(int j=0;j<8;j++)cams.emplace_back(w,width,frame+j/16.);
    Series series(flash);Pixel p;
    for(int y=y0+3;y<y0+ny;y+=8)for(int x=x0;x<x0+nx;x++){
        p.collect(cams,x,y,series.visits);
        if(p.refs)series.pixel(p);
    }
    series.print();
}
} // namespace many
#if defined(GLINT)
#include "glint.h"
#elif defined(FIT)
#include "fit.h"
#elif defined(ORIGIN)
#include "origin.h"
#elif defined(PAIR)
#include "pair.h"
#elif defined(BLOCK)
#include "block.h"
#else
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="many")return 2;
    World w;
    many::run(w,51,320,0,0,320,180,false);
    many::run(w,17,1920,768,336,192,144,false);
    many::run(w,83,320,0,0,320,180,true);
}
#endif
