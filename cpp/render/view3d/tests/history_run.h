#pragma once
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <iostream>
#include <vector>

#include "palladion/gpu/trace.h"
#include "palladion/shaders/pld_view3d_control_shaders.h"

namespace palladion::render::view3d::history {

using U = std::uint32_t;
using Product = std::shared_ptr<gpu::Product>;
using Headers = std::array<gpu::BumpCounterWords, 2>;
using Image = std::vector<U>;
constexpr U width = 320, height = 180, frames = 8;
constexpr U cols = (width + 31) / 32, rows = (height + 31) / 32, roots = cols * rows;
constexpr U page_words = frames * roots * 64, budget = 16384;  // 1024 non-solid tiles
static_assert(width % 4 == 0 && height % 4 == 0);
constexpr U bytes(U capacity) { return sizeof(Headers) + 4 * (frames * roots + page_words + capacity); }
struct Push {
  std::uint64_t archive, output;
  U frame, tile_words, pages = page_words, table = roots * frames;
  std::uint64_t picture = 0;
};
using Block = check::push::history::g;
static_assert(sizeof(Push) == Block::size && offsetof(Push, frame) == Block::offset::frame);
static_assert(offsetof(Push, picture) == Block::offset::picture);

// Independently derive minimum allocation counts from the packed pictures.
// No pointers, directory walk or device data layout in this oracle.
inline void check_usage(const std::vector<Image>& images, const Headers& got) {
  ASSERT_EQ(images.size(), frames);
  U changed_pages = 0, new_tiles = 0, reused_tiles = 0, erased = 0;
  for (U f = 0; f < frames; ++f) {
    ASSERT_EQ(images[f].size(), width * height);
    for (U y = 0; y < height; y += 32) for (U x = 0; x < width; x += 32) {
      bool changed = false;
      for (U j = y; j < std::min(height, y + 32); j += 4)
        for (U i = x; i < std::min(width, x + 32); i += 4) {
          const U start = j * width + i;
          bool solid = true, same = f != 0, was_solid = true;
          for (U v = 0; v < 4; ++v) for (U u = 0; u < 4; ++u) {
            const U k = start + v * width + u;
            solid &= images[f][k] == images[f][start];
            if (f) {
              same &= images[f][k] == images[f-1][k];
              was_solid &= images[f-1][k] == images[f-1][start];
            }
          }
          changed |= !same;
          new_tiles += !solid && !same;
          reused_tiles += !solid && same;
          erased += solid && !was_solid;
        }
      changed_pages += changed;
    }
  }
  EXPECT_GT(erased, 0u);
  EXPECT_GT(reused_tiles, 0u);
  EXPECT_LT(changed_pages, frames * roots);
  EXPECT_EQ(got[0].used, new_tiles * 16);
  EXPECT_EQ(got[1].used, changed_pages * 64);
  std::cout << "packed history: new_tiles=" << new_tiles << " reused=" << reused_tiles
            << " pages=" << changed_pages << " used_bytes=" << sizeof(Headers) +
                4 * (roots * frames + got[0].used + got[1].used)
            << " product_bytes=" << bytes(budget) << " full=" << frames * width * height * 4 << "\n";
}

// Input frames are never copied from the CPU in the native test. A single
// recording owns the whole immutable batch, including all of its roots.
inline void encode(gpu::Device& d, gpu::trace::TraceDevice* trace, const std::vector<Product>& inputs,
                   U capacity, Product& saved, const std::vector<Image>& oracle = {}) {
  using enum gpu::Access;
  ASSERT_EQ(inputs.size(), frames);
  ASSERT_TRUE(capacity == 16 || capacity == budget);
  const bool refuse = capacity == 16;
  const Headers init{{{0, capacity}, {0, page_words}}};
  saved = d.product(d.derivedBudget(), {{gpu::SlotKind::Bytes, bytes(capacity), {}, "pages+tiles"}}, "history");
  ASSERT_EQ(saved->state(), gpu::ProductState::Empty) << saved->refusal();
  gpu::PassGraph g;
  g.slots = {{.own = gpu::Ownership::SharedDerived, .produced = true, .bytes = bytes(capacity), .texture = {}},
             {.memory = gpu::Memory::Stream, .key = 1, .bytes = sizeof init, .texture = {}},
             {.memory = gpu::Memory::Readback, .key = 2, .bytes = sizeof init, .texture = {}}};
  gpu::Bindings bindings;
  bindings.slots.resize(3 + frames);
  bindings.slots[0].product = saved;
  g.passes = {{gpu::PassKind::Copy, 0, 2}};
  g.uses = {{1, Read, gpu::kStageCopy}, {0, Write, gpu::kStageCopy}};
  for (U i = 0; i < frames; ++i) {
    ASSERT_EQ(inputs[i]->state(), gpu::ProductState::Complete);
    ASSERT_EQ(inputs[i]->components(), 1u);
    const auto& tex = inputs[i]->component(0).texture;
    ASSERT_EQ(tex.format, gpu::Format::RGBA32Float);
    ASSERT_EQ(tex.width, width);
    ASSERT_EQ(tex.height, height);
    g.slots.push_back({.own = gpu::Ownership::SharedDerived, .kind = gpu::SlotKind::Texture, .texture = tex});
    bindings.slots[3 + i].product = inputs[i];
    g.passes.push_back({gpu::PassKind::Compute, U(g.uses.size()), 2});
    g.uses.push_back({0, ReadWrite, gpu::kStageCompute});
    g.uses.push_back({3 + i, Read, gpu::kStageCompute});
  }
  g.passes.push_back({gpu::PassKind::Copy, U(g.uses.size()), 2});
  g.uses.insert(g.uses.end(), {{0, Read, gpu::kStageCopy}, {2, Write, gpu::kStageCopy}});
  g.lists = {{0, U(g.passes.size())}};
  g.segments = {{0, 1}};
  auto pipe = d.computePipeline({check::history(), "csSave", "save tiles"});
  ASSERT_TRUE(pipe);
  auto a = d.admit(d.frameBudget(), d.need(g));
  ASSERT_TRUE(a.frame) << a.what;
  auto stream = a.frame->stream(1, sizeof init);
  ASSERT_GE(stream.size(), sizeof init);
  std::memcpy(stream.data(), &init, sizeof init);
  auto rec = d.record(a.frame, g, bindings);
  auto* list = rec->list(0);
  ASSERT_TRUE(list) << rec->refusal();
  ASSERT_TRUE(list->copy(0, 0, 0, sizeof init)) << rec->refusal();
  for (U i = 0; i < frames; ++i) {
    auto* e = list->compute(1 + i);
    ASSERT_TRUE(e) << rec->refusal();
    e->bump({0, 0, capacity, 16, 0, gpu::BumpForm::Guarded, gpu::BumpDemand::LowerBound});
    e->bump({0, 16, page_words, 64, 0, gpu::BumpForm::Guarded, gpu::BumpDemand::LowerBound});
    const Push push{e->address(0), 0, i, capacity, page_words, roots * frames, e->handle(1)};
    e->dispatch(pipe.get(), &push, sizeof push, cols, rows);
    e->end();
  }
  ASSERT_TRUE(list->copy(1 + frames, 0, 0, sizeof init) && list->end()) << rec->refusal();
  if (trace) {
    auto report = init;
    report[0].used = 16;
    report[1].used = roots * 64;
    if (refuse) report[0].restLo = 16;
    auto dst = trace->bytes(*rec, 2);
    ASSERT_EQ(dst.size(), sizeof report);
    std::memcpy(dst.data(), &report, sizeof report);
  }
  Headers got{};
  bool judged = false;
  rec->onSegment([&](gpu::SegmentEvent& event) {
    if (event.completion().outcome != gpu::Outcome::Completed) return;
    const auto b = rec->readback(2);
    if (b.size() == sizeof got) std::memcpy(&got, b.data(), sizeof got);
    for (U i = 0; i < 2; ++i) {
      if (got[i].capacity != init[i].capacity || got[i].used > got[i].capacity ||
          got[i].overflowed(gpu::BumpForm::Guarded) || got[i].used % (i ? 64 : 16) ||
          (i && got[i].used < roots * 64)) {
        event.reject("invalid or full history");
        return;
      }
    }
    judged = true;
  });
  const gpu::SegmentRef ref{rec, 0};
  auto serial = d.submit({&ref, 1});
  ASSERT_NE(serial, 0u) << rec->refusal();
  if (trace) trace->completeAll();
  if (refuse) {
    EXPECT_THROW(d.wait(serial), gpu::SubmissionFailed);
    EXPECT_FALSE(judged);
    EXPECT_GT(got[0].rest(), 0u);
    EXPECT_EQ(got[1].rest(), 0u);
  } else {
    ASSERT_EQ(d.wait(serial).outcome, gpu::Outcome::Completed);
    ASSERT_TRUE(judged);
    if (!trace) ASSERT_NO_FATAL_FAILURE(check_usage(oracle, got));
  }
  a.frame->release();
}

inline void decode(gpu::Device& d, gpu::trace::TraceDevice* trace, const Product& saved,
                   const std::vector<Image>& oracle) {
  using enum gpu::Access;
  ASSERT_EQ(saved->state(), gpu::ProductState::Complete);
  ASSERT_EQ(saved->component(0).bytes, bytes(budget));
  if (!trace) ASSERT_EQ(oracle.size(), frames);
  auto pipe = d.computePipeline({check::history(), "csRestore", "read tiles"});
  ASSERT_TRUE(pipe);
  constexpr U size = width * height * 4;
  gpu::PassGraph g;
  g.slots = {{.own = gpu::Ownership::SharedDerived, .bytes = bytes(budget), .texture = {}},
             {.memory = gpu::Memory::Readback, .key = 1, .bytes = size, .texture = {}}};
  g.passes = {{gpu::PassKind::Compute, 0, 2}};
  g.uses = {{0, Read, gpu::kStageCompute}, {1, Write, gpu::kStageCompute}};
  g.lists = {{0, 1}};
  g.segments = {{0, 1}};
  gpu::Bindings bindings;
  bindings.slots.resize(2);
  bindings.slots[0].product = saved;
  for (U i : {7u, 0u, 5u, 3u, 6u, 2u, 4u, 1u, 0u}) {
    SCOPED_TRACE(i);
    auto a = d.admit(d.frameBudget(), d.need(g));
    ASSERT_TRUE(a.frame) << a.what;
    auto rec = d.record(a.frame, g, bindings);
    auto* list = rec->list(0);
    ASSERT_TRUE(list) << rec->refusal();
    auto* e = list->compute(0);
    ASSERT_TRUE(e) << rec->refusal();
    const Push push{e->address(0), e->address(1), i, budget};
    e->dispatch(pipe.get(), &push, sizeof push, (width + 7) / 8, (height + 7) / 8);
    e->end();
    ASSERT_TRUE(list->end()) << rec->refusal();
    Image actual(width * height);
    bool read = false;
    rec->onSegment([&](gpu::SegmentEvent& event) {
      if (event.completion().outcome != gpu::Outcome::Completed) return;
      const auto b = rec->readback(1);
      if (b.size() != size) return;
      if (!trace) std::memcpy(actual.data(), b.data(), size);
      read = true;
    });
    const gpu::SegmentRef ref{rec, 0};
    auto serial = d.submit({&ref, 1});
    ASSERT_NE(serial, 0u) << rec->refusal();
    if (trace) trace->completeAll();
    ASSERT_EQ(d.wait(serial).outcome, gpu::Outcome::Completed);
    a.frame->release();
    ASSERT_TRUE(read);
    if (!trace) ASSERT_EQ(actual, oracle[i]);
  }
}

}  // namespace palladion::render::view3d::history
