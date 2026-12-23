// The bracket check of Metal's timestamps (src/brackets.h), on made-up commit feedback.
#include "../src/brackets.h"

#include <gtest/gtest.h>

namespace palladion::gpu::detail::brackets {
namespace {

using Times = std::vector<std::pair<double, double>>;

Submission sub(uint64_t serial, double committedAt, Times times, std::vector<uint32_t> stamps, uint64_t doneAtCommit = 0) {
    Submission s;
    s.serial = serial, s.committedAt = committedAt, s.doneAtCommit = doneAtCommit;
    s.times = std::move(times), s.stampCommits = std::move(stamps), s.complete = true;
    return s;
}

// [ts0 | long work, ts1 | after, ts2] as three commits.
TEST(Brackets, HeldWhenEachCommitStartsAfterThoseBeforeItEnded) {
    const Submission s = sub(1, 10.0, {{10.0, 10.1}, {10.1, 11.0}, {11.0, 11.2}}, {0, 1});
    EXPECT_EQ(refused(s, {}), (std::vector<bool>{false, false}));
}

TEST(Brackets, BrokenWhenTheNextCommitStartedBeforeTheLongWorkEnded) {
    // The queued wait after ts1 released at 14.1 s while the long work ran to 15.5 s.
    const Submission s = sub(1, 10.0, {{10.0, 10.1}, {10.1, 15.5}, {14.1, 15.6}}, {0, 1});
    EXPECT_EQ(refused(s, {}), (std::vector<bool>{false, true}));
}

TEST(Brackets, AnUnreportedTimeRefusesTheTimestampsThatNeedIt) {
    const Submission s = sub(1, 10.0, {{10.0, 10.1}, {0.0, 10.5}, {10.5, 10.6}}, {0, 1});
    EXPECT_EQ(refused(s, {}), (std::vector<bool>{true, false})) << "ts0 needs commit 1's start; ts1 only its end";
}

// A commit whose GPU start equals its end is in order (cpp/rhi's rule: "A start equal to an end is in order"): the
// check holds both timestamps of the pair the mini read after dropped lists, whose first commit ran zero-length (gate
// run 20261212-043330: [3827411.687745, 3827411.687745], then [3827411.688242, 3827411.688246]). So that timestamp's
// "none" was not the check's: its entry read unwritten, which the device now reports (device_mtl.mm, complete()).
TEST(Brackets, AZeroLengthCommitIsInOrder) {
    const Submission s =
        sub(1, 3827411.687, {{3827411.687745, 3827411.687745}, {3827411.688242, 3827411.688246}}, {0, 1});
    EXPECT_EQ(refused(s, {}), (std::vector<bool>{false, false}));
}

TEST(Brackets, WithinTheHoldLaterSubmissionsAreNotNeeded) {
    const Submission s = sub(1, 10.0, {{10.0, 10.1}, {10.1, 11.0}}, {0, 1});
    Submission later = sub(2, 10.2, {{10.5, 11.5}}, {}, 0);  // started early, but the hold rules it out
    later.complete = false;
    EXPECT_EQ(refused(s, {&later}), (std::vector<bool>{false, false}));
}

TEST(Brackets, PastTheHoldItWaitsForLaterSubmissionsThenJudgesByTheirStart) {
    // The last timestamp was written 5.5 s after the first commit: its wait may have timed out.
    const Submission s = sub(1, 10.0, {{10.0, 10.1}, {10.1, 15.5}}, {0, 1});
    Submission later = sub(2, 10.2, {{14.1, 15.7}}, {}, 0);
    ASSERT_TRUE(concerns(s, later));
    later.complete = false;
    EXPECT_FALSE(refused(s, {&later})) << "not yet: the later submission's feedback is not in";
    later.complete = true;
    EXPECT_EQ(refused(s, {&later}), (std::vector<bool>{false, true})) << "it started inside ts1's bracket";
    later.times = {{15.5, 15.7}};
    EXPECT_EQ(refused(s, {&later}), (std::vector<bool>{false, false})) << "a start equal to an end is in order";
}

TEST(Brackets, OnlySubmissionsCommittedBeforeItWasSeenCompleteConcernIt) {
    const Submission s = sub(3, 10.0, {{10.0, 10.1}}, {0});
    EXPECT_TRUE(concerns(s, sub(4, 10.2, {}, {}, 2)));
    EXPECT_FALSE(concerns(s, sub(4, 10.2, {}, {}, 3))) << "committed after it was seen complete";
    EXPECT_FALSE(concerns(s, sub(2, 9.0, {}, {}, 1))) << "committed before it";
}

TEST(Turns, ACommitThatStartsBeforeWhatItFollowsHasEndedLostItsTurnOnceAWaitCanHaveRunOut) {
    const std::vector<uint8_t> built{0, 1, 0};
    Turns t;
    EXPECT_TRUE(t.kept(10.0, {{10.0, 10.1}, {10.1, 10.2}, {10.2, 10.3}}, built));
    // Two queues' times cross by some microseconds: no wait has run out so soon after it was queued.
    EXPECT_TRUE(t.kept(10.3, {{10.4, 10.5}, {10.499990, 10.6}, {10.599990, 10.7}}, built));
    EXPECT_FALSE(t.kept(11.0, {{11.0, 17.0}, {16.0, 16.1}, {17.0, 17.1}}, built)) << "a build before what it reads was made";
    EXPECT_FALSE(t.kept(18.0, {{18.0, 18.1}, {18.1, 23.0}, {22.0, 22.5}}, built)) << "a pass before its structure was made";
    // What lies before it may be another submission's, and commits of one queue do not wait for each other.
    EXPECT_TRUE(t.kept(24.0, {{24.0, 31.0}}, {0}));
    EXPECT_TRUE(t.kept(24.1, {{28.2, 28.3}}, {0}));
    EXPECT_FALSE(t.kept(24.2, {{28.2, 28.3}}, {1}));
    EXPECT_TRUE(t.kept(24.3, {{0, 0}}, {1})) << "a time that Metal did not report says nothing";
}

}  // namespace
}  // namespace palladion::gpu::detail::brackets
