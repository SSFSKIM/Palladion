// Private CPU comparison only. Keep the linked Tier0 builder as the oracle.
#include "packets.h"
#include "cubic_lift.h"
#include <iostream>
#include <tuple>

namespace palladion::pq::packet {
namespace {
void check(bool ok, const char* message) {
  if (!ok) throw std::runtime_error(message);
}
auto counts(const StripStats& s) {
  return std::tie(s.segments, s.commands, s.mask_px, s.alpha_px, s.fill_px, s.complex_tiles,
                  s.gap_violations, s.self_mask_px, s.complex_tiles4);
}

struct Trial {
  ThreadPool pool{1};
  StripBuilder fresh{pool};
  Replay replay{pool};

  StripBuffer compare(const scene::FrameDescription& frame, size_t step, bool expect_hit) {
    StripBuffer out = replay.build(frame, step);
    check(replay.last.hit == expect_hit, "wrong admission");

    // No subset adapter and no prior arrays in the oracle.
    auto bytes = scene::to_snapshot(frame);
    OverlayLists lists;
    overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data()), 1920, 1080,
                  {}, kFlattenTolerance, lists);
    StripBuffer ref;
    fresh.build(lists.steps.at(step), {}, ref);
    check(out.same_content(ref) && counts(out.stats) == counts(ref.stats), "strip contents or work counts");
    if (!ref.paints.empty())
      check(!std::memcmp(out.paints.data(), ref.paints.data(), ref.paints.size()*sizeof(Paint)), "paint bits");
    return out;
  }
};

using Frame = std::shared_ptr<const scene::FrameDescription>;
Frame fixture(const scene::View& view, std::vector<scene::Draw2> draws) {
  scene::DescriptionBuilder builder;
  builder.view(view);
  builder.overlay_step(std::move(draws));
  return builder.finish();
}
void controls(const scene::FrameDescription& group) {
  Trial trial;
  const auto& base = *group.overlay.front();
  auto draws = std::vector<scene::Draw2>{*base.draws[9], *base.draws[20]};
  auto step = [&](bool hit) { return trial.compare(*fixture(*group.view, draws), 0, hit); };
  auto seed = step(false);
  check(seed.paints.size()==2 && seed.paints[0].entity==10 && seed.paints[1].entity==21,
        "capture labels");
  auto blink = std::ranges::find_if(group.overlay.at(1)->draws, [](auto d) { return d->entity==2297; });
  check(blink!=group.overlay.at(1)->draws.end(), "missing blink");
  draws.push_back(**blink);
  auto hot = step(true);
  check(trial.replay.last.skipped==2 && trial.replay.last.converted==1, "duplicate geometry repeated");
  // Appended later in paint order, earlier in packed row order.
  const size_t header = 4*(235*30+3);
  check(seed.tiles.at(header+1)>0 && hot.tiles.at(header)>seed.tiles.at(header) &&
        hot.tiles.at(header+2)>seed.tiles.at(header+2), "stale absolute row offsets");
  Overlay a, b;
  resolve(hot,trial.pool,a);
  draws[1].entity=0;
  auto relabel = step(true);
  resolve(relabel,trial.pool,b);
  check(a.entity.at(941*1920+190)==21 && b.entity.at(941*1920+190)==0 &&
        a.rgba==b.rgba && a.alpha_at==b.alpha_at, "label-only replay");
  draws.pop_back();
  step(true);
  check(trial.replay.last.converted==0, "empty remainder converted paths");

  // Re-seed in the other order, then remove earlier payloads. The hot
  // row's absolute addresses must also move backwards.
  trial.replay.reset();
  draws.push_back(**blink);
  step(false);
  draws.pop_back();
  auto restored=step(true);
  check(restored.tiles==seed.tiles && restored.commands==seed.commands &&
        restored.data==seed.data, "reverse relocation");

  draws.push_back(**blink);
  draws.back().transform[5]-=56;  // y=940..947, even though x is disjoint
  step(false);
  check(trial.replay.last.collision && trial.replay.last.fallback && trial.replay.last.converted==4,
        "same strip overlap should force a fresh build");
  // After the failed admission there is no donor. Rebuild, then try a
  // changed prefix and an inactive paint (the raw rank is no longer live).
  step(false);
  draws[0].color[0]=.25f;
  step(false);
  draws[0].opacity=0;
  step(false);
  check(trial.replay.last.fallback, "inactive paint was assigned a rank");
  draws.clear();
  step(false);
}

void run(const perf::pdl::File& file) {
  const auto first = math_group(file,0);
  controls(*first);
  Trial trial;
  size_t hits=0, skipped=0, converted=0, points=0, sweeps=0;
  for (unsigned f=0; f<120; f+=8) {
    auto frame = math_group(file,f);
    check(!scene::validate_description(*frame,8).has_errors(), "invalid lifted group");
    trial.replay.reset();
    for (unsigned k=0; k<8; ++k) {
      trial.compare(*frame,k,k!=0);
      const auto& c = trial.replay.last;
      check(!c.fallback, "unexpected full fallback in the live lift");
      if (k) check(c.skipped==23 && c.reused_rows==8, "lost isolated rows");
      hits+=c.hit;
      skipped+=c.skipped;
      converted+=c.converted;
      points+=c.points;
      sweeps+=c.sweeps;
      std::cout<<f+k<<'\t'<<c.hit<<'\t'<<c.skipped<<'\t'<<c.converted<<'\t'<<c.points
               <<'\t'<<c.segments<<'\t'<<c.sweeps<<'\t'<<c.reused_rows<<'\t'<<c.row_bytes<<'\n';
    }
  }
  check(hits==105 && skipped==2415 && converted==6399 && points==482358 && sweeps==68589,
        "capture disagrees with the pre-strip counts");
}
}  // namespace
}  // namespace palladion::pq::packet

int main(int argc, char** argv) {
  try {
    if (argc!=2) throw std::runtime_error("usage: pq-packets W-math.pdl");
    palladion::pq::packet::run(palladion::perf::pdl::read(argv[1]));
  } catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
  }
}
