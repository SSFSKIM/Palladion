// Private spatial follow-up; both shifted estimates use the tested R15 poses and weights.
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

XY shift(int j,bool reverse=false) {
    if (!j) return {0,0};
    auto rank=[](int x) {return (2*x+11)%7-3;}; // balanced residue of 2x+1
    int a=(reverse ? 8-j : j)-4,b=rank(a),c=rank(b);
    return {9.*b/256,9.*c/256};
}
#include "phase_check.h"

enum Variant { Fixed, Balanced, Reverse, Variants };
constexpr std::array<const char*,Variants> label{"R15","balanced","reverse"};
struct Site {
    double truth=0,check96=0,box=0;
    std::array<double,Variants> value{};
    double error(int i) const {return value[i]-truth;}
    bool active() const {
        if (truth>1e-10 && truth<1-1e-10) return true;
        if (std::abs(truth-box)>1e-10 || std::abs(truth-check96)>1e-10) return true;
        for (double x:value) if (std::abs(x-truth)>1e-10) return true;
        return false;
    }
};
struct Grid {
    int width,height;
    std::vector<Site> field;
    explicit Grid(int w):width(w),height(w*9/16),field(w*height) {}
    void integrate(const Shape& mesh,int frame) {
        auto project=[&](int rule,int j) {
            return mesh.contour(Eye(frame,timeAt(rule,j),width/320));
        };
        for (int j=0;j<8;++j) {
            auto poly=project(R15,j);
            double w=weight(R15,j);
            raster(poly,width,height,[&](int x,int y,Foot f){
                auto& p=field[y*width+x];
                p.box+=w*f.area;
                p.value[Fixed]+=w*f.four();
                if (!j) p.value[Balanced]=p.value[Reverse]=p.value[Fixed];
            });
            if (!j) continue;
            for (int i:{Balanced,Reverse}) {
                auto moved=poly;
                auto q=shift(j,i==Reverse);
                for (auto& p:moved) p=p-q;
                raster(moved,width,height,[&](int x,int y,Foot f){
                    // Never compare to area of the shifted pixel.
                    field[y*width+x].value[i]+=w*f.four();
                });
            }
        }
        for (int r:{M96,M192}) for (int j=0;j<steps(r);++j) {
            auto poly=project(r,j);
            raster(poly,width,height,[&](int x,int y,Foot f){
                auto& p=field[y*width+x];
                (r==M96 ? p.check96 : p.truth)+=f.area*weight(r,j);
            });
        }
    }
};

struct Measure {
    double ss=0,worst=0;
    int count=0,pos=-1;
    void add(double e,int p) {
        ++count;
        ss+=e*e;
        if (std::abs(e)>worst) {worst=std::abs(e);pos=p;}
    }
    void print(const char* name,int width) const {
        if (!count) return;
        std::cout<<" "<<name<<"="<<std::sqrt(ss/count)<<"/"<<worst;
        if (pos>=0) std::cout<<"@"<<pos%width<<","<<pos/width;
    }
};
void report(int frame,const Grid& g,const Grid* previous) {
    std::array<Measure,Variants> total{},space{},jump{},regression{};
    std::array<int,Variants> better{},worse{};
    Measure time,ref;
    for (int p=0;p<int(g.field.size());++p) {
        const Site& now=g.field[p];
        bool here=now.active();
        if (previous && (here || previous->field[p].active())) {
            for (int i=0;i<Variants;++i)
                jump[i].add(now.error(i)-previous->field[p].error(i),p);
        }
        if (!here) continue;
        ref.add(now.check96-now.truth,p);
        time.add(now.box-now.truth,p);
        for (int i=0;i<Variants;++i) {
            total[i].add(now.error(i),p);
            space[i].add(now.value[i]-now.box,p);
            double loss=std::abs(now.error(i))-std::abs(now.error(Fixed));
            better[i]+=loss< -1e-10;
            worse[i]+=loss>1e-10;
            regression[i].add(std::max(0.,loss),p);
        }
    }
    int w=g.width;
    insist(time.count>0,"no swept coverage");
    std::cout<<"frame="<<frame<<" width="<<w<<" boundary="<<time.count<<" pair="<<jump[0].count;
    time.print("time",w);
    ref.print("ref",w);
    std::cout<<'\n';
    auto show=[&](int p) {
        if (p<0) return;
        const Site& s=g.field.at(p);
        std::cout<<"site="<<p%w<<","<<p/w<<" M192="<<s.truth<<" M96="<<s.check96<<" area="<<s.box;
        for (int i=0;i<Variants;++i) std::cout<<" "<<label[i]<<"="<<s.value[i];
        std::cout<<'\n';
    };
    for (int i=0;i<Variants;++i) {
        std::cout<<label[i]<<" better="<<better[i]<<" worse="<<worse[i];
        total[i].print("total",w);
        space[i].print("space",w);
        jump[i].print("jump",w);
        regression[i].print("loss",w);
        std::cout<<'\n';
        show(total[i].pos);
        show(regression[i].pos);
    }
    // Independent fixed-site values from the prior run. Never use to select a shift.
    auto control=[&](int x,int y,double a,double b) {
        int p=y*w+x;
        const auto& s=g.field.at(p);
        insist(std::abs(s.truth-a)<1e-8 && std::abs(s.value[Fixed]-b)<1e-8,"base changed");
        show(p);
    };
    if (frame==17 && w==1920) {
        control(830,812,.6301100503,.5);
        control(932,728,.06700833965,1./15);
    }
    if (frame==31 && w==320) control(190,122,.3166119131,.5);
    if (frame==51 && w==320) control(220,124,.3279981129,7./15);
}
int main(int argc,char** argv) try {
    std::cout<<std::setprecision(10);
    Shape mesh;
    if (argc==2 && std::string(argv[1])=="check") {
        phaseChecks(mesh);
        return 0;
    }
    if (argc!=4) {
        std::cerr<<"usage: balanced check | balanced WIDTH FIRST COUNT\n";
        return 2;
    }
    int w=std::stoi(argv[1]),start=std::stoi(argv[2]),n=std::stoi(argv[3]);
    insist((w==320 || w==1920) && start>=0 && start<120 && n>0 && n<=120-start,"outside W-3d");
    Grid prev(w);
    for (int j=0;j<n;++j) {
        Grid now(w);
        now.integrate(mesh,start+j);
        report(start+j,now,j ? &prev : nullptr);
        prev=std::move(now);
    }
} catch (const std::exception& e) {
    std::cerr<<"balanced: "<<e.what()<<'\n';
    return 1;
}
