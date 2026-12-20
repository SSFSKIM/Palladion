// Standalone W-3d opaque-owner discriminator. See README.md for pin and scope.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <initializer_list>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "geometry.h"
#include "clock.h"
#include "check.h"

struct Exposure {
    double four=0, area=0;
    void add(Foot f, double w) {
        four+=f.four()*w;
        area+=f.area*w;
    }
};

struct Pixel {
    int address=0;
    std::array<Exposure,Count> value{};
    // Sphere ownership only. The actual picking pass is not reconstructed.
    int opening=0;
    bool boundary() const {
        constexpr double tol=1e-10;
        double ref=value[M192].area;
        if (ref>tol && ref<1-tol) return true;
        for (auto v:value)
            if (std::abs(v.area-ref)>tol || std::abs(v.four-ref)>tol) return true;
        return false;
    }
};

struct Frame {
    int width,height;
    std::vector<int> table;
    std::vector<Pixel> touched;
    std::int64_t poses=0,arcs=0,boxes=0;
    explicit Frame(int scale):width(320*scale),height(180*scale),table(width*height,-1) {}
    Pixel& at(int address) {
        int& idx=table.at(address);
        if (idx<0) {
            idx=int(touched.size());
            touched.push_back(Pixel{address});
        }
        return touched[idx];
    }
    const Pixel& get(int address) const {
        static const Pixel blank{};
        int i=table.at(address);
        return i<0 ? blank : touched[i];
    }
    void integrate(const Shape& mesh,int frame) {
        // Cost saving only in this comparator: one opening for both schedules,
        // and reweight a given pose directly rather than rasterizing it twice.
        auto take=[&](double u, int j, std::initializer_list<Rule> rules) {
            if (u==0) insist(j==0 && poses==0,"opening must be first and unique");
            Eye eye(frame,u,width/320);
            auto path=mesh.contour(eye);
            ++poses;
            arcs+=int(path.size());
            raster(path,width,height,[&](int x,int y,Foot f) {
                ++boxes;
                Pixel& dst=at(y*width+x);
                if (u==0) dst.opening=f.mask;
                for (Rule rule:rules) dst.value[rule].add(f,weight(rule,j));
            });
        };
        take(0,0,{U8,U8C,R15,R15C});
        for (int j=1;j<8;++j) {
            take(timeAt(U8,j),j,{U8,U8C});
            take(timeAt(R15,j),j,{R15,R15C});
        }
        for (auto r:{Mid8,M96,M192})
            for (int j=0;j<steps(r);++j) take(timeAt(r,j),j,{r});
        insist(poses==311,"wrong pose count");
    }
};

struct Error {
    double ss=0,bias=0,peak=0;
    int site=-1,n=0;
    void add(double e,int address) {
        ++n;
        ss+=e*e;
        bias+=e;
        if (std::abs(e)>peak) {peak=std::abs(e);site=address;}
    }
    void log(const char* label,int w) const {
        if (!n) return;
        std::cout<<" "<<label<<"="<<std::sqrt(ss/n)<<"/"<<bias/n<<"/"<<peak;
        if (site>=0) std::cout<<"@"<<site%w<<","<<site/w;
    }
};

struct Stats {
    Error total,time,space,laneTime,jump;
    int miss=0,falseFull=0,worse=0,better=0;
};

void report(const Frame& now, const Frame* prev, int frame) {
    std::array<Stats,Count> stats{};
    auto diff=[](const Pixel& p,int rule) { return p.value[rule].four-p.value[M192].area; };
    for (const Pixel& p:now.touched) {
        if (!p.boundary()) continue;
        double truth=p.value[M192].area;
        for (int r=0;r<Count;++r) {
            auto& a=stats[r];
            auto z=p.value[r];
            a.total.add(diff(p,r),p.address);
            a.time.add(z.area-truth,p.address);
            a.space.add(z.four-z.area,p.address);
            a.laneTime.add(z.four-p.value[M192].four,p.address);
            a.miss+=z.four<1e-10 && truth>1e-10;
            a.falseFull+=z.four>1-1e-10 && truth<1-1e-10;
            double gap=std::abs(diff(p,r))-std::abs(diff(p,U8));
            a.worse+=gap>1e-10;
            a.better+=gap< -1e-10;
        }
    }
    if (prev) {
        auto transition=[&](int i) {
            const auto& a=prev->get(i);
            const auto& b=now.get(i);
            if (!a.boundary() && !b.boundary()) return;
            for (int r=0;r<Count;++r)
                stats[r].jump.add(diff(b,r)-diff(a,r),i);
        };
        for (const auto& p:now.touched) transition(p.address);
        for (const auto& p:prev->touched)
            if (now.table[p.address]<0) transition(p.address);
    }
    int w=now.width;
    insist(stats[U8].total.n>0,"no silhouette");
    std::cout<<"frame="<<frame<<" width="<<w<<" evalPoses="<<now.poses
             <<" contourEdges="<<now.arcs<<" boxVisits="<<now.boxes
             <<" boundary="<<stats[U8].total.n<<" pair="<<stats[U8].jump.n<<'\n';
    for (int r=0;r<Count;++r) {
        const auto& a=stats[r];
        std::cout<<names[r];
        a.total.log("total",w);
        a.time.log("time",w);
        a.space.log("space",w);
        a.laneTime.log("laneTime",w);
        a.jump.log("jump",w);
        std::cout<<" empty="<<a.miss<<" filled="<<a.falseFull
                 <<" better="<<a.better<<" worse="<<a.worse<<'\n';
    }
    auto site=[&](int addr) {
        if (addr<0) return;
        const Pixel& px=now.get(addr);
        std::cout<<"site="<<addr%w<<","<<addr/w<<" openingMask="<<px.opening;
        for (int r=0;r<Count;++r)
            std::cout<<" "<<names[r]<<"="<<px.value[r].four<<"/"<<px.value[r].area;
        std::cout<<'\n';
    };
    site(stats[U8].total.site);
    site(stats[U8].time.site);
    site(stats[R15].total.site);
    if (frame==17 && w==1920) {
        int addr=728*w+932;
        site(addr);
        const auto& z=now.get(addr).value;
        insist(z[U8].four==0 && std::abs(z[R15].four-1./15)<1e-12,"entry witness");
        insist(z[M192].area>.055 && z[M192].area<.080,"dense entry area");
        insist(z[M192].four>.054 && z[M192].four<.081,"dense entry rays");
    }
}

int main(int argc,char** argv) try {
    std::cout<<std::setprecision(10);
    Shape mesh;
    if (argc==2 && std::string(argv[1])=="check") {
        check(mesh);
        return 0;
    }
    if (argc!=4) {
        std::cerr<<"usage: silhouette check | silhouette WIDTH FIRST COUNT\n";
        return 2;
    }
    int width=std::stoi(argv[1]),first=std::stoi(argv[2]),n=std::stoi(argv[3]);
    insist((width==320 || width==1920) && first>=0 && first<120 && n>0 && n<=120-first,"outside W-3d");
    Frame prev(width/320);
    for (int j=0;j<n;++j) {
        Frame now(width/320);
        now.integrate(mesh,first+j);
        report(now,j ? &prev : nullptr,first+j);
        prev=std::move(now);
    }
} catch (const std::exception& e) {
    std::cerr<<"silhouette: "<<e.what()<<'\n';
    return 1;
}
