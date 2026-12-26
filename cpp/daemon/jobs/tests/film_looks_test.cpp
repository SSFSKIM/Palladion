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

}  // namespace
}  // namespace palladion::daemon::jobs::detail
