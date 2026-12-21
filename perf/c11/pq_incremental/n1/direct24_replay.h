#pragma once
#include "progress_replay.h"

namespace pqprogress {
// One proof stream per exposure. SDK group boundaries don't change
// the predecessor. The driver rotates pages only after actual builds.
using DirectReplay=replay_detail::Pass<1920,1080,24>;

inline void directReplayControls() {
    namespace d=replay_detail;
    replayControls();
    const auto a=pqskip::check_detail::fixture();
    auto same=a,drop=a;
    drop.data.at(1)^=1u; // (64,0): erase a point but no area colour
    for (bool merge:{false,true}) {
        d::Pass<128,8,24> replay;
        const d::Buffer* old=nullptr;
        d::Raw witness{};
        auto step=[&](int j,const d::Buffer& now) {
            std::size_t writes=0;
            replay.step(old,now,j,[&](std::size_t i,const d::Raw& raw) {
                if (i==64) witness=raw;
                ++writes;
            });
            old=&now;
            return writes;
        };
        d::check(step(0,a)&&witness[4]!=0,"direct seed");
        const auto initial=witness;
        // Either materialize the repeated middle group or suppress it
        // entirely. Neither is a seed, including after a long hold.
        if (!merge) d::check(!step(8,same),"reseed at first split");
        d::check(step(16,drop)==1&&witness==d::Raw{},"missed erasure at second split");
        d::check(step(23,a)==1&&witness==initial,"missed final sample");
        bool rejected=false;
        try { (void)step(24,same); } catch (const std::runtime_error&) { rejected=true; }
        d::check(rejected,"accepted a 25th sample");
    }
    std::cout<<"directReplayControls continuous=1 mergedGroup=1 erase=1 last=23 outside=1\n";
}
} // namespace pqprogress
