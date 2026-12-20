// NovaZeeke's Japanese Classroom, CC BY 3.0; Mitsuba version by
// Benedikt Bitterli. Stage the credited conversion including LICENSE.txt.
// Private CPU discriminator, no native path or timing.
#include "../2026-12-20-classroom/room.h"
#include "../2026-12-20-classroom/index.h"
#include "../2026-12-20-classroom/light.h"
#include "../2026-12-20-classroom/motion.h"
#include "../2026-12-20-classroom-clock/clock.h"
#include "../2026-12-20-classroom-moments/geometry.h"
#include "../2026-12-20-classroom-moments/illumination.h"
#include "../2026-12-20-classroom-pool/batch.h"
#include "../2026-12-20-classroom-pool/response.h"
#include "../2026-12-20-classroom-pool/schedule.h"
#include "../2026-12-20-classroom-time/picks.h"
#include "../2026-12-20-classroom-ink/transfer.h"
#include "../2026-12-20-classroom-ink/cut.h"
#include "../2026-12-20-classroom-ink/plane.h"
#include "../2026-12-20-classroom-ink/reference.h"
#include "../2026-12-20-classroom-ink/measure.h"
#include "../2026-12-20-classroom-ink/evaluate.h"
#include "../2026-12-20-classroom-ink/compare.h"

#include "link.h"
#include "sparse.h"
#include "consume.h"
#include "interface.h"
#include "beam.h"
#include "polygons.h"
#include "integral.h"
#include "directscore.h"
#include "directpath.h"

#include "../../../../perf/c11/pq_incremental/n1/beam_store.h"
#include "revision-check.h"
#include "refill.h"
#include "compact-light.h"
#include "compact-check.h"

