#pragma once
#include "temporal.h"
namespace sweep {
struct Counts {
    long tests=0,lights=0,whole=0,unresolved=0;
};
struct Detector {
    const Grid& g;
    Counts cost;
    struct Node {
        P lo{1e10,1e10},hi{-1e10,-1e10};
        int child[4]{};
        void add(P p) {
            lo={std::min(lo.x,p.x),std::min(lo.y,p.y)};
            hi={std::max(hi.x,p.x),std::max(hi.y,p.y)};
        }
    };
    std::vector<Node> tree;
    int roots[H][W]{};
    int build(int i,int j,int n) {
        Node z;
        ++cost.tests;
        if (n==1) {
            // Positive z: slopes of interpolated normals stay in the
            // convex hull of vertex slopes, even across the diagonal.
            for (int k=0;k<4;k++) {
                auto v=g.vertex(i+k%2,j+k/2);
                z.add({v.x/v.z,v.y/v.z});
            }
        } else for (int k=0;k<4;k++) {
            int q=build(i+k%2*(n/2),j+k/2*(n/2),n/2);
            z.child[k]=q;
            z.add(tree[q].lo);z.add(tree[q].hi);
        }
        tree.push_back(z);
        return int(tree.size()-1);
    }
    explicit Detector(const Grid& mesh):g(mesh) {
        require(g.subdiv==32,"trial hierarchy");
        for (int j=0;j<H;j++) for (int i=0;i<W;i++) roots[j][i]=build(i*g.subdiv,j*g.subdiv,g.subdiv);
        std::cout<<"tree nodes="<<tree.size()<<" payload="<<tree.size()*sizeof(Node)<<"\n";
    }
    Film predict(int f,int x,int y,double rate,bool collapse) {
        const auto& s=g.s;
        Film result{};
        auto search=[&](auto&& self,int q,double u,double v,double h,double a,double b,int depth)->void {
            ++cost.tests;
            if (std::min(s.wall(a),s.wall(b))>=u+h) return;
            auto& z=tree[q];
            P c=s.slope(s.centre(a)),d=s.slope(s.centre(b));
            double space=norm(z.hi-z.lo), time=collapse?0:norm(c-d);
            auto gap=[](double l,double r,double p,double t) {
                return std::max({0.,l-std::max(p,t),std::min(p,t)-r});
            };
            double dx=gap(z.lo.x,z.hi.x,c.x,d.x),dy=gap(z.lo.y,z.hi.y,c.y,d.y);
            double step=rate*std::sqrt(dx*dx+dy*dy+s.alpha()*s.alpha());
            if (time>step && (time>space || !z.child[3]) && depth<6) {
                self(self,q,u,v,h,a,(a+b)*.5,depth+1);
                self(self,q,u,v,h,(a+b)*.5,b,depth+1);
                return;
            }
            if (space>step && z.child[3]) {
                for (int i=0;i<4;i++) self(self,z.child[i],u+i%2*h*.5,v+i/2*h*.5,h*.5,a,b,depth);
                return;
            }
            if (space>step || time>step) ++cost.unresolved;
            if (h==1 && depth==0) ++cost.whole;
            if (collapse) {
                double cuts[4]={u,u+h};
                int count=2;
                for (double x:{s.wall(a),s.wall(b)})
                    if (x>u && x<u+h) cuts[count++]=x;
                std::sort(cuts,cuts+count);
                constexpr double d=.28867513459481287;
                for (int k=1;k<count;k++) for (double dx:{.5-d,.5+d}) {
                    double x=std::lerp(cuts[k-1],cuts[k],dx);
                    double first=a,last=b;
                    if (s.travel>0) last=std::min(b,(x-s.edge)/s.travel);
                    else if (s.travel<0) first=std::max(a,(x-s.edge)/s.travel);
                    else if (x<s.edge) continue;
                    if (last<=first) continue;
                    double weight=(last-first)*(cuts[k]-cuts[k-1])*h*.5;
                    for (double dy:{.5-d,.5+d}) {
                        result.area+=weight;
                        result.energy+=weight*timeLight(g,{x,v+h*dy},first,last);
                        ++cost.lights;
                    }
                }
                return;
            }
            // Positive Gauss weights in the surviving box, cutting
            // at actual moving wall events, not keeping hidden light.
            double cut[4]={a,b}; int count=2;
            if (s.travel!=0) for (double p:{u,u+h}) {
                double t=(p-s.edge)/s.travel;
                if (t>a && t<b) cut[count++]=t;
            }
            std::sort(cut,cut+count);
            constexpr double t=.28867513459481287;
            for (int k=1;k<count;k++) for (double dt:{.5-t,.5+t}) {
                double instant=std::lerp(cut[k-1],cut[k],dt);
                double left=std::max(u,s.wall(instant));
                if (left>=u+h) continue;
                Light light(s.slope(s.centre(instant)));
                double weight=(cut[k]-cut[k-1])*(u+h-left)*h/4;
                for (double i:{.5-t,.5+t}) for (double j:{.5-t,.5+t}) {
                    auto p=point(g,light,{std::lerp(left,u+h,i),v+j*h});
                    result.area+=weight;
                    result.energy+=weight*(p.diffuse+p.spec);
                    ++cost.lights;
                }
            }
        };
        search(search,roots[y][x],x,y,1,f,f+.5,0);
        return result;
    }
};

void fallback(bool collapse) {
    if (collapse) testKernel();
    Grid g(shots[5],32);
    Plan reject(g);
    require(!reject.accepted,"control must refuse");
    Detector detector(g);
    // Every queried node must bound the physical surface at its own
    // pixel, not a similarly shaped patch near the grid origin.
    for (int j=0;j<=H*g.subdiv;j++) for (int i=0;i<=W*g.subdiv;i++) {
        int x=std::min(i/g.subdiv,W-1), y=std::min(j/g.subdiv,H-1);
        auto z=detector.tree[detector.roots[y][x]];
        V n=g.vertex(i,j);
        require(n.x/n.z>=z.lo.x && n.x/n.z<=z.hi.x &&
                n.y/n.z>=z.lo.y && n.y/n.z<=z.hi.y,"root excludes vertex");
    }
    Errors error[4];
    auto prep=detector.cost.tests;
    Counts total[3]{};
    long peak[3]{};
    double turn=0,control=0;
    // Two fixed columns through the glint; judge temporal errors at
    // fixed pixels. Count the entire shot even outside these columns.
    for (int f=0;f<frames;f++) for (int y=0;y<H;y++) for (int x=0;x<W;x++) {
        Film results[3];
        for (int k=0;k<3;k++) {
            detector.cost={};
            results[k]=detector.predict(f,x,y,std::array<double,3>{4.,2.,1.}[k],collapse);
            auto& c=detector.cost;
            total[k].tests+=c.tests; total[k].lights+=c.lights;
            total[k].whole+=c.whole; total[k].unresolved+=c.unresolved;
            peak[k]=std::max(peak[k],c.lights);
        }
        if (!((x==1 && y==0) || (x==4 && y==1))) continue;
        auto dense=integrate(g,f,x,y,96,true,true);
        double ref=dense.film().code();
        control=std::max(control,std::abs(ref-integrate(g,f,x,y,64,true).film().code()));
        auto base=baseline(g,f,x,y);
        std::cout<<"site "<<f<<" "<<x<<","<<y<<" area="<<dense.area<<" ref="<<ref<<" U8="<<base.code();
        for (auto r:results) {
            std::cout<<" "<<r.code();
            require(std::abs(r.area-dense.area)<1e-5,"coverage error");
        }
        std::cout<<std::endl;
        error[0].add(f,x,y,base.code()-ref);
        for (int k=0;k<3;k++) error[k+1].add(f,x,y,results[k].code()-ref);
        if (f==2 && x==1) {
            turn=std::abs(results[2].code()-ref);
            std::cout<<"witness ref="<<ref<<" U8="<<base.code();
            for (auto a:results) std::cout<<" "<<a.code();
            std::cout<<std::endl;
            require(turn<5,"bent highlight still missed");
        }
    }
    std::cout<<"build="<<prep<<" convergence="<<control<<"\n";
    error[0].show("U8");
    for (int k=0;k<3;k++) {
        auto c=total[k];
        std::cout<<"tests="<<c.tests<<" calls="<<c.lights<<" peak="<<peak[k]<<" wideLeaves="<<c.unresolved
                 <<" full="<<c.whole<<" ";
        error[k+1].show(k==0?"loose":k==1?"mid":"fine");
    }
    require(error[3].sq<error[0].sq && error[3].d2<error[0].d2,"no temporal gain");
    if (collapse) require(total[1].lights<83888/2,"did not save time subdivisions");
}
}
