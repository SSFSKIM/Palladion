#pragma once
// Include globally after 448966de6 axis_base.inc. Only packet() selects.
// Audit sees all M192/R15 rows (including unchanged neighbours), never
// shrinks a mask and does not create any camera or scene sample.
#include <set>
#include "sweep.h"
namespace exclusion {
using axis::Pixel;

class Audit {
    int width,height,stride;
    vector<Pixel> sites;
    vector<unsigned> sums;
    long poses=0,builds=0,queries=0,active=0,visits=0,corners=0,faces=0;
    unsigned at(int x,int y)const{return sums[y*stride+x];}
    void index(vector<Pixel> keys){
        barlight::check(!keys.empty(),"empty exclusion audit");
        sites=std::move(keys);
        ++builds;
        sums.assign((height+1)*stride,0);
        for(auto [x,y]:sites){
            barlight::check(0<=x&&x<width&&0<=y&&y<height,"site off screen");
            ++sums[(y+1)*stride+x+1];
        }
        for(int y=1;y<=height;++y){
            unsigned row=0;
            for(int x=1;x<=width;++x){
                row+=at(x,y);
                sums[y*stride+x]=row+at(x,y-1);
            }
        }
        barlight::check(at(width,height)==sites.size(),"incomplete prefix");
    }
    bool disjoint(const Camera& cam){
        // Fixed-time forward projection of all eight actual box corners,
        // not the candidate's moving inverse plane or packet query.
        long before=faces;
        barlight::check(cam.width==width&&cam.height==height&&cam.poses.size()==13,
                        "wrong audit camera");
        for(int i=0;i<13;++i){
            if(i==0||i==2)continue;
            const auto& pose=cam.poses[i];
            auto visit=[&](auto&& self,int n)->bool{
                ++visits;
                const auto& b=pose.d->boxes.at(n);
                double x0=1e20,x1=-1e20,y0=1e20,y1=-1e20;
                for(int j=0;j<8;++j){
                    ++corners;
                    V q{j&1?b.hi.x:b.lo.x,j&2?b.hi.y:b.lo.y,j&4?b.hi.z:b.lo.z};
                    V v=pose.origin+pose.rot.map(q);
                    double depth=dot(cam.forward,v);
                    barlight::check(depth>.1&&depth<100,"box crosses audit depth domain");
                    double x=width*.5+cam.focal*dot(cam.right,v)/depth;
                    double y=height*.5-cam.focal*dot(cam.up,v)/depth;
                    x0=min(x,x0);x1=max(x,x1);y0=min(y,y0);y1=max(y,y1);
                }
                // Include touching closed squares and round outwards.
                constexpr double pad=1e-8;
                int l=clamp(int(ceil(x0-pad))-1,0,width),r=clamp(int(floor(x1+pad))+1,0,width);
                int t=clamp(int(ceil(y0-pad))-1,0,height),u=clamp(int(floor(y1+pad))+1,0,height);
                if(at(r,u)-at(r,t)==at(l,u)-at(l,t)){
                    faces+=b.end-b.begin;
                    return true;
                }
                // An overlapping leaf is already a failed certificate,
                // even if none of its triangles actually hit.
                return b.right&&self(self,n+1)&&self(self,b.right);
            };
            if(!visit(visit,0))return false;
        }
        return faces-before==993444-2048-12;
    }
public:
    explicit Audit(int w):width(w),height(w*9/16),stride(w+1){}
    static void negative(const Camera& opening){
        Audit test(320);
        test.index({{160,124}});
        barlight::check(!test.disjoint(opening),"projected verifier missed foreground");
    }
    template<class Rows> void check(const Camera& cam,const Rows& rows){
        barlight::check(!rows.empty(),"empty evaluated support");
        if(sites.size()!=rows.size()||!equal(sites.begin(),sites.end(),rows.begin(),
                [](Pixel p,const auto& item){return p==item.first;})){
            vector<Pixel> keys;
            keys.reserve(rows.size());
            for(const auto& item:rows)keys.push_back(item.first);
            index(std::move(keys));
        }
        ++poses;
        queries+=long(rows.size());
        for(const auto& [p,entry]:rows){
            active+=entry.active;
            // Check the real finite square, not the inscribed-disk guard.
            for(int i=0;i<4;++i){
                V ray=cam.ray(p.first+(i&1),p.second+(i>>1));
                double t=-cam.eye.z/ray.z;
                V q=cam.eye+ray*t;
                barlight::check(t>.1&&t<100&&abs(q.x)<6&&abs(q.y)<6,"unsupported floor");
            }
        }
        barlight::check(disjoint(cam),"foreign swept-leaf contact on an evaluated square");
    }
    void print()const{
        cout<<"projectionAudit poses="<<poses<<" grids="<<builds<<" sitePoses="<<queries
            <<" activePoses="<<active<<" floorRays="<<queries*4<<" boxes="<<visits
            <<" corners="<<corners<<" coveredFaces="<<faces<<" leafContacts=0"
            <<" indexBytes="<<sums.capacity()*sizeof(unsigned)+sites.capacity()*sizeof(Pixel)<<'\n';
    }
};

inline set<Pixel> packet(const World& world,int width,int frame,const axis::Frame& g){
    // b56ec138a packet arm: group discovered cells only, identical tight
    // hull within each aligned 8x8 tile. Never let adjacent audits enlarge it.
    vector<Pixel> sites;
    sites.reserve(g.cells.size());
    for(const auto& entry:g.cells)sites.push_back(entry.first);
    Camera first(world,width,frame),last(world,width,frame+.5);
    sweep::Gate gate(first,last);
    sweep::Bill bill;
    set<Pixel> pass;
    struct Item {int tile,index;};
    vector<Item> order;
    order.reserve(sites.size());
    for(int i=0;i<int(sites.size());++i){
        auto [x,y]=sites[i];
        order.push_back({(y/8)*((width+7)/8)+x/8,i});
    }
    sort(order.begin(),order.end(),[](Item a,Item b){return a.tile<b.tile;});
    for(size_t i=0;i<order.size();){
        int x0=width,y0=first.height,x1=0,y1=0;
        size_t end=i;
        while(end<order.size()&&order[end].tile==order[i].tile){
            auto [x,y]=sites[order[end++].index];
            x0=min(x0,x);y0=min(y0,y);x1=max(x1,x+1);y1=max(y1,y+1);
        }
        bool ok=gate.clear(x0,y0,x1,y1,bill);
        for(;i<end;++i)if(ok){
            auto p=sites[order[i].index];
            barlight::check(barlight::valid(g.cells.at(p)),"invalid admitted areas");
            pass.insert(p);
        }
    }
    constexpr int expected[2][3]={{264,269,262},{6436,6491,6449}};
    barlight::check(frame>=50&&frame<=52&&(width==320||width==1920)&&
        int(pass.size())==expected[width==1920][frame-50],"packet drift");
    auto bytes=(sites.capacity()+pass.size())*sizeof(Pixel)+order.capacity()*sizeof(Item)+
               gate.bytes()+(first.poses.capacity()+last.poses.capacity())*sizeof(Pose);
    cout<<"packet width="<<width<<" frame="<<frame<<" pass="<<pass.size()
        <<" reject="<<sites.size()-pass.size()<<" payloadExcludingSetNodes="<<bytes;
    bill.print();
    if(width==320&&frame==51)Audit::negative(first);
    return pass;
}
} // namespace exclusion
