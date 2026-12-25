// Sound effects (package.fbs SoundClip; C7): a scene with them builds to the same timeline as without; what a sound
// cannot be is PACKAGE_INVALID by its index and name; and where and how loud it is are inside the package hash.
#include <gtest/gtest.h>

#include <array>
#include <functional>
#include <limits>
#include <string>

#include "palladion/eval/validate.h"
#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "scene_build.h"

namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace S = palladion::schema;
using palladion::eval::kFlicksPerSecond;

namespace {

// Two seconds in sequence, and a sound a quarter of a second before the second.
et::Package scene(const std::function<void(S::SoundClipT&)>& change = nullptr) {
  et::Package p(30);
  std::array<std::uint8_t, 32> bytes;
  bytes.fill(0x11);
  auto b = std::make_unique<S::BlobT>();
  b->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(bytes));
  b->size = 1000;
  p.pkg->blobs.push_back(std::move(b));
  const std::uint32_t one = p.fixed(kFlicksPerSecond, "one"), two = p.fixed(kFlicksPerSecond, "two");
  p.t().root = p.seq({one, two});
  p.fixed(kFlicksPerSecond, "in no group");
  auto s = std::make_unique<S::SoundClipT>();
  s->interval = two, s->delay = -kFlicksPerSecond / 4, s->gain_db = -6, s->name = "pop.wav";
  if (change) change(*s);
  p.pkg->composition->sounds.push_back(std::move(s));
  return p;
}

std::string refused(const std::function<void(S::SoundClipT&)>& change) {
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(scene(change).wire(), d));
  std::string all;
  for (const ir::Diagnostic& x : d.items()) all += x.to_json();
  return all;
}

std::string hash(et::Package p) {
  ir::Diagnostics d;
  const auto built = ir::build_package(p.wire(), d);
  EXPECT_TRUE(built);
  return built ? built->package_hash.hex() : "";
}

TEST(SoundClip, ASoundIsInThePackageAndItsHash) {
  const std::string is = hash(scene());
  EXPECT_NE(is, hash(scene([](S::SoundClipT& s) { s.offset += 1; })));
  EXPECT_NE(is, hash(scene([](S::SoundClipT& s) { s.delay += 1; })));
  EXPECT_NE(is, hash(scene([](S::SoundClipT& s) { s.gain_db = -5; })));
  EXPECT_NE(is, hash(scene([](S::SoundClipT& s) { s.at_end = true; })));
  EXPECT_NE(is, hash(scene([](S::SoundClipT& s) { s.from = 1; })));
  EXPECT_NE(is, hash(scene([](S::SoundClipT& s) { s.duration = 1; })));
  EXPECT_NE(is, hash(scene([](S::SoundClipT& s) { s.levels = {S::SoundLevel(0, 0.5)}; })));
  EXPECT_NE(is, hash(scene([](S::SoundClipT& s) { s.with_picture = true; })));
  EXPECT_EQ(is, hash(scene([](S::SoundClipT& s) { s.name = "renamed.wav"; })));
}

TEST(SoundClip, RefusalsNameTheSound) {
  const auto says = [](const std::string& all, const char* why) {
    return all.find("PACKAGE_INVALID") != std::string::npos && all.find("pop.wav") != std::string::npos &&
           all.find(why) != std::string::npos;
  };
  EXPECT_TRUE(says(refused([](S::SoundClipT& s) { s.blob = 1; }), "blob table"));
  EXPECT_TRUE(says(refused([](S::SoundClipT& s) { s.from = -1; }), "negative"));
  EXPECT_TRUE(says(refused([](S::SoundClipT& s) { s.levels = {S::SoundLevel(5, 1), S::SoundLevel(5, 0)}; }), "ascending"));
  EXPECT_TRUE(says(refused([](S::SoundClipT& s) { s.levels = {S::SoundLevel(0, 1.5)}; }), "from 0 to 1"));
  EXPECT_TRUE(says(refused([](S::SoundClipT& s) { s.interval = 99; }), "under the timing's root"));
  EXPECT_TRUE(says(refused([](S::SoundClipT& s) { s.interval = 3; }), "under the timing's root"));
  EXPECT_TRUE(says(refused([](S::SoundClipT& s) { s.offset = std::numeric_limits<std::int64_t>::min(); }), "offset"));
  EXPECT_TRUE(says(refused([](S::SoundClipT& s) { s.delay = std::numeric_limits<std::int64_t>::max(); }), "delay"));
  EXPECT_TRUE(says(refused([](S::SoundClipT& s) { s.gain_db = std::numeric_limits<double>::quiet_NaN(); }), "decibels"));
  EXPECT_TRUE(says(refused([](S::SoundClipT& s) { s.gain_db = 41; }), "decibels"));
}

}  // namespace
