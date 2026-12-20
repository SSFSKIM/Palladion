// CPU-only f51 certificate at e4960e866. The 3D edit copies the view and
// all screen draws unchanged. overlay_lists reads only those and path bytes.
#include <flatbuffers/flatbuffers.h>

#include <bit>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string_view>

#include "palladion/perf/w3d.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"

namespace {
using namespace palladion;
namespace t = render::tier0;
using U = std::uint32_t;
constexpr U W=1920, H=1080;
void check(bool b, const char* what) { if (!b) throw std::runtime_error(what); }

struct Scan {
  U tested=0, occupied=0;
  std::uint64_t commands=0;
};

// An independent scan over the complete directory, not the supplier's
// floor-divided rectangle. Check the partition against the command buffer.
Scan inspect(const t::StripBuffer& s) {
  check(s.width==1920 && s.height==1080 && s.mode==t::Mode::Hybrid64 &&
        s.wide_w==64 && s.tiles_x==30 && s.tiles_y==270 && !s.stats.gap_violations &&
        s.tiles.size()==4*30*270, "unexpected strip layout or uniform gap");
  Scan r;
  U total=0, panel=0;
  for (U tile=0; tile<30*270; ++tile) {
    const U x=64*(tile%30), y=4*(tile/30);
    const U n=s.tiles.at(4*tile+1);
    if (n) check(s.tiles.at(4*tile)==total, "command range");
    total+=n;
    if (x<51 && y<50 && y+4>39) panel+=n; // clipped left query
    if (x>=1472 || x+64<=1296 || y>=928 || y+4<=632) continue;
    ++r.tested;
    r.occupied+=n!=0;
    r.commands+=n;
  }
  check(total==s.stats.commands && s.commands.size()==2ull*total, "incomplete command directory");
  check(r.tested==222 && panel>0, "wrong crop or missing left panel");
  return r;
}

void mirror(const t::StripBuffer& s,t::ThreadPool& pool,bool moved) {
  t::Overlay out;
  t::resolve(s,pool,out);
  check(out.entity.at(44*W+44)!=0, "missing panel pick");
  if (moved) {
    check(out.entity.at(650*W+1340)==23, "missing last-pose panel");
    return;
  }
  for (U y=632; y<928; ++y) for (U x=1296; x<1472; ++x) {
    const U i=y*W+x;
    check(out.entity.at(i)==0, "screen entity in empty window");
    for (U j=4*i; j<4*i+4; ++j)
      check(std::bit_cast<U>(out.rgba.at(j))==0 && std::bit_cast<U>(out.alpha_at.at(j))==0,
            "nonzero screen field");
  }
}
}  // namespace

int main(int argc, char** argv) try {
  const bool pixels=argc==2 && std::string_view(argv[1])=="--mirror";
  check(argc==1 || pixels,"usage: pld-orbit-screen [--mirror]");
  const perf::w3d::Workload w;
  check(w.options().frames==120 && w.options().steps==8 && w.options().fps==60 &&
        w.options().shutter==.5, "wrong workload");
  const auto preset=w.preset(W,H);
  const auto* settings=flatbuffers::GetRoot<schema::Preset>(preset.data())->settings();
  check(settings && settings->tier0_mode()==schema::Tier0Mode::Hybrid64 &&
        settings->samples_3d()==4 && settings->shutter_steps()==8, "wrong preset");
  const auto bytes=w.snapshot(51);
  const auto& snap=*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data());
  t::OverlayLists lists;
  t::overlay_lists(snap,W,H,[&](const schema::Hash256& h)->std::span<const std::uint8_t> {
    ir::Hash key;
    std::memcpy(key.bytes.data(),h.bytes()->data(),key.bytes.size());
    return w.resources().at(key);
  },t::kFlattenTolerance,lists);
  check(lists.steps.size()==8, "collapsed screen");
  t::ThreadPool pool(1);
  t::StripBuilder build(pool);
  t::StripBuffer s;
  U tested=0, occupied=0;
  for (U k=0; k<8; ++k) {
    const auto& list=lists.steps.at(k);
    check(list.draws.size()==w.summary().overlay_draws && list.draws.size()>2 &&
          list.draws.front().entity==23 && list.draws.back().entity==25,"lost panel, title or bar");
    build.build(list,t::Config{},s);
    const auto hit=inspect(s);
    std::cout << "pose=" << k << " total_commands=" << s.stats.commands
              << " tested=" << hit.tested << " occupied=" << hit.occupied
              << " patch_commands=" << hit.commands << '\n';
    tested+=hit.tested;
    occupied+=hit.occupied;
    if (pixels) mirror(s,pool,false);
  }
  check(tested==1776 && !occupied, "f51 no-command certificate refused");

  // Add one translated copy only in the last list. An opening-only
  // certificate would incorrectly accept; the original panel still exists.
  auto late=lists.steps.back();
  auto panel=late.draws.front();
  panel.transform.e+=1260;
  panel.transform.f+=600;
  late.draws.push_back(panel);
  build.build(late,t::Config{},s);
  const auto hit=inspect(s);
  check(hit.occupied && hit.commands, "last-pose false acceptance");
  if (pixels) mirror(s,pool,true);
  std::cout << "OK f51 empty=" << tested << " late_occupied=" << hit.occupied
            << " mirror=" << pixels << '\n';
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
