#pragma once
// Private exact lift-edit trial. Both the original full raster and
// LocalRows' compact stack are ordinary strip programs. Tile identity
// and the mapping to published pixels stay with the caller, which must
// use the SAME ordered tile list for the opening and every display step.
#include "anchor_light.h"
#include "anchor_replay.h"
#include "holdout_open.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <stdexcept>
#include <vector>

namespace pqlift24 {
namespace lift_replay_detail {
using Raw=std::array<std::uint16_t,8>;
inline void check(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
} // namespace lift_replay_detail

class Replay {
    using Buffer=palladion::render::tier0::StripBuffer;
    using Code=pqhold::RGB;
    using Count=std::size_t;
    static constexpr Count MiB=1u<<20;
    static Count admit(int w,int h) {
        // The driver admits up to 2048 selected wide tiles for the
        // 128 MiB local phase. No padding to a square or a full raster.
        lift_replay_detail::check((w==1920&&h==1080)||(w==64&&h>0&&h%4==0&&h/4<=2048),
                                  "lift replay extent or budget");
        return Count(w)*h;
    }

    const int width,height;
    const Count n;
    pqprogress::AnchorLight history;
    pqprogress::replay_detail::Pass<1920,1080,8> first;
    pqprogress::AnchorReplay flanks;
    Count tapPeak=0;
    int pilots=0,sides=0;
    bool opened=false,previewed=false,done=false;

    Count live() const {
        return sizeof(*this)-sizeof(history)-sizeof(first)-sizeof(flanks)
             +history.peakBytes()+first.bytes()+flanks.bytes();
    }
    void budget() const {
        lift_replay_detail::check(peakBytes()<=(width==64?128:336)*MiB,"lift replay storage");
    }
public:
    Replay(std::array<float,3> bg,int w,int h)
        :width(w),height(h),n(admit(w,h)),history(bg,n),first(w,h),flanks(w,h) {
        // At maximum local extent: 8 raw literals (128 B) and one
        // 36 B fold lane per pixel, two 64-pixel indexes, directories
        // and allocation margins. Allow 224 B/px plus page tails.
        // Full-frame light instead enforces its own 320 MiB cap before
        // every allocation. The borrowed bank/outputs are not here.
        const auto allowance=width==64?224*n+2*MiB:320*MiB;
        lift_replay_detail::check(allowance+MiB+n*sizeof(std::uint32_t)
                                  <=(width==64?128:336)*MiB,"lift preflight");
    }

