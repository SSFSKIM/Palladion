#pragma once
#include "progress_replay.h"

namespace pqprogress {
// The driver binds k=2*j and k=2*j+1 to the actual pilot at 3*j+1.
// Neither a prior side nor an unused seed is a valid reference.
using AnchorReplay=replay_detail::Pass<1920,1080,16,true>;

inline void anchorReplayControls() {
    namespace d=replay_detail;
    namespace t=palladion::render::tier0;
    replayControls();
    auto on=pqskip::check_detail::fixture();
    auto point=on,clear=on;
    point.data.at(1)^=1u; // only sample zero at (64,0), no area change
    clear.tiles.assign(16,0);
    clear.paints.clear(); clear.data.clear(); clear.commands.clear();
    clear.simple={0,1,2,3}; clear.complex.clear();
    // Equal to a pilot does not imply equal to the preceding side.
    // k=1,2 even use the SAME side bytes with opposite references.
    auto active=on,empty=clear;
    active.simple.clear(); active.complex.clear();
    empty.simple.clear();
    const d::Buffer* centres[]={&active,&empty,&active,&empty,&active,&active,&empty,&active};
    const d::Buffer* side[]={&clear,&on, &on,&clear, &point,&on, &clear,&on,
                             &clear,&clear, &on,&point, &on,&on, &on,&clear};
    d::Pass<128,8,16,true> replay;
    auto rejects=[&](int k) {
        try { replay.step(active,on,k,[](auto,const auto&){}); }
        catch (const std::runtime_error&) { return true; }
        return false;
    };
    d::check(rejects(1),"accepted omitted first side");
    t::ThreadPool pool{1};
    t::Overlay reference,expected;
    auto pack=[](const t::Overlay& o,std::size_t i) {
        d::Raw raw{};
        for (unsigned c=0;c<4;++c) {
            raw[c]=std::bit_cast<std::uint16_t>(_Float16(o.rgba[4*i+c]));
            raw[4+c]=std::bit_cast<std::uint16_t>(_Float16(o.alpha_at[4*i+c]));
        }
        return raw;
    };
    for (int k=0;k<16;++k) {
        const auto& centre=*centres[k/2];
        // Forward dense baseline does not consult the proof mask.
        t::resolve(centre,pool,reference);
        t::resolve(*side[k],pool,expected);
        std::array<d::Raw,1024> result;
        for (std::size_t i=0;i<result.size();++i) result[i]=pack(reference,i);
        std::size_t next=0,count=0;
        replay.step(centre,*side[k],k,[&](std::size_t i,const d::Raw& raw) {
            d::check(i>=next&&i<result.size(),"wrong anchor address or order");
            result[i]=raw; next=i+1; ++count;
        });
        for (std::size_t i=0;i<result.size();++i)
            d::check(result[i]==pack(expected,i),"side did not reconstruct from its centre");
        if (k==0||k==15) d::check(count&&result[64]==d::Raw{},"omitted explicit clear");
        if (k==1||k==5) d::check(!count&&result[64][4]!=0,"inherited prior side");
        if (k==2) d::check(count&&result[64][4]!=0,"missed repeated side on new centre");
        if (k==4) d::check(count==1&&result[64]==d::Raw{},"lost point-only erasure");
        if (k==6) d::check(rejects(6)&&rejects(8),"accepted duplicate or skipped side");
    }
    d::check(rejects(16),"accepted extra side");
    std::cout<<"anchorReplayControls sides=16 pixels=16384 compact=1 explicitClear=1"
             <<" pointOnly=1 repeatedSide=1 intermittent=1 order=1\n";
}
} // namespace pqprogress