namespace room::chain {
struct Work {
    boundary::Geometry geometry;
    bt::Cost cost;
    long frames=0,opaque=0,peakBatch=0;
    void print(const char* stage)const{
        check(frames*8==cost.runs.steps&&geometry.visible+opaque==frames*8,"compact render bill");
        cout<<"compactColour stage="<<stage<<" frames="<<frames<<" poses="<<8*frames
            <<" opaque="<<opaque<<" peakBatchBytes="<<peakBatch<<'\n';
        geometry.print();cost.print(bt::All,8*frames-opaque,frames);
    }
};

// Identical fixed-pose All shader for cold, delta and fresh. A sparse
// submission contains only the endpoints changed on this link. Keep
// original address order within an endpoint; never cache a geometry
// decision made for the previous batch.
template<class Emit>
void play(const World& w,const Pair& src,const vector<uint16_t>* masks,Work& work,Emit emit){
    check(src.first==200,"wrong screen timeline");
    size_t n=src.sites.size();
    if(masks)check(masks->size()==n,"missing endpoint masks");
    for(int f=0;f<2;++f){
        vector<size_t> local;
        vector<Pixel> sites;
        for(size_t i=0;i<n;++i){
            if(masks&&!((*masks)[i]&(255u<<(8*f))))continue;
            local.push_back(i);sites.push_back(src.sites[i]);
        }
        if(local.empty())continue;
        work.frames+=long(local.size());
        vector<ink::Runs> streams(local.size());
        vector<joint::Input> rows(local.size());
        vector<bool> hard(local.size());
        work.peakBatch=std::max(work.peakBatch,long(local.capacity()*sizeof(size_t)+
            sites.capacity()*sizeof(Pixel)+streams.capacity()*sizeof(ink::Runs)+
            rows.capacity()*sizeof(joint::Input)+(hard.capacity()+7)/8));
        for(int j=0;j<8;++j){
            Camera c=bt::pose(f,j);
            for(size_t k=0;k<local.size();++k){
                size_t i=local[k];
                rows[k]=src.read(i,f,j);
                check(!rows[k].cut&&rows[k].screen.a>=0&&rows[k].screen.a<=1,"bad compact input");
                hard[k]=rows[k].screen.a<1&&src.step(i,f,j).type==rv::Type::Boundary;
            }
            auto cells=work.geometry.solve(w,c,sites,rows,hard);
            check(cells.size()==local.size(),"compact discovery population");
            for(size_t k=0;k<local.size();++k){
                size_t i=local[k];
                auto& state=rows[k].screen;
                Light value;
                if(state.a==1)++work.opaque;
                else{
                    check(src.step(i,f,j).type!=rv::Type::Zero,"zero transmission at visible step");
                    if(hard[k]){
                        boundary::Mass m;
                        value=work.cost.apply(w,c,sites[k],src.edges(i,f,j),cells[k].pieces,m);
                    }else value=work.cost.whole(w,c,sites[k],cells[k].cut.whole);
                }
                streams[k].add(state,value,work.cost.runs);
            }
        }
        for(size_t k=0;k<local.size();++k){
            size_t i=local[k];
            auto& stream=streams[k];
            Frame out{};
            out.codes=stream.finish(work.cost.runs);
            out.linear={stream.closedBase,stream.closedEdit};
            emit(i,f,sites[k],src.step(i,f,0).owner,out);
        }
    }
}

inline size_t temporary(const Pair& src){
    size_t bytes=sizeof(src)+src.sites.capacity()*sizeof(Pixel)+src.data().capacity()*sizeof(pqbeam::Site);
    for(auto& item:src.data())for(auto& step:item.steps)bytes+=step.edges.capacity()*sizeof(pqbeam::Edge);
    return bytes;
}

// Only this object crosses an edit boundary. No old image, decoded
// address vector, prior delta, camera sample or visible polygon pool.
struct Resident {
    int first=-1;
    pqbeam::Store source;
    rv::LightStore image;
    explicit Resident(const char* path):source(path,first),image(source.size()){
        check(first==200&&source.size()==16200,"incomplete cold chain");
    }
    size_t bytes()const{
        return sizeof(*this)+source.bytes()-sizeof(source)+image.bytes()-sizeof(image);
    }
    void seal(const char* label)const{
        source.report(label);image.print(label);
        cout<<"compactSealed stage="<<label<<" sourceBytes="<<source.bytes()
            <<" pictureBytes="<<image.bytes()<<" totalBytes="<<bytes()<<std::endl;
    }
};

inline void publish(const World& w,const char* label,Resident& state,const Pair& batch,
                    Audit& audit,bool cold){
    const auto n=batch.sites.size();
    if(!cold){
        check(n>0,"empty delta for known motion");
        check(n==audit.index.size()&&n==audit.masks.size(),"compact delta size");
        for(size_t i=0;i<n;++i)
            check(audit.masks[i]&&audit.index[i]<state.source.size()&&
                  (!i||audit.index[i]>audit.index[i-1]),"invalid compact delta");
    }
    cout<<"compactInput stage="<<label<<" sites="<<n<<" transientSourceBytes="<<temporary(batch)
        <<" deltaIndexBytes="<<(cold?0:audit.maskBytes())<<std::endl;
    Work work;rv::Refill openings;
    play(w,batch,cold?nullptr:&audit.masks,work,[&](size_t i,int f,Pixel p,uint32_t owner,Frame out){
        size_t slot=cold?i:audit.index[i];
        Pick old{};
        if(!cold)old=state.image.selected(slot,f);
        out.selected=openings.solve(w,p,f,owner,cold?nullptr:&old,&audit.queried);
        state.image.put(slot,f,out);
    });
    work.print(label);openings.print(label,work.frames);
}

inline void start(const World& w,Resident& state,Audit& audit){
    vector<pqbeam::Site> sites;sites.reserve(state.source.size());
    for(size_t i=0;i<state.source.size();++i)sites.push_back(state.source.at(i));
    const Pair batch(std::move(sites),state.first);
    publish(w,"A",state,batch,audit,true);
}
inline void update(const World& w,Resident& state,Audit& audit,const char* path,const char* label){
    auto delta=state.source.apply(path);
    const Pair batch(std::move(delta.changed),state.first);
    audit.index=std::move(delta.index);audit.masks=std::move(delta.bits);
    publish(w,label,state,batch,audit,false);
}

// Raw fresh builds, independent of Store and LightStore, always span
// all sites, both exposures and all four opening rays. No call until
// both edits are finished. The fixed 3D key allows checking A's
// lane-zero refills against B at the same addresses.
struct Fresh {
    Pair source;
    rv::Image image;
    Fresh(const World& w,const char* file,const char* name,Audit& audit,Audit* initial=nullptr)
        :source(file),image(source.sites.size()){
        check(source.first==200&&source.sites.size()==16200,"incomplete chain control");
        Work work;
        play(w,source,nullptr,work,[&](size_t i,int f,Pixel,uint32_t,Frame out){
            image[i][f]=out;
        });
        RayBill rays;
        array<Camera,2> camera{Camera(59),Camera(60)};
        for(size_t i=0;i<image.size();++i)for(int f=0;f<2;++f){
            Pixel p=source.sites[i];
            rv::Four hits{};
            for(int s=0;s<4;++s)hits[s]=nearest(w,camera[f],
                motion_detail::rayAt(camera[f],p,motion_detail::lanes[s]),rays);
            if(initial)initial->queried.checkHit(p,f,hits[0]);
            audit.queried.checkHit(p,f,hits[0]);
            image[i][f].selected=rv::pick(source.step(i,f,0).owner,hits);
        }
        if(initial)initial->queried.finish("A");
        audit.queried.finish(name);
        work.print(name);rays.print("compactFreshOpening");
    }
};

// Audit-only export of both completed previews, before reading either
// fresh file. The stored orientation is x-major, the P6 payload row-major.
inline void preview(const Resident& state,const char* version,const std::filesystem::path& dir){
    for(int f=0;f<2;++f){
        const auto name=std::string(version)+"-"+std::to_string(200+f)+"-all.ppm";
        std::ofstream stream(dir/name,std::ios::binary);
        stream<<"P6\n180 90\n255\n";
        for(size_t y=0;y<90;++y)for(size_t x=0;x<180;++x){
            const auto i=x*90+y;
            if(!f){
                const auto s=state.source.at(i);
                check(s.x==int(x+896)&&s.y==int(y+344),"unexpected preview address");
            }
            const V c=state.image.get(i,f).codes.base;
            for(double v:{c.x,c.y,c.z}){
                check(v>=0&&v<=255,"invalid preview code");
                stream.put(static_cast<char>(static_cast<unsigned char>(std::floor(v+.5))));
            }
        }
        stream.close();
        check(bool(stream)&&std::filesystem::file_size(dir/name)==48614,"preview export");
        cout<<"previewAuditOnly "<<name<<" payloadBytes=48600\n";
    }
}

struct Verified {
    long changed=0,changedFrames=0,changedRecords=0,screen=0;
    size_t cursor=0;
    uint16_t site(size_t i,const pqbeam::Site& prior,const Fresh& expected,
                  const Resident& got,const Audit& audit){
        const auto& current=expected.source.data()[i];
        auto actual=got.source.at(i);
        uint16_t mask=difference(prior,current);
        if(difference(actual,current)||audit.next(i,cursor)!=mask)
            rv::Comparison::fail(expected.source.sites[i],0,-1,"stored source or link mask");
        changed+=mask!=0;changedRecords+=std::popcount(mask);
        for(int f=0;f<2;++f){
            auto value=got.image.get(i,f);
            auto& target=expected.image[i][f];
            if(!equal(value,target))rv::Comparison::fail(expected.source.sites[i],f,-1,"compact colour or pick");
            screen+=value.selected.screen;
            changedFrames+=bool(mask&(255u<<(8*f)));
        }
        return mask;
    }
    void finish(const char* label,const Audit& audit,long n)const{
        check(cursor==audit.index.size()&&long(cursor)==changed,"unchecked mask");
        cout<<"compactMatch stage="<<label<<" records="<<16*n<<" frames="<<2*n
            <<" screen="<<screen<<" underlyingOrSky="<<2*n-screen
            <<" changedSites="<<changed<<" changedFrames="<<changedFrames
            <<" changedRecords="<<changedRecords<<" mismatches=0\n";
    }
};

inline void verify(const World& w,const char* cold,const char* first,const char* second,
                   const Resident& saved,const Resident& final,Audit& a,Audit& b,Audit& c){
    // Reload A solely for independent mask truth. In particular, C's
    // mask is computed against FRESH1, not the current or original store.
    const Pair original(cold);
    const Fresh B(w,first,"freshB",b,&a);
    const Fresh C(w,second,"freshC",c);
    const auto n=original.sites.size();
    check(original.first==200&&n==saved.source.size()&&n==final.source.size(),"stored sample size changed");
    Verified ab,bc;
    Changes changes;
    for(size_t i=0;i<n;++i){
        auto& old=original.data()[i];
        uint16_t x=ab.site(i,old,B,saved,b);
        uint16_t y=bc.site(i,B.source.data()[i],C,final,c);
        changes.add(x,y,difference(old,C.source.data()[i]));
    }
    ab.finish("B",b,long(n));bc.finish("C",c,long(n));changes.print();
}
} // namespace room::chain

