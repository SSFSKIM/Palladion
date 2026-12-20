#pragma once
// Frozen before the comparison (580aaa8a:406); independent of depth, target or edit.
namespace room::ink {
namespace md=room::motion_detail;
using std::array;
using std::vector;
using std::cout;
constexpr V pigment{.125,.75,.9375};
inline Set crop(){
    Set s;
    for(int x=944;x<992;++x)for(int y=496;y<520;++y)s.emplace(x,y);
    return s;
}
inline md::Line plane(Pixel p,int axis,int j){
    constexpr int offset[]{1,1,58,155,287,155,58,1};
    int a=2-axis,b=1+axis;
    return {-double(a),-double(b),offset[j]/32.-a*(p.first-962)-b*(p.second-500)};
}
inline double coverage(double t){
    if(t<=0)return 0;
    if(t>=3)return 1;
    auto sq=[](double a){return a>0?a*a:0.;};
    return (sq(t)-sq(t-1)-sq(t-2))*.25;
}
struct Ink {
    bool reverse=false;
    double opacity=1;
    bool covers(md::Line l,md::P p)const{return (l.at(p)>=0)!=reverse;}
    unsigned mask(md::Line l)const{
        unsigned bits=0;
        for(int s=0;s<4;++s)if(covers(l,md::lanes[s]))bits|=1u<<s;
        return bits;
    }
    double fraction(md::Line l)const{
        double a=coverage(l.b);
        return reverse?1-a:a;
    }
    State record(md::Line l)const{return state(pigment,opacity,fraction(l),mask(l));}
};
inline void planeControls(){
    Ink forward{},back{true,1};
    auto edge=plane({962,500},0,0);
    check(coverage(edge.b)==1./4096&&forward.mask(edge)==0&&back.mask(edge)==15&&
          back.record(edge).a==4095./4096,"lost analytic fallback sliver");
    edge.b=.875;
    check(forward.mask(edge)==5&&back.mask(edge)==10,"tie must go to forward ink");
    edge.b=1.25;
    auto a=forward.record(edge);
    edge.x=-1;edge.y=-2;
    auto b=forward.record(edge);
    check(a.a==.375&&b.a==.375&&peak(a.o-b.o)==0&&!(a==b),"lane-alpha equality control");
    for(int axis=0;axis<2;++axis){
        Pixel p{962,500};
        auto s=[&](int j){return forward.record(plane(p,axis,j));};
        check(s(0)==s(1)&&s(1)==s(7)&&s(2)==s(6)&&!(s(1)==s(2))&&
              !(s(2)==s(3))&&s(3)==s(4)&&s(4)==s(5),"A B C B A fixture");
    }
}
} // namespace room::ink
