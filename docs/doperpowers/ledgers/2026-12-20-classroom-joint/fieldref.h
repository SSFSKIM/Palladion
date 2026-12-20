#pragma once
// Private CPU oracle. Include after stockref.h and film.h. Geometry:
// NovaZeeke's Japanese Classroom via Benedikt Bitterli (CC BY 3.0).
// Keep 01fd2283d:perf/c11/library/classroom/LICENSE.txt.
namespace room::joint {
struct FieldTruth {
    Light high{},low{},independent{};
    double z=0,scale=0;
    ink::Moments whole,weighted; // raw area and raw area times T, including sky
    bool known=false,valid=false;
};

namespace field_detail {
// Keep intersections in extended precision through area integration.
// The shade sees double coordinates, never a new nearest-face lookup.
struct P {
    long double x,y;
    P operator+(P b)const{return {x+b.x,y+b.y};}
    P operator-(P b)const{return {x-b.x,y-b.y};}
    P operator*(long double k)const{return {x*k,y*k};}
};
using Ring=vector<P>;
inline long double cross(P a,P b){return a.x*b.y-a.y*b.x;}
inline Ring ring(const auto& polygon){
    Ring out;
    for(auto p:polygon)out.push_back({p.x,p.y});
    return out;
}
inline Ring intersect(Ring q,const Ring& mask,long& tests){
    Ring next;
    P a=mask.back();
    for(P b:mask){
        if(q.size()<3)break;
        next.clear();
        P edge=b-a,prev=q.back();
        auto h=cross(edge,prev-a);
        for(P v:q){
            ++tests;
            auto t=cross(edge,v-a);
            if((h<0&&t>0)||(h>0&&t<0)){
                // Interpolate from the closer endpoint.
                if(std::abs(h)<std::abs(t))next.push_back(prev+(v-prev)*(h/(h-t)));
                else next.push_back(v+(prev-v)*(t/(t-h)));
            }
            if(t>=0)next.push_back(v);
            prev=v;h=t;
        }
        next.swap(q);a=b;
    }
    return q;
}
inline ink::Moment moment(const Ring& poly,auto visit){
    ink::Moment sum;
    for(size_t k=2;k<poly.size();++k){
        P a=poly[0],b=poly[k-1],d=poly[k];
        auto area=cross(b-a,d-a)/2;
        if(area<=0){check(area>=-1e-12L,"nonconvex transmission fan");continue;}
        double m=double(area);
        check(m>0,"unrepresentable transmission fragment");
        auto g=(a+b+d)*(1.L/3);
        sum.add(m,{double(g.x),double(g.y)});
        visit(a,b,d,m);
    }
    return sum;
}
inline ink::Moment measure(const Ring& q){return moment(q,[](P,P,P,double){});}
inline void add(ink::Moment& x,const ink::Moment& y,double t){
    x.mass+=y.mass*t;x.first=x.first+y.first*t;
}
struct Errors {
    double area=0,first=0;
    void compare(const ink::Moments& a,double az,const ink::Moments& b,double bz){
        ink::Moments delta;
        auto include=[&](const ink::Moments& m,double z,double sign){
            check(z>0,"invalid field normalization");
            for(auto& [id,v]:m){
                auto& d=delta[id];d.mass+=sign*(v.mass/z);
                d.first=d.first+md::P{v.first.x/z,v.first.y/z}*sign;
            }
        };
        include(a,az,1);include(b,bz,-1);
        double mass=0,xy=0;
        for(auto& [id,d]:delta){
            mass+=std::abs(d.mass);
            xy+=std::abs(d.first.x)+std::abs(d.first.y);
        }
        check(std::isfinite(mass+xy),"invalid field moment error");
        area=std::max(area,mass);first=std::max(first,xy);
    }
};
} // namespace field_detail

struct FieldRef {
    md::Count geometry;
    LightBill high,low;
    long sites=0,unknown=0,zero=0,implicit=0,regions=0,pairs=0,tests=0,fans=0,sky=0;
    long wholeChecks=0,reducedChecks=0;
    double minZ=1,squareGap=0,sourceGap=0,relativeZ=0,scaledZ=0;
    field_detail::Errors partition,raw,unit,wholeError;

