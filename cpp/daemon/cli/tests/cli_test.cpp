// The command line's parts that need no daemon: the JSON reader for frame descriptors, the
// runtime directory and socket path rules.
#include <gtest/gtest.h>

#include <cstdlib>

#include "json.h"
#include "palladion/daemon/cli/client.h"

namespace cli = palladion::daemon::cli;

namespace {

TEST(CliJson, ReadsDescriptors) {
  std::string error;
  auto v = cli::json::parse(R"([{"v": 1, "frame": 12, "added": "later"}, {"frame": -3, "v": 1}])", error);
  ASSERT_TRUE(v) << error;
  ASSERT_EQ(v->items.size(), 2u);
  EXPECT_EQ(v->items[0].get("frame")->number, 12);
  EXPECT_EQ(v->items[0].get("added")->text, "later");
  EXPECT_EQ(v->items[1].get("frame")->number, -3);
}

TEST(CliJson, RefusesMalformed) {
  std::string error;
  for (const char* bad : {"[", "{\"v\": }", "[1,]", "\"open", "[1] x", "{\"a\" 1}"})
    EXPECT_FALSE(cli::json::parse(bad, error)) << bad;
}

TEST(CliPaths, SocketNamesTheBuild) {
  const std::string id(64, 'a');
  const auto p = cli::socket_path(id, "/tmp/somewhere");
  EXPECT_EQ(p.filename().string(), "palladiond-" + std::string(32, 'a') + ".sock");
  ::setenv("PALLADION_RUNTIME_DIR", "/tmp/k9-runtime-test", 1);
  EXPECT_EQ(cli::runtime_dir(), "/tmp/k9-runtime-test");
  ::unsetenv("PALLADION_RUNTIME_DIR");
  EXPECT_NE(cli::runtime_dir().string().find("palladion-"), std::string::npos);
}

}  // namespace