int main(int argc,char** argv)try{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    room::check(argc==6||argc==7,"expected COLD PATCH1 PATCH2 FRESH1 FRESH2 [NEW_PREVIEW_DIR]");
    room::revision::checkControls();
    room::revision::refillControls();
    room::revision::lightControls();
    pqbeam::storeControls();
    room::chain::checkControls();
    const room::World w(std::cin);
    room::chain::Audit a,b,c;
    room::chain::Resident state(argv[1]);
    room::chain::start(w,state,a);
    state.seal("A");
    room::chain::update(w,state,b,argv[2],"B");
    state.seal("B");
    const room::chain::Resident savedB(state); // deep copy for audit only
    room::chain::update(w,state,c,argv[3],"C");
    state.seal("C");
    std::cout<<"compactAuditOnly snapshotB="<<savedB.bytes()
             <<" masksB="<<b.maskBytes()<<" masksC="<<c.maskBytes()<<std::endl;
    if(argc==7){
        room::check(std::filesystem::create_directory(argv[6]),"need new preview directory");
        room::chain::preview(savedB,"B",argv[6]);
        room::chain::preview(state,"C",argv[6]);
    }
    room::chain::verify(w,argv[1],argv[4],argv[5],savedB,state,a,b,c);
    std::cout<<"PASS compact sites="<<state.source.size()<<" revisions=2\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL classroom compact: "<<e.what()<<'\n';
    return 1;
}
