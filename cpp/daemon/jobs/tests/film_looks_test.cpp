// The frames of a film that are looked at before it is drawn (src/film_looks.h).
#include "film_looks.h"

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace palladion::daemon::jobs::detail {
namespace {

namespace source = palladion::render::source;

source::Shot shot_of(std::uint32_t package) {
  source::Shot s;
  s.name = std::to_string(package), s.duration = 1000, s.scene = package;
  s.open = [] { return std::shared_ptr<source::SceneWorkers>(); };
  return s;
}

W::MixedFrame mix(std::uint32_t a, std::int64_t from, std::uint32_t b, std::int64_t to) {
  return W::MixedFrame(from, to, 1, 2, a, b, 0, W::Over::Picture);
}

// A film takes them whole, wherever its passages are: behind stretches of plain frames, beside each other, at either end.
TEST(FilmLooks, AreAFilmWhereverItsPassagesStand) {
  const std::vector<W::MixedFrame> into{mix(0, 100, 1, 0), mix(0, 101, 1, 1), mix(0, 102, 1, 2)}, on{mix(1, 60, 2, 0)}, back{mix(2, 50, 2, 51)};
  const std::vector<ChunkSupply::Stretch> film{{0, 0, 40, {}}, {0, 40, 60, {}}, {0, 0, 3, into}, {1, 3, 57, {}}, {0, 0, 1, on}, {0, 0, 1, back}, {2, 9, 1, {}}};
  const FilmLooks looks = film_looks(film, 10, shot_of);

  ASSERT_EQ(looks.passages.size(), 3u);
  // Each where it stands in the film: before the shots it shows, of which it has its own.
  EXPECT_EQ(looks.passages[0].before, 2u);
  EXPECT_EQ(looks.passages[1].before, 5u);
  EXPECT_EQ(looks.passages[2].before, 7u);
  const source::Mix& middle = looks.passages[0].frames.at(0);
  ASSERT_TRUE(middle.first && middle.second);
  EXPECT_EQ(looks.shots.at(middle.first->shot).scene, 0u);
  EXPECT_EQ(looks.shots.at(middle.second->shot).scene, 1u);
  EXPECT_EQ(middle.first->frame, 101);
  EXPECT_EQ(middle.second->frame, 1);
  // The plain ones: their first and last, none more than 10 apart, and no two under one key.
  std::vector<source::Shot> plain;
  for (const source::Shot& s : looks.shots)
    if (!s.frames.empty()) plain.push_back(s);
  ASSERT_EQ(plain.size(), 4u);
  const std::set<std::int64_t> second(plain[1].frames.begin(), plain[1].frames.end());
  EXPECT_EQ(*second.begin(), 40);
  EXPECT_EQ(*second.rbegin(), 99);
  for (auto it = second.begin(); std::next(it) != second.end(); ++it) EXPECT_LE(*std::next(it) - *it, 10);
  EXPECT_EQ(plain[3].frames, std::vector<std::int64_t>{9});

  source::FilmSource taken{source::FilmSource::With{}};
  std::size_t frames = looks.passages.size();
  for (const source::Shot& s : plain) frames += s.frames.size();
  ASSERT_NO_THROW(taken.append(looks.shots, looks.passages));
  EXPECT_EQ(taken.positions(), frames);
}

// Of a film's frames the heaviest of each kind, and the film of those alone: they stand in it as they stood, passages too.
TEST(FilmLooks, TheHeaviestOfEachKindAreAFilmOfTheirOwn) {
  const std::vector<W::MixedFrame> into{mix(0, 100, 1, 0)};
  const std::vector<ChunkSupply::Stretch> film{{0, 0, 21, {}}, {0, 0, 1, into}, {1, 5, 11, {}}};
  const FilmLooks looks = film_looks(film, 10, shot_of);  // 0, 20, 10; the passage; 5, 15
  ASSERT_EQ(looks.shots.front().frames, (std::vector<std::int64_t>{0, 20, 10}));
  ASSERT_EQ(looks.shots.back().frames.size(), 2u);
  using Weight = render::loop::Engine::Weight;
  const auto kind = [](std::uint8_t k) {
    ir::Hash h{};
    h.bytes[0] = k;
    return h;
  };
  const std::vector<std::optional<Weight>> weights{Weight{5, kind(1)}, Weight{9, kind(1)}, std::nullopt, Weight{7, kind(2)}, Weight{3, kind(3)}, Weight{8, kind(1)}};
  EXPECT_EQ(heaviest(weights, 12), (std::vector<std::uint32_t>{1, 3, 4}));
  EXPECT_EQ(heaviest(weights, 2), (std::vector<std::uint32_t>{1, 3})) << "the heavier kinds";
  const Chosen all = only(looks, heaviest(weights, 12), [](std::uint32_t package) { return "s" + std::to_string(package); });
  EXPECT_EQ(all.places, (std::vector<std::string>{"frame 20 of s0", "a frame of two pictures", "frame " + std::to_string(looks.shots.back().frames[0]) + " of s1"}));
  source::FilmSource taken{source::FilmSource::With{}};
  ASSERT_NO_THROW(taken.append(all.looks.shots, all.looks.passages));
  EXPECT_EQ(taken.positions(), 3u);
}

// Whichever of its frames are chosen: a shot of which none is stands in no film, unless a passage shows it.
TEST(FilmLooks, AnyOfItsFramesAreAFilm) {
  const std::vector<W::MixedFrame> into{mix(0, 100, 1, 0)}, back{mix(1, 60, 2, 0)};
  const std::vector<ChunkSupply::Stretch> film{{0, 0, 1, {}}, {0, 0, 1, into}, {1, 5, 1, {}}, {0, 0, 1, back}, {2, 9, 1, {}}, {3, 0, 1, {}}};
  const FilmLooks looks = film_looks(film, 10, shot_of);
  const std::vector<std::string> places{"frame 0 of 0", "a frame of two pictures", "frame 5 of 1", "a frame of two pictures", "frame 9 of 2", "frame 0 of 3"};
  for (std::uint32_t which = 1; which < 64; ++which) {
    std::vector<std::uint32_t> at;
    std::vector<std::string> want;
    for (std::uint32_t pos = 0; pos < 6; ++pos)
      if (which >> pos & 1) at.push_back(pos), want.push_back(places[pos]);
    const Chosen few = only(looks, at, [](std::uint32_t package) { return std::to_string(package); });
    EXPECT_EQ(few.places, want) << which;
    for (const source::Passage& p : few.looks.passages) {
      const source::Mix& m = p.frames.at(0);
      ASSERT_TRUE(m.first && m.second);
      const std::uint32_t from = m.second->frame == 0 && m.first->frame == 100 ? 0 : 1;
      EXPECT_EQ(few.looks.shots.at(m.first->shot).scene, from) << which;
      EXPECT_EQ(few.looks.shots.at(m.second->shot).scene, from + 1) << which;
    }
    source::FilmSource taken{source::FilmSource::With{}};
    ASSERT_NO_THROW(taken.append(few.looks.shots, few.looks.passages)) << which;
    EXPECT_EQ(taken.positions(), at.size()) << which;
  }
}

}  // namespace
}  // namespace palladion::daemon::jobs::detail
