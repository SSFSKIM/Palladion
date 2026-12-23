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
  const auto desc = w.describe(5, {1}, d);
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

/// Frames N1 refuses (a square whose scale grows to 1e200, its transform not finite in float32 from
/// some frame on, refused there as production refuses it) are counted, not timed; the run says it
/// is incomplete and exits 1.
TEST(SceneTool, CostAndRecordFormCountRefusedFramesApart) {
  Package s;
  Spans span{s, {}};
  const auto square = s.path(0, unit_square());
  styled(s, square);
  s.tween(square, P::Scale, span(0, 20), constant({1, 1, 1}), constant({1e200, 1e200, 1}));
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
  EXPECT_EQ(c.out.find("\"production_refused\": {\"snapshot\": 0,"), std::string::npos) << c.out;
  // Over frames N1 refuses every one of, no first frame to time a second worker on.
  const std::vector<std::string> late{PLD_SCENE_TOOL, "cost", file.path(), "--frames", "21:24"};
  const Ran l = run_program(late);
  EXPECT_TRUE(l.started && l.exit_code == 1) << line_of(late) << ": exit " << l.exit_code << "\n" << l.out;
  EXPECT_NE(l.out.find("\"n1_second_worker_first_frame\": null"), std::string::npos) << l.out;
  const std::vector<std::string> form{PLD_SCENE_TOOL, "record-form", file.path()};
  const Ran f = run_program(form);
  EXPECT_TRUE(f.started && f.exit_code == 1) << line_of(form) << ": exit " << f.exit_code << "\n" << f.out;
  EXPECT_NE(f.out.find("\"complete\": false"), std::string::npos) << f.out;
  EXPECT_EQ(f.out.find("\"refused\": 0,"), std::string::npos) << f.out;
}

/// A number that follows `key` in `out` after `from` (-1 when there is none).
long long number_after(const std::string& out, const std::string& from, const std::string& key) {
  const std::size_t at = out.find(from);
  if (at == std::string::npos) return -1;
  const std::size_t k = out.find("\"" + key + "\": ", at);
  if (k == std::string::npos) return -1;
  return std::atoll(out.c_str() + k + key.size() + 4);
}

/// The decimal that follows `key` in `out` after `from` (-1 when there is none).
double decimal_after(const std::string& out, const std::string& from, const std::string& key) {
  const std::size_t at = out.find(from);
  if (at == std::string::npos) return -1;
  const std::size_t k = out.find("\"" + key + "\": ", at);
  if (k == std::string::npos) return -1;
  return std::atof(out.c_str() + k + key.size() + 4);
}

/// cost gives the frame a root mover crosses the whole list on by itself, apart from the average
/// over every frame after the first: 60 squares at the roots and a 61st whose ZIndex tweens from -1
/// to 1 over 24 frames, crossing them all once, at the run's middle, where every leaf after its old
/// place (the whole list, a single group) is hashed again.
TEST(SceneTool, CostGivesTheFrameARootMoverCrossesTheListOnApart) {
  Package s;
  Spans span{s, {}};
  for (int i = 0; i < 60; ++i) {
    const auto square = s.path(0, unit_square());
    styled(s, square);
    s.base(square, P::Translation, constant({0.01 * i, 0, 0}));
  }
  const auto mover = s.path(0, unit_square());
  styled(s, mover);
  s.tween(mover, P::ZIndex, span(0, 24), constant({-1}), constant({1}));
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  const PackageFile file(built->file);
  ASSERT_FALSE(file.path().empty());
  const std::vector<std::string> cost{PLD_SCENE_TOOL, "cost", file.path()};
  const Ran c = run_program(cost);
  ASSERT_TRUE(c.ok()) << line_of(cost) << ": exit " << c.exit_code << "\n" << c.out;
  const std::string most = "\"most_leaves_hashed\"";
  const long long frame = number_after(c.out, most, "frame");
  EXPECT_GE(frame, 11) << c.out;
  EXPECT_LE(frame, 13) << c.out;
  EXPECT_GE(number_after(c.out, most, "leaves_hashed"), 15) << c.out;  // 61 records, four to a leaf
  EXPECT_EQ(number_after(c.out, most, "groups_hashed"), 1) << c.out;
  EXPECT_GE(number_after(c.out, "\"slowest\"", "frame"), 1) << c.out;
  // The two workers take the same frames: the timed one every frame the describing one times after
  // its first, and each one's whole frame printed beside the other's.
  const long long described = number_after(c.out, "\"frames_timed\"", "n1_describe");
  EXPECT_EQ(described, 24) << c.out;
  EXPECT_EQ(number_after(c.out, "\"n1_steps_per_frame\"", "frames"), described - 1) << c.out;
  EXPECT_NE(c.out.find("\"timed\": {\"frame_ms\": "), std::string::npos) << c.out;
  EXPECT_NE(c.out.find("\"describing\": {\"frame_ms\": "), std::string::npos) << c.out;
  // The whole frame's split: every part a clock inside describe's, so what none covers is not
  // negative; a rank moves the mover's place, not its record, so no record is made.
  const std::string split = "\"n1_frame_split_ms\"";
  const std::size_t rest = c.out.find("\"rest\": ", c.out.find(split));
  ASSERT_NE(rest, std::string::npos) << c.out;
  EXPECT_GE(std::atof(c.out.c_str() + rest + 8), 0.0) << c.out;
  const std::size_t made = c.out.find("\"records_made\": ", c.out.find(split));
  ASSERT_NE(made, std::string::npos) << c.out;
  EXPECT_EQ(std::atof(c.out.c_str() + made + 16), 0.0) << c.out;
}

