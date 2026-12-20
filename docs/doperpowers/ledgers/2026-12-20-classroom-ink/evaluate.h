#pragma once
namespace room::ink {
constexpr int normals=2,styles=4;
inline Ink style(int k){return {bool(k&1),k<2?1.:.5};}
inline void label(int axis,int k){
    auto ink=style(k);
    cout<<" normal="<<2-axis<<","<<1+axis<<" sense="<<(ink.reverse?"gt":"le")
        <<" opacity="<<ink.opacity;
}
struct Basis {
    CutBill geometry;
    LightBill whole;
    array<Meter,styles> work{};
};
struct Work {
    picks::Bill ids;
    RayBill rays;
    LightBill samples;
    Oracle audit;
    array<Basis,normals> axis{};
    long checked=0,differences=0;
    void print(long sites)const{
        check(ids.matched==4*sites&&checked==32*sites&&samples.calls==checked&&rays.rays==checked&&
              audit.geometry.poses==16&&audit.checked==2*normals*8*sites,"shared crop accounting");
        cout<<"inkShared sites="<<sites<<" checked="<<checked<<" idDiff="<<differences
            <<" streamBytes="<<sizeof(Runs)<<" auditBundleBytes="<<sizeof(Stream)<<'\n';
        ids.print();rays.print("pointGeometry");samples.print("point4");audit.print();
        long partial=0,slivers=0,boundaries=0;
        for(int d=0;d<normals;++d){
            auto& g=axis[d];
            check(g.geometry.discovery.geometry.pixels==8*sites&&g.geometry.op.whole==g.whole.calls,
                  "visibility count");
            cout<<"inkNormal normal="<<2-d<<","<<1+d<<'\n';
            g.geometry.print();g.whole.print("independent");
            for(int k=0;k<styles;++k){
                auto& m=g.work[k];
                cout<<"inkCase";label(d,k);cout<<'\n';
                m.print(sites);
                partial+=m.partial;slivers+=m.slivers;boundaries+=m.expectedRuns-sites;
            }
        }
        cout<<"inkCensus records="<<sites*normals*styles*8<<" partial="<<partial
            <<" visibleFallback="<<slivers<<" boundaries="<<boundaries<<'\n';
    }
};
using Crop=array<array<vector<Result>,styles>,normals>;

inline Crop evaluate(const World& w,const md::Window& win,int f,Work& bill){
    const size_t n=win.sites.size();
    auto picks=bill.ids.solve(w,Camera(f),win.sites);
    check(picks.size()==n,"opening query count");
    array<array<vector<Stream>,styles>,normals> streams;
    for(auto& group:streams)for(auto& active:group)active.resize(n);
    for(int j=0;j<8;++j){
        auto node=timing::node(timing::Mid,j);
        Camera c(f+double(node.ticks)/timing::length);
        auto bins=win.project(w,c,bill.audit.geometry);
        vector<array<Light,4>> lanes(n);
        for(size_t i=0;i<n;++i)for(int s=0;s<4;++s){
            auto ray=md::rayAt(c,win.sites[i],md::lanes[s]);
            auto h=nearest(w,c,ray,bill.rays);
            auto other=md::projected(bins[i],md::lanes[s]);
            ++bill.checked;bill.differences+=h.face!=other.face;
            check(md::target(w,h.face)==md::target(w,other.face),"point target disagreement");
            lanes[i][s]=radiance(w,c,h.face,ray,bill.samples);
        }
        for(int d=0;d<normals;++d){
            auto& g=bill.axis[d];
            vector<md::Line> lines;
            for(auto p:win.sites)lines.push_back(plane(p,d,j));
            auto cuts=g.geometry.solve(w,c,win.sites,lines);
            check(cuts.size()==n,"cut population changed");
            for(size_t i=0;i<n;++i){
                Pixel p=win.sites[i];
                auto edge=lines[i];auto& cut=cuts[i];
                auto ref=bill.audit.solve(w,c,p,bins[i],edge);
                bill.audit.compare(ref.in.faces,cut.in);
                bill.audit.compare(ref.out.faces,cut.out);
                Light whole;
                for(auto& part:cut.whole){
                    V ray=md::rayAt(c,p,part.center);
                    whole.add(radiance(w,c,part.face,ray,g.whole),part.mass);
                }
                for(int k=0;k<styles;++k)
                    streams[d][k][i].step(j,w,c,p,bins[i],edge,style(k),cut,ref,lanes[i],whole,g.work[k]);
            }
        }
    }
    Crop crop;
    for(int d=0;d<normals;++d)for(int k=0;k<styles;++k){
        auto& result=crop[d][k];result.reserve(n);
        for(auto& stream:streams[d][k])result.push_back(stream.finish(bill.axis[d].work[k]));
    }
    return crop;
}
} // namespace room::ink
