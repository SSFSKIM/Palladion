#include "palladion/media/blur_steps.h"

#include <gtest/gtest.h>

using namespace palladion::media;

// Chunk by chunk, of films, one line a reason, by the video's own frames.
TEST(BlurSteps, IsOneLineForEachReasonOfAVideo) {
    const BlurSteps haze{"of", 8, "Leave it out.", {"the haze (a.py:3)"}, {{0, 48}}}, cut{"a cut moves through a solid", 8, "", {"the `Cube` (b.py:9)"}, {{4, 5}}};
    std::vector<BlurSteps> all;
    for (const int64_t at : {48, 0, 200}) addSteps(all, haze, at);
    addSteps(all, cut, 96);
    addSteps(all, {"of", 8, "Leave it out.", {"the volume `Mist` (scene.py:41)", "the haze (a.py:3)"}, {{0, 1}}}, 96);
    ASSERT_EQ(all.size(), 2u);
    EXPECT_EQ(all[0].count(), 145);
    EXPECT_EQ(stepsTold(all[0], framesTold(all[0], {30, 1}), true),
              "Motion blur drew 145 frames, 0-96 (0-3.23 s) and 200-247 (6.67-8.27 s), as 8 whole pictures each, because of the haze (a.py:3) and the "
              "volume `Mist` (scene.py:41). That takes several times as long as usual.");
    EXPECT_EQ(stepsTold(all[1], framesTold(all[1], {24, 1}), false),
              "Motion blur drew frame 100 (4.17 s) as 8 whole pictures, because a cut moves through a solid: the `Cube` (b.py:9). That takes several times as long as "
              "usual.");
    // Few pictures, and many stretches and things.
    BlurSteps many{"`--shutter-steps 4` asks for them", 4, "", {"a", "b", "c", "d", "e"}, {}};
    for (int64_t k = 0; k < 6; ++k) many.frames.push_back({10 * k, 10 * k + 1});
    EXPECT_EQ(stepsTold(many, framesTold(many, {10, 1}), true),
              "Motion blur drew 6 frames, 0 (0 s), 10 (1 s), 20 (2 s) and 3 more stretches, as 4 whole pictures each, because `--shutter-steps 4` asks for them: a, b, c "
              "and more like them. That takes longer than usual.");
}

TEST(BlurSteps, ComesBackFromARecord) {
    std::vector<BlurSteps> all{{"of", 8, "Leave it out.", {"the haze (a.py:3)", "the volume `Mi\tst\n` (b.py:4)"}, {{0, 1}, {5, 48}}}, {"a cut moves through a solid", 4, "", {}, {{2, 3}}}};
    Facts facts{{"frames", "48"}};
    putSteps(facts, all);
    for (const auto& [name, value] : facts) EXPECT_EQ((name + value).find('\n'), std::string::npos);
    all[0].things[1] = "the volume `Mi st ` (b.py:4)";  // a record's value is one line
    EXPECT_EQ(stepsOf(facts), all);
    EXPECT_TRUE(stepsOf({{"frames", "48"}}).empty());
    EXPECT_TRUE(stepsOf({{"blur_steps.0", "8"}}).empty());
}
