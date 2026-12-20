#pragma once
// Private Screen-only chain. Include after revision-check.h.
// Japanese Classroom by NovaZeeke via Benedikt Bitterli (CC BY 3.0);
// preserve the staged conversion and licence. No area or Mid8 lookup.
#include <algorithm>
#include <string_view>

namespace room::revision {
namespace refill_detail {
// The selected value, not the hidden four-ray tuple, is the product
// of this trial. A previous non-Screen selection is the *exact* lane
// zero answer at this same site/opening under an unchanged 3D key.
inline Pick choose(uint32_t stock,const Pick* prior,auto query){
    if(stock)return {stock,true};
    if(prior&&!prior->screen)return *prior;
    Hit h=query();
    return {uint32_t(h.face+1),false};
}
} // namespace refill_detail

// Write-only during rendering. Keep one audit object per version,
// outside the resident state. Compare only after sealing both edits,
// against the independent four-ray rebuild in (x,y,frame) order.
class RefillAudit {
    struct Event {uint32_t at;int face;double depth;};
    vector<Event> events;
    size_t cursor=0,visits=0;
    uint32_t previous=0;
    static uint32_t key(Pixel p,int f){
        return 1u+uint32_t(2*(p.first*Camera::height+p.second)+f);
    }
public:
    void record(Pixel p,int f,Hit h){
        check(!visits,"late opening audit write");
        events.push_back({key(p,f),h.face,h.depth});
    }
    void checkHit(Pixel p,int f,const Hit& fresh){
        if(!visits)std::sort(events.begin(),events.end(),
            [](const Event& a,const Event& b){return a.at<b.at;});
        ++visits;
        auto at=key(p,f);
        check(previous<at,"unsorted opening verification");
        previous=at;
        if(cursor==events.size())return;
        const auto& event=events[cursor];
        check(event.at>=at,"missed or duplicate opening refill");
        if(event.at!=at)return;
        check(event.face==fresh.face&&same(event.depth,fresh.depth),"opening refill ID/depth mismatch");
        ++cursor;
    }
    void finish(std::string_view label)const{
        check(cursor==events.size(),"unchecked opening refill");
        cout<<"refillAuditOnly "<<label<<" visited="<<visits<<" exactIDDepth="<<cursor
            <<" eventBytes="<<sizeof(Event)<<" heldBytes="<<sizeof(*this)+events.capacity()*sizeof(Event)
            <<'\n';
    }
};

struct Refill {
    RayBill cost;
    long visits=0,stockWins=0,inherited=0,inheritedSky=0;
    long cold=0,reveals=0,queriedSky=0,logged=0;
    array<Camera,2> cameras{Camera(59),Camera(60)};

    Pick solve(const World& w,Pixel p,int f,uint32_t stock,const Pick* prior=nullptr,
               RefillAudit* log=nullptr){
        check(f>=0&&f<2&&p.first>=0&&p.first<Camera::width&&p.second>=0&&p.second<Camera::height,
              "opening outside chain");
        ++visits;
        auto result=refill_detail::choose(stock,prior,[&](){
            const Camera& c=cameras[f];
            auto hit=nearest(w,c,md::rayAt(c,p,md::lanes[0]),cost);
            if(prior)++reveals;else ++cold;
            queriedSky+=hit.face<0;
            if(log){log->record(p,f,hit);++logged;}
            return hit;
        });
        if(stock)++stockWins;
        else if(prior&&!prior->screen){++inherited;inheritedSky+=!result.id;}
        return result;
    }
    void print(std::string_view label,size_t frames)const{
        check(size_t(visits)==frames&&visits==stockWins+inherited+cost.rays&&
              cost.rays==cold+reveals&&(!logged||logged==cost.rays),"opening refill bill");
        cout<<"refillOpening "<<label<<" visited="<<visits<<" screen="<<stockWins
            <<" inherited="<<inherited<<" inheritedSky="<<inheritedSky
            <<" coldQueries="<<cold<<" revealQueries="<<reveals<<" queriedSky="<<queriedSky
            <<" rays="<<cost.rays<<" boxes="<<cost.boxes<<" tests="<<cost.tests
            <<" residentHitBytes=0 workBytes="<<sizeof(*this)<<" auditEvents="<<logged<<'\n';
    }
};

// Never interpret a colliding Screen ID as an underlying hit. Once
// covered, the old underlying answer is no longer in the resident state.
inline void refillControls(){
    Four lanes{};
    lanes[0]={6,2};lanes[1]={9,1};
    long calls=0;
    auto step=[&](uint32_t stock,const Pick* before,const Four& hits,long expected){
        Pick got=refill_detail::choose(stock,before,[&](){++calls;return hits[0];});
        check(got==pick(stock,hits)&&calls==expected,"opening selection or spurious query");
        return got;
    };
    auto cold=step(0,nullptr,lanes,1);
    auto covered=step(7,&cold,lanes,1);
    auto revealed=step(0,&covered,lanes,2);
    step(0,&revealed,lanes,2);
    Four sky{};
    auto first=step(UINT32_MAX,nullptr,sky,2);
    auto second=step(7,&first,sky,2);
    auto empty=step(0,&second,sky,3);
    step(0,&empty,sky,3);

    // Audit is independent of solve order. A bit change in depth with
    // the right ID must still fail; an omitted query must not disappear.
    RefillAudit log;
    log.record({1,0},1,lanes[0]);
    log.record({0,9},0,sky[0]);
    log.checkHit({0,9},0,sky[0]);
    log.checkHit({0,9},1,lanes[0]);
    log.checkHit({1,0},0,sky[0]);
    log.checkHit({1,0},1,lanes[0]);
    log.finish("control");
    auto rejects=[&](Pixel p,Hit other){
        RefillAudit test;
        test.record({0,0},0,lanes[0]);
        try{test.checkHit(p,0,other);}catch(const std::runtime_error&){return true;}
        return false;
    };
    check(rejects({0,0},{6,std::nextafter(2.,3.)})&&rejects({0,0},{5,2})&&
          rejects({0,1},lanes[0]),"refill audit accepted wrong depth, face or key");
    cout<<"refillControls selections=8 laneZeroQueries="<<calls
        <<" namespace=1 sky=1 depthBit=1 missing=1\n";
}
} // namespace room::revision
