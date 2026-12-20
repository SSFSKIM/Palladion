#pragma once
// The include is extracted verbatim from the pinned W-3d generator. No engine linkage.
#include "geometry.inc"

void insist(bool ok, const char* msg) {
    if (!ok) throw std::runtime_error(msg);
}
struct XY {
    double x,y;
    XY operator+(XY v) const {return {x+v.x,y+v.y};}
    XY operator-(XY v) const {return {x-v.x,y-v.y};}
    XY operator*(double k) const {return {x*k,y*k};}
};
double det(XY a,XY b) {return a.x*b.y-a.y*b.x;}

struct Eye {
    V3 centre, forward, right, up;
    double focal;
    XY origin;

    Eye(int frame, double u, int scale) {
        double t=(frame+.5*u)/60;
        V3 eye=camera_eye(t);
        centre=sphere_centre(t)-eye;
        forward=normalize(kTarget-eye);
        right=normalize(cross(forward,{0,0,1}));
        up=cross(right,forward);
        focal=(90.*scale)/std::tan(.5*float(40*kPi/180));
        origin={160.*scale,90.*scale};
        insist(dot(centre,forward)>.41 && dot(centre,forward)<99.69, "unexpected clipping");
    }
    XY project(V3 p) const {
        double k=focal/dot(p,forward);
        return origin+XY{dot(p,right)*k,-dot(p,up)*k};
    }
    V3 ray(XY point) const {
        XY s=(point-origin)*(1/focal);
        return forward + right*s.x - up*s.y;
    }
};

struct Shape {
    std::vector<V3> vertices;
    std::vector<std::array<int,3>> faces;
    struct Edge {int a,b,left,right;};
    std::vector<Edge> edges;
    Shape() {
        // W-3d opaque mesh draw five, narrowed as in mesh upload. Weld seam and poles.
        Mesh source=sphere({0,0,0},.3,96,48);
        std::map<std::array<float,3>,int> ids;
        std::vector<int> index;
        for (size_t j=0; j<source.positions.size(); j+=3) {
            const auto& p=source.positions;
            std::array<float,3> v{float(p[j]),float(p[j+1]),float(p[j+2])};
            auto [it,fresh]=ids.emplace(v,int(vertices.size()));
            if (fresh) vertices.push_back({v[0],v[1],v[2]});
            index.push_back(it->second);
        }
        std::map<std::pair<int,int>,int> byEdge;
        for (size_t j=0; j<source.indices.size(); j+=3) {
            const auto& q=source.indices;
            std::array<int,3> f{index[q[j]],index[q[j+1]],index[q[j+2]]};
            int face=int(faces.size());
            faces.push_back(f);
            for (int k=0; k<3; ++k) {
                int a=f[k],b=f[(k+1)%3];
                auto [it,fresh]=byEdge.emplace(std::make_pair(std::min(a,b),std::max(a,b)),int(edges.size()));
                if (fresh) edges.push_back({a,b,face,-1});
                else {
                    auto& e=edges[it->second];
                    insist(e.right<0 && e.a==b && e.b==a, "not oriented manifold");
                    e.right=face;
                }
            }
        }
        insist(vertices.size()==4514 && faces.size()==9024 && edges.size()==13536, "wrong W-3d mesh");
        for (auto e:edges) insist(e.right>=0,"open seam");
    }

    // Front faces have negative projected determinant in screen coordinates.
    // Reverse their boundary to integrate with positive winding. Demand a single
    // star-shaped cycle: no hull replacement or unsigned overlapping face sum.
    std::vector<XY> contour(const Eye& eye) const {
        std::vector<XY> p;
        p.reserve(vertices.size());
        for (V3 v:vertices) p.push_back(eye.project(eye.centre+v));
        std::vector<char> front;
        front.reserve(faces.size());
        for (auto f:faces) front.push_back(det(p[f[1]]-p[f[0]],p[f[2]]-p[f[0]])<0);
        std::vector<int> next(vertices.size(),-1);
        int start=-1,count=0;
        for (auto e:edges) if (front[e.left]!=front[e.right]) {
            if (front[e.left]) std::swap(e.a,e.b);
            insist(next[e.a]==-1,"branched silhouette");
            next[e.a]=e.b;
            start=e.a;
            ++count;
        }
        insist(count>=3, "empty silhouette");
        XY o=eye.project(eye.centre);
        std::vector<XY> poly;
        double angle=0;
        for (int a=start;;) {
            int b=next[a];
            insist(b>=0 && int(poly.size())<count,"broken silhouette");
            XY v=p[a]-o,w=p[b]-o;
            insist(det(v,w)>0,"non-star contour");
            angle+=std::atan2(det(v,w),v.x*w.x+v.y*w.y);
            poly.push_back(p[a]);
            a=b;
            if (a==start) break;
        }
        insist(int(poly.size())==count && std::abs(angle-2*kPi)<1e-9, "multiple windings");
        return poly;
    }
};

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
