#pragma once
#include "trace.h"
#include "directed.h"
struct Error {
    V previous{};
    I n=0,pairs=0;
    double sum=0,adj=0,worst=0,worstDelta=0;
    void add(Film f,Film ref,bool start) {
        V e=f.code()-ref.code();
        assert(isfinite(dot2(e)));
        ++n;
        sum+=dot2(e)/3;
        worst=max(worst,peak(e));
        if(!start) {
            ++pairs;
            adj+=dot2(e-previous)/3;
            worstDelta=max(worstDelta,peak(e-previous));
        }
        previous=e;
    }
    void print(const char* label) const {
        cout<<label<<" n="<<n<<" rms="<<sqrt(sum/n)<<" peak="<<worst
            <<" adjacent="<<sqrt(adj/pairs)<<" deltaPeak="<<worstDelta<<"\n";
    }
};

void confirm(const Index& idx) {
    // Chosen before temporal testing by the two largest screened
    // changes in each 89x12 pilot; not unbiased quality statistics.
    struct Site {int x,y,f;double rough;};
    const Site sites[]={{134,61,17,.1},{177,104,17,.1},{172,93,51,.065},{149,82,51,.065}};
    array<Error,14> errors{};
    Budget cost[4];
    Trace base,extra,poses,reference;
    for(auto s:sites) for(int f=s.f-2;f<=s.f+2;f++) {
        auto plan=idx.collect(320,f,s.rough);
        auto mask=plan.map[s.y*320+s.x];
        auto run=[&](Trace& tr,int n,int times,bool direct){
            return tr.expose(idx.world,s.x,s.y,f,s.rough,n,times,direct,mask);
        };
        auto a=run(base,4,8,false);
        auto test=run(reference,4,8,true);
        assert(peak(a.beauty.L-test.beauty.L)<1e-6 && abs(a.beauty.w-test.beauty.w)<1e-8);
        auto b=mask?run(extra,16,8,false):a;
        auto c=mask?run(poses,1,128,false):a;
        auto ref=run(reference,4181,96,true);
        auto halfSpace=run(reference,1597,96,true);
        auto halfTime=run(reference,4181,48,true);
        auto preferred=[&](int i,int times,double offset,bool single=false) {
            return correct(a,directed(idx.world,s.x,s.y,f,s.rough,mask,times,offset,single,cost[i]));
        };
        auto l=preferred(0,8,0),m=preferred(1,8,.5),q=preferred(2,16,.5),cheap=preferred(3,8,.5,true);
        auto only=correct(a,ref);
        Film modes[]={a.beauty,correct(a,b),correct(a,c),only,b.beauty,c.beauty,halfSpace.beauty,
                      halfTime.beauty,test.beauty,l,m,q,cheap,q};
        cout<<"site "<<s.x<<","<<s.y<<" f="<<f<<" bits="<<mask<<" W="<<a.beauty.w<<","<<ref.beauty.w
            <<" shine="<<peak(a.shine)<<","<<peak(b.shine)<<","<<peak(c.shine)<<","<<peak(ref.shine)<<" peak";
        for(int i=0;i<int(errors.size());i++) {
            Film target=i==13?only:ref.beauty;
            errors[i].add(modes[i],target,f==s.f-2);
            cout<<" "<<peak(modes[i].code()-target.code());
        }
        cout<<endl;
    }
    const char* labels[]={"U8","S16core","T128core","denseCore","S16all","T128all","space","time","directU8",
                          "directL","directM","directM16","singleM","M16vsDenseCore"};
    for(int i=0;i<int(errors.size());i++) errors[i].print(labels[i]);
    cout<<"U8";base.work.log();cout<<" S16";extra.work.log();cout<<" T128";poses.work.log();cout<<endl;
    for (auto& b:cost) b.log();
    if(errors[10].sum>=errors[1].sum) throw runtime_error("no improvement vs blind spatial");
}
