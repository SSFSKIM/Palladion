// Private W-3d probe. Compare sparse discovery and local integration to geometry.h.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "geometry.h"
#include "clock.h"
#include "check.h"

struct Cell {
    double integral=0,first=5;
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
            integral+=start ? v.y : -v.y;
        } else return;
        insist(s!=first,"wall tie");
        if (s<first) { first=s; wrap=start; }
    }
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
            c.integral+=.5*(p.x+q.x)*(q.y-p.y);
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

#include "boundary_check.h"

int main() try {
    controls();
    Shape mesh;
    GridNormals normals;
    std::cout<<std::setprecision(10);
    for (int first:{16,30,50}) for (int i=0;i<3;++i)
        compareFrame(mesh,normals,first==16 ? 1920 : 320,first+i);
    std::cout<<"boundary controls passed\n";
} catch (const std::exception& e) {
    std::cerr<<"boundary: "<<e.what()<<'\n';
    return 1;
}
