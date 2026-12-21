// Private CPU holdout: Japanese Classroom by NovaZeeke via Benedikt
// Bitterli, CC BY 3.0. Keep the staged conversion and AgX notices.
#include "compact.h"
#include "time-resolve.h"
#include "parallax-exact-light.h"
#include "parallax-tiny.h"
#include "scatter-source.h"
#include "scatter-row.h"
#include "scatter-pick.h"
#include "scatter-light.h"
#include "scatter-film.h"
#include "scatter-picture.h"
#include "opaque-pick.h"
#include "opaque-film.h"
#include <sys/resource.h>

namespace room::scatter {
using std::vector;
using std::cout;
namespace rv=room::revision;
namespace rd=room::joint::rank_detail;
namespace bt=room::beam_trial;

// Compare event identity before the span index is consumed. Count
// reference probes separately: an equal final picture would not show
// dropped rivals or reordered, numerically coincident faces.
struct Discovery {
    boundary::Geometry geometry;
    Rows rows;
    rd::Traffic comparison;
    joint::Sparse stock;
    size_t events=0,slots=0;

    auto solve(const World& w,const Camera& c,const vector<Pixel>& sites,
               const auto& source,const vector<bool>& hard){
        std::optional<rd::Grid> ref;
        return geometry.solveWith(w,c,sites,source,hard,[&](const auto& keys,auto& q){
            rows.begin(q);
            ref.emplace(keys,comparison);
        },[&](const Camera& camera,const auto& global,const Triangle& t,int id,auto& q,auto& bill){
            rows.emit(camera,global,t,id,q,bill);
            rd::emit(camera,global,t,id,*ref,stock);
            check(ref->spans.size()==q.spans.size(),"lost span after face");
        },[&](const auto& q){
            check(ref->slots.size()==q.slots.size(),"wrong event grid size");
            for(size_t i=0;i<q.slots.size();++i){
                auto a=q.slots[i],b=ref->slots[i];
                check(a.head==b.head&&a.site==b.site,"rank slot order");
            }
            for(size_t i=0;i<q.spans.size();++i){
                auto a=q.spans[i],b=ref->spans[i];
                check(a.id==b.id&&a.end==b.end&&a.next==b.next,"rank event order");
            }
            events+=q.spans.size();
            slots+=q.slots.size();
        },true);
    }
    void print(const char* label)const{
        geometry.print();
        rows.print(label);
        const auto& a=geometry.dispatch.bill.query;
        const auto& b=stock.query;
        check(a.spans==b.spans&&a.spanLength==b.spanLength&&events==size_t(a.spans)&&
              slots==size_t(geometry.visible),"discovery census");
        cout<<"scatterGrid stage="<<label<<" slots="<<slots<<" events="<<events
            <<" stockRows="<<b.rows<<" rows="<<a.rows<<" stockGates="<<b.gates<<" gates="<<a.gates
            <<" stockRanks="<<comparison.rankCalls<<" ranks="<<geometry.dispatch.traffic.rankCalls
            <<" stockPopcounts="<<comparison.popcounts<<" mismatches=0\n";
    }
};

// In-process recipient. Deliver both rounded colours and the opening
// pick for each replayed endpoint. This is not a packet size model.
struct Viewer {
    using Sample=Picture::Display;
    vector<Sample> display;
    size_t delivered=0;
    void accept(size_t k,Sample value){
        display.at(k)=value;
        ++delivered;
    }
    explicit Viewer(size_t n):display(2*n){}
    void publish(const Source& input,Picture& picture,const char* label,bool cold){
        size_t writes=0,colour=0,tags=0,both=0;
        for(size_t i=0;i<input.size();++i){
            const auto slot=input.slot(i);
            for(int f=0;f<2;++f)if(input.active(i,f)){
                const auto now=picture.display(slot,f);
                auto& prev=display.at(2*slot+f);
                if(!cold){
                    bool c=prev.base!=now.base||prev.edit!=now.edit;
                    bool t=prev.selected!=now.selected;
                    colour+=c;tags+=t;both+=c&&t;
                }
                accept(2*slot+f,now);
                ++writes;
            }
        }
        check(!cold||writes==display.size(),"incomplete viewer");
        cout<<"scatterViewer stage="<<label<<" delivered="<<writes
            <<" colourChanges="<<colour<<" tagChanges="<<tags<<" both="<<both
            <<" recipient_B="<<sizeof(*this)+display.capacity()*sizeof(Sample)<<'\n';
    }
    void verify(const rv::Image& expected)const{
        check(display.size()==2*expected.size(),"viewer domain");
        for(size_t k=0;k<display.size();++k){
            const auto& p=display[k];
            const auto& q=expected[k/2][k%2];
            const auto a=motion_detail::rounded(q.codes.base);
            const auto b=motion_detail::rounded(q.codes.edit);
            check(p.selected==q.selected,"viewer label mismatch");
            for(int c=0;c<3;++c)
                check(p.base[c]==a[c]&&p.edit[c]==b[c],"viewer colour mismatch");
        }
    }
};

// Current Source is temporary during rendering; freeze its storage
// alongside the snapshots for verification only after each seal.
struct Audit {
    chain::Audit openings;
    rv::Image picture;
    vector<pqbeam::Site> full;
    Source input;
    void freeze(const Picture& result,const pqbeam::Store& store){
        picture.resize(store.size());
        full.reserve(store.size());
        for(size_t i=0;i<store.size();++i){
            for(int f=0;f<2;++f)picture[i][f]=result.snapshot(i,f);
            full.push_back(store.at(i));
        }
    }

