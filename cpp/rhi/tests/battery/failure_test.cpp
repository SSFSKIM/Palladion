// A submission that fails on the GPU is never taken for one that completed (C1 K2.g; rhi.h, Device::wait): every way
// to its results refuses, and only its own. The failure is injected (palladion/rhi/testing.h: on Metal through the
// commit-feedback path a real error takes), never provoked: a real GPU fault reaches every process on the machine.
#include "battery.h"
#include "palladion/rhi/frames.h"
#include "palladion/rhi/testing.h"

#include <atomic>
#include <cstring>
#include <mutex>

namespace battery {
namespace {

namespace hook = palladion::rhi::testing;

constexpr uint64_t kBytes = 256;

class Failures : public ::testing::Test {
protected:
    NegativeDevice nd;
    Device* d = nullptr;
    Buffer* source = nullptr;
    std::vector<Buffer*> readbacks;

    void SetUp() override {
        if (!device()) GTEST_SKIP() << "no device here";
        ASSERT_TRUE(nd.create());
        d = nd.dev.get();
        source = d->createBuffer({kBytes * 4, kBufCopySrc | kBufCopyDst, "failure.source"});
        ASSERT_NE(source, nullptr);
        std::vector<uint8_t> init(kBytes * 4);
        for (size_t i = 0; i < init.size(); ++i) init[i] = uint8_t(i / kBytes + 1);  // block k holds k + 1
        d->writeBuffer(source, 0, init.data(), init.size());
    }
    void TearDown() override {
        if (!d) return;
        for (Buffer* b : readbacks) d->destroy(b);
        d->destroy(source);
    }
    Buffer* readback(const char* label) {
        readbacks.push_back(d->createBuffer({kBytes, kBufReadback | kBufCopyDst, label}));
        return readbacks.back();
    }
    // A submission that copies block `block` of the source (every byte block + 1) into `rb`.
    SubmitSerial copy(Buffer* rb, uint32_t block) {
        CommandEncoder* enc = d->beginCommands();
        enc->copyBufferToBuffer(source, block * kBytes, rb, 0, kBytes);
        return d->submit(enc);
    }
    bool holds(Buffer* rb, uint8_t value) {
        const auto* p = static_cast<const uint8_t*>(d->mapRead(rb));
        if (!p) return false;
        for (uint64_t i = 0; i < kBytes; ++i)
            if (p[i] != value) return false;
        return true;
    }
    size_t messagesNaming(const std::string& fragment) const {
        size_t n = 0;
        for (const std::string& m : nd.messages) n += m.find(fragment) != std::string::npos;
        return n;
    }
};

// The failure marked before the submission exists (Metal: its feedback handler finds it), in the middle of three in
// flight: wait throws for it alone, mapRead refuses its bytes alone, and the error is counted.
TEST_F(Failures, OnlyTheFailedSubmissionRefuses) {
    Buffer* rb[3] = {readback("failure.a"), readback("failure.b"), readback("failure.c")};
    const SubmitSerial first = copy(rb[0], 0);
    hook::failSubmission(*d, first + 1);
    const SubmitSerial failed = copy(rb[1], 1);
    const SubmitSerial last = copy(rb[2], 2);
    ASSERT_EQ(failed, first + 1);
    EXPECT_NO_THROW(d->wait(first));
    try {
        d->wait(failed);
        ADD_FAILURE() << "wait on the failed submission returned";
    } catch (const SubmissionFailed& e) {
        EXPECT_EQ(e.serial, failed);
        EXPECT_NE(std::string(e.what()).find("submission " + std::to_string(failed)), std::string::npos) << e.what();
    }
    EXPECT_NO_THROW(d->wait(last));
    EXPECT_TRUE(holds(rb[0], 1));
    EXPECT_EQ(d->mapRead(rb[1]), nullptr);
    EXPECT_TRUE(holds(rb[2], 3));
    EXPECT_EQ(messagesNaming("injected failure"), 2u);  // reported, and named by the refused read
    EXPECT_EQ(messagesNaming("mapRead: buffer 'failure.b' was last written by submission " + std::to_string(failed)), 1u);
    EXPECT_EQ(d->errorCount(), 2u);  // the failure, and the refused read
    // A second wait says so again; settle orders without a word.
    EXPECT_THROW(d->wait(failed), SubmissionFailed);
    EXPECT_NO_THROW(d->settle(failed));
}

// The failure marked once the submission has completed (Metal: after its feedback arrived) fails it from then on; a
// later submission that writes the buffer again makes it readable.
TEST_F(Failures, AFailureMarkedAfterCompletionAndARewrite) {
    Buffer* rb = readback("failure.rewritten");
    const SubmitSerial s = copy(rb, 0);
    d->settle(s);
    EXPECT_NO_THROW(d->wait(s));
    hook::failSubmission(*d, s);
    EXPECT_THROW(d->wait(s), SubmissionFailed);
    EXPECT_EQ(d->mapRead(rb), nullptr);
    const SubmitSerial again = copy(rb, 3);
    EXPECT_NO_THROW(d->wait(again));
    EXPECT_TRUE(holds(rb, 4));
}

// The notification carries the outcome, to Device::notifyCompleted's callbacks and FrameSlots' `retired` ones; the
// slots go on rotating past a failed frame.
TEST_F(Failures, NotificationsCarryTheOutcome) {
    Buffer* rb[3] = {readback("failure.n0"), readback("failure.n1"), readback("failure.n2")};
    std::mutex m;
    std::vector<std::pair<int, SubmitOutcome>> seen;
    {
        FrameSlots slots(*d, 3);
        for (uint32_t f = 0; f < 6; ++f) {
            const uint32_t k = slots.acquire();
            CommandEncoder* enc = d->beginCommands();
            enc->copyBufferToBuffer(source, (f % 4) * kBytes, rb[k], 0, kBytes);
            const SubmitSerial s = d->submit(enc);
            if (f == 1 || f == 4) hook::failSubmission(*d, s);
            d->notifyCompleted(s, [&, f](SubmitOutcome o) {
                std::lock_guard lock(m);
                seen.emplace_back(int(f), o);
            });
            slots.release(k, s, [&, f](SubmitOutcome o) {
                std::lock_guard lock(m);
                seen.emplace_back(100 + int(f), o);
            });
        }
    }
    ASSERT_EQ(seen.size(), 12u);
    for (const auto& [who, o] : seen) {
        const int f = who % 100;
        EXPECT_EQ(o, f == 1 || f == 4 ? SubmitOutcome::Failed : SubmitOutcome::Completed) << "frame " << f;
    }
}

// A failed submission's timestamps are refused too.
TEST_F(Failures, TimestampsOfAFailedSubmissionAreRefused) {
    if (!d->caps().timestamps) GTEST_SKIP() << "no timestamps";
    Buffer* rb = readback("failure.ts");
    CommandEncoder* enc = d->beginCommands();
    const uint32_t a = enc->writeTimestamp();
    enc->copyBufferToBuffer(source, 0, rb, 0, kBytes);
    const uint32_t b = enc->writeTimestamp();
    ASSERT_NE(a, ~0u);
    ASSERT_EQ(b, a + 1);
    const SubmitSerial s = d->submit(enc);
    hook::failSubmission(*d, s);
    d->settle(s);
    std::vector<uint64_t> ns(b + 1);
    EXPECT_FALSE(d->readTimestamps(s, ns));
    EXPECT_EQ(messagesNaming("readTimestamps: submission " + std::to_string(s) + " failed"), 1u);
}

}  // namespace
}  // namespace battery
