// Original standalone CPU TU through the refinement namespace.
#include "refine_base.inc"
#include "halo.h"
#include "keys.h"
#include "witness.h"
#include "events.h"
#include "report.h"

namespace events {
Selection discover(const World& world,int width,int f,const axis::Frame& g){
    Selection s;
    s.halo=halo::nominate(g,width);
    Search search(width,f);
    long both=0;
    for(auto p:s.halo){
        check(!g.cells.count(p),"halo not disjoint");
        int mask=search.contact(p);
        if(mask)s.hits.insert(p);
        if(mask==2)s.onlyTail.insert(p);
        both+=mask==3;
    }
    // No old packet decision is based on an event or a larger hull.
    s.prior=refinement::select(world,width,f,g);
    Set fresh=halo::admit(world,width,f,g,s.prior.packet,s.hits);
    s.all=s.prior.refined;
    long tails=0;
    for(auto p:fresh){
        check(s.hits.count(p)&&s.all.insert(p).second,"non-event or duplicate");
        tails+=s.onlyTail.count(p);
    }
    if(width==1920&&f==51)selectionChecks(g,s.halo,s.hits,s.onlyTail,fresh);
    cout<<"discovery width="<<width<<" f="<<f<<" priorCuts="<<g.cells.size()
        <<" haloOnly="<<s.halo.size()<<" edges="<<search.edges<<" roots="<<search.roots
        <<" intervals="<<search.intervals<<" events="<<s.hits.size()<<" onlyTail="<<s.onlyTail.size()
        <<" gapAndTail="<<both<<" priorActive="<<s.prior.refined.size()<<" admittedNew="<<fresh.size()
        <<" admittedTailOnly="<<tails<<" newDeclined="<<s.hits.size()-fresh.size()<<'\n';
    return s;
}

// Independent mesh check on ALL halo sites, even declined and unchanged.
// Compares geometry only, not visibility. No contact means one constant
// top/dark/floor class; a real, brief contact may escape even M192.
void audit(const World& world,int width,int f,const Selection& s,const tempo::Poses& poses){
    struct Sample {Pixel p;axis::Areas a;double high=0;};
    vector<Sample> test;
    for(auto p:s.halo)test.push_back({p,uncut(poses[0],p)});
    barlight::OracleCost work;
    for(int j=0;j<192;++j){
        Camera cam(world,width,f+.5*(j+.5)/192);
        barlight::Reference ref(cam,work);
        for(auto& item:test){
            auto a=ref.pixel(item.p,work,false).fraction;
            item.high=max({item.high,abs(item.a.top-a[barlight::Top]),
                           abs(item.a.floor-a[barlight::Ground])});
        }
    }
    long detected=0,miss=0,invisible=0;
    double high=0;
    for(auto& item:test){
        bool event=s.hits.count(item.p),seen=item.high>joint::eps;
        detected+=seen;miss+=seen&&!event;invisible+=!seen&&event;
        if(!event)high=max(high,item.high);
    }
    work.print("haloGeometryAudit");
    cout<<"haloVs192 changedFromOpen="<<detected<<" missed="<<miss
        <<" maxChangeOutsideEvents="<<high<<" eventNotSeen192="<<invisible<<'\n';
    check(!miss,"missed independent mesh contact in halo");
}

void study(const World& world,int width){
    vector<axis::Frame> frames;
    array<Selection,3> sel;
    for(int t=0;t<3;++t){
        frames.emplace_back(50+t,width);
        sel[t]=discover(world,width,50+t,frames.back());
    }
    Rows prev;
    Pairs pairs;
    Match prior,added,tailOnly,expanded;
    Dwell original,extra;
    joint::Witness worstAdded;
    keys::Bill bill;
    long updates=0,unavailable=0;
    for(int t=0;t<3;++t){
        int f=50+t;
        auto& g=frames[t];
        const auto& s=sel[t];
        tempo::Poses poses;
        for(int j=0;j<8;++j)poses[j]=axis::detail::project(f,width,j);
        Rows rows;
        for(auto p:s.all){
            auto& r=rows[p];
            r.active=true;r.legacy=s.prior.refined.count(p);
            if(!r.legacy){
                auto& a=g.cells[p];
                for(int j=0;j<8;++j)a[j]=uncut(poses[j],p);
                check(barlight::valid(a),"invalid constant state");
                if(width==1920&&f==51&&(p==gap||p==tail)){
                    for(int j=0;j<8;++j)
                        check((p==tail||j<2)?a[j].floor==1:a[j].end==1,"wrong pure R15 witness");
                }
            }
            const auto& a=g.cells.at(p);
            for(int j=0;j<8;++j)
                r.base+=tempo::Mass{a[j].top*barlight::weight(j),a[j].floor*barlight::weight(j)};
        }
        // Exactly the old signed dwell, including the extrapolated tail.
        // New cells now receive flux without changing any old cell.
        tempo::Work w;
        tempo::integrate(poses,true,rows,w);
        check(w.edges==64,"lost correspondence");
        updates+=w.used;
        joint::Costs c;
        for(auto& item:rows)joint::plan(item.second,c);

        Set wanted;
        for(int k:{t-1,t+1})if(k>=0&&k<3)
            for(auto p:sel[k].all)if(!s.all.count(p))wanted.insert(p);
        // Make the all-floor control observable even if neither neighbour
        // asks for it. It is never selected and cannot enter a pair by fiat.
        bool control=width==1920&&f==51;
        bool controlOnly=control&&wanted.insert(negative).second;
        Camera a(world,width,f),z(world,width,f+.5);
        sweep::Gate gate(a,z);
        sweep::Bill neighbor;
        for(auto p:wanted){
            auto [x,y]=p;
            if(gate.clear(x,y,x+1,y+1,neighbor)){
                check(!g.cells.count(p)&&!s.hits.count(p),"missed clear candidate");
                rows.try_emplace(p);
            }else ++unavailable;
        }
        cout<<"frame="<<f<<" width="<<width<<" active="<<s.all.size()
            <<" uncutNewStates="<<8*(s.all.size()-s.prior.refined.size())
            <<" wanted="<<wanted.size()<<" includesControlOnly="<<controlOnly
            <<" acceptedFixed="<<rows.size()-s.all.size()<<'\n';
        cout<<"neighborAudit";neighbor.print();w.print("sweep");
        joint::compare(world,width,f,g,rows,c);
        c.print();
        check(c.fixed.shades==32*long(s.all.size()),"fixed audit count");
        if(control)witnessChecks(rows);
        long oldAnchor=bill.anchor,oldTop=bill.newTop,oldGround=bill.newGround;
        for(const auto& [p,r]:rows)if(r.active){
            bill.add(f,p,r);
            (r.legacy?prior:added).add(f,p,r);
            (r.legacy?original:extra).add(r);
            expanded.add(f,p,r);
            if(!r.legacy)worstAdded.take(peak(r.rgb[joint::Lit]-r.truth),f,p,r);
            if(s.onlyTail.count(p))tailOnly.add(f,p,r);
        }
        check(bill.anchor-oldAnchor==c.anchor&&bill.newTop-oldTop==c.newTop
              &&bill.newGround-oldGround==c.newGround,"light accounting mismatch");
        if(t)pairs.add(f,sel[t-1],s,prev,rows);
        prev=std::move(rows);
        audit(world,width,f,s,poses);
    }
    const bool small=width==320;
    check(prior.n==(small?845:19492)&&abs(prior.rms()-(small?.06605879062:.04560987068))<1e-7
          &&prior.old.sum==prior.now.sum,"old correction changed");
    cout<<"summary width="<<width<<" newUsedUpdates="<<updates-(small?5151+5173+5177:35529+35579+35528)
        <<" unavailableNeighborSites="<<unavailable<<" sharedDark=3\n";
    bill.print(width);
    original.print("prior");extra.print("added");
    prior.report("priorPixels",true);added.report("addedPixels",true);
    tailOnly.report("tailOnlySubset",true);expanded.report("expandedPixels",true);
    worstAdded.print("worstAdded");
    pairs.finish(small);
}
} // namespace events

int main()try{
    cout<<setprecision(10);
    tempo::controls();axis::check();
    const World world;
    for(int width:{320,1920})events::study(world,width);
    cout<<"PASS event support controls; compare matched and expanded populations separately\n";
}catch(const std::exception& e){
    cerr<<"FAIL events: "<<e.what()<<'\n';
    return 1;
}
