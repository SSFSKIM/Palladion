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
               const vector<joint::Input>& source,const vector<bool>& hard){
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
        });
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
    }
};

struct Render {
    Discovery grid;
    Open picker;
    Shade shader;
    boundary::Integrator integrator;
    size_t visible=0,boundaries=0,copied=0,workPeak=0;
    size_t screen=0,inherited=0,queried=0;
    bt::Cost oracle;
    RayBill scalar;

    void play(const World& w,const char* label,const Source& input,Picture& picture,
              bool cold,rv::RefillAudit& log){
        for(int f=0;f<2;++f){
            vector<size_t> local;
            vector<Pixel> sites;
            vector<rv::Pick> picked;
            vector<size_t> pending;
            vector<Pixel> request;
            for(size_t i=0;i<input.size();++i)if(input.active(i,f)){
                local.push_back(i);
                sites.push_back(input.pixel(i));
                const auto owner=input.owner(i,f);
                if(owner){picked.push_back({owner,true});++screen;continue;}
                if(!cold){
                    auto tag=picture.selected(input.slot(i),f);
                    if(!tag.screen){picked.push_back(tag);++inherited;continue;}
                }
                pending.push_back(picked.size());
                request.push_back(sites.back());
                picked.push_back({});
            }
            const size_t n=local.size();
            auto hits=picker.solve(w,f,request);
            check(hits.size()==pending.size(),"wrong opening count");
            const Camera eye(59+f);
            for(size_t j=0;j<hits.size();++j){
                const auto h=hits[j];
                picked[pending[j]]={uint32_t(h.face+1),false};
                ++queried;
                log.record(request[j],f,h);
                auto ref=nearest(w,eye,motion_detail::rayAt(eye,request[j],motion_detail::lanes[0]),scalar);
                check(h.face==ref.face&&rv::same(h.depth,ref.depth),"wrong primary depth");
            }
            if(!n)continue;
            Film film(n);
            vector<joint::Input> rows(n);
            vector<bool> hard(n);
            workPeak=std::max(workPeak,sizeof(size_t)*(local.capacity()+pending.capacity())+
                sizeof(Pixel)*(sites.capacity()+request.capacity())+sizeof(Hit)*hits.capacity()+
                sizeof(rv::Pick)*picked.capacity()+sizeof(joint::Input)*rows.capacity()+(hard.capacity()+7)/8);
            for(int j=0;j<8;++j){
                const auto c=bt::pose(f,j);
                for(size_t k=0;k<n;++k){
                    rows[k]=input.read(local[k],f,j);
                    hard[k]=rows[k].screen.a<1&&input.hard(local[k],f,j);
                }
                auto cells=grid.solve(w,c,sites,rows,hard);
                for(size_t k=0;k<n;++k){
                    const auto& s=rows[k].screen;
                    Light light;
                    if(s.a<1){
                        ++visible;
                        auto& cell=cells[k];
                        boundary::Mass m{};
                        Light expected;
                        if(hard[k]){
                            ++boundaries;
                            auto e=input.edges(local[k],f,j);
                            copied+=e.size();
                            m=integrator.solve(e,cell.pieces);
                            boundary::Mass audit{};
                            expected=oracle.apply(w,c,sites[k],e,cell.pieces,audit);
                        }else expected=oracle.whole(w,c,sites[k],cell.cut.whole);
                        light=shader.shade(w,c,sites[k],cell.cut.whole,hard[k]?&m:nullptr);
                        check(parallax::sameLight(light,expected),"scatter light drift");
                    }
                    film.add(k,s,light);
                }
            }
            for(size_t k=0;k<n;++k){
                auto frame=film.finish(k);
                frame.selected=picked[k];
                picture.put(input.slot(local[k]),f,frame);
            }
            film.print(label,f);
        }
        grid.print(label);
        shader.print(label);
        picker.print(label);
        integrator.print();
        check(visible==size_t(grid.geometry.visible)&&boundaries==size_t(oracle.conditioned)&&
              screen+inherited+queried==size_t(grid.geometry.scans)/8&&
              queried==size_t(scalar.rays),"scatter accounting");
        cout<<"scatterCosts stage="<<label<<" endpoints="<<screen+inherited+queried
            <<" labels="<<screen<<" inherited="<<inherited<<" queries="<<queried
            <<" stockRayBoxes="<<scalar.boxes<<" stockRayTests="<<scalar.tests
            <<" visible="<<visible<<" edgeSites="<<boundaries<<" copiedEdges="<<copied
            <<" lightFields=9 materialHits="<<oracle.lights.eraser<<" metal="<<oracle.lights.metal
            <<" stockLit="<<oracle.lights.lit<<" driverArrays_B="<<workPeak<<'\n';
    }
};

inline void run(const World& w,char** files){
    int first=-1;
    pqbeam::Store store(files[0],first);
    check(first==200&&store.size()==16200,"wrong root");
    Picture picture(store.size());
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
            work.play(w,label,input,picture,!r,a.openings.queried);
        }
        input.print(label);
        picture.print(label);
        store.report(label);
        cout<<"scatterSealed stage="<<label<<" source_B="<<store.bytes()<<" picture_B="<<picture.bytes()
            <<" retained_B="<<store.bytes()+picture.bytes()
            <<" staged_B="<<input.bytes()<<std::endl;
        a.freeze(picture,store);
    }
    // Only now load FRESH1/FRESH2; never reuse the old consumer's
    // sparse mask or compressed picture to decide what is correct.
    cout<<"scatterAudit snapshots=3"<<std::endl;
    for(int r=0;r<3;++r)
        audit[r].verify(w,files[r?2+r:0],labels[r],r?&audit[r-1]:nullptr);
}
} // namespace room::scatter

int main(int argc,char** argv)try{
    using namespace room::scatter;
    room::check(argc==6,"expected COLD PATCH1 PATCH2 FRESH1 FRESH2");
    std::cout<<std::setprecision(15);
    pqbeam::storeControls();
    room::refine::tinyControls();
    rowControls();sourceControls();shadeControls();pickControls();filmControls();pictureControls();
    const room::World w(std::cin);
    run(w,argv+1);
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
