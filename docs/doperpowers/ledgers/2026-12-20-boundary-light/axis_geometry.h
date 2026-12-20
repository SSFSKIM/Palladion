#pragma once
// Private R15 geometry control: projected W-3d draw 3 versus an unbounded
// ground plane. No other geometry, shading, motion guard or renderer linkage.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <stdexcept>
#include <utility>
#include <vector>

namespace axis {
using Pixel=std::pair<int,int>;
struct Areas {
    double top=0,side=0,end=0,floor=0;
    bool valid=false;
};

namespace detail {
inline void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
struct Point {
    double x,y;
    Point operator-(Point p) const { return {x-p.x,y-p.y}; }
};
using Face=std::array<Point,4>;
using Faces=std::array<Face,3>;
inline double det(Point a,Point b) { return a.x*b.y-a.y*b.x; }

inline Faces project(int frame,int width,int j) {
    constexpr double pi=3.14159265358979323846;
    double theta=(35+1.5*frame+.75*(2.*j/15))*pi/180;
    double c=std::cos(theta),s=std::sin(theta);
    double f=(width*9./32)/std::tan(.5*float(40*pi/180));
    std::array<Point,8> p{};
    for (int i=0;i<8;++i) {
        double x=(i&1 ? 1 : -1)*double(float(.02)),y=(i&2 ? 3 : 0),z=(i&4 ? float(.04) : 0);
        double radial=7.5-(c*x+s*y),vertical=3.2-z;
        double denom=7.5*radial+2*vertical;
        p[i]={width*.5+f*std::sqrt(60.25)*(c*y-s*x)/denom,
              width*9./32+f*(7.5*vertical-2*radial)/denom};
        require(p[i].x>0 && p[i].x<width && p[i].y>0 && p[i].y<width*9./16,
                "axis viewport");
    }
    // The eye remains above, left of and past the end of this convex box.
    Faces faces{Face{p[4],p[5],p[7],p[6]},Face{p[0],p[4],p[6],p[2]},
                Face{p[2],p[6],p[7],p[3]}};
    for (auto& q:faces) {
        if (det(q[1]-q[0],q[2]-q[0])<0) std::reverse(q.begin(),q.end());
        for (int i=0;i<4;++i)
            require(det(q[(i+1)%4]-q[i],q[(i+2)%4]-q[i])>1e-9,"axis degenerate");
    }
    return faces;
}

// Positive x dy orientation. A wall arc contributes just its right-wall
// ordinate difference, plus 1 if it crosses the bottom-right cut.
struct Integral {
    double sum=0,first=5;
    bool wrap=false;
    void wall(Point p,bool start) {
        double s;
        if (p.y==1) s=1-p.x;
        else if (p.x==0) s=2-p.y;
        else if (p.y==0) s=2+p.x;
        else if (p.x==1) {
            s=3+p.y;
            sum+=start ? p.y : -p.y;
        } else return;
        require(std::abs(s-first)>1e-11,"axis wall tie");
        if (s<first) { first=s; wrap=start; }
    }
    void add(Point a,Point b) {
        sum+=.5*(a.x+b.x)*(b.y-a.y);
        wall(a,true);
        wall(b,false);
    }
    double area() const { return sum+(wrap ? 1 : 0); }
};
using Cuts=std::map<Pixel,std::array<Integral,3>>;

inline void split(Point a,Point b,int face,Cuts& cuts,int& pieces) {
    auto away=[](double x){ return std::abs(x-std::round(x))>1e-10; };
    require(away(a.x) && away(a.y) && away(b.x) && away(b.y),"axis vertex tie");
    std::vector<std::pair<double,Point>> path{{0,a},{1,b}};
    auto cross=[&](double u,double v,bool vertical) {
        for (int k=int(std::ceil(std::min(u,v)));k<std::max(u,v);++k) {
            double t=(k-u)/(v-u);
            Point p{a.x+t*(b.x-a.x),a.y+t*(b.y-a.y)};
            require(away(vertical ? p.y : p.x),"axis corner tie");
            (vertical ? p.x : p.y)=k;
            path.emplace_back(t,p);
        }
    };
    cross(a.x,b.x,true);
    cross(a.y,b.y,false);
    std::sort(path.begin(),path.end(),[](const auto& l,const auto& r){return l.first<r.first;});
    for (std::size_t i=1;i<path.size();++i) {
        Point p=path[i-1].second,q=path[i].second;
        Point o{std::floor((p.x+q.x)*.5),std::floor((p.y+q.y)*.5)};
        cuts[{int(o.x),int(o.y)}][face].add(p-o,q-o);
        ++pieces;
    }
}

inline bool inside(const Face& f,Point p) {
    for (int i=0;i<4;++i)
        if (det(f[(i+1)%4]-f[i],p-f[i])<0) return false;
    return true;
}
inline Areas regions(double top,double side,double end) {
    double floor=1-top-side-end;
    for (double x:{top,side,end,floor})
        if (!(x>=-1e-9 && x<=1+1e-9)) return {};
    auto clean=[](double x){return std::clamp(x,0.,1.);};
    return {clean(top),clean(side),clean(end),clean(floor),true};
}
} // namespace detail

struct Frame {
    std::map<Pixel,std::array<Areas,8>> cells;
    int pieces=0,sites=0,uncut=0;
    Frame(int frame,int width) {
        detail::require(frame>=50 && frame<=52 && (width==320 || width==1920),"axis scope");
        std::array<detail::Faces,8> poses;
        std::array<detail::Cuts,8> cut;
        for (int j=0;j<8;++j) {
            poses[j]=detail::project(frame,width,j);
            for (int i=0;i<3;++i) {
                const auto& q=poses[j][i];
                for (int k=0;k<4;++k)
                    detail::split(q[k],q[(k+1)%4],i,cut[j],pieces);
            }
            sites+=int(cut[j].size());
            for (const auto& item:cut[j]) cells.try_emplace(item.first);
        }
        for (auto& [pixel,state]:cells) for (int j=0;j<8;++j) {
            auto it=cut[j].find(pixel);
            if (it!=cut[j].end()) {
                // A face with no piece here cannot cover this entire pixel:
                // the three visible face interiors are pairwise disjoint.
                const auto& a=it->second;
                state[j]=detail::regions(a[0].area(),a[1].area(),a[2].area());
            } else {
                // No boundary on this pose: the connected cell is constant.
                detail::Point p{pixel.first+.5,pixel.second+.5};
                const auto& q=poses[j];
                state[j]=detail::regions(detail::inside(q[0],p),detail::inside(q[1],p),
                                         detail::inside(q[2],p));
                ++uncut;
            }
        }
    }
};

// Control only. These values come from separate world-plane inequalities,
// not the projected edges. An outer-contour-only mask loses the end/top split.
inline void check() {
    Frame g(51,320);
    const auto& witness=g.cells.at({109,174});
    constexpr double top[]{.85823819,.86415631,.81144785,.70586906,
                            .54816705,.35003388,.17124859,.05486555};
    double m=0,e=0;
    for (int j=0;j<8;++j) {
        const auto& a=witness[j];
        detail::require(a.valid && std::abs(a.top-top[j])<1e-7 &&
                        std::abs(a.floor-(j ? 0 : .01204446))<1e-7,"axis witness");
        m+=a.top*(j ? 2 : 1)/15;
        e+=a.end*(j ? 2 : 1)/15;
    }
    detail::require(std::abs(m-.52465432)<1e-7 && std::abs(e-.06435104)<1e-7,
                    "axis face split");
    detail::require(g.sites>0 && g.uncut>0 && g.pieces>g.sites &&
                    g.sites+g.uncut==8*int(g.cells.size()),"axis counts");
    // Decline a polygon edge passing exactly through a grid corner:
    // it must not silently choose an arbitrary wrap or drop a touched pixel.
    bool refused=false;
    try {
        detail::Cuts cuts;
        int n=0;
        detail::split({2.5,2.5},{3.5,3.5},0,cuts,n);
    } catch (const std::runtime_error&) { refused=true; }
    detail::require(refused,"axis corner guard");
}
} // namespace axis
