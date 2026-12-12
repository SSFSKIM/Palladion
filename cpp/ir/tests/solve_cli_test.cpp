// `pld-ir solve <wire>` (C3 V3 B9), run as the process the SDK's compile runs: on a wire the
// build accepts, its intervals and frame count are what the full build's solve stage writes into
// `baked.solved`. It runs the timing solve alone, so it answers on a wire the build refuses in a
// stage it skips: validation (which the build runs before the solve) or the narration-overlap
// check (which solve_stage runs after the solve). It exits 1 with the build's own diagnostics on a
// timing the solve refuses or a wire the build's first stage refuses.
#include <gtest/gtest.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/eval/timing.h"
#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "scene_build.h"

extern char** environ;

namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace fs = std::filesystem;
namespace S = palladion::schema;
using palladion::eval::kFlicksPerSecond;

namespace {

struct Solved {
  int status = -1;  // the exit status, -1 if the tool did not exit
  std::string out, err;
};

std::string slurp(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

/// Runs `pld-ir solve` on `bytes` written to a file of its own.
Solved solve(const std::vector<std::uint8_t>& bytes) {
  // A directory this run creates (mkdtemp), so the remove_all below removes only its own; a
  // failure throws, which stops the test.
  std::string templ = (fs::temp_directory_path() / "pld_ir_solve_XXXXXX").string();
  if (::mkdtemp(templ.data()) == nullptr)
    throw std::runtime_error("mkdtemp " + templ + ": " + std::strerror(errno));
  const fs::path dir = templ;
  const fs::path in = dir / "scene.wire", out = dir / "out", err = dir / "err";
  std::ofstream(in, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, 1, out.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  posix_spawn_file_actions_addopen(&actions, 2, err.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  std::string tool = PALLADION_PLD_IR, cmd = "solve", path = in.string();
  char* argv[] = {tool.data(), cmd.data(), path.data(), nullptr};
  Solved r;
  pid_t pid = 0;
  const int spawned = posix_spawn(&pid, argv[0], &actions, nullptr, argv, environ);
  posix_spawn_file_actions_destroy(&actions);
  EXPECT_EQ(spawned, 0) << argv[0];
  int status = 0;
  if (spawned == 0 && waitpid(pid, &status, 0) == pid && WIFEXITED(status)) r.status = WEXITSTATUS(status);
  r.out = slurp(out);
  r.err = slurp(err);
  fs::remove_all(dir);
  return r;
}

/// The line `pld-ir solve` owes for a built package: its `baked.solved`, and the root's end.
std::string expected_line(const et::Built& built) {
  const S::ScenePackage& pkg = *built.container->package();
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
  std::string line = "{\"intervals\":[";
  for (std::uint32_t i = 0; solved && i < solved->size(); ++i)
    line += (i ? ",[" : "[") + std::to_string(solved->Get(i)->start()) + "," + std::to_string(solved->Get(i)->end()) +
            "]";
  const std::int64_t frames = solved && solved->size() ? solved->Get(pkg.composition()->timing()->root())->end() : 0;
  return line + "],\"frames\":" + std::to_string(frames) + "}\n";
}

/// A timeline the grid has to round: elastic leaves off the frame grid, a parallel group whose
/// branches differ, and (with a cue) a leaf pinned to a cue between frames, which stretches the
/// group before it.
void timeline(et::Package& p, bool with_cue) {
  const auto a = p.elastic(kFlicksPerSecond * 7 / 10, "a");
  const auto b = p.frames(5, "b");
  const auto c = p.elastic(kFlicksPerSecond * 13 / 10, "c", 2.0);
  const auto g = p.par({b, c}, "g");
  const auto d = p.elastic(kFlicksPerSecond / 3, "d");
  p.t().root = p.seq({a, g, d}, "scene");
  if (with_cue) {
    p.cue("beat", kFlicksPerSecond * 2537 / 1000);
    p.constrain(et::cue_at(0), et::start(d), 0, 0, "on the beat");
  }
  // Something the build evaluates and bakes along with the timing.
  const auto n = p.group();
  p.tween(n, S::PropertyId::Opacity, a, et::constant({0.0}), et::constant({1.0}));
}

class SolveCli : public ::testing::TestWithParam<std::int64_t> {};

TEST_P(SolveCli, IntervalsAreTheBuildsSolvedIntervals) {
  std::vector<std::string> lines;
  for (const bool with_cue : {false, true}) {
    et::Package p(GetParam());
    timeline(p, with_cue);
    const auto built = et::build(p);
    ASSERT_TRUE(built);
    const Solved r = solve(p.wire());
    EXPECT_EQ(r.status, 0) << r.err;
    EXPECT_EQ(r.out, expected_line(*built)) << "cue " << with_cue;
    EXPECT_EQ(r.err, "");
    EXPECT_NE(r.out.find("\"frames\":"), std::string::npos);
    EXPECT_EQ(r.out.find("\"frames\":0}"), std::string::npos) << "an empty timeline proves nothing";
    lines.push_back(r.out);
  }
  EXPECT_NE(lines[0], lines[1]) << "the cue moves no interval: " << lines[0];
}

INSTANTIATE_TEST_SUITE_P(FrameRates, SolveCli, ::testing::Values(24, 60));

TEST(SolveCliRefusals, AWireValidationRefusesStillSolves) {
  // A spring whose target reads another node: validation refuses it (SCHEMA_MEMBER_UNIMPLEMENTED,
  // a baked sink that reads), after which the build stops; the solve does not run validation. The
  // expected frames are the full build's on the same timing without the spring.
  const auto scene = [](et::Package& p, bool refused) {
    timeline(p, true);
    if (!refused) return;
    const auto source = p.group(), target = p.group();
    auto read = std::make_unique<S::ReadT>();
    read->node = source;
    read->channel = S::ReadChannel::Property;
    read->property = S::PropertyId::Opacity;
    p.pkg->composition->reads.push_back(std::move(read));
    const auto e = p.b.read(std::uint32_t(p.pkg->composition->reads.size() - 1));
    p.spring(target, S::PropertyId::Opacity, 0, et::expr({e.id}), 100, 10);
  };
  et::Package accepted(30), refused(30);
  scene(accepted, false);
  scene(refused, true);
  const auto built = et::build(accepted);
  ASSERT_TRUE(built);

  const std::vector<std::uint8_t> wire = refused.wire();
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(wire, d));
  EXPECT_TRUE(d.contains("SCHEMA_MEMBER_UNIMPLEMENTED")) << et::messages(d);

  const Solved r = solve(wire);
  EXPECT_EQ(r.status, 0) << r.err;
  EXPECT_EQ(r.out, expected_line(*built));
  EXPECT_EQ(r.err, "");
}

TEST(SolveCliRefusals, ATimingConflictIsReportedAndExitsOne) {
  et::Package p(60);
  const auto a = p.fixed(kFlicksPerSecond, "intro"), b = p.fixed(kFlicksPerSecond, "proof");
  p.t().root = p.seq({a, b}, "chapter");
  p.constrain(et::start(a), et::end(b), et::kUnboundedLo, 3 * kFlicksPerSecond / 2, "tight", 42);
  const std::vector<std::uint8_t> wire = p.wire();
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(wire, d));
  EXPECT_TRUE(d.contains("TIMING_CONFLICT")) << et::messages(d);
  std::string reported;  // as the tool reports them: one JSON line per diagnostic
  for (const ir::Diagnostic& x : d.items()) reported += x.to_json() + "\n";
  const Solved r = solve(wire);
  EXPECT_EQ(r.status, 1);
  EXPECT_EQ(r.out, "");
  EXPECT_EQ(r.err, reported);
  EXPECT_NE(r.err.find("\"line\":42"), std::string::npos) << r.err;
}

TEST(SolveCliRefusals, OverlappingNarrationsSolve) {
  // Two valid narration clips on the branches of one Parallel: validation accepts them, the build's
  // solve_stage refuses their overlap after solving (NARRATION_OVERLAP); the tool, which runs the
  // solve alone, gives the solved intervals.
  constexpr std::int64_t kF = kFlicksPerSecond / 30;
  et::Package p(30);
  for (const std::uint8_t fill : {0x11, 0x22}) {
    std::array<std::uint8_t, 32> digest;
    digest.fill(fill);
    auto blob = std::make_unique<S::BlobT>();
    blob->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256,
                                                   flatbuffers::span<const std::uint8_t, 32>(digest));
    blob->size = 10;
    blob->role = "narration";
    p.pkg->blobs.push_back(std::move(blob));
  }
  const auto a = p.frames(30, "first"), b = p.frames(20, "second");
  p.t().root = p.par({a, b});
  for (const auto [blob, interval, frames] : {std::array<std::uint32_t, 3>{0, a, 30}, {1, b, 20}}) {
    auto c = std::make_unique<S::NarrationClipT>();
    c->blob = blob;
    c->interval = interval;
    c->duration = frames * kF;
    c->key = "voice " + std::to_string(blob);
    p.pkg->composition->narrations.push_back(std::move(c));
  }
  const std::vector<std::uint8_t> wire = p.wire();
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(wire, d));
  EXPECT_TRUE(d.contains("NARRATION_OVERLAP")) << et::messages(d);

