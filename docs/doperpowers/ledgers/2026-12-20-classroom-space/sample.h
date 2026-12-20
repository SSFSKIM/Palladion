#pragma once
// Private CPU measurement for NovaZeeke's Japanese Classroom (CC BY 3.0).
namespace room::space {
namespace md=room::motion_detail;
using std::array;
using std::cout;
using std::vector;
enum Strategy { Fixed,Net,Strategies };
inline constexpr const char* names[]{"R15","R15net"};
using Rows=vector<md::Row>;

struct Cost {
    RayBill rays;
    LightBill shades;
    ResponseBill response;
    ExactBill exact;
    long checked=0,idChanges=0,targetChanges=0,opening=0;
    double gap=0;
    void observe(const World& w,Hit direct,Hit other){
        ++checked;
        idChanges+=direct.face!=other.face;
        targetChanges+=md::target(w,direct.face)!=md::target(w,other.face);
        gap=std::max(gap,std::abs(direct.depth-other.depth));
    }
    void print(int k,long sites)const{
        check(checked==32*sites&&rays.rays==checked&&shades.calls==checked&&opening==4*sites,
              "wrong space budget");
        check(!targetChanges,"BVH and projected target disagree");
        check(response.pixels==sites&&exact.pixels==sites&&response.updates==exact.updates&&
              response.updates==shades.updates,"inconsistent response population");
        cout<<"cost "<<names[k]<<" sites="<<sites<<" poses=8 opening="<<opening
            <<" checked="<<checked<<" idDifferences="<<idChanges<<" targetDifferences="<<targetChanges
            <<" depthGap="<<gap<<'\n';
        rays.print(names[k]);shades.print(names[k]);response.print(names[k]);exact.print(names[k]);
    }
};

struct Work {
    md::Work control,area;
    array<Cost,Strategies> cost{};
    void print(long sites)const{
        check(control.directDisagree==0&&control.geometry.poses==400&&
              control.geometry.laneChecks==32*sites&&area.geometry.poses==16,
              "lost U8/dense/area controls");
        cout<<"previousControl\n";control.print();
        cout<<"sharedR15Area\n";area.geometry.print();area.light[md::Area8].print("sameClockReference");
        for(int k=0;k<Strategies;++k)cost[k].print(k,sites);
    }
};

struct Exposure {
    // 'Eight' and 'Area8' here mean sampled R15 and clipped R15.
    // Freeze old U8 eligibility BEFORE replacing either value.
    array<Rows,Strategies> rows;
    vector<bool> selected;
    void evaluate(const World& w,const md::Window& window,const Frame& frame,Work& bill){
        Rows control=md::frame(w,window,frame,bill.control);
        const auto n=control.size();
        selected.reserve(n);
        for(auto& r:control){
            selected.push_back(r.observed());
            r.val[md::Eight]={};r.val[md::Area8]={};
        }
        rows[Fixed]=std::move(control);
        rows[Net]=rows[Fixed];
        array<vector<Response>,Strategies> response;
        for(auto& a:response)a.resize(n);
        for(int j=0;j<8;++j){
            auto node=timing::node(timing::Anchored,j);
            double weight=double(node.numerator)/node.denominator;
            Camera camera(frame.f+double(node.ticks)/timing::length);
            auto bins=window.project(w,camera,bill.area.geometry);
            for(size_t i=0;i<n;++i){
                Pixel p=window.sites[i];
                Light unused;
                auto coverage=md::integrate(w,camera,p,bins[i],false,unused,bill.area);
                if(coverage.target>md::eps)md::support(frame,p);
                rows[Fixed][i].val[md::Area8].l.add(coverage,weight);
                array<Hit,4> opening{};
                for(int k=0;k<Strategies;++k){
                    const auto& table=k==Fixed?fixed:pattern;
                    auto& cost=bill.cost[k];
                    Light four;
                    for(int s=0;s<4;++s){
                        auto point=table[j][s];
                        V ray=md::rayAt(camera,p,point);
                        Hit h=nearest(w,camera,ray,cost.rays);
                        cost.observe(w,h,md::projected(bins[i],point));
                        if(!j){
                            if(k==Fixed)opening[s]=h;
                            else check(h.face==opening[s].face&&h.depth==opening[s].depth,
                                       "ordered opening hit changed");
                            ++cost.opening;
                        }
                        if(md::target(w,h.face))md::support(frame,p);
                        response[k][i].add(w,camera,h.face,ray,weight*.25);
                        four.add(radiance(w,camera,h.face,ray,cost.shades),.25);
                    }
                    rows[k][i].val[md::Eight].l.add(four,weight);
                }
            }
        }
        for(size_t i=0;i<n;++i){
            auto& common=rows[Fixed][i].val[md::Area8];
            common.finish(w,bill.area.light[md::Area8]);
            rows[Net][i].val[md::Area8]=common;
            for(int k=0;k<Strategies;++k){
                auto& cost=bill.cost[k];
                auto& sample=rows[k][i].val[md::Eight];
                sample.finish(w,cost.shades);
                response[k][i].verify(w,sample.l,60,cost.response);
                cost.exact.add(w,sample.l);
            }
        }
    }
};
} // namespace room::space
