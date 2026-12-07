// NodeId stability (FD5, G2's K1.a tests).
#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "palladion/ir/node_id.h"
#include "test_support.h"

namespace palladion::ir {
namespace {

namespace S = palladion::schema;

struct Spec {
  std::string name;    // the test's handle on the node (its label)
  std::string parent;  // "" for a root
  std::string type;
  std::string key = {};
};

/// Builds the composition in list order and returns each named node's id.
std::map<std::string, std::uint64_t> ids(const std::vector<Spec>& specs, std::uint32_t line_offset = 0,
                                         Diagnostics* out = nullptr) {
  S::CompositionT comp;
  std::map<std::string, std::int32_t> index;
  for (const Spec& s : specs) {
    const std::int32_t parent = s.parent.empty() ? -1 : index.at(s.parent);
    auto n = test::node(parent, s.type, s.key, std::uint32_t(comp.nodes.size()) + 10 + line_offset);
    n->label = s.name;
    index[s.name] = std::int32_t(comp.nodes.size());
    comp.nodes.push_back(std::move(n));
  }
  Diagnostics local;
  Diagnostics& d = out ? *out : local;
  const bool ok = assign_node_ids(comp, d);
  if (!out) EXPECT_TRUE(ok);
  std::map<std::string, std::uint64_t> result;
  for (const auto& n : comp.nodes) result[n->label] = n->id;
  return result;
}

const std::vector<Spec> kBase = {
    {"scene", "", "Scene"},
    {"circle0", "scene", "Circle"},
    {"label0", "circle0", "Text"},
    {"square", "scene", "Square"},
    {"circle1", "scene", "Circle"},
    {"label1", "circle1", "Text"},
    {"hero", "scene", "Circle", "hero"},
    {"axes", "scene", "Axes"},
    {"tick", "axes", "Line"},
};

std::vector<Spec> insert_before(std::vector<Spec> specs, const std::string& before, Spec s) {
  for (auto it = specs.begin(); it != specs.end(); ++it)
    if (it->name == before) {
      specs.insert(it, s);
      return specs;
    }
  specs.push_back(s);
  return specs;
}

void expect_same(const std::map<std::string, std::uint64_t>& a, const std::map<std::string, std::uint64_t>& b,
                 const std::vector<std::string>& except = {}) {
  for (const auto& [name, id] : a) {
    if (!b.count(name)) continue;
    const bool changes = std::find(except.begin(), except.end(), name) != except.end();
    if (changes) EXPECT_NE(id, b.at(name)) << name << " should have been renumbered";
    else EXPECT_EQ(id, b.at(name)) << name << " changed id";
  }
}

TEST(NodeId, IdsAreNonZeroAndDistinct) {
  auto a = ids(kBase);
  std::set<std::uint64_t> seen;
  for (const auto& [name, id] : a) {
    EXPECT_NE(id, 0u) << name;
    EXPECT_TRUE(seen.insert(id).second) << name;
  }
  // The rule, stated directly.
  EXPECT_EQ(a["scene"], unkeyed_node_id(kRootParentId, "Scene", 0));
  EXPECT_EQ(a["circle1"], unkeyed_node_id(a["scene"], "Circle", 1));
  EXPECT_EQ(a["hero"], keyed_node_id(a["scene"], "hero"));
  EXPECT_EQ(a["label1"], unkeyed_node_id(a["circle1"], "Text", 0));
}

TEST(NodeId, InsertionElsewhereInTheTreeChangesNoId) {
  auto a = ids(kBase);
  auto specs = kBase;
  specs.push_back({"tick2", "axes", "Line"});
  specs.push_back({"inner_circle", "axes", "Circle"});
  specs.push_back({"late", "scene", "Arrow"});
  expect_same(a, ids(specs));
}

TEST(NodeId, SiblingOfAnotherTypeChangesNoId) {
  auto a = ids(kBase);
  expect_same(a, ids(insert_before(kBase, "circle0", {"dot", "scene", "Dot"})));
}

TEST(NodeId, KeyedSiblingChangesNoId) {
  auto a = ids(kBase);
  expect_same(a, ids(insert_before(kBase, "circle0", {"keyed", "scene", "Circle", "intro"})));
}

TEST(NodeId, LineNumbersChangeNoId) { expect_same(ids(kBase), ids(kBase, 1000)); }

TEST(NodeId, EarlierUnkeyedSameTypeSiblingRenumbersTheLaterOnesOnly) {
  auto a = ids(kBase);
  auto b = ids(insert_before(kBase, "circle0", {"new_circle", "scene", "Circle"}));
  // Each later unkeyed Circle takes the next ordinal, and its descendants follow.
  expect_same(a, b, {"circle0", "label0", "circle1", "label1"});
  EXPECT_EQ(b["new_circle"], a["circle0"]);  // positional: the first unkeyed Circle
  EXPECT_EQ(b["circle0"], a["circle1"]);
  EXPECT_EQ(b["label0"], a["label1"]);
  // Removing it again restores every id.
  expect_same(a, ids(kBase));
}

TEST(NodeId, DuplicateKeyIsAnErrorNamingBothNodes) {
  Diagnostics d;
  auto specs = kBase;
  specs.push_back({"hero2", "scene", "Square", "hero"});
  ids(specs, 0, &d);
  ASSERT_TRUE(d.has_errors());
  ASSERT_TRUE(d.contains("DUPLICATE_NODE_KEY"));
  EXPECT_FALSE(d.contains("NODE_ID_COLLISION"));
  const Diagnostic& e = d.items().front();
  EXPECT_NE(e.message.find("node 9"), std::string::npos) << e.message;
  EXPECT_NE(e.message.find("node 6"), std::string::npos) << e.message;
  EXPECT_NE(e.message.find("scene.py:"), std::string::npos) << e.message;
  EXPECT_EQ(e.file, "scene.py");
  EXPECT_NE(e.node_id, 0u);
}

TEST(NodeId, EqualKeysUnderDifferentParentsAreFine) {
  auto specs = kBase;
  specs.push_back({"a", "axes", "Line", "hero"});
  Diagnostics d;
  ids(specs, 0, &d);
  EXPECT_FALSE(d.has_errors());
}

}  // namespace
}  // namespace palladion::ir