  // The solve itself on the same package, for the line the tool owes.
  ir::Diagnostics sd;
  const auto c = ir::parse_container(wire, ir::Verify::Structure, sd);
  ASSERT_TRUE(c) << et::messages(sd);
  const auto solved = palladion::eval::solve_timing(*c->package(), sd);
  ASSERT_TRUE(solved) << et::messages(sd);
  std::string line = "{\"intervals\":[";
  for (std::size_t i = 0; i < solved->intervals.size(); ++i)
    line += (i ? ",[" : "[") + std::to_string(solved->intervals[i].start()) + "," +
            std::to_string(solved->intervals[i].end()) + "]";
  line += "],\"frames\":" + std::to_string(solved->duration) + "}\n";
  EXPECT_EQ(line, "{\"intervals\":[[0,30],[0,20],[0,30]],\"frames\":30}\n");

  const Solved r = solve(wire);
  EXPECT_EQ(r.status, 0) << r.err;
  EXPECT_EQ(r.out, line);
  EXPECT_EQ(r.err, "");
}

TEST(SolveCliRefusals, AWireTheBuildsFirstStageRefusesExitsOne) {
  // A built package is not the wire form: from_wire refuses it, as the build's first stage does.
  et::Package p(60);
  timeline(p, false);
  const auto built = et::build(p);
  ASSERT_TRUE(built);
  const Solved r = solve(built->file);
  EXPECT_EQ(r.status, 1);
  EXPECT_EQ(r.out, "");
  EXPECT_NE(r.err.find("PACKAGE_INVALID"), std::string::npos) << r.err;
  EXPECT_NE(r.err.find("not the wire form"), std::string::npos) << r.err;
}

}  // namespace
