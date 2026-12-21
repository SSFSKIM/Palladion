#pragma once
// Private, fixed preset and validated C11 snapshots only. The driver
// binds actual times and packages. Slot 0 is the opening, 1..8 the
// pilot, 9..24 the chronological complement. No B strips in planning.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "palladion/ir/keys.h"
#include "palladion/ir/snapshot.h"
#include "palladion/render/tier0/overlay.h"
#include "cpp/media/tests/delivery/geometry_local.h"
#include "cpp/render/tier0/tests/snapshot_scene.h"

namespace pqlift24::support_detail {
namespace t=palladion::render::tier0;
namespace l=t::lift;
namespace s=palladion::schema;
namespace ir=palladion::ir;
using U=std::uint32_t;
using IDs=std::vector<U>;
constexpr U W=1920,H=1080,cols=W/64,rows=H/4,slots=25,complete=(1u<<slots)-1;
constexpr size_t MiB=1u<<20;
using Bands=std::array<U,rows>;
static_assert(std::endian::native==std::endian::little && cols<32 && rows<1024);
inline void ensure(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
inline size_t cap(const auto& a){return a.capacity()*sizeof(a.front());}
inline size_t heap(const t::OverlayLists& lists){
    size_t n=cap(lists.steps);
    for(const auto& list:lists.steps)n+=cap(list.draws);
    for(const auto& path:lists.paths)n+=sizeof(path)+cap(path.verbs())+cap(path.points());
    return n;
}
struct Inputs {
    const s::FrameSnapshot &opening,&pilot,&extra;
    const s::FrameSnapshot& batch(U k)const{
        ensure(k<slots,"lift slot");
        return !k?opening:k<=8?pilot:extra;
    }
    const s::OverlayStep& step(U k)const{
        return *batch(k).overlay()->steps()->Get(!k?0:k<=8?k-1:k-9);
    }
    const s::Draw2D& draw(U k,U i)const{return *step(k).draws()->Get(i);}
};

struct Work {
    size_t hashes=0,strokes=0,points=0;
    void report()const{
        std::cout<<" draw_hashes="<<hashes<<" ordinal_input_B="<<36*hashes
                 <<" input_strokes="<<strokes<<" bound_points="<<points;
    }
};
struct Shape {
    ir::Hash view,tier;
    U count=0;
    explicit Shape(Inputs in){
        for(U k:{0u,1u,9u}){
            const auto& b=in.batch(k);
            auto empty=[](auto p){return !p || p->size()==0;};
            ensure(b.view() && b.tier1() && b.overlay() && b.overlay()->steps() &&
                   b.overlay()->steps()->size()==(!k?1u:k==1?8u:16u) &&
                   empty(b.tier1()->cards()) && empty(b.tier1()->draws()),"lift pose domain");
            const auto v=ir::canonical_hash(*b.view()),t1=ir::canonical_hash(*b.tier1());
            if(!k){view=v;tier=t1;}
            ensure(v==view && t1==tier,"lift batch view");
        }
        for(U k=0;k<slots;++k){
            const auto* list=in.step(k).draws();
            ensure(list && list->size() && list->size()<=4096,"lift ordinal budget");
            if(!k)count=list->size();
            ensure(list->size()==count,"lift changed ordinal extent");
        }
    }
    bool operator==(const Shape&)const=default;
};

// Match geometry_rows.cpp's shutter-wide commitment. Draw2D.entity
// is non_semantic for colour; by itself it can invalidate a click.
inline ir::Hash signature(Inputs in,U i,Work& work){
    std::array<uint8_t,36*slots> input;
    for(U k=0;k<slots;++k){
        const auto& d=in.draw(k,i);
        const auto h=ir::canonical_hash(d);
        const U owner=d.entity();
        std::memcpy(input.data()+36*k,h.bytes.data(),32);
        std::memcpy(input.data()+36*k+32,&owner,4);
        ++work.hashes;
        work.strokes+=d.stroke()!=nullptr;
    }
    return ir::blake3(input);
}

// Bound actual outlines under the original float transform. These are
// stock-only boxes: y is the stock bucket range, x includes its guard.
// A contour that encloses the tile must survive even with no local leg.
inline U box(const t::Draw& d,Work& work){
    ensure(d.path,"missing expanded path");
    if(d.color[3])work.points+=d.path->points().size();
    const auto b=l::bounds(d,{0,0,int(cols),int(rows)},64);
    return U(b.l)|(U(b.r)<<6)|(U(b.t)<<12)|(U(b.b)<<22);
}
inline bool walk(U packed,size_t& visits,auto visit){
    const U mask=(1u<<((packed>>6)&63))-(1u<<(packed&63));
    for(U y=(packed>>12)&1023;y<(packed>>22);++y){
        ++visits;
        if(visit(y,mask))return true;
    }
    return false;
}
struct Slot {
    ir::Hash hash;
    std::array<U,slots> boxes;
    bool operator==(const Slot&)const=default;
};
static_assert(sizeof(Slot)==32+4*slots);
class Support {
    friend class Plan;
    Shape shape;
    std::vector<Slot> records;
    Work work;
    U captured=0;
    bool sealed=false;
    ir::Hash digest;
    ir::Hash commitment()const{
        return ir::blake3(std::span<const uint8_t>(
            reinterpret_cast<const uint8_t*>(records.data()),records.size()*sizeof(Slot)));
    }
    // Plan has already computed the exact per-ordinal signatures and
    // bounds. Only accept a complete new generation, never a parent link.
    Support(Shape domain,std::vector<Slot>&& all)
        :shape(domain),records(std::move(all)),captured(complete){
        ensure(records.size()==shape.count,"incomplete successor");
        seal();
    }
public:
    explicit Support(Inputs in):shape(in),records(shape.count){
        for(U i=0;i<shape.count;++i)records[i].hash=signature(in,i,work);
    }
    Support(const Support&)=delete;
    Support& operator=(const Support&)=delete;
    Support(Support&&)=default;
    Support& operator=(Support&&)=default;
    void capture(U k,const t::DisplayList& list){
        ensure(!sealed && k<slots && !(captured&(1u<<k)) &&
               list.width==int(W) && list.height==int(H) &&
               list.draws.size()==records.size(),"wrong lift capture");
        for(U i=0;i<shape.count;++i)records[i].boxes[k]=box(list.draws[i],work);
        captured|=1u<<k;
    }
    void seal(){
        ensure(!sealed && captured==complete,"missing or repeated cold capture");
        digest=commitment();
        sealed=true;
    }
    // The caller keeps this by value with the current editor generation.
    // Record count is implicit in the fixed-stride commitment's length.
    ir::Hash key()const{
        ensure(sealed && records.size()==shape.count,"no current lift support");
        const std::array<ir::Hash,3> input{shape.view,shape.tier,digest};
        static_assert(sizeof(input)==96);
        return ir::blake3({reinterpret_cast<const uint8_t*>(input.data()),sizeof(input)});
    }
    // Post-publication only. No plan, selected lists or candidate
    // hashes feed the independent stock expansion, even for stills.
    void verifyFresh(Inputs in,const t::PathResource& fetch,bool log=true)const{
        Support fresh(in);
        size_t fetched=0,peak=0,total=0;
        for(U k:{0u,1u,9u}){
            t::OverlayLists lists;
            t::overlay_lists(in.batch(k),W,H,[&](const s::Hash256& h){
                auto data=fetch(h);
                fetched+=data.size();
                return data;
            },t::kFlattenTolerance,lists);
            ensure(lists.steps.size()==in.batch(k).overlay()->steps()->size(),"fresh slot extent");
            const size_t n=heap(lists);
            peak=std::max(peak,n);
            total+=n;
            for(U j=0;j<lists.steps.size();++j)fresh.capture(k+j,lists.steps[j]);
        }
        fresh.seal();
        const auto expected=fresh.key();
        ensure(shape==fresh.shape && records==fresh.records && key()==expected,
               "incremental support differs from cold rebuild");
        if(!log)return;
        const size_t n=records.size()*sizeof(Slot);
        std::cout<<"liftSupportFresh key="<<expected.hex()<<" ordinals="<<shape.count
                 <<" boxes="<<slots*shape.count<<" record_compare_read_B="<<2*n
                 <<" proof_input_B="<<n<<" key_input_B=192 fetched_B="<<fetched
                 <<" cumulative_lists_B="<<total<<" peak_list_B="<<peak
                 <<" fresh_support_B="<<fresh.bytes();
        fresh.work.report();
        std::cout<<'\n';
    }
    size_t bytes()const{return sizeof(*this)+cap(records);}
    void report()const{
        ensure(sealed,"unsealed support");
        std::cout<<"liftSupport slots="<<slots<<" ordinals="<<shape.count
                 <<" records_B="<<records.size()*sizeof(Slot)<<" retained_B="<<bytes()
                 <<" digest="<<digest.hex();
        work.report();
        std::cout<<'\n';
    }
};

// A single B gather is either for discovery (all changed ordinals)
// or for one pose's unchanged overlaps. Only discovery lists survive
// planning. The old boxes of unchanged ordinals are also valid at B.
struct Gather {
    size_t draws=0,strokes=0,calls=0,resources=0,packed=0,peakPacket=0,totalLists=0,peakList=0;
    void report(const char* role)const{
        std::cout<<"liftGather role="<<role<<" calls="<<calls<<" draws="<<draws
                 <<" strokes="<<strokes<<" path_B="<<resources<<" snapshot_B="<<packed
                 <<" peak_snapshot_B="<<peakPacket<<" cumulative_lists_B="<<totalLists
                 <<" peak_list_B="<<peakList<<'\n';
    }
};
class Plan {
    const Support& old;
    ir::Hash predecessor;
    Inputs in;
    t::PathResource fetch;
    t::ThreadPool& pool;
    IDs moved,dirty,departed;
    std::vector<uint8_t> changed;
    // Same compact order as moved and each mobile list. Includes
    // changes with no visible tile, e.g. a wholly offscreen edit.
    std::vector<Slot> replacements;
    std::array<t::OverlayLists,slots> mobile;
    Bands both{};
    size_t bands=0,prior=0,after=0,mobileBytes=0,boxReads=0,probes=0;
    size_t bucketed=0,swept=0,segments=0,emitted=0,emitBytes=0,commands=0,clears=0;
    size_t packedBytes=0,peakStrip=0,peakStage=0,peakRows=0;
    U built=0;
    Work work;
    Gather discovery,overlap;

    U before(U i,U k){
        boxReads+=sizeof(U);
        return old.records[i].boxes[k];
    }
    // Equivalent to geometry_rows.cpp::Input::expand. The ordinary
    // bridge reads the exact current view, path, scene_map and style.
    void expand(U k,const IDs& ids,t::OverlayLists& result,Gather& bill){
        if(ids.empty())return;
        ensure(ids.size()<=512,"lift gather budget");
        s::FrameSnapshotT part;
        part.view.reset(in.batch(k).view()->UnPack());
        part.overlay=std::make_unique<s::OverlaySectionT>();
        auto& step=part.overlay->steps.emplace_back(std::make_unique<s::OverlayStepT>());
        step->draws.reserve(ids.size());
        for(U i:ids){
            const auto& d=in.draw(k,i);
            bill.strokes+=d.stroke()!=nullptr;
            step->draws.emplace_back(d.UnPack());
        }
        flatbuffers::FlatBufferBuilder fbb;
        fbb.ForceDefaults(true);
        fbb.Finish(s::FrameSnapshot::Pack(fbb,&part));
        const size_t length=fbb.GetSize();
        ensure(length<=2*MiB,"lift gather snapshot");
        ++bill.calls;
        bill.draws+=ids.size();
        bill.packed+=length;
        bill.peakPacket=std::max(bill.peakPacket,length);
        const auto& partial=*flatbuffers::GetRoot<s::FrameSnapshot>(fbb.GetBufferPointer());
        t::overlay_lists(partial,W,H,[&](const s::Hash256& h){
            auto data=fetch(h);
            bill.resources+=data.size();
            return data;
        },t::kFlattenTolerance,result);
        ensure(result.steps.size()==1 && result.steps.front().draws.size()==ids.size(),
               "lift reordered gather");
        const size_t n=heap(result);
        ensure(n<=8*MiB,"lift selected list");
        bill.totalLists+=n;
        bill.peakList=std::max(bill.peakList,n);
    }
public:
    Plan(const Support& a,Inputs b,t::PathResource resource,t::ThreadPool& workers)
        :old(a),predecessor(a.key()),in(b),fetch(std::move(resource)),pool(workers){
        ensure(old.shape==Shape(in) && old.commitment()==old.digest,"lift donor mismatch");
        changed.resize(old.shape.count);
        for(U i=0;i<old.shape.count;++i){
            const auto hash=signature(in,i,work);
            if(hash==old.records[i].hash)continue;
            ensure(moved.size()<256,"lift changed ordinal budget");
            if(moved.empty())replacements.reserve(std::min(256u,old.shape.count));
            replacements.push_back({hash,{}});
            moved.push_back(i);
            changed[i]=1;
        }
        Bands previous{},current{};
        auto mark=[&](Bands& rowsOut,U packed){
            walk(packed,probes,[&](U y,U bits){rowsOut.at(y)|=bits;return false;});
        };
        for(U k=0;k<slots;++k){
            expand(k,moved,mobile[k],discovery);
            mobileBytes+=heap(mobile[k]);
            ensure(mobileBytes<=16*MiB,"lift discovery storage");
            for(U v=0;v<moved.size();++v){
                mark(previous,before(moved[v],k));
                const U bound=box(mobile[k].steps.front().draws[v],work);
                replacements[v].boxes[k]=bound;
                mark(current,bound);
            }
        }
        for(U y=0;y<rows;++y){
            prior+=std::popcount(previous[y]);
            after+=std::popcount(current[y]);
            both[y]=previous[y]|current[y];
            bands+=both[y]!=0;
            for(U bits=both[y];bits;bits&=bits-1){
                ensure(dirty.size()<2048,"lift tile budget");
                const U x=std::countr_zero(bits),id=y*cols+x;
                dirty.push_back(id);
                if(!(current[y]&(1u<<x)))departed.push_back(id);
            }
        }
        ensure(dirty.size()==after+departed.size(),"lift union");
    }
    const IDs& tiles()const{return dirty;}
    const IDs& oldOnly()const{return departed;}
    size_t bytes()const{
        return sizeof(*this)+cap(moved)+cap(dirty)+cap(departed)+cap(changed)+
               cap(replacements)+mobileBytes;
    }

    // The expected key comes from the caller's current publication,
    // not the Plan. Leave the donor intact until the editor commits.
    Support successor(const ir::Hash& expected,bool log=true)const{
        ensure(expected==predecessor && old.key()==predecessor,"wrong lift predecessor");
        ensure(dirty.empty() || built==complete,"incomplete lift repair");
        std::vector<Slot> all;
        all.reserve(changed.size());
        size_t j=0;
        for(U i=0;i<changed.size();++i)
            all.push_back(changed[i]?replacements.at(j++):old.records[i]);
        ensure(j==replacements.size(),"unconsumed support changes");
        Support next(old.shape,std::move(all));
        if(log){
            const size_t n=changed.size()*sizeof(Slot),update=j*sizeof(Slot);
            std::cout<<"liftSuccessor prior="<<predecessor.hex()<<" key="<<next.key().hex()
                     <<" retained_ordinals="<<changed.size()-j<<" replaced_ordinals="<<j
                     <<" replaced_boxes="<<j*slots<<" mask_read_B="<<changed.size()
                     <<" inherited_read_B="<<n-update<<" replacement_read_B="<<update
                     <<" records_written_B="<<n<<" proof_input_B="<<n<<" key_input_B=192"
                     <<" extra_expansions=0 extra_draw_hashes=0 retained_B="<<next.bytes()
                     <<" plan_and_both_supports_B="<<bytes()+old.bytes()+next.bytes()<<'\n';
        }
        return next;
    }

    t::StripBuffer build(U k){
        ensure(!dirty.empty() && k<slots && !(built&(1u<<k)),"empty or repeated lift build");
        ensure(k<=8 || (built&0x1feu)==0x1feu,"side before pilot");
        ensure(old.key()==predecessor,"changed lift donor during repair");
        IDs still;
        for(U i=0;i<changed.size();++i)
            if(!changed[i] && walk(before(i,k),probes,[&](U y,U mask){return (both.at(y)&mask)!=0;}))
                still.push_back(i);
        ensure(moved.size()+still.size()<=512,"lift overlap budget");
        t::OverlayLists stationary;
        expand(k,still,stationary,overlap);
        // No edge clipping or paint inference. Even a buried draw or
        // nonpainting contact can affect classification of a neighbour.
        t::DisplayList selected{int(W),int(H),{}};
        selected.draws.reserve(moved.size()+still.size());
        size_t i=0,j=0;
        while(i<moved.size() || j<still.size()){
            if(j==still.size() || (i<moved.size() && moved[i]<still[j]))
                selected.draws.push_back(mobile[k].steps.front().draws[i++]);
            else
                selected.draws.push_back(stationary.steps.front().draws[j++]);
        }
        l::Rows cost;
        l::LocalRows local(pool);
        auto patch=local.assemble(selected,dirty,cost);
        ensure(cost.strips==bands && cost.grid==dirty.size() && patch.width==64 &&
               patch.height==4*int(dirty.size()) && patch.tiles.size()==4*dirty.size() &&
               !patch.stats.gap_violations,"wrong lift packing");
        const size_t workspace=local.workspace()+cost.temp;
        const size_t strip=sizeof(patch)+cap(patch.positions)+cap(patch.tiles)+cap(patch.commands)+
                           cap(patch.data)+cap(patch.paints)+cap(patch.simple)+cap(patch.complex);
        ensure(workspace<=64*MiB && strip<=16*MiB,"lift assembly storage");
        const size_t staging=workspace+strip+bytes()+heap(stationary)+cap(selected.draws)+cap(still);
        peakStage=std::max(peakStage,staging);
        peakRows=std::max(peakRows,workspace);
        peakStrip=std::max(peakStrip,strip);
        bucketed+=cost.total_sweeps;
        swept+=cost.sweeps;
        segments+=patch.stats.segments;
        emitted+=cost.emitted;
        emitBytes+=cost.emitted_bytes;
        commands+=patch.commands.size()/2;
        clears+=cost.clears;
        packedBytes+=4*(patch.tiles.size()+patch.commands.size()+patch.data.size()+
                        patch.simple.size()+patch.complex.size())+patch.paints.size()*sizeof(t::Paint)+
                        patch.positions.size()*sizeof(t::SamplePosition);
        built|=1u<<k;
        return patch;
    }
    void report()const{
        discovery.report("discovery");
        overlap.report("overlap");
        std::cout<<"liftPlan changed_ordinals="<<moved.size()<<" prior="<<prior<<" current="<<after
                 <<" union_tiles="<<dirty.size()<<" old_only="<<departed.size()
                 <<" new_only="<<dirty.size()-prior<<" rows="<<bands<<" box_reads_B="<<boxReads
                 <<" row_probes="<<probes<<" proof_read_B="<<old.records.size()*sizeof(Slot)
                 <<" signature_read_B="<<old.records.size()*sizeof(ir::Hash)
                 <<" key_input_B="<<96*(1+std::popcount(built))
                 <<" replacement_init_B="<<replacements.size()*sizeof(Slot)
                 <<" replacement_box_write_B="<<replacements.size()*slots*sizeof(U)
                 <<" replacement_capacity_B="<<cap(replacements)
                 <<" retained_B="<<bytes()<<" discovery_lists_B="<<mobileBytes
                 <<" planning_bands_B="<<2*sizeof(Bands);
        work.report();
        std::cout<<"\nliftRows builds="<<std::popcount(built)<<" strips="<<bands*std::popcount(built)
                 <<" bucketed="<<bucketed<<" swept="<<swept<<" segments="<<segments
                 <<" emitted="<<emitted<<" emitted_B="<<emitBytes<<" packed_commands="<<commands
                 <<" clears="<<clears<<" packed_B="<<packedBytes<<" peak_strip_B="<<peakStrip
                 <<" peak_workspace_B="<<peakRows<<" peak_assembly_parts_B="<<peakStage<<'\n';
    }
};

// A last-side-only move, an opening-only entity edit, a common
// enclosing paint below them and an unrelated draw. No old list,
// path, snapshot pointer or resource survives the cold lambda.
inline void supportControls(){
    namespace fixture=tier0_test;
    using Files=std::array<std::vector<uint8_t>,3>;
    auto make=[](bool edited,bool hidden=false){
        Files out;
        for(int part=0;part<3;++part){
            fixture::SnapshotScene scene(1920,1080);
            for(int j=0;j<(part==0?1:part==1?8:16);++j){
                auto& step=scene.step();
                auto rect=[&](float x,float y,float w,float h,U id){
                    fixture::Outline p;
                    p.move(x-960,540-y).line(x+w-960,540-y).line(x+w-960,540-y-h)
                     .line(x-960,540-y-h).close();
                    step.draws.push_back(fixture::inline_draw(p,{0,0,1,1},1,id));
                };
                rect(790,300,170,100,7);
                // Width, not just the centreline, reaches column 16.
                const float x=part==2 && j==15 ? (edited?1022.f:730.f) : 834.f;
                fixture::Outline line;
                line.move(x-960,198).line(x-960,184);
                auto d=fixture::inline_draw(line,{1,0,0,1},1,19);
                d->stroke=std::make_unique<s::StrokeT>();
                d->stroke->width=8;
                d->stroke->cap=s::LineCap::Round;
                d->stroke->join=s::LineJoin::Round;
                step.draws.push_back(std::move(d));
                rect(918,340,8,16,edited && !part ? 0 : 81);
                rect(50+float(j),200,8,8,91);
                rect(-120,-90,8,8,hidden?37:38);
            }
            out[part]=scene.pack();
        }
        return out;
    };
    auto inputs=[](const Files& data){
        auto at=[&](int i)->const s::FrameSnapshot&{
            return *flatbuffers::GetRoot<s::FrameSnapshot>(data[i].data());
        };
        return Inputs{at(0),at(1),at(2)};
    };
    const t::PathResource fetch=[](const s::Hash256&)->std::span<const uint8_t>{
        throw std::logic_error("unexpected fixture resource");
    };
    const auto prior=[&]{
        const auto data=make(false);
        const auto a=inputs(data);
        Support cold(a);
        for(U k:{0u,1u,9u}){
            t::OverlayLists lists;
            t::overlay_lists(a.batch(k),W,H,fetch,t::kFlattenTolerance,lists);
            for(U j=0;j<lists.steps.size();++j)cold.capture(k+j,lists.steps[j]);
        }
        cold.seal();
        return cold;
    }();
    t::ThreadPool pool(1);
    const auto equal=make(false),change=make(true);
    Support missing(inputs(equal));
    bool refused=false;
    try{missing.seal();}catch(const std::runtime_error&){refused=true;}
    ensure(refused,"accepted missing support");
    Plan clean(prior,inputs(equal),fetch,pool);
    ensure(clean.tiles().empty() && clean.oldOnly().empty(),"identical damage");
    const auto aKey=prior.key();
    auto held=clean.successor(aKey,false);
    ensure(held.key()==aKey,"held support changed");
    // An empty patch does not imply equal support: an offscreen
    // ordinal can change its identity without touching the raster.
    const auto hidden=make(false,true);
    Plan invisible(prior,inputs(hidden),fetch,pool);
    ensure(invisible.tiles().empty(),"offscreen patch");
    const auto unseen=invisible.successor(aKey,false);
    ensure(unseen.key()!=aKey,"lost invisible identity edit");
    unseen.verifyFresh(inputs(hidden),fetch,false);
    auto rejects=[](auto run){
        try{run();}catch(const std::runtime_error&){return true;}
        return false;
    };
    Plan edit(prior,inputs(change),fetch,pool);
    ensure(rejects([&]{edit.successor(aKey,false);}),"accepted incomplete edit");
    const auto& tiles=edit.tiles();
    auto slot=[&](U x,U y){
        const auto id=y/4*cols+x/64;
        auto it=std::lower_bound(tiles.begin(),tiles.end(),id);
        ensure(it!=tiles.end() && *it==id,"missing damage");
        return size_t(it-tiles.begin())*256+(y%4)*64+x%64;
    };
    const auto gone=slot(730,346),arrive=slot(1025,346),tap=slot(920,346);
    ensure(std::binary_search(edit.oldOnly().begin(),edit.oldOnly().end(),tiles[gone/256]),
           "missing departure");
    for(U k=0;k<25;++k){
        const auto fb=edit.build(k);
        if(k!=0 && k!=1 && k!=24)continue;
        t::Overlay local;
        t::resolve(fb,pool,local);
        ensure(local.entity.at(gone)==0 && !fb.tiles.at(4*(gone/256)+1),"missing clear");
        ensure(local.entity.at(tap)==(k?81u:0u) && local.rgba.at(4*tap+3)==1,"label edit");
        ensure(local.entity.at(slot(840,346))==7,"missed winding contributor");
        ensure(local.entity.at(slot(834,346))==(k==24?7u:19u),"paint order");
        ensure(local.entity.at(arrive)==(k==24?19u:0u),"late stroke reach");
    }
    // Undo must clear B's new stroke, not just repaint A. The two
    // supports share the same view, tier, draw count and slot domain.
    const auto revised=edit.successor(aKey,false);
    const auto bKey=revised.key();
    ensure(bKey!=aKey && prior.key()==aKey,"mutated or stale lift predecessor");
    revised.verifyFresh(inputs(change),fetch,false);
    Plan undo(revised,inputs(equal),fetch,pool);
    ensure(undo.tiles()==tiles &&
           std::binary_search(undo.oldOnly().begin(),undo.oldOnly().end(),tiles[arrive/256]),
           "lost successor departure");
    for(U k=0;k<slots;++k)undo.build(k);
    ensure(rejects([&]{undo.successor(aKey,false);}),"accepted wrong predecessor");
    auto restored=undo.successor(bKey,false);
    ensure(restored.key()==aKey,"support failed to round trip");
    restored.verifyFresh(inputs(equal),fetch,false);

    // A valid replacement donor cannot be substituted beneath a plan.
    Plan swapped(held,inputs(equal),fetch,pool);
    held=edit.successor(aKey,false);
    ensure(rejects([&]{swapped.successor(aKey,false);}) &&
           rejects([&]{swapped.successor(bKey,false);}),"rebound lift plan");
    std::cout<<"liftSupportControls held=1 incomplete=1 opening_only=1 side_only=1 zero=1"
             <<" stroke=1 old_only=1 order=1 winding=1 clear=1 successor=1 undo=1"
             <<" incomplete_edit=1 wrong_predecessor=1 swapped=1 invisible=1\n";
}
} // namespace pqlift24::support_detail

namespace pqlift24 {
using support_detail::Inputs;
using support_detail::Support;
using support_detail::Plan;
using support_detail::supportControls;
} // namespace pqlift24