    void verify(const World& w,const char* path,const char* label,const Audit* prior){
        chain::Fresh reference(w,path,label,openings);
        size_t cursor=0,frames=0;
        for(size_t i=0;i<full.size();++i){
            const auto& src=reference.source;
            check(!chain::difference(full[i],src.data()[i]),"retained Screen changed");
            for(int f=0;f<2;++f)
                check(chain::equal(reference.image[i][f],picture[i][f]),"retained frame mismatch");
            const auto mask=prior?chain::difference(prior->full[i],full[i]):uint16_t(0xffff);
            if(!mask)continue;
            check(cursor<input.size()&&input.slot(cursor)==i&&input.pixel(cursor)==src.sites[i],
                  "moved replay address");
            check(input.auditBits(cursor)==mask,"damage sample mask mismatch");
            for(int f=0;f<2;++f){
                const bool active=(mask&(255u<<(8*f)))!=0;
                check(input.active(cursor,f)==active,"damage half mismatch");
                if(!active)continue;
                ++frames;
                check(input.owner(cursor,f)==src.step(i,f,0).owner,"opening label mismatch");
                for(int j=0;j<8;++j){
                    const auto x=input.read(cursor,f,j),y=src.read(i,f,j);
                    check(bool(input.visibleMask(cursor,f)&(1u<<j))==(y.screen.a<1),
                          "packed visibility mismatch");
                    const bool change=!j||src.step(i,f,j).raw!=src.step(i,f,j-1).raw;
                    check(bool(input.rawStarts(cursor,f)&(1u<<j))==change,"packed transition mismatch");
                    check(rv::same(x.screen.o,y.screen.o)&&rv::same(x.screen.a,y.screen.a)&&
                          x.cut==y.cut&&rv::same(x.line.x,y.line.x)&&rv::same(x.line.y,y.line.y)&&
                          rv::same(x.line.b,y.line.b),"packed state mismatch");
                    for(int k=0;k<4;++k)check(rv::same(x.screen.b[k],y.screen.b[k]),"point mismatch");
                    const bool boundary=src.step(i,f,j).type==pqbeam::Type::Boundary;
                    check(input.hard(cursor,f,j)==boundary,"boundary classification");
                    if(!boundary||x.screen.a==1)continue;
                    const auto a=input.edges(cursor,f,j),b=src.edges(i,f,j);
                    check(a.size()==b.size(),"edge count");
                    for(size_t k=0;k<a.size();++k){
                        const auto& l=a[k];const auto& r=b[k];
                        check(rv::same(l.a.x,r.a.x)&&rv::same(l.a.y,r.a.y)&&rv::same(l.b.x,r.b.x)&&
                              rv::same(l.b.y,r.b.y)&&rv::same(l.weight,r.weight),"source fan bits");
                    }
                }
            }
            ++cursor;
        }
        check(cursor==input.size()&&full.size()==reference.image.size(),"extra selected site");
        cout<<"scatterExact stage="<<label<<" sites="<<full.size()<<" selected="<<cursor
            <<" records="<<16*full.size()<<" endpoints="<<2*full.size()<<" replayed="<<frames
            <<" colourFields=12 tags=1 mismatches=0\n";
        cout<<"viewerExact stage="<<label<<" checked="<<2*full.size()<<" colours=2 tags=1 mismatches=0\n";
    }
};

// A beam step always supplies the whole aperture to geometry. The
// ordered fan (if any) is applied separately, never reduced to a line.
struct Projection {
    struct {double a;} screen;
    static constexpr bool cut=false;
    static constexpr motion_detail::Line line{0,0,-1};
};

struct Render {
    struct Work {uint16_t i;uint8_t visible,starts;};
    Discovery grid;
    Open picker;
    Openings openings;
    OpaqueFilm opaque;
    Shade shader;
    boundary::Integrator integrator;
    size_t visible=0,boundaries=0,copied=0,workPeak=0,driverBound=0;
    size_t hidden=0,mixed=0,transitions=0;
    bt::Cost oracle;

