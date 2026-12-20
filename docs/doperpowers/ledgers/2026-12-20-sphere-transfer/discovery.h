#pragma once
// 91ac35e04 geometry.h:5-116, boundary.cpp:19-149 with Cell/Cells
// extended to first moments. Generator definitions supplied by world.h.
#include <map>
#include <set>
namespace curved {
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

struct Cell {
    double integral=0,first=5,xMoment=0,yMoment=0;
    bool wrap=false;
    void endpoint(XY v,bool start) {
        // Traverse the wall from (1,1) towards (0,1), then up, right and down.
        // Integral of x dy from the cut is zero except on the right side.
        double s=0;
        if (v.y==1) s=1-v.x;
        else if (v.x==0) s=2-v.y;
        else if (v.y==0) s=2+v.x;
        else if (v.x==1) {
            s=3+v.y;
            double sign=start ? 1 : -1;
            integral+=sign*v.y;
            xMoment+=sign*.5*v.y;
            yMoment+=sign*.5*v.y*v.y;
        } else return;
        insist(s!=first,"wall tie");
        if (s<first) { first=s; wrap=start; }
    }
    double mx() const { return xMoment+(wrap ? .5 : 0); }
    double my() const { return yMoment+(wrap ? .5 : 0); }
    double area() const { return integral+(wrap ? 1 : 0); }
};

struct Cells {
    std::map<std::pair<int,int>,Cell> data;
    int pieces=0;
    void split(XY a,XY b) {
        // Reject vertices on walls and near-corner crossings in this diagnostic.
        auto away=[](double x) { return std::abs(x-std::round(x))>1e-10; };
        insist(away(a.x) && away(a.y) && away(b.x) && away(b.y),"vertex tie");
        std::vector<std::pair<double,XY>> cuts{{0,a},{1,b}};
        auto crossLines=[&](double u,double v,bool x) {
            for (int k=int(std::ceil(std::min(u,v)));k<std::max(u,v);++k) {
                double t=(k-u)/(v-u);
                XY p=a+(b-a)*t;
                insist(away(x ? p.y : p.x),"corner tie");
                (x ? p.x : p.y)=k;
                cuts.emplace_back(t,p);
            }
        };
        crossLines(a.x,b.x,true);
        crossLines(a.y,b.y,false);
        std::sort(cuts.begin(),cuts.end(),[](auto& p,auto& q){return p.first<q.first;});
        for (size_t k=1;k<cuts.size();++k) {
            XY p=cuts[k-1].second,q=cuts[k].second;
            XY o{std::floor((p.x+q.x)*.5),std::floor((p.y+q.y)*.5)};
            auto& c=data[{int(o.x),int(o.y)}];
            p=p-o; q=q-o;
            double h=q.y-p.y;
            c.integral+=.5*(p.x+q.x)*h;
            c.xMoment+=h*(p.x*p.x+p.x*q.x+q.x*q.x)/6;
            c.yMoment+=h*(2*p.x*p.y+p.x*q.y+q.x*p.y+2*q.x*q.y)/6;
            c.endpoint(p,true);
            c.endpoint(q,false);
            ++pieces;
        }
    }
};

// The two unrounded triangles of each latitude-longitude quad are coplanar.
// Only faces near the ideal sign transition need actual narrowed vertex tests.
struct GridNormals {
    static constexpr double step=kPi/48;
    double c=std::cos(step/2),plane=.3*c*c;
    std::array<XY,96> az{};
    std::array<XY,48> lat{};
    GridNormals() {
        for (int i=0;i<96;++i) {
            double a=(i+.5)*step;
            az[i]={std::cos(a),std::sin(a)};
        }
        for (int j=0;j<48;++j) {
            double a=(j+.5)*step-kPi/2;
            lat[j]={std::cos(a),c*std::sin(a)};
        }
    }
};

using Edges=std::map<std::pair<int,int>,int>; // unordered endpoints -> signed incidence
std::vector<std::pair<int,int>> discover(const Shape& mesh,const Eye& eye,
                                          const GridNormals& g,int& signs,int& tests) {
    V3 v=eye.centre*(-1);
    auto id=[](int i,int j) { // first occurrence in welded generator order
        if (j==0) return 0;
        if (j==48) return 4513;
        return 1+(j-1)*96+i%96;
    };
    Edges incidence;
    auto add=[&](int a,int b) {
        if (a!=b) incidence[std::minmax(a,b)]+=a<b ? 1 : -1;
    };
    auto uncertain=[&](int a,int b,int c) {
        if (a==b || b==c || a==c) return;
        auto p=[&](int k) { return eye.project(eye.centre+mesh.vertices.at(k)); };
        ++tests;
        if (det(p(b)-p(a),p(c)-p(a))<0) { add(a,c); add(c,b); add(b,a); }
    };
    std::array<int,96> cut{};
    for (int i=0;i<96;++i) {
        double radial=v.x*g.az[i].x+v.y*g.az[i].y;
        auto first=[&](double level) {
            int l=0,r=48;
            while (l<r) {
                int j=(l+r)/2;
                ++signs;
                double value=radial*g.lat[j].x+v.z*g.lat[j].y-g.plane;
                if (value<level) l=j+1;
                else r=j;
            }
            return l;
        };
        int j=first(-.002),k=first(.002);
        insist(j>0 && k<48 && j<=k && k-j<=1,"ambiguous latitude band");
        cut[i]=k;
        // Reverse orientation of the front patch, as in Shape::contour.
        add(id(i+1,k),id(i,k));
        if (j!=k) {
            uncertain(id(i,j),id(i+1,j),id(i+1,k));
            uncertain(id(i,j),id(i+1,k),id(i,k));
        }
    }
    // Adjacent column interiors cancel. Emit just their difference.
    for (int i=0;i<96;++i) {
        int l=cut[(i+95)%96],r=cut[i];
        for (int j=std::min(l,r);j<std::max(l,r);++j) {
            int a=id(i,j),b=id(i,j+1);
            if (r>l) std::swap(a,b);
            add(a,b);
        }
    }
    std::vector<std::pair<int,int>> result;
    for (auto [key,n]:incidence) {
        insist(std::abs(n)<=1,"edge multiplicity");
        if (n) result.emplace_back(n>0 ? key.first : key.second,n>0 ? key.second : key.first);
    }
    return result;
}
} // namespace curved
