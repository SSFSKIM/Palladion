// The order in which a job of sums asks for them, by what they tell (source/sums.h). The frames are names and the sums are numbers.
#include <gtest/gtest.h>

#include <cstring>

#include "palladion/render/source/sums.h"

namespace palladion::render::source {
namespace {
using U = std::uint32_t;

struct Named final : loop::JobSource {
  U sums;
  explicit Named(U s) : sums(s) {}
  std::shared_ptr<const loop::Described> describe(U, U pos) override {
    auto d = std::make_shared<loop::Described>();
    d->name = std::to_string(pos) + ":" + std::to_string(sums), d->frameKey = pos;
    return d;
  }
  U frames(U, U pos) const override { return pos + 1; }
};
// A film whose sums are off by 8, 4, 2.7 ... codes; `stood`: how many of each frame's were made before, of which the last three are in the store.
struct Job {
  std::vector<U> stood;
  std::vector<float> off;  // by how much instead, one for each sum; the last goes on
  float each = 10;         // samples a pixel of each sum
  std::vector<std::string> made;
  U told = 0;
  loop::StreamMore more;
  std::unique_ptr<SumsSource> source;
  Job(std::vector<bool> has, traced::Enough enough, U most = 100, std::vector<U> stand = {}, std::vector<float> by = {}) : stood(std::move(stand)), off(std::move(by)) {
    source = std::make_unique<SumsSource>(SumsSource::With{
        .of = [](U sums) { return std::make_shared<Named>(sums); }, .has = std::move(has), .enough = enough, .most = most,
        .standing = [this](const loop::Described& d) {
          const U sums = U(std::stoul(d.name.substr(d.name.find(':') + 1))), far = d.frameKey < stood.size() ? stood[d.frameKey] : 0;
          return loop::Engine::Standing{sums + 3 > far ? std::min(far, sums) : 0, far};
        }});
    more.positions = source->positions();
    source->begin([this](loop::StreamMore m) { more = std::move(m); });
  }
  float after(U sums) const { return off.empty() ? 8.f / float(sums) : off[std::min<std::size_t>(sums, off.size()) - 1]; }
  // The next position, as an engine with a window of two would: described before the one before it has told.
  void run() {
    std::vector<std::string> names;
    while (told < more.positions) {
      while (names.size() < std::min(more.positions, told + 2)) names.push_back(source->describe(0, U(names.size()))->name);
      const U shown = source->frames(0, told), sums = U(std::stoul(names[told].substr(names[told].find(':') + 1)));
      made.push_back(names[told] + (shown ? "!" : ""));
      if (names[told].starts_with("9:")) break;
      std::vector<std::byte> words(traced::told_bytes(sums));
      traced::State s;
      s.parts = sums, s.worst = after(sums), s.samples = each * float(sums);
      std::memcpy(words.data(), &s, sizeof s);
      for (U k = 0; k < sums; ++k) {
        const traced::State::After a{after(k + 1), each * float(k + 1)};
        std::memcpy(words.data() + sizeof s + k * sizeof a, &a, sizeof a);
      }
      source->told(0, told++, words);
    }
  }
};
using Names = std::vector<std::string>;

TEST(SumsSource, AFrameIsTheSumAfterTheFirstThatIsGoodEnough) {
  Job job({true, true}, {2.7f, 0});
  EXPECT_FALSE(job.more.last);
  job.run();
  EXPECT_EQ(job.made, (Names{"0:1", "0:2", "0:3", "0:4", "0:4!", "1:1", "1:2", "1:3", "1:4", "1:4!"}));
  EXPECT_TRUE(job.more.last);
  EXPECT_EQ(job.source->frames(0, 9), 2u);
  ASSERT_TRUE(job.source->state(1));
  EXPECT_EQ(job.source->met(1), SumsSource::Met::Yes);
  EXPECT_EQ(job.source->state(1)->parts, 4u);
}
TEST(SumsSource, OrWhenItHasSoManySamples) {
  Job job({true}, {.1f, 20});
  job.run();
  EXPECT_EQ(job.made, (Names{"0:1", "0:2", "0:3", "0:3!"}));
}
TEST(SumsSource, OneThatIsNeverGoodEnoughEnds) {
  Job job({true}, {.1f, 0}, 4);
  job.run();
  EXPECT_EQ(job.made, (Names{"0:1", "0:2", "0:3", "0:4", "0:4", "0:4!"}));
  EXPECT_EQ(job.source->met(0), SumsSource::Met::Ended);
  EXPECT_TRUE(job.more.last);
}
// Samples that a place gets in any case may meet light where the first of them met none (Enough::kFewest).
TEST(SumsSource, NoGrainInTooFewSamplesIsNoEnd) {
  Job dark({true}, {0, 100}, 9, {}, {0, 3, 2});
  dark.each = 4, dark.run();
  EXPECT_EQ(dark.made.back(), "0:9!");
  EXPECT_EQ(dark.source->met(0), SumsSource::Met::Ended);
  Job even({true}, {0, 100}, 9, {}, {0});
  even.each = 4, even.run();
  EXPECT_EQ(even.made, (Names{"0:1", "0:2", "0:3", "0:3!"}));
  EXPECT_EQ(even.source->met(0), SumsSource::Met::Yes);
}
TEST(SumsSource, APictureThatIsOffByMoreThanTheSumBeforeItIsToldOf) {
  Job job({true}, {2, 0}, 100, {}, {5, 1.9f, 4});
  job.run();
  EXPECT_EQ(job.made, (Names{"0:1", "0:2", "0:3", "0:3!"}));
  EXPECT_EQ(job.source->met(0), SumsSource::Met::LightFoundLate);
  Job near({true}, {2, 0}, 100, {}, {5, 1.9f, 2.1f});
  near.run();
  EXPECT_EQ(near.source->met(0), SumsSource::Met::Yes);
}
TEST(SumsSource, FramesWithoutLightAreOnePositionEach) {
  Job job({false, false, true, false}, {8, 0});
  job.run();
  EXPECT_EQ(job.made, (Names{"0:1!", "1:1!", "2:1", "2:2", "2:2!", "3:1!"}));
  EXPECT_TRUE(job.more.last);
  Job none({false, false}, {8, 0});
  EXPECT_TRUE(none.more.last);
}
TEST(SumsSource, AFrameThatWasBegunGoesOnFromWhatStands) {
  Job stopped({true}, {2, 0}, 100, {2});
  stopped.run();
  EXPECT_EQ(stopped.made, (Names{"0:2", "0:2", "0:3", "0:4", "0:5", "0:5!"}));
  Job again({true}, {2, 0}, 100, {5});
  again.run();
  EXPECT_EQ(again.made, (Names{"0:5", "0:5", "0:5!"}));
  // One that is better than what is asked for: the same picture as from the beginning, and not the better one.
  Job better({true}, {2, 0}, 100, {90});
  better.run();
  EXPECT_EQ(better.made, (Names{"0:90", "0:90", "0:5!"}));
}

}  // namespace
}  // namespace palladion::render::source
