// Private temporal control. The include is the unchanged 448966de6
// boundary-light study.cpp up to (but not including) its main.
#include "axis_base.inc"
#include "flux.h"
#include "controls.h"
#include "measure.h"

namespace tempo {
void reference(const World& world,int width,int frame,Rows& rows) {
    // No new density: same M192 poses, triangle clips and lighting rule.
    barlight::OracleCost cost;
    for (int j=0;j<192;++j) {
        Camera cam(world,width,frame+.5*(j+.5)/192);
        barlight::Reference ref(cam,cost);
        for (auto& [p,r]:rows) {
            auto q=ref.pixel(p,cost);
            r.truth=r.truth+q.high*(1./192);
            r.goal+=Mass{q.fraction[barlight::Top]/192,q.fraction[barlight::Ground]/192};
        }
    }
    for (auto& entry:rows) entry.second.truth=barlight::code(entry.second.truth);
    cost.print("M192Audit");
}

void study(const World& world,int width) {
    using barlight::check;
    std::vector<axis::Frame> frames;
    for (int f=50;f<=52;++f) frames.emplace_back(f,width);
    Metrics all,inner,adjacent;
    Rows previous;
    for (int t=0;t<3;++t) {
        int frame=t+50;
        const auto& g=frames[t];
        Rows rows;
        barlight::Guard guard(world,width,frame);
        for (const auto& [pixel,c]:g.cells) {
            if (!guard.accepts(pixel)) continue;
            check(barlight::valid(c),"invalid admitted cut");
            Row& r=rows[pixel];
            r.active=true;
            bool full=true,split=false;
            for (int j=0;j<8;++j) {
                double w=barlight::weight(j);
                r.mass[One]+=Mass{c[j].top*w,c[j].floor*w};
                full&=c[j].floor<=barlight::eps;
                split|=c[j].top>barlight::eps && c[j].side+c[j].end>barlight::eps;
            }
            r.internal=full&&split;
        }

        // Replay only the original 64 projected vertices for this diagnostic.
        // No between-pose projection. Accumulate only to already admitted cells.
        Poses poses;
        for (int j=0;j<8;++j) poses[j]=axis::detail::project(frame,width,j);
        Work fine,coarse;
        integrate(poses,true,rows,fine);
        integrate(poses,false,rows,coarse);
        check(fine.edges==64 && coarse.edges==64,"shared edge count");
        std::array<Decisions,Count> policy{};
        for (auto& entry:rows) {
            Row& r=entry.second;
            Mass m=r.mass[One];
            r.mass[Single]=policy[Single].apply(m+r.coarse.gaps+r.coarse.tail,m);
            r.mass[Held]=policy[Held].apply(m+r.refined.gaps,m);
            r.mass[Sweep]=policy[Sweep].apply(m+r.refined.gaps+r.refined.tail,m);
        }
        // Separate neighbour-only samples for adjacent-union scoring.
        for (int k:{t-1,t+1}) if (k>=0 && k<3) {
            for (const auto& entry:frames[k].cells) {
                Pixel p=entry.first;
                if (!g.cells.count(p) && guard.accepts(p)) rows.try_emplace(p);
            }
        }
        barlight::Tracer trace;
        barlight::LaneBill original,neighbors;
        std::vector<Camera> cameras;
        for (int j=0;j<8;++j) cameras.emplace_back(world,width,frame+j/15.);
        V dark=shade(world.draws[2].m,{-1,0,0},{-1,0,0}).total();
        int lights=0;
        for (auto& [p,r]:rows) {
            // Original 32-lane control. Only unchanged neighbours use this
            // as the reported value of a non-fixed arm.
            V fixed{};
            for (int j=0;j<8;++j) {
                auto lanes=trace.get(cameras[j],p,true,false,r.active?original:neighbors);
                double w=barlight::weight(j);
                fixed=fixed+lanes.fixed*w;
                r.mass[Lane]+=Mass{lanes.hits[barlight::Top]*.25*w,
                                   lanes.hits[barlight::Ground]*.25*w};
            }
            r.rgb.fill(barlight::code(fixed));
            if (!r.active) continue;
            V top{},floorLight{};
            if (r.mass[One].top>barlight::eps) {
                top=barlight::Reconstruction::centre(cameras[4],p,barlight::Top);
                ++lights;
            }
            if (r.mass[One].ground>barlight::eps) {
                floorLight=barlight::Reconstruction::centre(cameras[4],p,barlight::Ground);
                ++lights;
            }
            for (int i=One;i<Count;++i) {
                auto m=r.mass[i];
                r.rgb[i]=barlight::code(dark*(1-m.top-m.ground)+top*m.top+floorLight*m.ground);
            }
        }
        std::cout<<"frame="<<frame<<" width="<<width<<" union="<<g.cells.size()
                 <<" active="<<original.queries/32<<" oneShades="<<lights<<" sharedDark=1\n";
        original.print("fixedAudit");
        neighbors.print("neighborAudit");
        fine.print("refined");coarse.print("coarse");
        for (int i=Single;i<Count;++i) policy[i].print(names[i]);
        reference(world,width,frame,rows);
        if (width==1920 && frame==52) witness(rows,694,996);
        if (width==1920 && frame==51) {
            witness(rows,652,1048);
            witness(rows,651,1053);
        }
        if (width==320 && frame==51) witness(rows,109,174);
        Metrics local;
        for (const auto& [p,r]:rows) {
            if (r.active) {
                local.add(p,r);all.add(p,r);
                if (r.internal) inner.add(p,r);
            }
            auto prev=previous.find(p);
            if (prev!=previous.end() && (r.active || prev->second.active))
                adjacent.add(p,r,&prev->second);
        }
        local.print("frameActive");
        previous=std::move(rows);
    }
    pin(all,adjacent,width);
    std::cout<<"summary width="<<width<<"\n";
    all.print("all");
    inner.print("internalOnly");
    adjacent.print("adjacent");
}
} // namespace tempo

int main() try {
    std::cout<<std::setprecision(10);
    tempo::controls();
    axis::check();
    const World world;
    for (int w:{320,1920}) tempo::study(world,w);
    std::cout<<"PASS sweep controls; compare errors, declines and work\n";
} catch(const std::exception& e) {
    std::cerr<<"FAIL sweep: "<<e.what()<<"\n";
    return 1;
}
