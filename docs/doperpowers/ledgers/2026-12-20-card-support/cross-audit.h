#pragma once
#include "cross-area.h"
#include "cross-fold.h"

namespace stack::trial {
// Compare both policies before any temporal or display quantization.
// Never require equality *between* them. The scalar sample path owns
// opening tags even on an exposure with no matching midpoint.
inline void audit(int variant){
    constexpr int width=Cards::width;
    CrossFold fold,isolated;
    CrossArea area;
    Samples sample;
    Reference reference;
    long poses=0,opens=0,different=0,wrongOpen=0;
    int peak=0;
    double gap=0;
    for(int f=0;f<Cards::frames;++f)for(int y=0;y<Cards::height;++y){
        Colour display[width]{},linear[width]{},control[width]{};
        int tag[width]{};
        for(int k=-1;k<8;++k){
            const auto world=Crossing::pose(variant,(8*f+(k<0?0:k+.5))/128.);
            Colour samples[width],joint[width];
            int ids[width],next=0;
            auto span=[&](int lo,int hi){
                slab::require(lo==next&&lo<hi&&hi<=width,"invalid row partition");
                next=hi;
            };
            fold.row(world,y,[&](int lo,int hi,Colour c,int id){
                span(lo,hi);
                for(int i=lo;i<hi;++i){samples[i]=c;ids[i]=id;}
            });
            slab::require(next==width,"incomplete sample row");
            if(k>=0){
                next=0;
                area.row(world,y,[&](int lo,int hi,Colour c){
                    span(lo,hi);
                    for(int i=lo;i<hi;++i)joint[i]=c;
                });
                slab::require(next==width,"incomplete area row");
            }
            for(int x=0;x<width;++x){
                const auto v=Crossing::local(world,{x+.5,y+.5});
                const auto a=sample.solve(v),b=samples[x];
                if(a.red!=b.red||a.green!=b.green||sample.pick()!=ids[x]){
                    std::cerr<<"crossSample variant="<<variant<<" f="<<f<<" k="<<k<<" x="<<x<<" y="<<y
                             <<" scalar="<<a.red<<","<<a.green<<","<<sample.pick()
                             <<" span="<<b.red<<","<<b.green<<","<<ids[x]<<'\n';
                    throw std::runtime_error("sample or pick changed");
                }
                if(k<0){
                    slab::require(isolated.opening(v)==ids[x],"isolated opening changed");
                    ++opens;tag[x]=ids[x];continue;
                }
                const auto isolatedColour=isolated.one(v);
                slab::require(isolatedColour.red==a.red&&isolatedColour.green==a.green,
                              "isolated repair colour changed");
                if(k==0)wrongOpen+=tag[x]!=ids[x];
                ++poses;
                const auto c=reference.solve(v),d=joint[x];
                const double red=abs(c.red-d.red),green=abs(c.green-d.green);
                if(!(red<2e-11&&green<2e-11)){
                    std::cerr<<"crossJoint variant="<<variant<<" f="<<f<<" k="<<k<<" x="<<x<<" y="<<y
                             <<" sweep="<<c.red<<","<<c.green<<" span="<<d.red<<","<<d.green<<'\n';
                    throw std::runtime_error("joint colour changed");
                }
                gap=max(gap,max(red,green));
                display[x].red+=b.red/8;display[x].green+=b.green/8;
                linear[x].red+=d.red/8;linear[x].green+=d.green/8;
                control[x].red+=c.red/8;control[x].green+=c.green/8;
            }
        }
        auto delta=[](Colour a,Colour b){
            return max(abs(slab::grey(a.red)-slab::grey(b.red)),
                       abs(slab::grey(a.green)-slab::grey(b.green)));
        };
        for(int x=0;x<width;++x){
            slab::require(!delta(linear[x],control[x]),"joint exposure rounded differently");
            const int d=delta(display[x],linear[x]);
            different+=d>0;peak=max(peak,d);
        }
    }
    slab::require(wrongOpen&&different,"controls did not distinguish policies");
    std::cout<<"crossCase variant="<<variant<<" poses="<<poses<<" openings="<<opens
             <<" firstMidpointWrong="<<wrongOpen<<" maxJointError="<<gap
             <<" policyDiff="<<different<<" maxCode="<<peak<<'\n';
    fold.print();
    area.print();
}
} // namespace stack::trial
