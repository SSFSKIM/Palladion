// What a film claims (package.fbs Claim; root H5): it is in the built package as it was given, its hash and every key are
// those of the scene without it, and nothing about it is refused.
#include <gtest/gtest.h>

#include <memory>
#include <string>

#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "scene_build.h"

namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace S = palladion::schema;

namespace {

ir::BuiltPackage built(const char* says) {
  et::Package p(30);
  const std::uint32_t n = p.path(0, et::unit_square());
  p.t().root = p.fixed(palladion::eval::kFlicksPerSecond, "one");
  if (says != nullptr) {
    auto c = std::make_unique<S::ClaimT>();
    c->says = says, c->grounds = S::Grounds::Measured, c->changed = {"its size"};
    for (const std::uint32_t about : {n, 4000u}) {  // one that isn't there is the reader's to pass over
      c->about.push_back(std::make_unique<S::ClaimSubjectT>());
      c->about.back()->node = about;
    }
    p.pkg->composition->claims.push_back(std::move(c));
  }
  ir::Diagnostics d;
  auto out = ir::build_package(p.wire(), d);
  EXPECT_TRUE(out) << (d.items().empty() ? "" : d.items()[0].to_json());
  return std::move(*out);
}

TEST(Claims, AreInThePackageAndNotInItsHash) {
  const auto bare = built(nullptr), one = built("It is here."), other = built("It is there.");
  EXPECT_EQ(bare.package_hash.hex(), one.package_hash.hex());
  EXPECT_EQ(bare.package_hash.hex(), other.package_hash.hex());
  ir::Diagnostics d;
  const auto read = ir::parse_container(other.file, ir::Verify::Full, d);
  ASSERT_TRUE(read);
  const auto* claims = read->package()->composition()->claims();
  ASSERT_TRUE(claims && claims->size() == 1);
  EXPECT_EQ(claims->Get(0)->says()->str(), "It is there.");
  EXPECT_EQ(claims->Get(0)->about()->size(), 2u);
}

}  // namespace
