#pragma once
#include "confirm.h"

// Fixed screen sites, selected by change (or disagreement), never by
// reference quality. Four midpoint poses are already present in U8.
void reuse(const Index& idx,bool held) {
    struct Site {int x,y,f;double rough;};
    const vector<Site> train={{134,61,17,.1},{177,104,17,.1},{172,93,51,.065},{149,82,51,.065}};
    const vector<Site> test={{121,106,31,.08},{163,106,83,.08},{167,78,83,.08}};
    const char* labels[]={"U8","space","time","denseCore","S16core","L8","M8","anchor8",
                          "reuse4","anchor4","reuse2","vsCore8","vsCore4","anchorGap8"};
    array<Error,size(labels)> errors{};
    Budget cost[6];
    Trace coarse,reference,blind;
    cout<<(held?"held":"pilot")<<endl;
    for(auto s:held?test:train) for(int f=s.f-2;f<=s.f+2;++f) {
        auto plan=idx.collect(320,f,s.rough);
        auto bits=plan.map[s.y*320+s.x];
        auto run=[&](Trace& t,int n,int times,bool direct) {
            return t.expose(idx.world,s.x,s.y,f,s.rough,n,times,direct,bits);
        };
        auto a=run(coarse,4,8,false);
        auto ref=run(reference,4181,96,true);
        auto space=run(reference,1597,96,true);
        auto time=run(reference,4181,48,true);
        auto dense=correct(a,ref);
        auto contrast=bits?correct(a,run(blind,16,8,false)):a.beauty;
        auto estimate=[&](int i,int times,bool anchor=false) {
            return correct(a,directed(idx.world,s.x,s.y,f,s.rough,bits,times,i?.5:0,anchor,cost[i]));
        };
        auto l=estimate(0,8),m=estimate(1,8),one=estimate(2,8,true);
        auto four=estimate(3,4),cheap=estimate(4,4,true),two=estimate(5,2);
        Film modes[]={a.beauty,space.beauty,time.beauty,dense,contrast,l,m,one,
                      four,cheap,two,m,four,one};
        static_assert(size(modes)==size(labels));
        cout<<"site "<<s.x<<","<<s.y<<" f="<<f<<" bits="<<bits<<" W="<<a.beauty.w<<","<<ref.beauty.w
            <<" core="<<peak(a.shine)<<","<<peak(ref.shine)<<" peak";
        for(size_t i=0;i<errors.size();++i) {
            auto target=i==13?m:i>=11?dense:ref.beauty;
            errors[i].add(modes[i],target,f==s.f-2);
            cout<<" "<<peak(modes[i].code()-target.code());
        }
        cout<<endl;
    }
    for(size_t i=0;i<errors.size();++i) errors[i].print(labels[i]);
    cout<<"U8";coarse.work.log();cout<<" S16";blind.work.log();cout<<endl;
    for(int i=0;i<6;i++){cout<<labels[i+5]<<" ";cost[i].log();}
}
