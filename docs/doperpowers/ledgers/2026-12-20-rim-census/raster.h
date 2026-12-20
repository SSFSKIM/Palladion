#pragma once
#include <bit>
// Unchanged 3ad07d043 geometry.h lines 118-200, evaluation only.
namespace curved {
constexpr std::array<XY,4> positions{{{.375,.125},{.875,.375},{.125,.625},{.625,.875}}};
struct Foot {
    double area=0;
    int mask=0;
    double four() const {return std::popcount(unsigned(mask))*.25;}
};

// Average clamp(x,0,1) on the linear edge piece with endpoint x offsets a,b.
double ramp(double a, double b) {
    if (a>b) std::swap(a,b);
    if (a>=1) return 1;
    if (b<=0) return 0;
    if (a>=0 && b<=1) return (a+b)*.5;
    double lo=std::max(a,0.),hi=std::min(b,1.);
    return ((hi-lo)*(hi+lo)*.5+std::max(b-1,0.))/(b-a);
}

// Green's theorem: area in a unit square is the oriented integral of
// clamp(x-x0,0,1) dy on its row. Use a difference array for full prefixes.
// Independently accumulate four horizontal winding tests on the same edges.
template<class Emit>
void raster(const std::vector<XY>& poly, int width, int height, Emit emit) {
    int l=width,r=0,t=height,b=0;
    for (auto p:poly) {
        insist(p.x>0 && p.x<width && p.y>0 && p.y<height,"outside diagnostic viewport");
        l=std::min(l,int(std::floor(p.x))); r=std::max(r,int(std::ceil(p.x)));
        t=std::min(t,int(std::floor(p.y))); b=std::max(b,int(std::ceil(p.y)));
    }
    struct Cell {double sum=0,local=0;std::array<int,4> wind{};};
    int stride=r-l+1;
    std::vector<Cell> cells(stride*(b-t));
    auto at=[&](int x,int y)->Cell& {return cells[(y-t)*stride+(x-l)];};
    double polygonArea=0;
    XY a=poly.back();
    for (XY z:poly) {
        polygonArea+=.5*det(a-poly.front(),z-poly.front());
        XY low=a,high=z;
        a=z;
        int sign=1;
        if (low.y==high.y) continue;
        if (low.y>high.y) {std::swap(low,high); sign=-1;}
        auto edge=[&](double y) {
            return std::clamp(low.x+(high.x-low.x)*((y-low.y)/(high.y-low.y)),
                              double(l),double(r));
        };
        for (int y=int(std::floor(low.y)); y<int(std::ceil(high.y)); ++y) {
            double top=std::max(double(y),low.y),bottom=std::min(y+1.,high.y);
            double x0=edge(top),x1=edge(bottom),h=sign*(bottom-top);
            int full=int(std::floor(std::min(x0,x1)));
            at(l,y).sum+=h;
            at(full,y).sum-=h;
            for (int x=full;x<int(std::ceil(std::max(x0,x1)));++x)
                at(x,y).local+=h*ramp(x0-x,x1-x);
            for (int s=0;s<4;++s) {
                double sample=y+positions[s].y;
                if (sample<top || sample>=bottom) continue;
                int end=int(std::ceil(edge(sample)-positions[s].x));
                at(l,y).wind[s]+=sign;
                at(end,y).wind[s]-=sign;
            }
        }
    }
    double total=0;
    for (int y=t;y<b;++y) {
        double prefix=0;
        std::array<int,4> count{};
        for (int x=l;x<r;++x) {
            auto& cell=at(x,y);
            prefix+=cell.sum;
            double area=prefix+cell.local;
            insist(area>=-1e-9 && area<=1+1e-9,"area escaped pixel");
            Foot f{std::clamp(area,0.,1.),0};
            for (int s=0;s<4;++s) {
                count[s]+=cell.wind[s];
                insist(count[s]==0 || count[s]==1,"bad winding");
                f.mask|=count[s]<<s;
            }
            total+=f.area;
            emit(x,y,f);
        }
    }
    insist(std::abs(total-polygonArea)<1e-7,"area not conserved");
}
} // namespace curved