    FieldTruth solve(const World& w,const Camera& c,Pixel p,const vector<md::Sheet>& sheets,
                     const pqfilm::Step& step){
        namespace fd=field_detail;
        using K=pqfilm::Kind;
        ++sites;
        FieldTruth ref;
        // Full fields take precedence over the certificate, including
        // for declined reductions. No packed alpha enters this solve.
        ref.known=!step.cells.empty()||step.kind==K::Uniform||step.kind==K::Zero;
        if(!ref.known){check(step.kind==K::Uncertain,"missing transmission field");++unknown;}
        if(step.cells.empty()){
            ++implicit;
            if(step.kind==K::Uniform)ref.scale=step.scale;
        }
        for(auto& cell:step.cells){
            check(cell.t>=0&&cell.t<=1&&cell.polygon.size()>=3,"invalid transmission region");
            ref.scale=std::max(ref.scale,cell.t);
        }
        check(ref.scale>=0&&ref.scale<=1,"invalid transmission scale");
        auto cells=md::square();
        for(auto& sheet:sheets)md::insert(cells,sheet,geometry);
        geometry.pieces+=long(cells.size());
        geometry.peakPieces=std::max(geometry.peakPieces,long(cells.size()));
        for(auto& cell:cells)stock_ref_detail::add(ref.whole[cell.face],stock_ref_detail::boundary(cell.polygon));

        ink::Moments split;
        ink::Moment source,transmitted;
        Light full{},hi{},lo{};
        double z=0;
        auto visit=[&](const fd::Ring& mask,double t){
            ++regions;
            auto area=fd::measure(mask);
            fd::add(source,area,1);fd::add(transmitted,area,t);
            double factor=ref.scale>0?t/ref.scale:0;
            for(auto& cell:cells){
                ++pairs;
                int face=cell.face;
                auto poly=fd::intersect(fd::ring(cell.polygon),mask,tests);
                auto rule=[&](fd::P a,fd::P b,fd::P d,double m,bool dense){
                    auto center=(a+b+d)*(1.L/3);
                    for(auto v:{a,b,d}){
                        auto at=(v+center)*.5L;
                        auto ray=md::rayAt(c,p,{double(at.x),double(at.y)});
                        auto l=radiance(w,c,face,ray,dense?high:low);
                        if(dense)full.add(l,m/3);
                        (dense?hi:lo).add(l,factor*m/3);
                    }
                };
                auto part=fd::moment(poly,[&](fd::P a,fd::P b,fd::P d,double m){
                    ++fans;
                    rule(a,b,d,m,false);
                    auto h=(a+b)*.5L,i=(a+d)*.5L,j=(b+d)*.5L;
                    rule(a,h,i,m/4,true);rule(h,b,j,m/4,true);
                    rule(i,j,d,m/4,true);rule(h,j,i,m/4,true);
                });
                if(part.mass==0)continue;
                sky+=face<0;
                fd::add(split[face],part,1);
                if(t>0){
                    check(part.mass*t>0,"unrepresentable positive transmitted mass");
                    fd::add(ref.weighted[face],part,t);
                    z+=part.mass*factor;
                }
            }
        };
        // Unknown records still get whole-area diagnostics, not truth.
        if(step.cells.empty())visit({{0,0},{1,0},{1,1},{0,1}},ref.scale);
        else for(auto& cell:step.cells)visit(fd::ring(cell.polygon),cell.t);
        auto sum=stock_ref_detail::sum(split),weighted=stock_ref_detail::sum(ref.weighted);
        squareGap=std::max(squareGap,stock_ref_detail::gap(source,{1,{.5,.5}}));
        partition.compare(ref.whole,1,split,1);
        sourceGap=std::max({sourceGap,stock_ref_detail::gap(source,sum),
                           stock_ref_detail::gap(transmitted,weighted)});
        check(squareGap<1e-8&&sourceGap<1e-8&&partition.area<1e-8&&partition.first<1e-8,
              "inconsistent field partition");
        ref.independent.add(full,1/sum.mass);
        ref.z=weighted.mass;
        ref.valid=ref.known&&ref.z>0;
        check((ref.z>0)==(transmitted.mass>0),"lost positive field");
        if(ref.valid){
            minZ=std::min(minZ,ref.z);
            relativeZ=std::max(relativeZ,std::abs(ref.z-transmitted.mass)/transmitted.mass);
            ref.high.add(hi,1/z);ref.low.add(lo,1/z);
        }else zero+=ref.known;
        return ref;
    }

