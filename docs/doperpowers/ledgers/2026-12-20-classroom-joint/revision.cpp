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

#include "../../../../perf/c11/pq_incremental/n1/beam_patch.h"
#include "revision-controls.h"
#include "revision-check.h"

namespace room::revision {
// Only the overlay changes. The ordered underlying hits for each
// integer opening are invariant, including sites behind opaque paint.
inline Openings query(const World& w,const Pair& src,RayBill& cost){
    Openings hits(src.sites.size());
    for(int f=0;f<2;++f){
        Camera c(59+f);
        for(size_t i=0;i<hits.size();++i)for(int s=0;s<4;++s){
            auto ray=md::rayAt(c,src.sites[i],md::lanes[s]);
            hits[i][f][s]=nearest(w,c,ray,cost);
        }
    }
    return hits;
}

// Capacity of the actual retained data, excluding allocator overhead.
// The paired coral output and linear audit sums are included.
inline size_t payload(const Pair& src){
    size_t bytes=sizeof(src)+src.sites.capacity()*sizeof(Pixel)+src.data().capacity()*sizeof(pqbeam::Site);
    for(auto& site:src.data())for(auto& r:site.steps)bytes+=r.edges.capacity()*sizeof(pqbeam::Edge);
    return bytes;
}
template<class T> size_t held(const vector<T>& v){return sizeof(v)+v.capacity()*sizeof(T);}

struct Usage {
    boundary::Geometry geometry;
    bt::Cost cost;
    long opaque=0,visits=0,peakStreams=0;
    void print(const char* name,long n)const{
        check(visits==16*n&&geometry.visible+opaque==visits&&cost.runs.steps==visits,
              "revision exposure bill");
        cout<<"revisionColour "<<name<<" sites="<<n<<" records="<<visits
            <<" opaque="<<opaque<<" peakStreamBytes="<<peakStreams<<'\n';
        geometry.print();cost.print(bt::All,visits-opaque,2*n);
    }
};

// Audit only. Not available to the patch receiver or repair renderer.
struct Masks {uint16_t proved=0,single=0;};
inline Image render(const World& w,const Pair& src,const Openings& hits,
                    const vector<size_t>* map,Usage& b,vector<Masks>* trace=nullptr){
    const size_t n=src.sites.size();
    check(src.first==200&&(map?map->size():hits.size())==n,"revision input shape");
    Image image(n);
    if(trace)trace->resize(n);
    if(!n)return image;
    for(int f=0;f<2;++f){
        vector<ink::Runs> streams(n);
        b.peakStreams=std::max(b.peakStreams,long(streams.capacity()*sizeof(ink::Runs)));
        for(int j=0;j<8;++j){
            Camera c=bt::pose(f,j);
            vector<joint::Input> rows;rows.reserve(n);
            vector<bool> boundaries(n,false);
            for(size_t i=0;i<n;++i){
                auto d=src.read(i,f,j);
                check(!d.cut&&d.screen.a>=0&&d.screen.a<=1,"unexpected beam record");
                rows.push_back(d);
                boundaries[i]=d.screen.a<1&&src.step(i,f,j).type==Type::Boundary;
            }
            auto cells=b.geometry.solve(w,c,src.sites,rows,boundaries);
            check(cells.size()==n,"revision visibility population");
            for(size_t i=0;i<n;++i){
                auto& state=rows[i].screen;
                auto p=src.sites[i];
                auto& cell=cells[i];
                ++b.visits;
                Light value;
                if(state.a==1)++b.opaque;
                else{
                    check(src.step(i,f,j).type!=Type::Zero,"visible zero transmission");
                    if(trace){
                        auto bit=uint16_t(1u<<(8*f+j));
                        if(cell.uniform)(*trace)[i].proved|=bit;
                        if(cell.cut.whole.size()==1)(*trace)[i].single|=bit;
                    }
                    if(boundaries[i]){
                        boundary::Mass m;
                        value=b.cost.apply(w,c,p,src.edges(i,f,j),cell.pieces,m);
                    }else value=b.cost.whole(w,c,p,cell.cut.whole);
                }
                streams[i].add(state,value,b.cost.runs);
            }
        }
        for(size_t i=0;i<n;++i){
            size_t h=map?map->at(i):i;
            auto& out=image[i][f];auto& stream=streams[i];
            out.codes=stream.finish(b.cost.runs);
            out.linear={stream.closedBase,stream.closedEdit};
            out.selected=pick(src.step(i,f,0).owner,hits.at(h)[f]);
        }
    }
    return image;
}

struct Cold {
    Pair src;
    RayBill bill;
    Openings hits;
    vector<Masks> trace;
    Image output;
    Cold(const World& w,const char* file,const char* name,bool donor):src(file){
        cout<<"revisionBegin "<<name<<" first="<<src.first<<" sites="<<src.sites.size()<<std::endl;
        check(src.first==200&&src.sites.size()==16200,"expected complete illustration pair");
        hits=query(w,src,bill);
        check(bill.rays==8*long(src.sites.size()),"incomplete opening");
        Usage work;
        output=render(w,src,hits,nullptr,work,donor?&trace:nullptr);
        bill.print("revisionOpening");
        work.print(name,long(src.sites.size()));
        cout<<"revisionFull "<<name<<" sourceBytes="<<payload(src)<<" hitBytes="<<held(hits)
            <<" imageBytes="<<held(output)<<" auditMaskBytes="<<trace.capacity()*sizeof(Masks)
            <<" totalBytes="<<payload(src)+held(hits)+held(output)<<std::endl;
    }
};

// Sorted replacements over the immutable cold image. No dense copy,
// donor rewrite, lookup against a revised picture or retained film.
struct Overlay {
    Pair src;
    vector<size_t> index;
    vector<uint16_t> masks;
    Image output;
    Overlay(const World& w,const Cold& old,pqbeam::Delta&& delta)
        :src(std::move(delta.changed),old.src.first),index(std::move(delta.index)),
         masks(std::move(delta.bits)){
        size_t n=index.size();
        check(n>0,"empty delta for known motion");
        check(n==masks.size()&&n==src.sites.size(),"delta cardinality");
        for(size_t i=0;i<n;++i){
            check(masks[i]&&(!i||index[i]>index[i-1])&&
                  old.src.sites.at(index[i])==src.sites[i],"invalid sparse index");
        }
        Usage work;
        output=render(w,src,old.hits,&index,work);
        work.print("patch",long(n));
        cout<<"revisionSealed changed="<<n<<" inherited="<<old.src.sites.size()-n
            <<" openingQueries=0 reusedHits="<<8*old.hits.size()
            <<" sourceBytes="<<payload(src)<<" imageBytes="<<held(output)
            <<" indexBytes="<<held(index)+held(masks)
            <<" totalBytes="<<payload(src)+held(output)+held(index)+held(masks)<<std::endl;
    }
};

// Post-hoc opportunities, NOT reused work. Count only the repaired
// histories. No subtraction from the measured geometry or shade bill.
struct Opportunities {
    long records=0,hidden=0,reveals=0,sameInput=0,boundaryToConstant=0;
    long constantToBoundary=0,changedBoundary=0,proved=0,lateSingle=0,multiple=0;
    long runs=0,sameExtent=0,retained=0,members=0,runMisses=0;
    long multipleToBoundary=0,lateToBoundary=0;
    void add(const Pair& old,size_t slot,const Pair& revised,size_t i,const Masks& history){
        for(int f=0;f<2;++f){
            array<ink::State,8> before{},after{};
            array<bool,8> sameT{};
            for(int j=0;j<8;++j){
                ++records;
                const auto& a=old.step(slot,f,j);const auto& b=revised.step(i,f,j);
                before[j]=old.read(slot,f,j).screen;after[j]=revised.read(i,f,j).screen;
                if(after[j].a==1){++hidden;continue;}
                if(before[j].a==1){++reveals;continue;}
                if(sameField(a,b)){sameT[j]=true;++sameInput;continue;}
                if(b.type==Type::Constant)++boundaryToConstant;
                else if(a.type==Type::Constant)++constantToBoundary;
                else ++changedBoundary;
                auto bit=1u<<(8*f+j);
                if(history.proved&bit)++proved;
                else if(history.single&bit){
                    ++lateSingle;
                    lateToBoundary+=a.type==Type::Constant;
                }else{
                    ++multiple;
                    multipleToBoundary+=a.type==Type::Constant;
                }
            }
            for(int start=0,end;start<8;start=end){
                end=start+1;
                while(end<8&&after[end]==after[start])++end;
                if(after[start].a==1)continue;
                ++runs;
                bool extent=(!start||!(before[start-1]==before[start]))&&
                            (end==8||!(before[end]==before[start]));
                bool eligible=true;
                for(int j=start;j<end;++j){
                    extent&=before[j]==before[start];
                    eligible&=sameT[j];
                }
                sameExtent+=extent;
                if(extent&&eligible){++retained;members+=end-start;}
                else runMisses+=end-start;
            }
        }
    }
    void print(long n)const{
        long different=boundaryToConstant+constantToBoundary+changedBoundary;
        check(records==16*n&&hidden+reveals+sameInput+different==records&&
              proved+lateSingle+multiple==different&&members+runMisses==records-hidden,
              "reuse census incomplete");
        cout<<"revisionOpportunityOnly records="<<records<<" hiddenNow="<<hidden
            <<" revealed="<<reveals<<" identicalLightInput="<<sameInput
            <<" boundaryToConstant="<<boundaryToConstant<<" constantToBoundary="<<constantToBoundary
            <<" changedBoundary="<<changedBoundary<<" differingProved="<<proved
            <<" differingLateSingle="<<lateSingle<<" differingMultiple="<<multiple
            <<" constantToBoundaryMultiple="<<multipleToBoundary
            <<" constantToBoundaryLateSingle="<<lateToBoundary
            <<" visibleRuns="<<runs<<" sameExtent="<<sameExtent<<" sameExtentAndInput="<<retained
            <<" coveredSteps="<<members<<" uncoveredSteps="<<runMisses<<'\n';
    }
};

inline void verify(const Cold& old,const Overlay& patch,const Cold& fresh){
    check(old.src.first==fresh.src.first&&old.src.sites==fresh.src.sites,"fresh site drift");
    Comparison audit;
    size_t j=0;
    for(size_t i=0;i<old.src.sites.size();++i){
        bool changed=j<patch.index.size()&&patch.index[j]==i;
        audit.site(old.src.sites[i],old.src.data()[i],
                   changed?patch.src.data()[j]:old.src.data()[i],fresh.src.data()[i],
                   changed?patch.masks[j]:0,old.hits[i],fresh.hits[i],old.output[i],
                   changed?patch.output[j]:old.output[i],fresh.output[i]);
        j+=changed;
    }
    check(j==patch.index.size(),"unconsumed sparse row");
    audit.print(long(old.src.sites.size()),long(j));
    Opportunities next;
    for(size_t i=0;i<patch.index.size();++i){
        auto slot=patch.index[i];
        next.add(old.src,slot,patch.src,i,old.trace[slot]);
    }
    next.print(long(j));
}
} // namespace room::revision

int main(int argc,char** argv)try{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    room::check(argc==4,"expected COLD PATCH FRESH");
    room::revision::checkControls();
    room::revisionControls();
    pqbeam::patchControls();
    room::joint::sparseControls();
    room::boundary::polygonControls();
    const room::World w(std::cin);
    const room::revision::Cold cold(w,argv[1],"cold",true);
    const room::revision::Overlay patch(w,cold,pqbeam::apply(argv[2],cold.src.data()));
    // Only now may the comparison read the independent render input.
    const room::revision::Cold fresh(w,argv[3],"fresh",false);
    room::revision::verify(cold,patch,fresh);
    std::cout<<"PASS revision sites="<<cold.src.sites.size()<<" changed="<<patch.index.size()<<'\n';
}catch(const std::exception& e){
    std::cerr<<"FAIL classroom revision: "<<e.what()<<'\n';
    return 1;
}
