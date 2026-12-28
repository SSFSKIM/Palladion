// What a package may state of its finish (package.fbs FrameFinish), and what is refused by name.
#include <gtest/gtest.h>

#include <functional>
#include <limits>
#include <string>

#include "palladion/eval/finish.h"
#include "palladion/eval/properties.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

struct Finished {
  Package s;
  std::uint32_t view, inside, caption, finish;
  std::vector<std::uint32_t>& over() { return s.pkg->composition->nodes[finish]->kind.AsFrameFinish()->over; }
};

/// A square under the camera's group, a caption fixed to the frame, and bloom.
Finished finished() {
  Finished f;
  Package& s = f.s;
  f.view = s.group();
  s.pkg->composition->view_group = f.view;
  f.inside = s.path(f.view, unit_square());
  f.caption = s.path(0, unit_square());
  f.finish = s.picture_finish({f.caption});
  s.base(f.finish, P::Bloom, constant({0.25}));
  s.t().root = s.frames(10);
  return f;
}

TEST(PackageFinish, OnlyOneThatMakesSenseBuilds) {
  struct Case {
    std::function<void(Finished&)> change;
    const char* says;  // "" for a scene that builds
  };
  const Case cases[] = {
      {[](Finished&) {}, ""},
      {[](Finished& f) { f.s.pkg->composition->nodes[f.inside]->blend = S::BlendMode::Multiply; }, ""},
      {[](Finished& f) { f.s.pkg->composition->nodes[f.caption]->blend = S::BlendMode::Plus; }, ""},
      {[](Finished& f) { f.s.pkg->composition->nodes[f.caption]->blend = S::BlendMode::Multiply; }, "FINISH_UNSUPPORTED"},
      {[](Finished& f) { f.s.base(f.inside, P::Brightness, constant({4})); }, ""},
      {[](Finished& f) { f.s.base(f.inside, P::Brightness, constant({4})), f.s.pkg->composition->nodes.pop_back(), f.s.pkg->composition->finish = schema::CompositionT{}.finish; },
       "has a brightness above 1 in a scene without a finish"},
      {[](Finished& f) { f.s.picture_finish(); }, "is a second finish"},
      {[](Finished& f) { f.s.pkg->composition->finish = 0xFFFFFFFFu; }, "is not named as the scene's finish"},
      {[](Finished& f) { f.s.pkg->composition->finish = f.view; }, "and is none"},
      {[](Finished& f) { f.s.pkg->composition->finish = 99; }, "does not have"},
      {[](Finished& f) { f.s.pkg->composition->nodes[f.finish]->parent = std::int32_t(f.view); }, "stands at the root of the scene"},
      {[](Finished& f) { f.s.pkg->composition->nodes[f.finish]->parent = std::int32_t(f.caption); }, "stands at the root of the scene"},
      {[](Finished& f) { f.s.group(f.finish); }, "which holds nothing"},
      {[](Finished& f) { f.over() = {f.inside}; }, "the camera's group"},
      {[](Finished& f) { f.over() = {f.caption, f.caption}; }, "out of order"},
      {[](Finished& f) { f.over() = {99}; }, "does not have"},
      {[](Finished& f) { f.s.base(f.finish, P::Opacity, constant({0.5})); }, "states opacity"},
      {[](Finished& f) { f.s.base(f.caption, P::Bloom, constant({0.5})); }, "is a FrameFinish's"},
      {[](Finished& f) { f.s.base(f.finish, P::FilmGrain, constant({std::numeric_limits<double>::quiet_NaN()})); }, "finite"},
  };
  for (const Case& c : cases) {
    Finished f = finished();
    c.change(f);
    ir::Diagnostics d;
    const bool made = bool(ir::build_package(f.s.wire(), d));
    const std::string said = messages(d);
    if (*c.says) EXPECT_NE(said.find(c.says), std::string::npos) << "wanted: " << c.says << "\nsaid: " << said;
    EXPECT_EQ(made, !*c.says) << said;
  }
}

TEST(PackageFinish, ItsNumbersAreHeldToWhereTheyCount) {
  const auto at = [](P p, double v) {
    return finish_at([&](P id, std::size_t k) { return id == p ? v : property_info(id)->unset[k]; }, 7);
  };
  for (const auto& [p, v] : {std::pair{P::Bloom, 0.0}, {P::Bloom, -1.0}, {P::BloomFrom, 0.5}, {P::ContrastAround, 0.5}, {P::ContrastColor, 0.5}, {P::Exposure, 0.0}, {P::FilmGrain, -0.0}})
    EXPECT_FALSE(at(p, v)) << int(p) << " " << v << " changes nothing";
  EXPECT_EQ(at(P::Bloom, 3)->bloom, 1);
  EXPECT_EQ(at(P::Exposure, -2)->exposure, 0.25f);
  EXPECT_EQ(at(P::Contrast, 2)->time, 0);
  EXPECT_EQ(at(P::FilmGrain, 0.5)->time, 7);  // each frame's own
}

}  // namespace
}  // namespace palladion::eval::test
