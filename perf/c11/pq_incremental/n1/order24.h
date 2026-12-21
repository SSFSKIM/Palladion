#pragma once
// Single-TU private comparator. Only ordered integer topology is cached;
// the stock float pieces, winding, classification and emission run anew.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <utility>
#include "palladion/render/tier0/strips.h"
#include "coverage.h"
#include "perf/pq_shot/strip_order.h"
#ifdef PQ_ORDER_COMPACT
#include "perf/pq_shot/compact_order.h"
#endif

namespace palladion::render::tier0::ordertrial {
#ifdef PQ_ORDER_COMPACT
// Use exactly the same generated sweep for both policy implementations.
namespace pqorder=::pqcompact;
#endif
namespace {
#include "order24-sweep.inc"

void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
constexpr size_t unit=1u<<20;
template<class T> size_t cap(const std::vector<T>& v){return v.capacity()*sizeof(T);}

// One run per exposure, across the three SDK groups. An item rank
// is a lookup hint, never proof that the same draw kept that rank.
class Run {
    OrderEngine engine;
    size_t builds=0,peakBuilder=0,peakPlan=0,peakBuckets=0;
    size_t peakArena=0,peakPerItem=0,peakHeaders=0;
    size_t auditSegments=0,auditCommands=0,auditPayload=0,auditPeak=0;

