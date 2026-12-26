// What the suites of lamps and of what lies over a surface run their kernels with.
#pragma once
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <random>
#include <span>
#include <utility>
#include <vector>

#include "palladion/gpu/testkit.h"
#include "reference.h"

namespace palladion::render::light {
namespace {

namespace tk = gpu::testkit;
namespace ref = reference;
using U = std::uint32_t;
using ref::V;

struct Slot {
  gpu::Memory memory;
  std::uint64_t bytes;
  std::function<void(std::byte*)> fill;  // Stream
};

// One compute pass: slot 0 is written and read back, the others are filled here.
void compute(gpu::Device& d, const std::vector<Slot>& slots, void* out,
             const std::function<void(gpu::PassEncoder&)>& body, std::uint64_t* nanoseconds = nullptr) {
  gpu::PassGraph graph;
  for (U i = 0; i < slots.size(); ++i) {
    graph.slots.push_back({.memory = slots[i].memory, .key = i + 1, .bytes = slots[i].bytes, .texture = {}});
    graph.uses.push_back({i, i ? gpu::Access::Read : gpu::Access::Write, gpu::kStageCompute});
  }
  graph.passes = {{gpu::PassKind::Compute, 0, U(slots.size())}};
  if (out) {
    graph.slots.push_back({.memory = gpu::Memory::Readback, .key = 90, .bytes = slots[0].bytes, .texture = {}});
    graph.passes.push_back({gpu::PassKind::Copy, U(graph.uses.size()), 2});
    graph.uses.push_back({0, gpu::Access::Read, gpu::kStageCopy});
    graph.uses.push_back({U(slots.size()), gpu::Access::Write, gpu::kStageCopy});
  }
  graph.lists = {{0, U(graph.passes.size())}};
  graph.segments = {{0, 1}};
  auto frame = tk::admit(d, graph);
  ASSERT_TRUE(frame);
  for (U i = 1; i < slots.size(); ++i) slots[i].fill(frame->stream(i + 1, slots[i].bytes).bytes.data());
  auto rec = d.record(frame, graph);
  ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
  auto* e = rec->list(0)->compute(0);
  ASSERT_TRUE(e) << rec->refusal();
  body(*e);
  e->end();
  if (out) ASSERT_TRUE(rec->list(0)->copy(1, 0, 0, slots[0].bytes)) << rec->refusal();
  ASSERT_TRUE(rec->list(0)->end()) << rec->refusal();
  bool read = !out;
  if (out)
    rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
      const auto data = raw->readback(U(slots.size()));
      if (data.size() < slots[0].bytes) return;
      std::memcpy(out, data.data(), slots[0].bytes);
      read = true;
    });
  const gpu::SegmentRef part{rec, 0};
  const auto serial = d.submit({&part, 1});
  ASSERT_NE(serial, 0u) << rec->refusal();
  const auto done = d.wait(serial);
  EXPECT_EQ(done.outcome, gpu::Outcome::Completed) << done.what;
  if (nanoseconds) *nanoseconds = done.gpuEndNs - done.gpuStartNs;
  frame->release();
  EXPECT_TRUE(read);
}

template <class T>
Slot stream(std::span<const T> data) {
  return {gpu::Memory::Stream, data.size_bytes(), [data](std::byte* to) { std::memcpy(to, data.data(), data.size_bytes()); }};
}
Slot scratch(std::uint64_t bytes) { return {gpu::Memory::Scratch, bytes, {}}; }

struct Random {
  std::mt19937_64 g{20261223};
  double in(double a, double b) { return std::uniform_real_distribution<>(a, b)(g); }
  V way() {
    std::normal_distribution<> n;
    return ref::unit({n(g), n(g), n(g)});
  }
};

struct Errors {
  double square = 0, most = 0, sum = 0;
  int n = 0;
  void add(double e) { square += e * e, sum += e, most = std::max(most, std::abs(e)), ++n; }
  double rms() const { return n ? std::sqrt(square / n) : 0; }
};

}  // namespace
}  // namespace palladion::render::light
