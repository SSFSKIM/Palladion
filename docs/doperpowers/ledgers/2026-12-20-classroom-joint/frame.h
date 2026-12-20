#pragma once
namespace room::joint {
struct Support {
    long leak=0,miss=0;
    double targetGap=0,alphaGap=0;
    void add(const Light& v,const Light& ref){
        leak+=v.target>md::eps&&ref.target<=md::eps;
        miss+=v.target<=md::eps&&ref.target>md::eps;
        targetGap=std::max(targetGap,std::abs(v.target-ref.target));
        alphaGap=std::max(alphaGap,std::abs(v.alpha-ref.alpha));
    }
};
struct Bill {
    Discovery sparse,baseline,fused;
    array<Work,Count> work{};
    array<Support,IndependentHigh> support{};
    ink::RunBill offline;
    long partial=0,clear=0,saturated=0,opaque=0,mixed=0,candidateMixed=0,unseen=0;
    long equalIDs=0,returns=0,sparseOnly=0,fusedOnly=0;
    struct Route {
        long steps=0,clear=0;
        double peakZ=0,clearZ=0;
    };
    array<Route,IndependentHigh> routes{};
    double batchGap=0;
    void print(long n)const{
        const long visible=partial-saturated;
        check(routes[Patch].steps-sparseOnly==routes[Overlap].steps-fusedOnly&&
              work[Move].weighted==visible&&work[Area].whole==n-opaque&&
              work[Point].runs.points==n-opaque,"routing drift");
        cout<<"jointStates records="<<n<<" opaque="<<opaque<<" edge="<<partial
            <<" roundedClear="<<clear<<" saturated="<<saturated<<" visibleCuts="<<visible
            <<" mixed="<<mixed<<" candidateMixed="<<candidateMixed
            <<" sparseOnly="<<sparseOnly<<" fusedOnly="<<fusedOnly
            <<" equalIDsMixed="<<equalIDs<<" unseen="<<unseen<<" returns="<<returns
            <<" batchGap="<<batchGap<<'\n';
        for(auto k:{Patch,Overlap,Move}){
            auto& r=routes[k];
            check(r.steps==work[k].weighted,"route and shade count disagree");
            cout<<"jointRoute "<<names[k]<<" weighted="<<r.steps<<" roundedClear="<<r.clear
                <<" peakZError="<<r.peakZ<<" peakClearZError="<<r.clearZ<<'\n';
        }
        sparse.print(Patch,n,visible);baseline.print(Area,n,n-opaque);fused.print(Overlap,n,n-opaque);
        for(int k=0;k<Count;++k){
            auto& a=work[k];
            if(k<IndependentHigh){
                check(a.skips==opaque,"opaque shading");
                a.print(Arm(k),n);
                auto& s=support[k];
                cout<<"jointSupport "<<names[k]<<" leak="<<s.leak<<" miss="<<s.miss
                    <<" targetGap="<<s.targetGap<<" alphaGap="<<s.alphaGap<<'\n';
            }
            check(a.runs.steps==n&&a.runs.runs==offline.runs,"run mismatch");
            a.runs.print(names[k]);
        }
        offline.print("offline");
    }
};
struct Stream {
    array<ink::Runs,Count> runs{};
    array<ink::State,8> keys{};
    array<Light,8> high{};
    Result result{};
    void add(int j,const Input& d,Sample& sample,const Truth& t,Bill& b){
        check(d.screen==t.screen&&d.cut==t.edge,"decoded state disagrees with source");
        unsigned bit=1u<<j;
        keys[j]=t.screen;high[j]=t.high;
        if(j&&!(keys[j]==keys[j-1]))for(int h=0;h<j-1;++h)if(keys[h]==keys[j]){
            ++b.returns;if(t.edge)result.returns|=bit;
            break;
        }
        if(t.edge){++b.partial;result.edge|=bit;}
        if(t.overlap)result.overlap|=bit;
        if(t.hidden)result.hidden|=bit;
        if(t.sliver)result.sliver|=bit;
        b.clear+=t.edge&&t.screen.a==0;
        b.saturated+=t.edge&&t.screen.a==1;
        b.opaque+=t.screen.a==1;
        if(t.edge&&t.screen.a<1){
            if(sample.patch)result.patch|=bit;
            if(sample.overlap)result.fused|=bit;
            for(auto k:{Patch,Overlap,Move}){
                if((k==Patch&&!sample.patch)||(k==Overlap&&!sample.overlap))continue;
                auto& r=b.routes[k];
                ++r.steps;r.clear+=t.screen.a==0;
                double gap=std::abs(sample.transmission[k]-t.z);
                r.peakZ=std::max(r.peakZ,gap);
                if(t.screen.a==0)r.clearZ=std::max(r.clearZ,gap);
                check(gap<1e-9,"transmission disagrees with source CDF");
            }
            for(int k=0;k<IndependentHigh;++k)b.support[k].add(sample.v[k],t.high);
        }
        sample.v[IndependentHigh]=t.independent;
        sample.v[Low]=t.low;sample.v[Reference]=t.high;
        for(int k=0;k<Count;++k)
            runs[k].add(k<IndependentHigh?d.screen:t.screen,sample.v[k],b.work[k].runs);
    }
    Result finish(Bill& b){
        for(int k=0;k<Count;++k)result.v[k]=runs[k].finish(b.work[k].runs);
        auto online=result.v[Reference];
        auto offline=ink::batch(keys,high,b.offline);
        b.batchGap=std::max({b.batchGap,peak(online.base-offline.base),peak(online.edit-offline.edit)});
        check(b.batchGap<1e-8,"stream vs backwards batch");
        result.v[Reference]=offline;
        return result;
    }
};

struct Frame {
    link::Link wire;
    vector<Stream> streams;
    void start(const vector<Pixel>& sites,int axis,int style){
        streams.resize(sites.size());
        wire.send(sites,axis,ink::style(style));wire.print();
    }
    // Shade first. Audit below uses no candidate outputs as inputs to
    // the reference or vice versa.
    void pose(const World& w,const Camera& c,const vector<Pixel>& sites,int j,Bill& b,
              const vector<ink::Split>& refs,int axis,ink::Ink paint,ink::Oracle& audit){
        vector<Input> rows;rows.reserve(sites.size());
        for(size_t i=0;i<sites.size();++i)rows.push_back(wire.read(i,j));
        auto sparse=b.sparse.solve(Patch,w,c,sites,rows);
        auto baseline=b.baseline.solve(Area,w,c,sites,rows);
        auto fused=b.fused.solve(Overlap,w,c,sites,rows);
        for(size_t i=0;i<sites.size();++i){
            auto p=sites[i];auto& d=rows[i];
            auto* patch=sparse.get(i);auto* area=baseline.get(i);auto* full=fused.get(i);
            bool uniformPatch=patch&&b.sparse.geometry.uniform[sparse.index[i]];
            bool uniformFull=full&&b.fused.geometry.uniform[fused.index[i]];
            Sample sample;
            auto take=[&](Arm k,const ink::Cut* cut,bool uniform){
                consume(k,w,c,p,d,cut,uniform,b.work[k],sample);
            };
            take(Point,nullptr,false);take(Patch,patch,uniformPatch);
            take(Area,area,false);take(Overlap,full,uniformFull);take(Move,full,uniformFull);

            auto& ref=refs[i];
            auto t=truth(ref,ink::plane(p,axis,j),paint);
            check(bool(patch)==(t.edge&&t.screen.a<1)&&bool(area)==(t.screen.a<1)&&
                  bool(full)==bool(area),"compact index");
            if(area){
                auto all=whole(ref);
                audit.compare(all,area->whole);audit.compare(all,full->whole);
                if(patch){
                    check(uniformPatch==uniformFull&&sameCut(*patch,*full),"canonical replay");
                    audit.compare(all,patch->whole);
                    for(auto* cut:{patch,full}){
                        audit.compare(paint.reverse?ref.out.faces:ref.in.faces,cut->in);
                        audit.compare(paint.reverse?ref.in.faces:ref.out.faces,cut->out);
                    }
                    // Independent tolerance only for this audit census,
                    // never for candidate routing or discarding a face.
                    long positive=0;
                    bool missing=false;
                    auto& ids=sample.face;
                    for(auto& [face,m]:all)if(m.mass>md::eps){
                        ++positive;
                        missing|=std::find(ids.begin(),ids.end(),face)==ids.end();
                    }
                    // Different bounding rectangles can admit different
                    // supersets. A refusal to certify is not evidence of
                    // mixed ownership. A positive second owner is.
                    bool multi=patch->whole.size()>1||full->whole.size()>1||area->whole.size()>1;
                    b.candidateMixed+=multi;
                    bool missed=(all.size()>1||multi)&&(!sample.patch||!sample.overlap);
                    bool sparseOnly=sample.patch&&!sample.overlap;
                    bool fusedOnly=sample.overlap&&!sample.patch;
                    b.sparseOnly+=sparseOnly;b.fusedOnly+=fusedOnly;
                    if((sparseOnly&&b.sparseOnly==1)||(fusedOnly&&b.fusedOnly==1)||missed){
                        cout<<"jointDecision";ink::label(axis,int(paint.reverse)+2*(paint.opacity==.5));
                        cout<<" time="<<c.frame<<" j="<<j<<" p="<<p.first<<","<<p.second
                            <<" sparse="<<sample.patch<<" fused="<<sample.overlap
                            <<" ownersOracleSparseFusedArea="<<all.size()<<","<<patch->whole.size()
                            <<","<<full->whole.size()<<","<<area->whole.size()<<" missed="<<missed<<std::endl;
                    }
                    check(!missed,"mixed cut wrongly certified");
                    if(positive>1){
                        ++b.mixed;
                        b.equalIDs+=std::all_of(ids.begin(),ids.end(),[&](int v){return v==ids[0];});
                        if(missing){++b.unseen;streams[i].result.missedOwner|=1u<<j;}
                    }
                }
            }
            streams[i].add(j,d,sample,t,b);
        }
    }
    Crop finish(Bill& b){
        Crop crop;crop.reserve(streams.size());
        for(auto& s:streams)crop.push_back(s.finish(b));
        return crop;
    }
};

constexpr int cases=ink::normals*ink::styles;
using Workload=array<Bill,cases>;
using Pictures=array<Crop,cases>;
inline Pictures render(const World& w,const md::Window& win,int f,Workload& work,
                       picks::Bill& ids,ink::Oracle& audit){
    auto& sites=win.sites;
    check(ids.solve(w,Camera(f),sites).size()==sites.size(),"opening queries");
    array<Frame,cases> frames;
    for(int k=0;k<cases;++k){
        cout<<"jointLink f="<<f;ink::label(k/ink::styles,k%ink::styles);cout<<'\n';
        frames[k].start(sites,k/ink::styles,k%ink::styles);
    }
    for(int j=0;j<8;++j){
        auto node=timing::node(timing::Mid,j);
        Camera c(f+double(node.ticks)/timing::length);
        auto bins=win.project(w,c,audit.geometry);
        for(int axis=0;axis<ink::normals;++axis){
            vector<ink::Split> refs;refs.reserve(sites.size());
            for(size_t i=0;i<sites.size();++i)
                refs.push_back(audit.solve(w,c,sites[i],bins[i],ink::plane(sites[i],axis,j)));
            for(int style=0;style<ink::styles;++style){
                int k=axis*ink::styles+style;
                frames[k].pose(w,c,sites,j,work[k],refs,axis,ink::style(style),audit);
            }
        }
    }
    Pictures out;
    for(int k=0;k<cases;++k)out[k]=frames[k].finish(work[k]);
    return out;
}
inline void run(const World& w,const md::Window& win){
    picks::Bill ids;
    ink::Oracle audit;
    Workload work{};
    auto left=render(w,win,59,work,ids,audit);
    auto right=render(w,win,60,work,ids,audit);
    const long n=16*long(win.sites.size());
    check(ids.matched==n/2&&audit.geometry.poses==16,"opening and reference accounting");
    cout<<"jointShared streamBytes="<<sizeof(ink::Runs)<<" decodedRowBytes="<<sizeof(Input)<<'\n';
    ids.print();audit.print();
    long partial=0,clear=0,saturated=0,slivers=0,runs=0,returns=0;
    for(int k=0;k<cases;++k){
        cout<<"jointCase";ink::label(k/ink::styles,k%ink::styles);cout<<'\n';
        auto& b=work[k];
        b.print(n);compare(win.sites,left[k],right[k]);
        partial+=b.partial;clear+=b.clear;saturated+=b.saturated;returns+=b.returns;
        slivers+=b.work[Point].runs.sliver;runs+=b.offline.runs;
    }
    cout<<"jointCensus records="<<n*cases<<" partial="<<partial<<" roundedClear="<<clear
        <<" saturated="<<saturated<<" visibleFallback="<<slivers<<" runs="<<runs
        <<" returns="<<returns<<'\n';
    // Prior packed control, e23c49497. No error or quality target.
    check(n*cases==147456&&partial==5072&&clear==428&&saturated==214&&slivers==304&&
          runs==25776&&returns==3672,"packed control changed");
}
} // namespace room::joint
