// pld-scene's measurement commands on the edges a package can have: a frame whose overlay step
// holds no draw (cost and record-form measure the last frame's list, and an empty list is a list),
// and frames N1 refuses (counted, never timed, and the run marked incomplete).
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
    EXPECT_NE(r.out.find("\"complete\": true"), std::string::npos) << line << "\n" << r.out;
  }
}

/// Frames N1 refuses (a square moving out to 2,000 frame units under a view group, refused by name
/// once past K5.d's switch) are counted, not timed; the run says it is incomplete and exits 1.
TEST(SceneTool, CostAndRecordFormCountRefusedFramesApart) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  const auto far = s.path(view, unit_square());
  styled(s, far);
  s.tween(far, P::Translation, span(0, 20), constant({0, 0, 0}), constant({2000, 0, 0}));
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  const PackageFile file(built->file);
  ASSERT_FALSE(file.path().empty());
  const std::vector<std::string> cost{PLD_SCENE_TOOL, "cost", file.path()};
  const Ran c = run_program(cost);
  EXPECT_TRUE(c.started && c.exit_code == 1) << line_of(cost) << ": exit " << c.exit_code << "\n" << c.out;
  EXPECT_NE(c.out.find("\"complete\": false"), std::string::npos) << c.out;
  EXPECT_EQ(c.out.find("\"n1_refused\": 0,"), std::string::npos) << c.out;
  EXPECT_NE(c.out.find("\"production_refused\": {\"snapshot\": 0,"), std::string::npos) << c.out;
  const std::vector<std::string> form{PLD_SCENE_TOOL, "record-form", file.path()};
  const Ran f = run_program(form);
  EXPECT_TRUE(f.started && f.exit_code == 1) << line_of(form) << ": exit " << f.exit_code << "\n" << f.out;
  EXPECT_NE(f.out.find("\"complete\": false"), std::string::npos) << f.out;
  EXPECT_EQ(f.out.find("\"refused\": 0,"), std::string::npos) << f.out;
}

}  // namespace
}  // namespace palladion::scene::test
