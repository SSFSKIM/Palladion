// The command line's parts that need no daemon: the JSON reader for frame descriptors, the
// runtime directory and socket path rules.
#include <gtest/gtest.h>

#include <pwd.h>
#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>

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
  ::setenv("PALLADION_FRAME_PATH", "present", 1);
  EXPECT_EQ(cli::socket_path(id, "/tmp/somewhere"), "/tmp/somewhere/" + p.filename().string());
  ::setenv("PALLADION_FRAME_PATH", "loop", 1);
  EXPECT_EQ(cli::socket_path(id, "/tmp/somewhere"), "/tmp/somewhere/palladiond-loop-" + std::string(32, 'a') + ".sock");
  ::setenv("PALLADION_FRAME_PATH", "fast", 1);
  EXPECT_THROW(cli::socket_path(id), cli::DaemonError);
  ::unsetenv("PALLADION_FRAME_PATH");
  ::setenv("PALLADION_RUNTIME_DIR", "/tmp/k9-runtime-test", 1);
  EXPECT_EQ(cli::runtime_dir(), "/tmp/k9-runtime-test");
  ::unsetenv("PALLADION_RUNTIME_DIR");
  EXPECT_NE(cli::runtime_dir().string().find("palladion-"), std::string::npos);
}

// The blob store's default root reads `~` as Python's os.path.expanduser does, so the native
// client and C6's Python name one store: HOME when set, even empty, else the password database.
TEST(CliPaths, DefaultBlobRootReadsHomeAsPythonDoes) {
  struct Env {
    std::string name;
    std::optional<std::string> old;
    explicit Env(const char* n) : name(n) {
      if (const char* v = std::getenv(n)) old = v;
    }
    ~Env() { old ? setenv(name.c_str(), old->c_str(), 1) : unsetenv(name.c_str()); }
  };
  Env home("HOME"), data("XDG_DATA_HOME"), pal("PALLADION_HOME"), blob("PALLADION_BLOB_ROOT");
  unsetenv("XDG_DATA_HOME");
  unsetenv("PALLADION_HOME");
  unsetenv("PALLADION_BLOB_ROOT");

  setenv("HOME", "/h/user//", 1);
  EXPECT_EQ(cli::default_blob_root(), std::filesystem::path("/h/user/.local/share/palladion/blobs"));
  setenv("HOME", "", 1);  // Python: "" + "" or "/"
  EXPECT_EQ(cli::default_blob_root(), std::filesystem::path("/.local/share/palladion/blobs"));
  unsetenv("HOME");  // Python asks the password database; a uid with no entry (a container) keeps ~
  if (const passwd* pw = getpwuid(getuid()); pw != nullptr && pw->pw_dir != nullptr) {
    std::string dir = pw->pw_dir;
    while (!dir.empty() && dir.back() == '/') dir.pop_back();
    EXPECT_EQ(cli::default_blob_root(), std::filesystem::path(dir.empty() ? "/" : dir) / ".local/share/palladion/blobs");
  } else {
    EXPECT_EQ(cli::default_blob_root(), std::filesystem::path("~/.local/share/palladion/blobs"));
  }
}

}  // namespace
