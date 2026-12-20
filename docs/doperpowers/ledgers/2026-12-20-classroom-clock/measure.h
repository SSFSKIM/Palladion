#pragma once
namespace room::timing {
namespace md=room::motion_detail;
using std::array;
using std::vector;
using std::cout;
using std::max;
using Rows=vector<md::Row>;
struct Bills {
    RayBill camera,pick;
    LightBill samples;
    ResponseBill response;
    md::Work audit;
    long firstChanged=0;
    void print(int k,long sites)const{
        check(camera.rays==sites*32&&pick.rays==(k==Mid?4*sites:0),"clock ray count");
        check(samples.calls==camera.rays&&response.pixels==sites,"clock lighting count");
        cout<<"cost clock="<<names[k]<<" sites="<<sites<<" shadedPoses=8"
            <<" extraOpening="<<(k==Mid)<<" firstFaceVsOpen="<<firstChanged<<'\n';
        camera.print("candidate");pick.print("idOnly");
        samples.print(names[k]);response.print(names[k]);
        if(k!=Left){
            audit.geometry.print();
            audit.light[md::Area8].print("sameClockReference");
            check(audit.geometry.laneChecks==sites*32&&audit.directDisagree==0,
                  "sampled eraser disagrees with independent projection");
        }
    }
};

struct Exposure {
    array<Rows,Count> rows;
    // All four opening face/depth values, not one arbitrarily chosen
    // lane or a temporally averaged ID. No shader call for ID-only work.
    using Ids=array<Hit,4>;
    vector<Ids> ids;
    static void match(Hit a,Hit b){
        check(a.face==b.face&&a.depth==b.depth,"opening visibility changed");
    }
    void evaluate(const World& w,const md::Window& window,const Frame& f,
                  md::Work& baseline,array<Bills,Count>& costs){
        // Exact previous dense and U8 study. Replay U8 as a standalone
        // strategy for the independent per-hit material audit. Do not
        // count this reference run as part of any estimator.
        const auto control=md::frame(w,window,f,baseline);
        ids.resize(window.sites.size());
        for(int k=0;k<Count;++k){
            Bills& work=costs[k];
            auto& result=rows[k];
            result=control;
            vector<Response> responses(result.size());
            for(auto& r:result){
                r.val[md::Eight]={};
                if(k!=Left)r.val[md::Area8]={};
            }
            if(k==Mid){
                Camera open(f.f);
                for(size_t i=0;i<result.size();++i)for(int s=0;s<4;++s){
                    auto ray=md::rayAt(open,window.sites[i],md::lanes[s]);
                    match(nearest(w,open,ray,work.pick),ids[i][s]);
                }
            }
            for(int j=0;j<8;++j){
                auto t=node(k,j);
                double weight=double(t.numerator)/t.denominator;
                Camera c(f.f+double(t.ticks)/length);
                vector<vector<md::Sheet>> bins;
                if(k!=Left)bins=window.project(w,c,work.audit.geometry);
                for(size_t i=0;i<result.size();++i){
                    Pixel p=window.sites[i];
                    Light four;
                    for(int s=0;s<4;++s){
                        auto point=md::lanes[s];
                        V ray=md::rayAt(c,p,point);
                        Hit h=nearest(w,c,ray,work.camera);
                        if(j==0){
                            if(k==Left)ids[i][s]=h;
                            if(k==Anchored)match(h,ids[i][s]);
                            work.firstChanged+=h.face!=ids[i][s].face;
                        }
                        if(md::target(w,h.face))md::support(f,p);
                        responses[i].add(w,c,h.face,ray,weight*.25);
                        four.add(radiance(w,c,h.face,ray,work.samples),.25);
                        if(k==Left)continue;
                        auto ref=md::projected(bins[i],point);
                        auto& a=work.audit.geometry;
                        ++a.laneChecks;
                        a.disagree+=ref.face!=h.face;
                        work.audit.directDisagree+=md::target(w,ref.face)!=md::target(w,h.face);
                        a.depthGap=max(a.depthGap,std::abs(h.depth-ref.depth));
                    }
                    auto& r=result[i];
                    r.val[md::Eight].l.add(four,weight);
                    if(k!=Left){
                        Light unused;
                        auto exact=md::integrate(w,c,p,bins[i],false,unused,work.audit);
                        if(exact.target>md::eps)md::support(f,p);
                        r.val[md::Area8].l.add(exact,weight);
                    }
                }
            }
            for(size_t i=0;i<result.size();++i){
                auto& r=result[i];
                auto& value=r.val[md::Eight];
                value.finish(w,work.samples);
                responses[i].verify(w,value.l,k==Anchored?60:32,work.response);
                if(k==Left){
                    const auto& old=control[i][md::Eight];
                    check(peak(old.base-value.base)==0&&peak(old.edit-value.edit)==0&&
                          old.l.target==value.l.target,"U8 replay changed");
                }else r.val[md::Area8].finish(w,work.audit.light[md::Area8]);
            }
        }
    }
};
} // namespace room::timing
