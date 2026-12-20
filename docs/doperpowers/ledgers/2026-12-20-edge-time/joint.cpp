// Combined CPU control. Original boundary-light study.cpp through line 380.
#include "axis_base.inc"
#include "../2026-12-20-axis-predepth/joint.h"
#include "flux.h"
#include "controls.h"
#include "measure.h"
#include "joint_report.h"

namespace joint {
using Set=std::set<Pixel>;
struct Costs {
    int anchor=0,newTop=0,newGround=0,oracle=0,oldExtra=0,heldMiss=0;
    double maxArea=0;
    tempo::Decisions budget,held;
    barlight::LaneBill fixed,neighbors;
    barlight::OracleCost r15,dense;
    void print() const {
        std::cout<<"light anchor="<<anchor<<" sharedDark=1 extraTop="<<newTop
                 <<" extraFloor="<<newGround<<" extraOnOld="<<oldExtra
                 <<" heldStillMissing="<<heldMiss<<" oracleOnly="<<oracle
                 <<" maxAreaDelta="<<maxArea<<"\n";
        budget.print("budget");held.print("holdOnRefusal");
        fixed.print("fixedAudit");neighbors.print("neighborAudit");
        r15.print("clip8Audit");dense.print("M192Audit");
    }
};

void plan(Entry& r,Costs& c) {
    // Exactly the previous budget policy, including the 1/1024 charge
    // to dark for tiny missing states. Measure the alternatives separately.
    Mass held=r.base+r.refined.gaps;
    r.raw=held+r.refined.tail;
    int before=c.budget.unlit,invalid=c.budget.invalid;
    r.safe=c.budget.apply(r.raw,r.base);
    r.refused=before!=c.budget.unlit;
    r.bad=invalid!=c.budget.invalid;
    r.rescue=r.safe;
    if (r.refused) {
        int missed=c.held.unlit+c.held.invalid;
        r.rescue=c.held.apply(held,r.base);
        c.heldMiss+=missed!=c.held.unlit+c.held.invalid;
    }
    if (r.bad) {r.lit=r.base;return;}
    r.lit.top=std::clamp(r.raw.top,0.,1.);
    r.lit.ground=std::clamp(r.raw.ground,0.,1.-r.lit.top);
    if (r.base.top<=eps) r.missing+=r.lit.top;
    if (r.base.ground<=eps) r.missing+=r.lit.ground;
    check(r.refused==(r.missing>1./1024),"missing policy mismatch");
}

// No missing surface gets extrapolated through a different stack.
// The arena has only two potentially lit materials and a common dark term.
V resolve(Mass m,V top,V floorLight,V dark) {
    return barlight::code(dark*(1-m.top-m.ground)+top*m.top+floorLight*m.ground);
}
void shadeArms(const Camera& anchor,Pixel p,Entry& r,V dark,Costs& c) {
    auto get=[&](bool top,double original,double paid) {
        if (original>eps) ++c.anchor;
        else if (paid>eps) {
            ++(top ? c.newTop : c.newGround);
            c.oldExtra+=r.legacy;
        } else return V{};
        return barlight::Reconstruction::centre(anchor,p,top?barlight::Top:barlight::Ground);
    };
    V top=get(true,r.base.top,r.lit.top);
    V floorLight=get(false,r.base.ground,r.lit.ground);
    // Never leak newly evaluated light into unchanged-budget arms.
    V a=r.base.top>eps ? top : V{};
    V b=r.base.ground>eps ? floorLight : V{};
    r.rgb[One]=resolve(r.base,a,b,dark);
    r.rgb[Budget]=resolve(r.safe,a,b,dark);
    r.rgb[Rescue]=resolve(r.rescue,a,b,dark);
    r.rgb[Lit]=resolve(r.lit,top,floorLight,dark);
}

void compare(const World& world,int width,int f,const axis::Frame& geometry,Rows& rows,Costs& c) {
    exclusion::Audit audit(width);
    barlight::Tracer trace;
    V dark=shade(world.draws[2].m,{-1,0,0},{-1,0,0}).total();
    std::vector<Camera> cams;
    for (int j=0;j<8;++j) cams.emplace_back(world,width,f+j/15.);
    for (auto& [p,r]:rows) {
        V lanes{};
        for (int j=0;j<8;++j) {
            auto k=trace.get(cams[j],p,true,false,r.active ? c.fixed : c.neighbors);
            lanes=lanes+k.fixed*barlight::weight(j);
        }
        r.rgb.fill(barlight::code(lanes));
        if (r.active) shadeArms(cams[4],p,r,dark,c);
    }
    // Reference work begins only after all candidate choices and colours
    // are fixed. Adjacency-only records keep fixed in all candidate arms.
    for (int j=0;j<8;++j) {
        audit.check(cams[j],rows);
        barlight::Reference ref(cams[j],c.r15);
        for (auto& [p,r]:rows) {
            auto q=ref.pixel(p,c.r15);
            if (!r.active) continue;
            auto v=barlight::areas(geometry.cells.at(p)[j]);
            for (int i=0;i<4;++i)
                c.maxArea=std::max(c.maxArea,std::abs(v[i]-q.fraction[i]));
            if (j==0) r.rgb[Clip8]={};
            r.rgb[Clip8]=r.rgb[Clip8]+q.high*barlight::weight(j);
        }
    }
    check(c.maxArea<1e-8,"packet support changed geometry");
    for (int j=0;j<192;++j) {
        Camera cam(world,width,f+.5*(j+.5)/192);
        audit.check(cam,rows);
        barlight::Reference ref(cam,c.dense);
        for (auto& [p,r]:rows) {
            auto q=ref.pixel(p,c.dense);
            r.truth=r.truth+q.high*(1./192);
            r.goal+=Mass{q.fraction[barlight::Top]/192,q.fraction[barlight::Ground]/192};
        }
    }
    audit.print();
    for (auto& [p,r]:rows) {
        r.truth=barlight::code(r.truth);
        if (!r.active) continue;
        // Oracle-only: dense mass, same virtual anchor rule. Charge the
        // two repeated light calls here; they never feed a correction.
        r.rgb[Clip8]=barlight::code(r.rgb[Clip8]);
        auto at=[&](barlight::Region id){
            ++c.oracle;
            return barlight::Reconstruction::centre(cams[4],p,id);
        };
        V top=at(barlight::Top),ground=at(barlight::Ground);
        r.rgb[Anchor192]=resolve(r.goal,top,ground,dark);
    }
}

void study(const World& world,int width) {
    std::vector<axis::Frame> frames;
    std::array<Set,3> masks;
    for (int t=0;t<3;++t) {
        frames.emplace_back(t+50,width);
        masks[t]=exclusion::packet(world,width,t+50,frames.back());
    }
    Report report;
    Rows previous;
    int oldLights=0,added=0;
    for (int t=0;t<3;++t) {
        int f=t+50;
        const auto& g=frames[t];
        const auto& mask=masks[t];
        barlight::Guard legacy(world,width,f);
        Rows rows;
        for (auto p:mask) {
            auto& r=rows[p];r.active=true;
            const auto& a=g.cells.at(p);
            for (int j=0;j<8;++j)
                r.base+=Mass{a[j].top*barlight::weight(j),a[j].floor*barlight::weight(j)};
        }
        // Legacy mask is for cohort labels and regression pins only.
        int kept=0;
        for (const auto& item:g.cells) if (legacy.accepts(item.first)) {
            check(mask.count(item.first),"packet lost a legacy cell");
            rows.at(item.first).legacy=true;
            ++kept;
        }
        Costs c;
        tempo::Poses poses;
        for (int j=0;j<8;++j) poses[j]=axis::detail::project(f,width,j);
        tempo::Work w;
        tempo::integrate(poses,true,rows,w);
        check(w.edges==64,"edge topology changed");
        for (auto& item:rows) plan(item.second,c);

        // A neighbour that was not selected retains the fixed result,
        // even if it would pass scalar exclusion. Never change packet decisions.
        sweep::Gate scalar(legacy.open,legacy.close);
        sweep::Bill extra;
        Set wanted;
        for (int k:{t-1,t+1}) if (k>=0 && k<3)
            for (auto p:masks[k]) if (!mask.count(p)) wanted.insert(p);
        for (auto [x,y]:wanted)
            if (scalar.clear(x,y,x+1,y+1,extra)) rows.try_emplace(Pixel{x,y});
        std::cout<<"frame="<<f<<" width="<<width<<" union="<<g.cells.size()
                 <<" admitted="<<mask.size()<<" old="<<kept<<" extra="<<mask.size()-kept
                 <<" neighbors="<<rows.size()-mask.size()<<" pieces="<<g.pieces
                 <<" cutPoses="<<g.sites<<" uncut="<<g.uncut<<"\n";
        std::cout<<"pairAudit";extra.print();
        w.print("sweep");
        compare(world,width,f,g,rows,c);
        c.print();
        check(c.fixed.shades==32*long(mask.size()),"missing fixed samples");
        oldLights+=c.anchor;
        added+=c.newTop+c.newGround;
        Summary local;
        for (const auto& [p,r]:rows) {
            if (r.active) {report.add(f,p,r);local.add(f,p,r);}
            auto last=previous.find(p);
            if (last!=previous.end() && (last->second.active || r.active))
                report.adjacent.add(f,p,r,&last->second);
        }
        if (t) {
            Set both=masks[t-1];
            both.insert(mask.begin(),mask.end());
            report.candidatePairs+=long(both.size());
        }
        local.print("frameActive");
        if (width==1920 && f==52) {
            const auto& r=rows.at({694,996});
            check(r.active && r.legacy && std::abs(peak(r.rgb[Budget]-r.truth)-.09725439307)<1e-6,
                  "lost f52 recovery");
            const auto& tail=rows.at({678,1011});
            check(tail.active && tail.legacy &&
                  std::abs(peak(tail.rgb[Budget]-tail.truth)-5.422496057)<1e-6,
                  "lost prior tail peak");
            Witness site;
            site.take(tail.missing,f,{678,1011},tail);
            site.print("priorTail");
        }
        previous=std::move(rows);
    }
    std::cout<<"shades anchor="<<oldLights<<" additional="<<added<<" sharedDark=3\n";
    report.finish(width);
}
} // namespace joint

int main() try {
    std::cout<<std::setprecision(10);
    tempo::controls();
    axis::check();
    const World world;
    for (int width:{320,1920}) joint::study(world,width);
    std::cout<<"PASS packet-time controls; assess new population, unlit residuals and cost\n";
} catch (const std::exception& ex) {
    std::cerr<<"FAIL packet-time: "<<ex.what()<<"\n";
    return 1;
}
