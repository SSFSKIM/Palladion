// The resident store's client interface compiles on its own target (pld_loop_residency: the layer, the graph and the IR
// only), and a client can implement and call it with no store linked.
#include "palladion/render/loop/residency.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace loop = palladion::render::loop;

static_assert(std::is_abstract_v<loop::ResidentStore>);
static_assert(std::is_abstract_v<loop::ResidentSet>);
static_assert(std::is_abstract_v<loop::ResidentLoader>);
static_assert(sizeof(loop::ResidentLayout{}.metadata) == 64);
static_assert(std::is_aggregate_v<loop::ResidentKey>);

namespace {
palladion::ir::Hash content(unsigned char c) {
  palladion::ir::Hash h{};
  h.bytes[0] = decltype(h.bytes)::value_type(c);
  return h;
}

// A client's side of a load, and of a store that measures and holds nothing.
struct Loader final : loop::ResidentLoader {
  loop::ResidentLayout measure(const palladion::ir::Hash& h) const override { return {std::uint64_t(h.bytes[0]), {}}; }
  void write(const palladion::ir::Hash&, const loop::ResidentLayout&, std::span<std::byte>) const override {}
};
struct Set final : loop::ResidentSet {
  std::vector<loop::ResidentKey> keys;
  std::vector<loop::ResidentLayout> layouts;
  std::vector<std::uint32_t> places;
  std::size_t size() const override { return keys.size(); }
  std::uint32_t place(std::size_t i) const override { return places.at(i); }
  const loop::ResidentKey& key(std::uint32_t p) const override { return keys.at(p); }
  const loop::ResidentLayout& layout(std::uint32_t p) const override { return layouts.at(p); }
  std::vector<palladion::gpu::Pin> pin(const palladion::graph::RecordContext&) const override { return {}; }
  palladion::gpu::Pin pin(const palladion::graph::RecordContext&, std::uint32_t) const override { return {}; }
  std::uint64_t handle(std::uint32_t) const override { return 0; }
  std::uint64_t address(std::uint32_t) const override { return 0; }
};
struct Describing final : loop::ResidentStore {
  using loop::ResidentStore::request;
  std::uint64_t sampler(const palladion::gpu::SamplerDesc&) const override { return 0; }
  std::shared_ptr<const loop::ResidentSet> request(std::span<const loop::ResidentRequest> all) override {
    auto s = std::make_shared<Set>();
    for (const auto& r : all) for (const auto& h : r.contents) {
      const loop::ResidentKey k{h, r.layout, r.version, r.usage};
      const auto at = std::ranges::find(s->keys, k);
      s->places.push_back(std::uint32_t(at - s->keys.begin()));
      if (at != s->keys.end()) continue;
      s->keys.push_back(k);
      s->layouts.push_back(r.loader->measure(h));
    }
    return s;
  }
};
}  // namespace

TEST(Residency, AClientReadsSizesByPlaceAndNamesAContentAsOftenAsItLikes) {
  Describing store;
  loop::ResidentRequest req;
  req.layout = "test.layout";
  req.version = 1;
  req.usage = palladion::gpu::ResidentUsage::Index;
  req.contents = {content(5), content(3), content(5)};
  req.loader = std::make_shared<Loader>();
  const auto set = static_cast<loop::ResidentStore&>(store).request(req);
  ASSERT_EQ(set->size(), 2u);
  EXPECT_EQ(set->place(0), set->place(2));
  EXPECT_EQ(set->layout(set->place(1)).bytes, 3u);
  EXPECT_EQ(set->key(set->place(1)).usage, palladion::gpu::ResidentUsage::Index);
  EXPECT_EQ(req.loader->name(content(5)), content(5).hex()) << "a loader that names nothing is named by the hash";
}

// The same bytes requested for indices and for bytes are two keys: unequal, hashed apart, two contents of a store.
TEST(Residency, KeysThatDifferOnlyInUsageAreTwoKeys) {
  loop::ResidentKey pulled;
  pulled.layout = "test.layout";
  pulled.version = 1;
  EXPECT_EQ(pulled.usage, palladion::gpu::ResidentUsage::Bytes) << "a key that names no usage is a key for bytes";
  loop::ResidentKey indexed = pulled;
  indexed.usage = palladion::gpu::ResidentUsage::Index;
  EXPECT_NE(pulled, indexed);
  EXPECT_EQ(pulled, loop::ResidentKey(pulled));
  const loop::ResidentKeyHash hash;
  EXPECT_NE(hash(pulled), hash(indexed));
  EXPECT_EQ(hash(pulled), hash(loop::ResidentKey(pulled)));
  const std::unordered_set<loop::ResidentKey, loop::ResidentKeyHash> keys{pulled, indexed, pulled};
  EXPECT_EQ(keys.size(), 2u);
}