    void play(const World& w,const char* label,const Source& input,Picture& picture,
              bool cold,rv::RefillAudit& log,auto& output){
        check(input.size()<=UINT16_MAX,"oversized playback batch");
        for(int f=0;f<2;++f){
            // All tag dependencies must be consumed before replacing
            // any colours, including the fully hidden endpoints.
            openings.prepare(picker,w,input,picture,f,cold,log);
            vector<Work> jobs;
            jobs.reserve(input.size());
            for(size_t i=0;i<input.size();++i)if(input.active(i,f)){
                const auto mask=input.visibleMask(i,f);
                if(!mask){
                    output.putLinear(input.slot(i),f,opaque.resolve(input,i,f),openings.get(i));
                    ++hidden;
                }else{
                    const auto changes=input.rawStarts(i,f);
                    check(mask<256&&changes<256&&(changes&1),"invalid work masks");
                    jobs.push_back({uint16_t(i),uint8_t(mask),uint8_t(changes)});
                    ++mixed;
                }
            }
            // Bound scratch by mixed endpoints; no allocation per pose.
            const size_t n=jobs.size();
            vector<Pixel> sites;
            vector<Projection> rows;
            vector<uint16_t> back;
            vector<bool> hard;
            sites.reserve(n);rows.reserve(n);back.reserve(n);hard.reserve(n);
            const size_t scratch=jobs.capacity()*sizeof(Work)+sites.capacity()*sizeof(Pixel)+
                rows.capacity()*sizeof(Projection)+back.capacity()*sizeof(uint16_t)+(hard.capacity()+7)/8;
            workPeak=std::max(workPeak,scratch);
            driverBound=std::max(driverBound,scratch+openings.bytes());
            if(!n)continue;
            Film film(n);
            for(int j=0;j<8;++j){
                sites.clear();rows.clear();back.clear();hard.clear();
                const auto bit=1u<<j;
                for(size_t k=0;k<n;++k){
                    const auto job=jobs[k];
                    double a;
                    if(job.starts&bit){
                        ++transitions;
                        auto state=input.read(job.i,f,j).screen;
                        a=film.open(k,&state);
                    }else a=film.open(k,nullptr);
                    check((a<1)==bool(job.visible&bit),"mixed visibility mask drift");
                    if(a==1)continue;
                    sites.push_back(input.pixel(job.i));
                    rows.push_back({{a}});
                    hard.push_back(input.hard(job.i,f,j));
                    back.push_back(uint16_t(k));
                }
                const auto c=bt::pose(f,j);
                auto cells=grid.solve(w,c,sites,rows,hard);
                for(size_t t=0;t<sites.size();++t){
                    const auto k=back[t];
                    ++visible;
                    auto& cell=cells[t];
                    boundary::Mass m{};
                    Light expected;
                    if(hard[t]){
                        ++boundaries;
                        auto e=input.edges(jobs[k].i,f,j);
                        copied+=e.size();
                        m=integrator.solve(e,cell.pieces);
                        boundary::Mass audit{};
                        expected=oracle.apply(w,c,sites[t],e,cell.pieces,audit);
                    }else expected=oracle.whole(w,c,sites[t],cell.cut.whole);
                    auto light=shader.shade(w,c,sites[t],cell.cut.whole,hard[t]?&m:nullptr);
                    check(parallax::sameLight(light,expected),"scatter light drift");
                    film.submit(k,light);
                }
                film.endPose();
            }
            for(size_t k=0;k<n;++k){
                auto i=jobs[k].i;
                output.putLinear(input.slot(i),f,film.finishLinear(k),openings.get(i));
            }
            film.print(label,f);
        }
        grid.print(label);
        shader.print(label);
        picker.print(label);
        openings.print(label);
        opaque.print(label);
        integrator.print();
        check(visible==size_t(grid.geometry.visible)&&boundaries==size_t(oracle.conditioned)&&
              visible==size_t(grid.geometry.scans)&&visible==size_t(grid.geometry.packedSites)&&
              mixed<=visible&&visible<=8*mixed&&mixed<=transitions&&transitions<=8*mixed,
              "opaque routing accounting");
        cout<<"opaqueRoute stage="<<label<<" endpoints="<<hidden+mixed<<" hidden="<<hidden
            <<" mixed="<<mixed<<" mixedSteps="<<8*mixed<<" mixedReads="<<transitions
            <<" visible="<<visible<<" edgeSites="<<boundaries<<" copiedEdges="<<copied
            <<" lightFields=9 materialHits="<<oracle.lights.eraser<<" metal="<<oracle.lights.metal
            <<" stockLit="<<oracle.lights.lit<<" mixedArrays_B="<<workPeak
            <<" driverBound_B="<<std::max(openings.peak(),driverBound)<<'\n';
    }
};

inline void run(const World& w,char** files){
    int first=-1;
    pqbeam::Store store(files[0],first);
    check(first==200&&store.size()==16200,"wrong root");
    Picture picture(store.size());
    Viewer viewer(store.size());
    std::array<Audit,3> audit;
    constexpr std::array labels{"A","B","C"};
    for(int r=0;r<3;++r){
        const auto label=labels[r];
        cout<<"scatterStage label="<<label<<std::endl;
        auto& a=audit[r];
        auto& input=a.input;
        if(!r)input.cold(store);
        else input=store.applyStaged<Source>(files[r]);
        {
            Render work;
            work.play(w,label,input,picture,!r,a.openings.queried,picture);
        }
        viewer.publish(input,picture,label,!r);
        input.print(label);
        store.report(label);
        cout<<"scatterSealed stage="<<label<<" source_B="<<store.bytes()<<" picture_B="<<picture.bytes()
            <<" retained_B="<<store.bytes()+picture.bytes()
            <<" staged_B="<<input.bytes()<<std::endl;
        a.freeze(picture,store);
        viewer.verify(a.picture);
        picture.print(label);
    }
    // Only now load FRESH1/FRESH2; never reuse the old consumer's
    // sparse mask or compressed picture to decide what is correct.
    cout<<"scatterAudit snapshots=3"<<std::endl;
    for(int r=0;r<3;++r)
        audit[r].verify(w,files[r?2+r:0],labels[r],r?&audit[r-1]:nullptr);
}
} // namespace room::scatter

#ifdef PQ_HISTORY
#include "return.h"
#endif

int main(int argc,char** argv)try{
    using namespace room::scatter;
    room::check(argc==6,"expected COLD PATCH1 PATCH2 FRESH1 FRESH2");
    std::cout<<std::setprecision(15);
    pqbeam::storeControls();
    room::refine::tinyControls();
    rowControls();sourceControls();shadeControls();pickControls();filmControls();pictureControls();
    opaqueControls();openingControls();
    const room::World w(std::cin);
#ifdef PQ_HISTORY
    room::scatter::history::run(w,argv+1);
#else
    run(w,argv+1);
#endif
    room::boundary::packedControls(w);
    rusage usage{};
    room::check(!getrusage(RUSAGE_SELF,&usage),"scatter RSS");
    auto peakKiB=usage.ru_maxrss;
#ifdef __APPLE__
    peakKiB/=1024; // Darwin reports bytes; Linux reports KiB.
#endif
    std::cout<<"PASS scatter sites=16200 versions=3 peak_KiB="<<peakKiB<<'\n';
}catch(const std::exception& e){
    std::cerr<<"FAIL scatter: "<<e.what()<<'\n';
    return 1;
}
