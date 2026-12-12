// pld-scene's measurement commands on the edges a package can have: a frame whose overlay step
// holds no draw (cost and record-form measure the last frame's list, and an empty list is a list).
#include <stdlib.h>
#include <unistd.h>

#include <cstdio>
#include <fstream>

#include "corpus.h"
#include "spawn.h"

namespace palladion::scene::test {
namespace {

/// A package written to a file of its own in a directory of its own (mkdtemp), both removed at the
/// end.
class PackageFile {
 public:
  explicit PackageFile(const std::vector<std::uint8_t>& bytes) {
    std::string pattern = ::testing::TempDir() + "pld_scene_tool_XXXXXX";
    if (!::mkdtemp(pattern.data())) return;
    dir_ = pattern;
    path_ = dir_ + "/package.pldn";
    std::ofstream f(path_, std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    if (!f.good()) {
      f.close();
      std::remove(path_.c_str());
      path_.clear();
    }
  }
  ~PackageFile() {
    if (!path_.empty()) std::remove(path_.c_str());
    if (!dir_.empty()) ::rmdir(dir_.c_str());
  }
  PackageFile(const PackageFile&) = delete;
  PackageFile& operator=(const PackageFile&) = delete;
  const std::string& path() const { return path_; }

 private:
  std::string dir_, path_;
};

std::string line_of(const std::vector<std::string>& argv) {
  std::string line;
  for (const std::string& a : argv) line += " " + a;
  return line;
}

TEST(SceneTool, CostAndRecordFormMeasureAnEmptyOverlayStep) {
  Package s;
  s.t().root = s.frames(6);
  auto built = build(s);
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  const auto desc = w.describe(5, 1, d);
  ASSERT_TRUE(desc) << messages(d);
  ASSERT_EQ(desc->overlay.size(), 1u);
  ASSERT_TRUE(desc->overlay[0]->draws.empty());
  const PackageFile file(built->file);
  ASSERT_FALSE(file.path().empty());
  for (const std::vector<std::string>& argv :
       {std::vector<std::string>{PLD_SCENE_TOOL, "cost", file.path()},
        std::vector<std::string>{PLD_SCENE_TOOL, "cost", file.path(), "--steps", "8"},
        std::vector<std::string>{PLD_SCENE_TOOL, "record-form", file.path()}}) {
    const Ran r = run_program(argv);
    const std::string line = line_of(argv);
    EXPECT_TRUE(r.ok()) << line << ": exit " << r.exit_code << ", signal " << r.signal << "\n" << r.out;
    EXPECT_EQ(r.out.find("nan"), std::string::npos) << line << "\n" << r.out;
    EXPECT_EQ(r.out.find("inf"), std::string::npos) << line << "\n" << r.out;
  }
}

}  // namespace
}  // namespace palladion::scene::test
