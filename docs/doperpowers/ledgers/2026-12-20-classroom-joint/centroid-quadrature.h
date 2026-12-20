#pragma once
// Independent CPU diagnostic, not part of the signed All solver.
// Partition visibility pieces into positive constant-T triangles before
// evaluating any nonlinear shade. All centers and weights stay frozen.
namespace room::centroid {
namespace bd=boundary;
namespace bt=beam_trial;
namespace md=motion_detail;
namespace ql=quality;
using std::array;
using std::cout;
using std::vector;
using P=md::P;
using W=bd::integral_detail::Wide;
using Point=bd::integral_detail::V<W>;
using Poly=vector<Point>;
using bd::integral_detail::det;
inline Point wide(P v){return {v.x,v.y};}
inline P narrow(Point v){return {double(v.x),double(v.y)};}

struct TriangleQ {
    P a,b,c;
    double area; // includes transmission
};
struct Region {
    vector<TriangleQ> triangles;
    long double area=0,x=0,y=0;
};
struct Tile {Poly ring;W level;};
struct Partition {
    long splits=0,triangles=0,negative=0,flat=0;
    size_t maxTiles=0,maxTriangles=0;
    double worstLoss=0,massL1=0,firstL1=0,maxRatio=0;

    // Keep both closed half polygons; shared boundaries have zero area.
    // The remainder of a fan is visited only on its inside branch.
    Poly split(Poly& inside,Point u,Point v){
        ++splits;
        Poly out,keep;
        Point a=inside.back();
        W da=det(v-u,a-u);
        for(Point b:inside){
            W db=det(v-u,b-u);
            if((da<0&&db>0)||(da>0&&db<0)){
                Point hit=a+(b-a)*(da/(da-db));
                out.push_back(hit);keep.push_back(hit);
            }
            if(db<=0)out.push_back(b);
            if(db>=0)keep.push_back(b);
            da=db;a=b;
        }
        inside.swap(keep);
        return out;
    }