/// cost and open print D19's state: on a camera pan, on, with its counts and which test decided the
/// switch after the first frame (a pan certifies every kept stretch, unless --no-stretch tests each
/// record on its own bound); with the decision off (every step varying, D5's oracle), off and why.
TEST(SceneTool, CostAndOpenPrintWhetherACameraFrameLeavesTheGroupResident) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.tween(view, P::Translation, span(0, 12), constant({0, 0, 0}), constant({1.5, -0.5, 0}));
  for (int i = 0; i < 8; ++i) {
    const auto square = s.path(view, unit_square());
    styled(s, square);
    s.base(square, P::Translation, constant({0.1 * i, 0, 0}));
  }
  span.finish(12);
  auto built = build(s);
  ASSERT_TRUE(built);
  const PackageFile file(built->file);
  ASSERT_FALSE(file.path().empty());
  for (const bool stretch : {true, false}) {
    std::vector<std::string> cost{PLD_SCENE_TOOL, "cost", file.path()};
    if (!stretch) cost.push_back("--no-stretch");
    const Ran c = run_program(cost);
    ASSERT_TRUE(c.ok()) << line_of(cost) << ": exit " << c.exit_code << "\n" << c.out;
    EXPECT_NE(c.out.find("\"d19\": {\"carry\": \"on\", \"why\": \"\", \"camera_moves\": true, \"under_group\": 8, "
                         "\"read_nodes\": 0, \"inexact_nodes\": 8, \"owned_under_group\": 0"),
              std::string::npos)
        << c.out;
    EXPECT_NE(c.out.find(stretch ? "\"stretch_bound\": true" : "\"stretch_bound\": false"), std::string::npos) << c.out;
    // Per frame after the first, over the frames described only: exactly one stretch, or the eight
    // squares each on its own bound, at every frame.
    const std::string sw = "\"n1_switch_per_frame\"";
    EXPECT_EQ(decimal_after(c.out, sw, "stretches_certified"), stretch ? 1.0 : 0.0) << c.out;
    EXPECT_EQ(decimal_after(c.out, sw, "stretches_not_certified"), 0.0) << c.out;
    EXPECT_EQ(decimal_after(c.out, sw, "node_bound_tests"), stretch ? 0.0 : 8.0) << c.out;
    EXPECT_EQ(decimal_after(c.out, sw, "node_bound_certified"), stretch ? 0.0 : 8.0) << c.out;
    EXPECT_EQ(decimal_after(c.out, sw, "exact_tests"), 0.0) << c.out;
    EXPECT_EQ(decimal_after(c.out, sw, "exact_written"), 0.0) << c.out;
    EXPECT_EQ(number_after(c.out, "\"n1_frame_split_ms\"", "records_made"), 0) << c.out;
    // A second worker's first frame, after the first worker made the shared records: the same
    // frame as the describing worker's first.
    EXPECT_NE(c.out.find("\"n1_second_worker_first_frame\": {\"frame\": 0, \"ms\": "), std::string::npos) << c.out;
  }
  const std::vector<std::string> open{PLD_SCENE_TOOL, "open", file.path()};
  const Ran o = run_program(open);
  ASSERT_TRUE(o.ok()) << line_of(open) << ": exit " << o.exit_code << "\n" << o.out;
  EXPECT_NE(o.out.find("\"d19\": {\"carry\": \"on\""), std::string::npos) << o.out;
}

/// A curve reading a tracker that is constant until a tween over the scene's last 19 frames (17 to
/// 35 of 36): M4's read-driven plot in small.
std::unique_ptr<Built> late_read_curve() {
  Package s;
  Spans span{s, {}};
  const auto t = tracker(s);
  s.base(t, P::Value, constant({1, 0}));
  s.tween(t, P::Value, span(16, 20), from_current(), constant({2, 0}));
  const E x = s.b.param(0);
  styled(s, s.curve(0, x, read(s, t, C::Property, 0, P::Value) * x * x, 0, 2), 0.03, 1);
  span.finish(24);
  return build(s);
}

