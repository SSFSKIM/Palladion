#pragma once
#include "reduce.h"
namespace ribbon {
void packing() {
    for (auto test:tests) {
        Mesh mesh(test.s);
        Atlas a(mesh,2048);
        PackCost costs[3];
        array<Atlas,3> tables={pack(a,32,costs[0]),pack(a,128,costs[1]),pack(a,256,costs[2])};
        for (int i=0;i<3;i++) {
            auto& p=tables[i];
            auto cap=array<size_t,3>{32,128,256}[i];
            require(!p.knots.empty() && p.knots.size()<=cap+1,"retained table overflow");
            require(std::abs(p.knots.back().m0-a.knots.back().m0)<1e-11,"lost integrated light");
            Work w;
            for (int k=0;k<=4096;++k) {
                double u=k/4096.;
                auto x=Integral{p,w}.read(u).f;
                auto y=Integral{a,w}.read(u).f;
                require(x.L>=-1e-9 && std::abs(x.m0-y.m0)<=costs[i].worst+1e-10,"prefix bound");
            }
        }
        Err stats[3];
        double prior[20][3]{}, maxChange[3]{};
        Work work[3];
        for (int frame=0;frame<32;frame++) for (int j=0;j<20;++j) {
            double pixel=j-3;
            auto m=test.m.at(frame);
            double ref=0;
            Film base;
            bool active=m.touches(pixel);
            if (active) {
                Work w;
                base=expose(a,m,pixel,w);
                ref=dense(mesh,m,pixel,resolution(mesh)).code();
            }
            for (int i=0;i<3;++i) {
                Film low;
                if (active) low=expose(tables[i],m,pixel,work[i]);
                double delta=std::abs(low.energy-base.energy);
                maxChange[i]=std::max(maxChange[i],delta);
                require(delta<=2*m.width*costs[i].worst+1e-8,"exposure bound");
                double error=low.code()-ref;
                stats[i].add(error,prior[j][i],frame==0);
                prior[j][i]=error;
            }
        }
        for (int i=0;i<3;++i) {
            std::cout<<"pack "<<test.name<<" cap="<<array<int,3>{32,128,256}[i]
                     <<" knots="<<tables[i].knots.size()<<" scanned="<<costs[i].scanned
                     <<" fits="<<costs[i].fit<<" bound="<<2*test.m.width*costs[i].worst
                     <<" observed="<<maxChange[i]<<" searches="<<work[i].comparisons;
            stats[i].log();
            std::cout<<std::endl;
        }
    }
}
} // namespace ribbon