    // Capacity census after each build, including temporarily unused
    // items. Plan payload, plan headers and buckets overlap builder_B.
    void census(){
        size_t dynamic=0,buckets=0;
        size_t n=sizeof(engine)+cap(engine.items)+cap(engine.row_items)+
                 cap(engine.rows)+cap(engine.scratch);
        for(auto& it:engine.items){
            it.draw=nullptr;
            n+=cap(it.segs)+cap(it.contours);
            buckets+=cap(it.bucket_off)+cap(it.bucket);
            dynamic+=it.plan.bytes();
        }
        peakPerItem=std::max(peakPerItem,dynamic);
#ifdef PQ_ORDER_COMPACT
        const size_t arena=engine.bill.bytes();
        peakArena=std::max(peakArena,arena);
        dynamic+=arena;
#endif
        check(dynamic==engine.bill.live && dynamic<=64*unit,"order plan storage");
        n+=dynamic+buckets;
        for(const auto& v:engine.row_items)n+=cap(v);
        for(const auto& r:engine.rows)n+=cap(r.cmds)+cap(r.data)+cap(r.entries);
        for(const auto& s:engine.scratch){
            n+=cap(s.pieces)+cap(s.ranges)+cap(s.deltas)+cap(s.spans)+
               cap(s.counts)+cap(s.wt_cmds);
            for(const auto& v:s.wt_cmds)n+=cap(v);
        }
        check(n<=192*unit,"order builder storage");
        peakBuilder=std::max(peakBuilder,n);
        const size_t headers=engine.items.capacity()*sizeof(pqorder::Plan)+sizeof(engine.bill);
        peakHeaders=std::max(peakHeaders,headers);
        peakPlan=std::max(peakPlan,dynamic+headers);
        peakBuckets=std::max(peakBuckets,buckets);
    }

public:
    explicit Run(ThreadPool& pool):engine(pool){
        // Bill and the compact arena are shared across items.
        check(pool.size()==1,"order trial needs one worker");
    }
    void build(const DisplayList& list,StripBuffer& page,StripBuilder& stock,StripBuffer& audit){
        check(list.width==1920 && list.height==1080 && builds<24,"order trial domain");
        engine.build(list,{},page);
        ++builds;
        census();

        // Stock sees precisely this gated list, never a prior candidate
        // buffer. The fresh ungated evaluator/resolve audit stays separate.
        stock.build(list,{},audit);
        check(page.same_content(audit) && page.stats.segments==audit.stats.segments &&
              page.stats.commands==audit.stats.commands && !audit.stats.gap_violations,
              "ordered strip differs from stock");
        auditSegments+=audit.stats.segments;
        auditCommands+=audit.stats.commands;
        auditPayload+=4*(audit.tiles.size()+audit.commands.size()+audit.data.size()+
                         audit.simple.size()+audit.complex.size())+
                      sizeof(Paint)*audit.paints.size()+sizeof(SamplePosition)*audit.positions.size();
        const size_t n=cap(audit.tiles)+cap(audit.commands)+cap(audit.data)+cap(audit.simple)+
                       cap(audit.complex)+cap(audit.paints)+cap(audit.positions);
        check(n<=32*unit,"order audit page storage");
        auditPeak=std::max(auditPeak,n);
    }
    void report(int frame,size_t expected)const{
        check(builds==expected && builds,"incomplete order trial");
        engine.bill.report(frame);
        // Independent peaks within peak_builder_B, not additive.
        std::cout<<"orderStorage frame="<<frame<<" plan_headers_peak_B="<<peakHeaders
                 <<" item_plans_peak_B="<<peakPerItem<<" shared_arena_peak_B="<<peakArena<<'\n';
        std::cout<<"orderBuilder frame="<<frame<<" builds="<<builds
                 <<" peak_builder_B="<<peakBuilder<<" of_which_plan_peak_B="<<peakPlan
                 <<" bucket_capacity_peak_B="<<peakBuckets<<" audit_only_builds="<<builds
                 <<" audit_only_segments="<<auditSegments<<" audit_only_commands="<<auditCommands
                 <<" audit_only_payload_B="<<auditPayload<<" audit_only_peak_page_B="<<auditPeak
                 <<" same_content="<<builds<<'\n';
    }
};

// The 4px translation is exact. Float addition of the stock +.01f
// contact guard rounds across 68 though the original stays below 64.
// A translated integer j1 (or widening the guard arithmetic) loses a
// pre-cull contact with the stationary second draw; no visible-area
// overlap is required to change the complex mask.
void controls(){
    ::pqorder::controls();
#ifdef PQ_ORDER_COMPACT
    pqcompact::controls();
#endif
    ThreadPool pool(1);
    StripBuilder stock(pool);
    Run trial(pool);
    StripBuffer page,audit;
    constexpr float x=64.f-1311.f*0x1p-17f;
    curve::Path edge,other;
    edge.move_to({56,0}).line_to({x,0}).line_to({x,1}).line_to({56,1}).close();
    other.move_to({68.5f,0}).line_to({70,0}).line_to({70,1}).line_to({68.5f,1}).close();
    DisplayList list{1920,1080,{{&edge,{}, {1,0,0,1},FillRule::NonZero,17},
                                 {&other,{}, {0,0,1,1},FillRule::NonZero,42}}};
    for(int dx:{0,4,4,0}){
        list.draws[0].transform=curve::Affine::translate(float(dx),0);
        trial.build(list,page,stock,audit);
        check(bool(page.tiles.at(1*kTileWords+3)&2u)==(dx==4),"lost +4 contact flip");
    }
    // Shift across a horizontal strip boundary, reindex a prepared
    // draw and go completely empty before starting up again.
    list.draws[0].transform=curve::Affine::translate(4,3.5f);
    trial.build(list,page,stock,audit);
    list.draws[0].color={};
    trial.build(list,page,stock,audit);
    list.draws[1].color={};
    trial.build(list,page,stock,audit);
    check(page.commands.empty(),"stale order after erase");
    list.draws[1].color={0,0,1,1};
    list.draws[0].color={1,0,0,1};
    trial.build(list,page,stock,audit);
    check(!page.commands.empty(),"lost order after erase");
#ifdef PQ_ORDER_COMPACT
    // One rank, one strip with >255 non-horizontal pieces AND the
    // entire 480-tile span. Neither index fits in a byte. Keep this
    // rank live across an item-array growth, shrink and wide restore.
    curve::Path wide,local;
    auto box=[](curve::Path& p,float x,float y,float right,float bottom) {
        p.move_to({x,y}).line_to({right,y}).line_to({right,bottom}).line_to({x,bottom}).close();
    };
    box(wide,-8,4.25f,1928,108.5f);
    for(int i=0;i<132;++i)box(wide,32+3*i,4.25f,33+3*i,6.75f);
    box(local,160.125f,4.25f,172.375f,6.75f);
    list.draws.resize(1);
    auto move=[&](const curve::Path& path,float dx) {
        list.draws[0].path=&path;
        list.draws[0].transform=curve::Affine::translate(dx,0);
        trial.build(list,page,stock,audit);
        check(!page.commands.empty(),"empty compact order fixture");
    };
    move(wide,0);
    // StripBuffer headers address wide tiles, not 4x4 contact columns.
    check(page.tiles.at((page.tiles_x+479/16)*kTileWords+1)>0,"missing last wide contact");
    for(int i=0;i<12;++i)
        list.draws.push_back({&local,curve::Affine::translate(float(20*i),0),
                              {0,0,1,1},FillRule::NonZero,uint32_t(i)});
    move(wide,4);
    const auto expanded=list.draws;
    list.draws.resize(1);
    for(float dx:{0.f,4.f,4.25f,0.f})move(local,dx);
    list.draws=expanded;
    move(wide,.25f);
    move(wide,0);
    std::cout<<"orderCompactIntegration wide=1 dense=1 tall=1 rebase=1 subpixel=1 regrow=1\n";
#endif
    std::cout<<"orderIntegration guard4=1 contact=1 row_cross=1 rank_change=1 clear=1 restore=1\n";
}
} // namespace
} // namespace palladion::render::tier0::ordertrial
