#pragma once
// After classroom-joint/study.cpp headers. Independent projected-z
// oracle, not a Screen certificate. NovaZeeke's Japanese Classroom
// via Benedikt Bitterli, CC BY 3.0. Keep the conversion notice at
// 01fd2283d:perf/c11/library/classroom/LICENSE.txt.
namespace room::joint {
namespace stock_ref_detail {

// Check the incoming arbitrary half-plane without the candidate's cap
// formula or triangle clipping. Integrate vertical sections, swapping
// axes to keep the larger coefficient in the denominator. Between
// crossings of the top and bottom, section moments are quadratic at most.
inline ink::Moment square(md::Line line){
    long double a=line.x,b=line.y,c=line.b;
    bool swap=std::abs(a)>std::abs(b);
    if(swap)std::swap(a,b);
    check(b!=0&&std::isfinite(a)&&std::isfinite(b)&&std::isfinite(c),"invalid certified edge");
    long double cuts[]{0,1,1,1};
    if(a!=0){
        cuts[2]=std::clamp(-c/a,0.L,1.L);
        cuts[3]=std::clamp(-(b+c)/a,0.L,1.L);
        std::sort(cuts,cuts+4);
    }
    long double area=0,mx=0,my=0;
    for(int i=1;i<4;++i){
        auto lo=cuts[i-1],width=cuts[i]-lo;
        if(width==0)continue;
        for(int j=0;j<=2;++j){
            auto x=lo+width*j/2;
            auto y=-(a*x+c)/b;
            auto h=std::clamp(b>0?1-y:y,0.L,1.L);
            auto mass=h*width*(j==1?4:1)/6;
            area+=mass;mx+=mass*x;my+=mass*(b>0?1-h/2:h/2);
        }
    }
    if(swap)std::swap(mx,my);
    return {double(area),{double(mx),double(my)}};
}

inline void add(ink::Moment& a,const ink::Moment& b){
    a.mass+=b.mass;a.first=a.first+b.first;
}
inline ink::Moment sum(const ink::Moments& cells){
    ink::Moment s;
    for(auto& entry:cells)add(s,entry.second);
    return s;
}
inline double gap(ink::Moment a,ink::Moment b){
    return std::max({std::abs(a.mass-b.mass),std::abs(a.first.x-b.first.x),
                     std::abs(a.first.y-b.first.y)});
}
// Direct boundary integral on each unsplit projected cell. Do not
// reconstruct the whole-face check from the two cut triangulations.
inline ink::Moment boundary(const md::Ring& q){
    ink::Moment m;
    auto prev=q.back();
    for(auto v:q){
        double det=md::cross2(prev,v);
        m.mass+=det*.5;m.first=m.first+(prev+v)*(det/6);
        prev=v;
    }
    return m;
}
inline Light normalizeFlux(const Light& in,const Light& out,double transmission,double z){
    Light result;
    if(z>0){
        result.add(out,1/z);
        if(transmission>0)result.add(in,transmission/z);
    }
    return result;
}
} // namespace stock_ref_detail

struct StockTruth {
    Light high{},low{};
    double area=0,z=0;
    ink::Moments whole,in,out;
    bool cut=false;
};

struct StockRef {
    md::Count geometry;
    ink::Oracle flux; // fan quadrature only; never its fixed-plane solve
    long sites=0,cuts=0,splits=0,sky=0,zero=0,wholeChecks=0,sideChecks=0;
    double minZ=1,squareGap=0,partitionGap=0,ownerGap=0,firstGap=0;

