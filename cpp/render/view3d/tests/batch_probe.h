#pragma once
#include <gtest/gtest.h>
#include <array>
#include <cstring>
#include "palladion/gpu/testkit.h"
#include "palladion/shaders/pld_view3d_control_shaders.h"

namespace palladion::render::view3d::build_trial {

// Lavapipe's validation rejects a module containing both vertex entries
// and fragment subgroup operations. Test the reservation separately there;
// the L4 must also validate actual mesh + card rendering.
inline void probe(gpu::Device& d) {
  using namespace gpu;
  using U = std::uint32_t;
  ASSERT_LE(d.facts().subgroupSize, 32u);
  const auto pipe = d.computePipeline({check::batch_probe(), "csBatch", "build.batch"});
  ASSERT_TRUE(pipe);
  constexpr U requests = 43;  // 64 lanes less 1,4,...,61
  for (U cap : {1u, 21u, requests, 64u}) {
    using enum Access;
    using enum PassKind;
    PassGraph g;
    g.slots = {{.memory = Memory::Stream, .key = 1, .bytes = 40},
               {.memory = Memory::Scratch, .key = 2, .bytes = 40},
               {.memory = Memory::Readback, .key = 3, .bytes = 256},
               {.memory = Memory::Readback, .key = 4, .bytes = 40}};
    g.uses = {{0, Read, kStageCopy}, {1, Write, kStageCopy}, {1, ReadWrite, kStageCompute},
              {2, Write, kStageCompute}, {1, Read, kStageCopy}, {3, Write, kStageCopy}};
    g.passes = {{Copy, 0, 2}, {Compute, 2, 2}, {Copy, 4, 2}};
    g.lists = {{0, 3}};
    g.segments = {{0, 1}};
    auto frame = testkit::admit(d, g);
    ASSERT_TRUE(frame);
    const U init[10] = {0, cap * 8};
    auto stream = frame->stream(1, sizeof init);
    ASSERT_EQ(stream.bytes.size(), sizeof init);
    std::memcpy(stream.bytes.data(), init, sizeof init);
    auto rec = d.record(frame, g);
    auto* l = rec->list(0);
    ASSERT_TRUE(l && l->copy(0, 0, 0, sizeof init));
    auto* e = l->compute(1);
    ASSERT_TRUE(e);
    e->bump({.use = 0, .capacity = cap * 8, .maxRequest = 128, .form = BumpForm::Guarded});
    std::uint64_t push[] = {e->address(0), e->address(1)};
    e->dispatch(pipe.get(), push, sizeof push, 1);
    e->end();
    ASSERT_TRUE(l->copy(2, 0, 0, sizeof init) && l->end());
    U result[64]{}, header[10]{};
    rec->onSegment([&](SegmentEvent&) {
      const auto ids = rec->readback(2), counts = rec->readback(3);
      if (ids.size() == sizeof result) std::memcpy(result, ids.data(), sizeof result);
      if (counts.size() == sizeof header) std::memcpy(header, counts.data(), sizeof header);
    });
    const SegmentRef ref{rec, 0};
    const auto serial = d.submit({&ref, 1});
    ASSERT_NE(serial, 0u) << rec->refusal();
    ASSERT_EQ(d.wait(serial).outcome, Outcome::Completed);
    frame->release();
    BumpCounterWords words{};
    std::memcpy(&words, header, sizeof words);
    ASSERT_EQ(header[9], 0u);
    ASSERT_EQ(words.overflowed(BumpForm::Guarded), cap < requests);
    ASSERT_EQ(words.demand(BumpForm::Guarded), 8 * requests);
    std::array<bool, 65> seen{};
    for (U k = 0; k < 64; ++k) {
      const U index = result[k];
      if (k % 3 == 1) {
        ASSERT_EQ(index, 0u);
      } else if (cap >= requests) {
        ASSERT_NE(index, 0u);
      }
      if (!index) continue;
      ASSERT_LE(index, std::min(cap, requests));
      ASSERT_FALSE(seen[index]);
      seen[index] = true;
    }
  }
}
}  // namespace palladion::render::view3d::build_trial
