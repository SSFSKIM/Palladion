#include <gtest/gtest.h>

#include <string>

#include "palladion/ir/diagnostics.h"

namespace palladion::ir {
namespace {

TEST(Diagnostics, RegistryHoldsTheCodesOfG2) {
  for (const char* c : {"RUNTIME_INPUT_IN_BAKED_SINK", "GRID_INFEASIBLE", "AMBIGUOUS_PREDECESSOR", "PROPERTY_CONFLICT"}) {
    const DiagnosticCode* d = find_diagnostic_code(c);
    ASSERT_NE(d, nullptr) << c;
    EXPECT_EQ(d->severity, Severity::Error);
    EXPECT_EQ(d->source, "k1.toml");
    EXPECT_FALSE(d->fix.empty());
  }
  EXPECT_EQ(find_diagnostic_code("NO_SUCH_CODE"), nullptr);
}

TEST(Diagnostics, RegistryIsSortedAndUnique) {
  auto codes = diagnostic_codes();
  for (std::size_t i = 1; i < codes.size(); ++i) EXPECT_LT(codes[i - 1].code, codes[i].code);
}

TEST(Diagnostics, CodesAreCheckedAtCompileTime) {
  // code("NOT_REGISTERED") would not compile.
  constexpr const DiagnosticCode& c = code("PROPERTY_CONFLICT");
  static_assert(c.code == "PROPERTY_CONFLICT");
  Diagnostics ds;
  Diagnostic& d = ds.add(c, "two \"absolute\" clips overlap");
  d.node_id = 0x0123456789abcdefull;
  d.file = "scene.py";
  d.line = 12;
  d.time_start = 0;
  d.time_end = 705600000;
  EXPECT_TRUE(ds.has_errors());
  EXPECT_TRUE(ds.contains("PROPERTY_CONFLICT"));
  EXPECT_EQ(d.to_json(),
            "{\"code\":\"PROPERTY_CONFLICT\",\"severity\":\"error\",\"message\":\"two \\\"absolute\\\" clips "
            "overlap\",\"fix\":\"Separate the clips in time, make one of them additive, or declare a blend "
            "mode.\",\"node_id\":\"0123456789abcdef\",\"file\":\"scene.py\",\"line\":12,\"time\":[0,705600000]}");
}

}  // namespace
}  // namespace palladion::ir
