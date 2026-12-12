// pld-scene's measurement commands on the edges a package can have: a frame whose overlay step
// holds no draw (cost and record-form measure the last frame's list, and an empty list is a list).
#include <cstdio>
#include <fstream>

#include "corpus.h"
#include "spawn.h"

namespace palladion::scene::test {
namespace {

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
  const std::string path = ::testing::TempDir() + "pld_scene_tool_empty_overlay.pldn";
  {
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(built->file.data()), std::streamsize(built->file.size()));
    ASSERT_TRUE(f.good()) << path;
  }
  for (const std::vector<std::string>& argv :
       {std::vector<std::string>{PLD_SCENE_TOOL, "cost", path}, std::vector<std::string>{PLD_SCENE_TOOL, "cost", path, "--steps", "8"},
        std::vector<std::string>{PLD_SCENE_TOOL, "record-form", path}}) {
    const Ran r = run_program(argv);
    std::string line;
    for (const std::string& a : argv) line += " " + a;
    EXPECT_TRUE(r.ok()) << line << ": exit " << r.exit_code << ", signal " << r.signal << "\n" << r.out;
    EXPECT_EQ(r.out.find("nan"), std::string::npos) << line << "\n" << r.out;
    EXPECT_EQ(r.out.find("inf"), std::string::npos) << line << "\n" << r.out;
  }
  std::remove(path.c_str());
}

}  // namespace
}  // namespace palladion::scene::test