    using Regions=std::map<int,Region>;
    Regions build(const bd::Pieces& pieces,const bd::Edges& edges,double z){
        check(z>0&&std::isfinite(z),"missing reference normalization");
        Regions regions;
        W lost=0;
        size_t count=0;
        for(const auto& piece:pieces){
            Poly p;
            for(P v:piece.polygon)p.push_back(wide(v));
            vector<Tile> tiles;
            tiles.push_back({std::move(p),edges.empty()?W(1):W(0)});
            for(const auto& e:edges){
                Point a=wide(e.a),b=wide(e.b),o{};
                W t=e.weight,d=det(a,b);
                if(d==0||t==0)continue;
                if(d<0){std::swap(a,b);t=-t;}
                vector<Tile> next;
                auto add=[&](Poly&& poly,W level){
                    if(poly.size()<3)return;
                    // Coincident cuts generate collinear rings; do not
                    // propagate those exponentially down later fans.
                    bool area=false;
                    for(size_t k=2;k<poly.size();++k)
                        area|=det(poly[k-1]-poly[0],poly[k]-poly[0])!=0;
                    if(!area){++flat;return;}
                    check(next.size()<16384,"reference tile limit");
                    next.push_back({std::move(poly),level});
                };
                for(auto& cell:tiles){
                    auto& r=cell.ring;
                    for(auto [u,v]:{std::pair{o,a},std::pair{a,b},std::pair{b,o}}){
                        add(split(r,u,v),cell.level);
                        if(r.size()<3)break;
                    }
                    add(std::move(r),cell.level+t);
                }
                tiles.swap(next);
                maxTiles=std::max(maxTiles,tiles.size());
            }
            for(auto& tile:tiles){
                if(tile.level==0)continue;
                const auto& r=tile.ring;
                for(size_t k=2;k<r.size();++k){
                    Point a=r[0],b=r[k-1],c=r[k];
                    W twice=det(b-a,c-a);
                    W m=twice*tile.level/2;
                    if(m==0)continue;
                    if(twice<0||tile.level<0){
                        ++negative;lost+=m<0?-m:m;continue;
                    }
                    auto& f=regions[piece.face];
                    f.area+=static_cast<long double>(m);
                    f.x+=static_cast<long double>(m*(a.x+b.x+c.x)/3);
                    f.y+=static_cast<long double>(m*(a.y+b.y+c.y)/3);
                    check(double(m)>0&&std::isfinite(double(m)),"lost positive quadrature triangle");
                    f.triangles.push_back({narrow(a),narrow(b),narrow(c),double(m)});
                    ++triangles;++count;
                }
            }
        }
        maxTriangles=std::max(maxTriangles,count);
        worstLoss=std::max(worstLoss,double(lost/z));
        check(worstLoss<1e-12,"negative quadrature support");
        return regions;
    }
    void print()const{
        cout<<"centroidSupport splits="<<splits<<" flat="<<flat<<" triangles="<<triangles
            <<" maxTiles="<<maxTiles<<" maxTriangles="<<maxTriangles
            <<" negative="<<negative<<" relativeRemoved="<<worstLoss
            <<" normalizedMassL1="<<massL1<<" normalizedFirstL1="<<firstL1
            <<" maxOwnerRelative="<<maxRatio<<'\n';
    }
};

enum Rule {Q2,Q5,Tensor,Fine,Rules};
// Triangle averages. Two symmetric positive rules and an independent
// product Gauss-Legendre on the Duffy square, plus a four-child Q5.
template<class F> inline void sample(const TriangleQ& t,F emit){
    auto symmetric=[&](Rule rule,P a,P b,P c,double scale){
        auto orbit=[&](double x,double weight){
            double y=(1-x)/2;
            emit(rule,a*x+(b+c)*y,weight*scale);
            emit(rule,b*x+(a+c)*y,weight*scale);
            emit(rule,c*x+(a+b)*y,weight*scale);
        };
        if(rule==Q2){orbit(2./3,1./3);return;}
        emit(rule,(a+b+c)*(1./3),.225*scale);
        orbit(.059715871789770,.132394152788506);
        orbit(.797426985353087,.125939180544827);
    };
    P a=t.a,b=t.b,c=t.c;
    symmetric(Q2,a,b,c,1);
    symmetric(Q5,a,b,c,1);
    constexpr double node[]={.06943184420297371,.33000947820757187,
                              .6699905217924281,.9305681557970262};
    constexpr double wt[]={.17392742256872692,.32607257743127307,
                            .32607257743127307,.17392742256872692};
    for(int i=0;i<4;++i)for(int j=0;j<4;++j){
        double u=node[i],v=node[j];
        emit(Tensor,a*u+(b*v+c*(1-v))*(1-u),2*(1-u)*wt[i]*wt[j]);
    }
    P ab=(a+b)*.5,ac=(a+c)*.5,bc=(b+c)*.5;
    symmetric(Fine,a,ab,ac,.25);
    symmetric(Fine,ab,b,bc,.25);
    symmetric(Fine,ac,bc,c,.25);
    symmetric(Fine,ab,bc,ac,.25);
}

inline void controls(){
    // The counterwound wedge removes half the y>=x triangle's
    // triangle's transmission. Reversing a jump or omitting a radial
    // wall breaks these moments. The two triangles of the unit square
    // have E[x^2]=1/2 and 1/6, respectively.
    bd::Pieces square{{0,{{0,0},{1,0},{1,1},{0,1}}}};
    bd::Edges e{{{1,0},{1,1},1},{{1,1},{0,1},1},{{0,1},{1,1},.5}};
    Partition b;
    auto r=b.build(square,e,.75);
    auto& region=r.at(0);
    check(std::abs(region.area-.75L)<1e-14L&&std::abs(region.x-5.L/12)<1e-14L&&
          std::abs(region.y-1.L/3)<1e-14L,"wedge support");
    array<V,Rules> test{};
    for(auto t:region.triangles)sample(t,[&](Rule k,P p,double w){
        test[k]+=V{1,p.x+p.y,p.x*p.x}*(w*t.area);
    });
    for(auto x:test)check(peak(x-V{.75,.75,7./24})<1e-13,"quadrature moments");
    // Distinct fixture, not an authored roughness or measured result.
    // Vary view across one pixel at a deliberately narrow GGX peak.
    Camera c(59.5);
    const auto& rig=lighting::rig();
    Pixel p{960,400};
    auto eye=[&](P u){return -normalize(md::rayAt(c,p,u));};
    V n=normalize(eye({.5,.5})+rig.sun);
    illumination_detail::Material metal(Mesh{"foil","ChairStainlessBSDF",{.7,.55,.4}});
    metal.rough=.04;
    auto glint=[&](P u){
        return illumination_detail::shade(metal,n,eye(u),rig.sun,rig.energy,rig.env);
    };
    array<V,Rules> mean{};
    auto full=b.build(square,{},1);
    for(auto t:full.at(0).triangles)sample(t,[&](Rule k,P u,double w){
        mean[k]+=glint(u)*(w*t.area);
    });
    V center=glint({.5,.5});
    double gap=peak(mean[Fine]-center),spread=peak(mean[Fine]-mean[Tensor]);
    check(gap>1e-4*peak(center)&&spread<.001*gap,"lost narrow GGX sensitivity");
    cout<<"centroidControls moments=1 narrowRelative="<<gap/peak(center)
        <<" tensorVsFineRelative="<<spread/peak(center)<<'\n';
}
} // namespace room::centroid