    StockTruth solve(const World& w,const Camera& c,Pixel p,
                     const vector<md::Sheet>& sheets,md::Line line,double opacity,bool cut){
        namespace sr=stock_ref_detail;
        StockTruth ref;
        ref.cut=cut;
        ++sites;cuts+=cut;
        if(cut)check(opacity>=0&&opacity<=1,"invalid Screen opacity");
        auto cells=md::square();
        for(auto& sheet:sheets)md::insert(cells,sheet,geometry);
        geometry.pieces+=long(cells.size());
        geometry.peakPieces=std::max(geometry.peakPieces,long(cells.size()));
        ink::Side in,out;
        for(auto& cell:cells){
            sky+=cell.face<0;
            sr::add(ref.whole[cell.face],sr::boundary(cell.polygon));
            if(cut){
                ++splits;
                md::Ring plus,minus;
                md::divide(cell.polygon,line,plus,minus);
                flux.integrate(w,c,p,cell.face,plus,in);
                flux.integrate(w,c,p,cell.face,minus,out);
            }else{
                // Uncertified: the comparison is against ordinary whole
                // area with the original packed overlay at run closure.
                flux.integrate(w,c,p,cell.face,cell.polygon,out);
            }
        }
        auto expected=cut?sr::square(line):ink::Moment{};
        ink::Moment rest{1-expected.mass,{.5-expected.first.x,.5-expected.first.y}};
        squareGap=std::max({squareGap,sr::gap(expected,sr::sum(in.faces)),
                            sr::gap(rest,sr::sum(out.faces)),
                            sr::gap({1,{.5,.5}},sr::sum(ref.whole))});
        double loss=0;
        for(auto& [id,whole]:ref.whole){
            ink::Moment both;
            for(auto* map:{&in.faces,&out.faces}){
                auto it=map->find(id);
                if(it!=map->end())sr::add(both,it->second);
            }
            loss+=sr::gap(whole,both);
        }
        partitionGap=std::max(partitionGap,loss);
        check(squareGap<1e-9&&partitionGap<1e-8,"projected Screen partition");
        ref.area=in.mass;
        double tr=cut?1-opacity:1;
        // Use measured open mass even near saturation. Neither
        // 1-packedAlpha nor 1-in.mass recovers all small caps.
        ref.z=out.mass+tr*in.mass;
        check(ref.z>=0&&ref.z<=1+1e-9,"invalid projected transmission");
        if(ref.z>0)minZ=std::min(minZ,ref.z);else ++zero;
        ref.high=sr::normalizeFlux(in.high,out.high,tr,ref.z);
        ref.low=sr::normalizeFlux(in.low,out.low,tr,ref.z);
        ref.in=std::move(in.faces);ref.out=std::move(out.faces);
        return ref;
    }

    void compare(const StockTruth& ref,const ink::Cut& candidate,bool sides=true){
        auto checkParts=[&](ink::Moments delta,const moments::Parts& parts){
            for(auto& part:parts)delta[part.face].add(-part.mass,part.center);
            double mass=0,first=0;
            for(auto& entry:delta){
                auto& r=entry.second;
                mass+=std::abs(r.mass);
                first+=std::abs(r.first.x)+std::abs(r.first.y);
            }
            ownerGap=std::max(ownerGap,mass);firstGap=std::max(firstGap,first);
            check(mass<1e-8&&first<1e-8,"stock projected owner mismatch");
        };
        ++wholeChecks;checkParts(ref.whole,candidate.whole);
        if(ref.cut&&sides){
            sideChecks+=2;
            checkParts(ref.in,candidate.in);checkParts(ref.out,candidate.out);
        }
    }
    void print()const{
        check(flux.high.calls==12*flux.triangles&&flux.low.calls==3*flux.triangles,
              "stock reference shade accounting");
        std::cout<<"stockRef sites="<<sites<<" certified="<<cuts<<" splits="<<splits
                 <<" skyCells="<<sky<<" zeroZ="<<zero<<" minPositiveZ="<<minZ
                 <<" fans="<<flux.triangles<<" wholeChecks="<<wholeChecks<<" sideChecks="<<sideChecks
                 <<" squareGap="<<squareGap<<" partitionL1="<<partitionGap
                 <<" massL1="<<ownerGap<<" firstL1="<<firstGap<<'\n';
        geometry.print();flux.high.print("stockHigh");flux.low.print("stockLow");
    }
};

inline void stockRefControls(){
    namespace sr=stock_ref_detail;
    auto test=[](md::Line line,ink::Moment expected){
        auto a=sr::square(line);
        check(sr::gap(a,expected)<1e-14,"wrong stock half-plane section");
        auto box=md::square();
        md::Ring in,out;
        md::divide(box.front().polygon,line,in,out);
        check(!in.empty()&&sr::gap(sr::boundary(in),a)<1e-14,"stock boundary control");
    };
    test({-1,-3,.5},{1./24,{1./144,1./432}});
    test({4,0,-1},{.75,{15./32,.375}});
    test({0,-2,1},{.5,{.25,.125}});
    constexpr double e=0x1p-23;
    auto cap=sr::square({-1,-1,e});
    check(cap.mass==0x1p-47&&std::abs(cap.first.y/cap.mass-e/3)<1e-20,"lost tiny stock cap");
    Light surface;
    surface.alpha=1;surface.base={.5,.4,.2};surface.edit={.8,.2,.1};
    // Opaque ink covers scene except a tiny cap, half sky. A
    // denominator based only on surface weight would double W.
    Light open;
    open.add(surface,cap.mass/2);
    auto tiny=sr::normalizeFlux(surface,open,0,cap.mass);
    auto hidden=sr::normalizeFlux(surface,{},0,0);
    check(tiny.alpha==.5&&peak(tiny.base-surface.base*.5)==0&&hidden.alpha==0&&
          peak(hidden.edit)==0,"stock sky or hidden fallback");
    std::cout<<"stockRefControl tiny="<<cap.mass<<" sceneWeight="<<tiny.alpha<<'\n';
}
} // namespace room::joint
