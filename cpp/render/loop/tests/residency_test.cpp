// The resident store's client interface compiles on its own target (pld_loop_residency: the layer, the graph and the IR
// only), and a client can implement and call it with no store linked.
#include "palladion/render/loop/residency.h"

#include <gtest/gtest.h>

#include <type_traits>
#include <unordered_set>
#include <utility>

namespace loop = palladion::render::loop;

static_assert(std::is_abstract_v<loop::ResidentStore>);
static_assert(std::is_abstract_v<loop::ResidentEntry>);
static_assert(sizeof(loop::ResidentLayout{}.metadata) == 64);
static_assert(std::is_aggregate_v<loop::ResidentKey>);

namespace {
// A store that refuses every request by name: what a client sees of a refusal.
struct Refusing final : loop::ResidentStore {
  loop::ResidentAnswer request(const loop::ResidentRequest& r) override { return {nullptr, r.label + ": refused"}; }
};
}  // namespace

TEST(Residency, AClientSeesARefusalByName) {
  Refusing store;
  loop::ResidentRequest req;
  req.key.layout = "test.layout";
  req.key.version = 1;
  req.label = "mesh";
  req.measure = [] { return loop::ResidentLayout{}; };
  req.write = [](std::span<std::byte>) {};
  const auto answer = static_cast<loop::ResidentStore&>(store).request(req);
  EXPECT_EQ(answer.entry, nullptr);
  EXPECT_EQ(answer.refusal, "mesh: refused");
}

namespace {
// An entry that only reports its key: what usage() reads.
struct KeyOnly final : loop::ResidentEntry {
  explicit KeyOnly(loop::ResidentKey k) : k_(std::move(k)) {}
  const loop::ResidentKey& key() const override { return k_; }
  std::uint64_t generation() const override { return 1; }
  std::span<const std::byte> metadata() const override { return {}; }
  palladion::gpu::Pin pin(const palladion::graph::RecordContext&) const override { return {}; }
  loop::ResidentKey k_;
};
}  // namespace

// The same bytes requested for indices and for bytes are two keys: unequal, hashed apart, two entries in a store's map.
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

TEST(Residency, AnEntryReportsItsKeysUsage) {
  loop::ResidentKey k;
  k.layout = "test.layout";
  k.version = 1;
  EXPECT_EQ(KeyOnly(k).usage(), palladion::gpu::ResidentUsage::Bytes);
  k.usage = palladion::gpu::ResidentUsage::Index;
  EXPECT_EQ(KeyOnly(k).usage(), palladion::gpu::ResidentUsage::Index);
}