/// cost at random access and at the floor (every step varying, no memo, random access): complete,
/// with its mode printed and every asked frame timed on both sides.
TEST(SceneTool, CostAtRandomAccessAndAtTheFloor) {
  const auto built = late_read_curve();
  ASSERT_TRUE(built);
  const PackageFile file(built->file);
  ASSERT_FALSE(file.path().empty());
  for (const bool floor : {false, true}) {
    std::vector<std::string> cost{PLD_SCENE_TOOL, "cost", file.path(), "--order", "random", "--steps", "8"};
    if (floor) cost.insert(cost.end(), {"--every-step", "--no-memo"});
    const Ran c = run_program(cost);
    ASSERT_TRUE(c.ok()) << line_of(cost) << ": exit " << c.exit_code << "\n" << c.out;
    EXPECT_NE(c.out.find("\"complete\": true"), std::string::npos) << c.out;
    EXPECT_NE(c.out.find(floor ? "\"mode\": {\"order\": \"random\", \"every_step\": true, \"memos\": false}"
                               : "\"mode\": {\"order\": \"random\", \"every_step\": false, \"memos\": true}"),
              std::string::npos)
        << c.out;
    EXPECT_EQ(number_after(c.out, "\"frames_timed\"", "n1_describe"), 36) << c.out;
    EXPECT_EQ(number_after(c.out, "\"frames_timed\"", "snapshot_and_frame_key"), 36) << c.out;
  }
  const std::vector<std::string> bad{PLD_SCENE_TOOL, "cost", file.path(), "--order", "sideways"};
  const Ran b = run_program(bad);
  EXPECT_TRUE(b.started && b.exit_code == 2) << b.out;
}

/// threads: every frame on both sides at each thread count, a worker per thread with its memos'
/// counts, and the generator's memo consulted.
TEST(SceneTool, ThreadsDescribeEveryFrameAtEachThreadCount) {
  const auto built = late_read_curve();
  ASSERT_TRUE(built);
  const PackageFile file(built->file);
  ASSERT_FALSE(file.path().empty());
  const std::vector<std::string> argv{PLD_SCENE_TOOL, "threads", file.path(), "--threads", "1,3,40", "--steps", "8"};
  const Ran r = run_program(argv);
  ASSERT_TRUE(r.ok()) << line_of(argv) << ": exit " << r.exit_code << "\n" << r.out;
  for (const std::string t : {"1", "3"}) {
    const std::string at = "{\"threads\": " + t + ",";
    ASSERT_NE(r.out.find(at), std::string::npos) << r.out;
    const std::size_t done = r.out.find("\"frames_done\": {\"production\": 36, \"n1\": 36}", r.out.find(at));
    EXPECT_NE(done, std::string::npos) << r.out;
    EXPECT_GT(number_after(r.out, at, "misses"), 0) << r.out;  // the first worker's geometry memo, consulted
  }
  // Three workers: three entries, each with its geometry memo's counts.
  const std::size_t three = r.out.find("{\"threads\": 3,");
  const std::size_t end = r.out.find('\n', r.out.find("\"workers\"", three));
  const std::string row = r.out.substr(three, end - three);
  std::size_t workers = 0;
  for (std::size_t at = row.find("\"geometry\": {\"made\": "); at != std::string::npos;
       at = row.find("\"geometry\": {\"made\": ", at + 1))
    ++workers;
  EXPECT_EQ(workers, 3u) << row;
  EXPECT_NE(r.out.find("{\"threads\": 40, \"skipped\": \"more threads than frames\"}"), std::string::npos) << r.out;
  EXPECT_NE(r.out.find("{\"complete\": true,"), std::string::npos) << r.out;
}

/// reruns: the curve's generator runs on the first frame and again only while its tracker moves.
TEST(SceneTool, RerunsNameTheFramesAReadDrivenCurveRunsAgain) {
  const auto built = late_read_curve();
  ASSERT_TRUE(built);
  const PackageFile file(built->file);
  ASSERT_FALSE(file.path().empty());
  const std::vector<std::string> argv{PLD_SCENE_TOOL, "reruns", file.path()};
  const Ran r = run_program(argv);
  ASSERT_TRUE(r.ok()) << line_of(argv) << ": exit " << r.exit_code << "\n" << r.out;
  const std::size_t ranges = r.out.find("\"ranges\": [[0, 0], [");
  ASSERT_NE(ranges, std::string::npos) << r.out;
  const long long again = std::atoll(r.out.c_str() + ranges + std::string("\"ranges\": [[0, 0], [").size());
  EXPECT_GE(again, 16) << r.out;  // nothing between the first frame and the tween
  EXPECT_LE(again, 18) << r.out;
  EXPECT_NE(r.out.find(", 35]]"), std::string::npos) << r.out;  // then every frame of the tween, to the last
  EXPECT_EQ(number_after(r.out, "\"frames\": 36", "frames_with_a_generator_run"), 1 + 36 - again) << r.out;
  EXPECT_NE(r.out.find("\"complete\": true"), std::string::npos) << r.out;
}

}  // namespace
}  // namespace palladion::scene::test