    void compare(const FieldTruth& ref,const ink::Cut& cut,double scale,double opacity,bool reduced){
        ink::Moments whole;
        for(auto& part:cut.whole)whole[part.face].add(part.mass,part.center);
        ++wholeChecks;
        wholeError.compare(whole,1,ref.whole,1);
        check(wholeError.area<1e-8&&wholeError.first<1e-8,"field whole owner mismatch");
        if(!reduced)return;
        ++reducedChecks;
        check(ref.valid&&scale>0&&scale<=1&&opacity>=0&&opacity<=1,"invalid reduced field");
        ink::Moments candidate;
        for(auto& part:cut.out)candidate[part.face].add(part.mass,part.center);
        if(opacity<1)for(auto& part:cut.in)candidate[part.face].add((1-opacity)*part.mass,part.center);
        auto z=stock_ref_detail::sum(candidate).mass;
        check(z>0,"reduced field lost all transmission");
        unit.compare(candidate,z,ref.weighted,ref.z);
        for(auto& [id,v]:candidate){v.mass*=scale;v.first=v.first*scale;}
        raw.compare(candidate,1,ref.weighted,1);
        scaledZ=std::max(scaledZ,std::abs(scale*z-ref.z)/ref.z);
        check(raw.area<1e-8&&raw.first<1e-8,"field transmission owner mismatch");
    }

    void print()const{
        check(high.calls==12*fans&&low.calls==3*fans,"field oracle shade accounting");
        cout<<"fieldRef sites="<<sites<<" unknown="<<unknown<<" zero="<<zero<<" implicit="<<implicit
            <<" regions="<<regions<<" pairs="<<pairs<<" sideTests="<<tests<<" fans="<<fans
            <<" skyParts="<<sky<<" minPositiveZ="<<minZ<<" squareGap="<<squareGap
            <<" sourceGap="<<sourceGap<<" relativeZ="<<relativeZ
            <<" partitionL1="<<partition.area<<","<<partition.first<<'\n';
        cout<<"fieldCompare whole="<<wholeChecks<<" reduced="<<reducedChecks
            <<" wholeL1="<<wholeError.area<<","<<wholeError.first<<" rawL1="<<raw.area<<","<<raw.first
            <<" normalizedL1="<<unit.area<<","<<unit.first<<" relativeZ="<<scaledZ<<'\n';
        geometry.print();high.print("fieldHigh");low.print("fieldLow");
    }
};

inline void fieldRefControls(){
    namespace fd=field_detail;
    long tests=0;
    fd::Ring box{{0,0},{1,0},{1,1},{0,1}},left{{0,0},{.5,0},{.5,1},{0,1}};
    fd::Ring triangle{{0,0},{1,0},{0,1}};
    auto cross=fd::measure(fd::intersect(triangle,left,tests));
    check(stock_ref_detail::gap(cross,{3./8,{1./12,7./48}})<1e-14,"incorrect triangular transmission");
    constexpr long double h=0x1p-23L;
    auto tiny=fd::measure(fd::intersect(box,{{1,1-h},{1,1},{1-h,1}},tests));
    check(tiny.mass==0x1p-47&&std::abs(tiny.first.x/tiny.mass-(1-h/3))<1e-14,"lost no-lane cap");
    // Two equal-area halves. The left (sky) transmits .25, right .5.
    // Candidate removes a common factor .5. Preserve both raw and
    // normalized weights; omitting sky would give 1 instead of 2/3.
    FieldTruth ref;
    ref.known=ref.valid=true;ref.z=.375;ref.scale=.5;
    ref.whole[-1]={.5,{.125,.25}};ref.whole[7]={.5,{.375,.25}};
    ref.weighted[-1]={.125,{.03125,.0625}};ref.weighted[7]={.25,{.1875,.125}};
    ink::Cut cut;
    cut.in={{-1,.5,{.25,.5}}};cut.out={{7,.5,{.75,.5}}};cut.whole={cut.in[0],cut.out[0]};
    FieldRef audit;
    audit.compare(ref,cut,.5,.5,true);
    check(audit.unit.area==0&&audit.unit.first==0&&audit.scaledZ==0,"scaled field control");
    cout<<"fieldRefControl tiny="<<tiny.mass<<" crossing="<<cross.mass
        <<" skyFraction="<<ref.weighted.at(-1).mass/ref.z<<'\n';
}
} // namespace room::joint
