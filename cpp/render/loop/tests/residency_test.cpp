// The resident store's client interface compiles on its own target (pld_loop_residency: the layer, the graph and the IR
// only), and a client can implement and call it with no store linked.
#include "palladion/render/loop/residency.h"

#include <gtest/gtest.h>

#include <type_traits>

namespace loop = palladion::render::loop;

static_assert(std::is_abstract_v<loop::ResidentStore>);
static_assert(std::is_abstract_v<loop::ResidentEntry>);
static_assert(sizeof(loop::ResidentLayout{}.metadata) == 64);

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
