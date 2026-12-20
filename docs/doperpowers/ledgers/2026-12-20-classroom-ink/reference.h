#pragma once
namespace room::ink {
// The reference first resolves all opaque competition using the projected
// z envelope, THEN clips the surviving cells, not the candidate pieces.
struct Moment {
    double mass=0;
    md::P first{};
    void add(double m,md::P p){mass+=m;first=first+p*m;}
};
using Moments=std::map<int,Moment>;
struct Side {
    double mass=0;
    Light high,low;
    Moments faces;
};
struct Split {Side in,out;};
struct Oracle {
    md::Count geometry;
    LightBill high,low;
    long cells=0,triangles=0,checked=0;
    double areaError=0,ownerError=0,momentError=0;
    void integrate(const World& w,const Camera& c,Pixel p,int face,
                   const md::Ring& polygon,Side& side){
        auto rule=[&](md::P a,md::P b,md::P d,double m,Light& result,LightBill& work){
            auto g=(a+b+d)*(1./3);
            for(auto q:{a,b,d})result.add(radiance(w,c,face,md::rayAt(c,p,(q+g)*.5),work),m/3);
        };
        for(size_t k=2;k<polygon.size();++k){
            auto a=polygon[0],b=polygon[k-1],d=polygon[k];
            double m=md::cross2(b-a,d-a)*.5;
            if(m<=0){check(m> -1e-10,"nonconvex reference fragment");continue;}
            side.mass+=m;side.faces[face].add(m,(a+b+d)*(1./3));++triangles;
            rule(a,b,d,m,side.low,low);
            auto h=(a+b)*.5,i=(a+d)*.5,j=(b+d)*.5;
            rule(a,h,i,m/4,side.high,high);rule(h,b,j,m/4,side.high,high);
            rule(i,j,d,m/4,side.high,high);rule(h,j,i,m/4,side.high,high);
        }
    }
    Split solve(const World& w,const Camera& c,Pixel p,const vector<md::Sheet>& sheets,md::Line edge){
        auto q=md::square();
        for(auto& s:sheets)md::insert(q,s,geometry);
        Split result;
        for(auto& cell:q){
            ++cells;
            md::Ring in,out;
            md::divide(cell.polygon,edge,in,out);
            integrate(w,c,p,cell.face,in,result.in);
            integrate(w,c,p,cell.face,out,result.out);
        }
        double a=coverage(edge.b);
        areaError=std::max({areaError,std::abs(result.in.mass-a),std::abs(result.out.mass-(1-a))});
        check(areaError<1e-9,"independent clip lost coverage");
        return result;
    }
    void compare(Moments delta,const moments::Parts& parts){
        ++checked;
        for(auto& f:parts)delta[f.face].add(-f.mass,f.center);
        double mass=0,moment=0;
        for(auto& e:delta){
            auto& m=e.second;
            mass+=std::abs(m.mass);moment+=std::abs(m.first.x)+std::abs(m.first.y);
        }
        ownerError=std::max(ownerError,mass);momentError=std::max(momentError,moment);
        check(mass<1e-8&&moment<1e-8,"owner partition disagrees with independent clip");
    }
    void print()const{
        cout<<"inkReference cells="<<cells<<" triangles="<<triangles<<" compares="<<checked
            <<" areaPeak="<<areaError<<" ownerL1="<<ownerError<<" firstL1="<<momentError<<'\n';
        geometry.print();high.print("inkHigh");low.print("inkLow");
    }
};
} // namespace room::ink
