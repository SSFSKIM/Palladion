#pragma once
// Expects the original axis_geometry.h. No access to lights, triangles,
// cameras between poses or the reference. All coordinates are in pixels.
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <utility>

namespace tempo {
using Point=axis::detail::Point;
struct Work {
    long edges=0,patches=0,triangles=0,rows=0,clips=0,updates=0,used=0;
    void print(const char* name) const {
        std::cout<<name<<" edges="<<edges<<" patches="<<patches<<" triangles="<<triangles
                 <<" rows="<<rows<<" clips="<<clips<<" updates="<<updates<<" used="<<used<<"\n";
    }
};

struct Vertex { double x,y,t; };
struct Poly {
    std::array<Vertex,12> v;
    int n=0;
    void add(Vertex p) {
        axis::detail::require(n<int(v.size()),"sweep clip capacity");
        v[n++]=p;
    }
    // Parameter t comes along for the clip. A single visible diagonal can
    // have either winding, so do NOT take absolute area or discard back faces.
    template<class D> void clip(const Poly& src,D dist) {
        n=0;
        if (!src.n) return;
        Vertex a=src.v[src.n-1];
        double da=dist(a);
        for (int i=0;i<src.n;++i) {
            Vertex b=src.v[i];
            double db=dist(b);
            if ((da<0)!=(db<0)) {
                double r=da/(da-db);
                add({a.x+r*(b.x-a.x),a.y+r*(b.y-a.y),a.t+r*(b.t-a.t)});
            }
            if (db>=0) add(b);
            a=b;da=db;
        }
    }
    double moment(double offset) const {
        if (n<3) return 0;
        Vertex o=v[0];
        double m=0;
        for (int i=2;i<n;++i) {
            Vertex p=v[i-1],q=v[i];
            double area=.5*((p.x-o.x)*(q.y-o.y)-(p.y-o.y)*(q.x-o.x));
            m+=area*(offset-(o.t+p.t+q.t)/3);
        }
        return m;
    }
};
template<class Emit>
void triangle(Vertex a,Vertex b,Vertex c,double offset,Work& w,Emit& emit) {
    ++w.triangles;
    Poly tri,tmp,row,cell;
    tri.add(a);tri.add(b);tri.add(c);
    int first=int(std::floor(std::min({a.y,b.y,c.y})));
    int last=int(std::ceil(std::max({a.y,b.y,c.y})));
    for (int y=first;y<last;++y) {
        ++w.rows;
        tmp.clip(tri,[&](Vertex p){return p.y-y;});
        row.clip(tmp,[&](Vertex p){return y+1-p.y;});
        if (row.n<3) continue;
        double l=row.v[0].x,r=l;
        for (int i=1;i<row.n;++i) {
            l=std::min(l,row.v[i].x); r=std::max(r,row.v[i].x);
        }
        for (int x=int(std::floor(l));x<int(std::ceil(r));++x) {
            ++w.clips;
            tmp.clip(row,[&](Vertex p){return p.x-x;});
            cell.clip(tmp,[&](Vertex p){return x+1-p.x;});
            double m=cell.moment(offset);
            if (m!=0) { ++w.updates; emit(x,y,m); }
        }
    }
}
inline Point mix(Point a,Point b,double t) {
    if (t==0) return a;
    if (t==1) return b;
    return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t};
}
// a->b at t=0 moves to c->d at t=1. Positive motion outwards
// increases coverage. Subdivision bounds the bilinear twist term.
template<class Emit>
void ribbon(Point a,Point b,Point c,Point d,bool tail,bool fine,Work& w,Emit& emit) {
    ++w.edges;
    Point twist=(d-b)-(c-a);
    int n=fine ? std::max(1,int(std::ceil(64*std::hypot(twist.x,twist.y)))) : 1;
    double offset=tail ? 1 : .5;
    for (int k=0;k<n;++k) {
        ++w.patches;
        Point p=mix(a,b,double(k)/n),q=mix(a,b,double(k+1)/n);
        Point r=mix(c,d,double(k)/n),s=mix(c,d,double(k+1)/n);
        Vertex A{p.x,p.y,0},B{q.x,q.y,0},C{r.x,r.y,1},D{s.x,s.y,1};
        triangle(A,C,D,offset,w,emit);
        triangle(A,D,B,offset,w,emit);
    }
}

struct Mass {
    double top=0,ground=0;
    Mass& operator+=(Mass b) {top+=b.top;ground+=b.ground;return *this;}
};
inline Mass operator+(Mass a,Mass b) {return a+=b;}
struct Changes {
    Mass gaps,tail;
};
struct Label { int top=0,ground=0; };
using Poses=std::array<axis::detail::Faces,8>;

// Form unique edges, including the top/side and top/end creases. Use a
// canonical direction so both incident regions get the same diagonal.
// The end/side crease cancels since these two shades are identical.
template<class Rows>
void integrate(const Poses& poses,bool fine,Rows& rows,Work& w) {
    for (int j=0;j<8;++j) {
        bool tail=j==7;
        std::map<std::array<double,8>,Label> edges;
        for (int i=0;i<3;++i) {
            const auto& face=poses[j][i];
            auto end=[&](int k) {
                return tail ? mix(poses[6][i][k],face[k],1.5) : poses[j+1][i][k];
            };
            for (int k=0;k<4;++k) {
                int l=(k+1)%4;
                Point a=face[k],b=face[l],c=end(k),d=end(l);
                int sign=1;
                if (a.x>b.x || (a.x==b.x && a.y>b.y)) {
                    std::swap(a,b);std::swap(c,d);sign=-1;
                }
                auto& v=edges[{a.x,a.y,b.x,b.y,c.x,c.y,d.x,d.y}];
                if (i==0) v.top+=sign;
                v.ground-=sign;
            }
        }
        axis::detail::require(edges.size()==9,"edge correspondence");
        for (const auto& [p,label]:edges) {
            if (!label.top && !label.ground) continue;
            auto accumulate=[&](int x,int y,double flux) {
                auto at=rows.find({x,y});
                if (at==rows.end() || !at->second.active) return;
                ++w.used;
                Changes& changes=fine ? at->second.refined : at->second.coarse;
                double signedMass=(tail ? 1. : 2.)/15*flux;
                (tail ? changes.tail : changes.gaps)+=Mass{signedMass*label.top,signedMass*label.ground};
            };
            ribbon({p[0],p[1]},{p[2],p[3]},{p[4],p[5]},{p[6],p[7]},tail,fine,w,accumulate);
        }
    }
}
} // namespace tempo