    void opening(const Buffer& fb,std::span<std::uint32_t> owners) {
        lift_replay_detail::check(!opened&&fb.width==width&&fb.height==height&&owners.size()==n,
                                  "wrong lift opening grid or stage");
        palladion::pq::holdout::opening_detail::Plane tap;
        tap.gather(fb);
        lift_replay_detail::check(tap.owners.size()==n,"missing lift opening");
        std::copy(tap.owners.begin(),tap.owners.end(),owners.begin());
        const auto bytes=tap.owners.capacity()*sizeof(std::uint32_t);
        tapPeak=live()+sizeof(tap)+bytes;
        opened=true;
        budget();
        std::cout<<"liftReplayTap width="<<width<<" height="<<height<<" labels="<<n
                 <<" commands="<<tap.commands<<" visited="<<tap.visited<<" dead="<<tap.culled
                 <<" fill="<<tap.fill<<" mask="<<tap.mask<<" alpha="<<tap.alpha
                 <<" claimed="<<tap.wins<<" claimedZero="<<tap.nil
                 <<" plane_B="<<bytes<<" copy_B="<<owners.size_bytes()<<'\n';
    }
    void pilot(const Buffer* old,const Buffer& now,int j) {
        lift_replay_detail::check(opened&&!previewed&&j==pilots,"missing lift pilot");
        first.step(old,now,j,[&](Count i,const auto& raw){history.pilot(j,i,raw);});
        ++pilots;
    }
    void preview(std::span<Code> low) {
        lift_replay_detail::check(!previewed&&pilots==8&&low.size()==n,"incomplete lift pilot");
        history.preview(low);
        previewed=true;
        budget();
    }
    void side(const Buffer& centre,const Buffer& now,int k) {
        lift_replay_detail::check(previewed&&!done&&k==sides,"missing or early lift side");
        flanks.step(centre,now,k,[&](Count i,const auto& raw){history.side(k,i,raw);});
        ++sides;
    }
    void finish(std::span<const Code> low,std::span<Code> high) {
        lift_replay_detail::check(!done&&sides==16&&low.size()==n&&high.size()==n&&
                                  low.data()!=high.data(),"incomplete or aliased lift output");
        history.finish(low,high);
        done=true;
        budget();
    }
    // Retained capacities plus peak named scratch. The opening plane
    // expires before the first pilot. One stack band/proof at a time.
    Count peakBytes() const { return std::max(tapPeak,live())+4096; }
    void report(const char* arm,int frame) const {
        lift_replay_detail::check(done,"unsealed lift replay");
        std::cout<<"liftReplay arm="<<arm<<" frame="<<frame<<" width="<<width<<" height="<<height
                 <<" pixels="<<n<<" pilot_B="<<first.bytes()<<" side_B="<<flanks.bytes()
                 <<" light_peak_B="<<history.peakBytes()<<" peak_B="<<peakBytes()<<'\n';
        first.report(frame,"pilot");
        flanks.report(frame,"sides");
        history.report();
    }
};

// Repack three nonempty wide tiles into a 64x12 strip. Compare
// selection and both folds to their original full-image addresses.
// The middle column boundary, point-only changes, fragment overflow,
// a completely erased tile and returning sides all survive this map.
inline void replayControls() {
    namespace d=lift_replay_detail;
    namespace t=palladion::render::tier0;
    pqprogress::anchorReplayControls();
    pqprogress::anchorLightControls();
    const auto full=pqskip::check_detail::fixture();
    auto blank=full,point=full;
    blank.tiles.assign(16,0);
    blank.paints.clear(); blank.commands.clear(); blank.data.clear();
    blank.simple={0,1,2,3}; blank.complex.clear();
    point.data.at(1)^=1u;
    auto local=[](const t::StripBuffer& src) {
        auto b=src;
        b.width=64; b.height=12; b.tiles_x=1; b.tiles_y=3;
        b.tiles.erase(b.tiles.begin(),b.tiles.begin()+4);
        b.simple.clear(); b.complex.clear();
        return b;
    };
    auto source=[](std::size_t i) {
        const auto tile=1+i/256;
        return (4*(tile/2)+(i/64)%4)*128+(tile%2)*64+i%64;
    };
    constexpr std::array<float,3> bg{.25f,.5f,.75f};
    constexpr std::size_t n=768;
    std::array<std::uint32_t,n> ids{};
    std::array<pqhold::RGB,n> low{},high{};
    Replay r(bg,64,12);
    r.opening(local(full),ids);
    auto centre=[&](int j)->const t::StripBuffer& { return j==3?blank:full; };
    auto flank=[&](int k)->const t::StripBuffer& {
        if (k==0||k>=14) return blank;
        if (k==5) return point;
        return full;
    };
    std::array<t::StripBuffer,8> bank;
    for (int j=0;j<8;++j) {
        bank[j]=local(centre(j));
        r.pilot(j?&bank[j-1]:nullptr,bank[j],j);
    }
    r.preview(low);
    for (int k=0;k<16;++k) r.side(bank[k/2],local(flank(k)),k);
    r.finish(low,high);

    t::ThreadPool pool{1};
    t::Overlay layer;
    t::resolve(full,pool,layer);
    for (std::size_t i=0;i<n;++i)
        d::check(ids[i]==layer.entity[source(i)],"wrong compact opening");
    d::check(ids[0]==UINT32_MAX&&layer.overflows,"missing lift witnesses");
    auto compare=[&](int steps,const auto& output) {
        const pqhold::Backdrop backdrop(bg,steps);
        pqhold::LightBill bill;
        std::vector<pqhold::Fold> folds(n);
        for (int j=0;j<steps;++j) {
            const auto& original=steps==8?centre(j):
                (j%3==1?centre(j/3):flank(2*(j/3)+int(j%3==2)));
            t::resolve(original,pool,layer);
            for (std::size_t i=0;i<n;++i) {
                const auto p=source(i);
                d::Raw raw{};
                for (unsigned k=0;k<4;++k) {
                    auto pack=[](float x){return std::bit_cast<std::uint16_t>(_Float16(x));};
                    raw[k]=pack(layer.rgba[4*p+k]);
                    raw[4+k]=pack(layer.alpha_at[4*p+k]);
                }
                folds[i].add(j,raw,backdrop,bill);
            }
        }
        using Bits=std::array<std::uint64_t,3>;
        for (std::size_t i=0;i<n;++i)
            d::check(std::bit_cast<Bits>(output[i])==std::bit_cast<Bits>(folds[i].finish(backdrop,bill)),
                     "compact lift RGB differs from original grid");
    };
    compare(8,low);
    compare(24,high);
    d::check(low!=high,"vacuous lift control");
    std::cout<<"liftReplayControls pixels="<<n
             <<" taps=1 sparse8=1 anchored24=1 clear=1 originalCoordinates=1\n";
}
} // namespace pqlift24
