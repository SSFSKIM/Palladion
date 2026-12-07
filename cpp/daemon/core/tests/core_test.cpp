// palladiond's core: the engine build id, the job registry, the typeset cache and the
// `measure` job, in process. The daemon as a process is tested in tests/py/.
#include <gtest/gtest.h>

#include <cstdlib>
#include <fstream>
#include <unistd.h>

#include "palladion/daemon/core/build_id.h"
#include "palladion/daemon/core/jobs.h"
#include "palladion/daemon/core/measure.h"
#include "palladion_typeset.h"

namespace fs = std::filesystem;
namespace pd = palladion::daemon;
namespace wire = palladion::daemon::wire;

namespace {

class TempDir {
 public:
  TempDir() {
    std::string tmpl = (fs::temp_directory_path() / "pld-core-XXXXXX").native();
    path_ = ::mkdtemp(tmpl.data());
  }
  ~TempDir() { fs::remove_all(path_); }
  const fs::path& path() const { return path_; }

 private:
  fs::path path_;
};

void write_file(const fs::path& p, std::string_view bytes) {
  std::ofstream(p, std::ios::binary) << bytes;
}

const std::string kBuild(64, 'a');

struct Item {
  wire::MeasureKind kind = wire::MeasureKind::Math;
  std::string source;
  float wrap_width = 0;
};

pd::Bytes measure_payload(const std::vector<Item>& items) {
  flatbuffers::FlatBufferBuilder fbb;
  std::vector<flatbuffers::Offset<wire::MeasureItem>> offsets;
  for (const Item& it : items) {
    offsets.push_back(wire::CreateMeasureItemDirect(fbb, it.kind, it.source.c_str(), "", 0, false, it.wrap_width));
  }
  fbb.Finish(wire::CreateMeasureRequestDirect(fbb, &offsets));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

std::vector<pd::MeasureValue> run_measure(const pd::JobRegistry& registry, const pd::Roots& roots,
                                          const pd::Bytes& payload) {
  const pd::JobRegistry::Job* job = registry.find("measure");
  EXPECT_TRUE(job->verify(payload));
  const pd::JobReply reply = job->run(pd::JobRequest{"measure", roots, payload, {}, kBuild});
  EXPECT_TRUE(pd::ipc::verify_root<wire::MeasureReply>(reply.payload));
  const auto* r = flatbuffers::GetRoot<wire::MeasureReply>(reply.payload.data());
  std::vector<pd::MeasureValue> out;
  for (const wire::MeasureResult* m : *r->results()) {
    pd::MeasureValue v{m->status(), m->message()->str(), m->width(), m->height(), m->depth(), {}};
    v.ink = {m->ink()->x0(), m->ink()->y0(), m->ink()->x1(), m->ink()->y1()};
    out.push_back(v);
  }
  return out;
}

std::size_t count_files(const fs::path& dir, bool temporaries) {
  std::size_t n = 0;
  if (!fs::exists(dir)) return 0;
  for (const auto& e : fs::recursive_directory_iterator(dir)) {
    if (!e.is_regular_file()) continue;
    const bool tmp = e.path().filename().native().ends_with(".tmp");
    n += tmp == temporaries;
  }
  return n;
}

void register_from_another_library(pd::JobRegistry& r) {
  r.add("test.registrar", pd::Replay::No, pd::any_payload, [](const pd::JobRequest&) { return pd::JobReply{}; });
}
PALLADION_DAEMON_JOBS(register_from_another_library);

}  // namespace

TEST(BuildId, FollowsTheBytesOfTheFile) {
  TempDir dir;
  write_file(dir.path() / "a", "the same bytes");
  write_file(dir.path() / "b", "the same bytes");
  write_file(dir.path() / "c", "the same bytes!");
  EXPECT_EQ(pd::build_id_of_file(dir.path() / "a"), pd::build_id_of_file(dir.path() / "b"));
  EXPECT_NE(pd::build_id_of_file(dir.path() / "a"), pd::build_id_of_file(dir.path() / "c"));
  EXPECT_THROW(pd::build_id_of_file(dir.path() / "missing"), std::runtime_error);
  const std::string hex = pd::to_hex(pd::build_id_of_self());
  EXPECT_EQ(hex.size(), 64u);
  EXPECT_EQ(hex.find_first_not_of("0123456789abcdef"), std::string::npos);
  EXPECT_EQ(pd::build_id_of_self(), pd::build_id_of_self());
}

TEST(BuildId, TheSidecarNamesTheRunningImageAndItsFile) {
  TempDir dir;
  const fs::path sidecar = dir.path() / "test.build-id";
  pd::write_build_id_sidecar(sidecar);
  std::ifstream in(sidecar);
  std::string id;
  std::uint64_t size = 0, mtime = 0, ctime = 0, dev = 0, inode = 0;
  in >> id >> size >> mtime >> ctime >> dev >> inode;
  ASSERT_TRUE(in);
  const pd::SelfImage self = pd::self_image();
  EXPECT_EQ(id, pd::to_hex(self.id));
  EXPECT_EQ(size, self.size);
  EXPECT_EQ(mtime, self.mtime_ns);
  EXPECT_EQ(ctime, self.ctime_ns);
  EXPECT_EQ(dev, self.dev);
  EXPECT_EQ(inode, self.inode);
  EXPECT_GT(size, 0u);
  EXPECT_FALSE(fs::exists(sidecar.native() + "." + std::to_string(::getpid()) + ".tmp"));
}

TEST(JobRegistry, RefusesDuplicatesAndListsNamesSorted) {
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  EXPECT_EQ(r.names(), (std::vector<std::string>{"measure", "shutdown"}));
  EXPECT_EQ(r.replayable_names(), (std::vector<std::string>{"measure"}));
  EXPECT_THROW(r.add("measure", pd::Replay::Yes, pd::any_payload, [](const pd::JobRequest&) { return pd::JobReply{}; }),
               std::logic_error);
  EXPECT_THROW(r.add("", pd::Replay::No, pd::any_payload, [](const pd::JobRequest&) { return pd::JobReply{}; }), std::logic_error);
  EXPECT_EQ(r.find("test.hang"), nullptr);
  pd::JobRegistry t;
  pd::register_builtin_jobs(t, true);
  EXPECT_NE(t.find("test.hang"), nullptr);
  EXPECT_NE(t.find("test.hold"), nullptr);
  EXPECT_NE(t.find("test.echo"), nullptr);
  EXPECT_NE(t.find("test.pause_store"), nullptr);
}

TEST(JobRegistry, LinkedLibrariesRegisterThemselves) {
  pd::JobRegistry r;
  pd::run_registrars(r);
  EXPECT_NE(r.find("test.registrar"), nullptr);
}

TEST(JobRegistry, AFlatBufferJobVerifiesItsPayload) {
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::JobRegistry::Job* measure = r.find("measure");
  EXPECT_TRUE(measure->verify(measure_payload({{wire::MeasureKind::Math, "x^2"}})));
  EXPECT_FALSE(measure->verify({}));
  EXPECT_FALSE(measure->verify(pd::Bytes{1, 2, 3, 4, 5, 6, 7, 8, 9}));
  auto truncated = measure_payload({{wire::MeasureKind::Math, "x^2"}});
  truncated.resize(truncated.size() / 2);
  EXPECT_FALSE(measure->verify(truncated));
}

TEST(TypesetCache, KeysCoverTheBuildAndEveryField) {
  const pd::TypesetCache cache("/nowhere", kBuild);
  const pd::MeasureInput base{1, 0, 0, 0.0f, "", "x^2"};
  const pd::CacheKey k = cache.key(base);
  auto changed = [&](auto edit) {
    pd::MeasureInput in = base;
    edit(in);
    return cache.key(in) != k;
  };
  EXPECT_TRUE(changed([](auto& in) { in.kind = 2; }));
  EXPECT_TRUE(changed([](auto& in) { in.flags = 1; }));
  EXPECT_TRUE(changed([](auto& in) { in.weight = 700; }));
  EXPECT_TRUE(changed([](auto& in) { in.wrap_width = -0.0f; }));
  EXPECT_TRUE(changed([](auto& in) { in.font = "Latin Modern Roman"; }));
  EXPECT_TRUE(changed([](auto& in) { in.source = "x^3"; }));
  // Fields are length-delimited: moving a byte between font and source changes the key.
  EXPECT_NE(cache.key({2, 0, 0, 0.0f, "ab", "c"}), cache.key({2, 0, 0, 0.0f, "a", "bc"}));
  EXPECT_NE(pd::TypesetCache("/nowhere", std::string(64, 'b')).key(base), k);
}

TEST(TypesetCache, StoresAtomicallyAndRejectsBadEntries) {
  TempDir dir;
  const pd::TypesetCache cache(dir.path(), kBuild);
  const pd::CacheKey key = cache.key({1, 0, 0, 0.0f, "", "x"});
  const pd::CacheKey other = cache.key({1, 0, 0, 0.0f, "", "y"});
  const pd::MeasureValue value{0, "", 1.5f, 0.75f, 0.25f, {0.1f, -0.25f, 1.4f, 0.75f}};
  EXPECT_FALSE(cache.load(key));
  cache.store(key, value);
  EXPECT_EQ(cache.load(key), value);
  EXPECT_EQ(count_files(dir.path(), true), 0u);
  EXPECT_EQ(count_files(dir.path(), false), 1u);

  // An entry stored under another key's name is a miss, and so is a torn one.
  fs::create_directories(cache.path_of(other).parent_path());
  fs::copy_file(cache.path_of(key), cache.path_of(other));
  EXPECT_FALSE(cache.load(other));
  const auto size = fs::file_size(cache.path_of(key));
  fs::resize_file(cache.path_of(key), size - 3);
  EXPECT_FALSE(cache.load(key));
  // Storing again replaces it.
  cache.store(key, value);
  EXPECT_EQ(cache.load(key), value);
}

TEST(Measure, AnswersThroughTheLibraryAndThenFromTheCache) {
  TempDir dir;
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::Roots roots{"/", dir.path(), "", ""};
  const std::vector<Item> items = {
      {wire::MeasureKind::Math, R"(\frac{a}{b} + x^2)"},
      {wire::MeasureKind::Text, "Hello"},
      {wire::MeasureKind::Text, "bad wrap", -1.0f},
      {static_cast<wire::MeasureKind>(0), "not a kind"},
  };
  const auto first = run_measure(r, roots, measure_payload(items));
  ASSERT_EQ(first.size(), 4u);

  const std::vector<pd::MeasureInput> direct_in = {
      {PLD_TS_MATH, 0, 0, 0.0f, "", items[0].source},
      {PLD_TS_TEXT, 0, 0, 0.0f, "", items[1].source},
      {PLD_TS_TEXT, 0, 0, -1.0f, "", items[2].source},
  };
  const auto direct = pd::measure_uncached(direct_in);
  EXPECT_EQ(first[0], direct[0]);
  EXPECT_EQ(first[1], direct[1]);
  EXPECT_EQ(first[2], direct[2]);
  EXPECT_EQ(first[0].status, PLD_TS_OK);
  EXPECT_GT(first[0].width, 1.0f);
  EXPECT_GT(first[0].height, 0.5f);
  EXPECT_GT(first[0].depth, 0.2f);  // the fraction's denominator
  EXPECT_EQ(first[1].status, PLD_TS_OK);
  EXPECT_EQ(first[2].status, PLD_TS_ERR_INVALID);
  EXPECT_EQ(first[3].status, PLD_TS_ERR_INVALID);
  EXPECT_EQ(count_files(dir.path() / "typeset", false), 3u);  // the bad kind is not cached
  EXPECT_EQ(count_files(dir.path() / "typeset", true), 0u);

  // The second answer comes from the cache: an entry rewritten under the same key is
  // what the job returns.
  const pd::TypesetCache cache(dir.path() / "typeset", kBuild);
  const pd::CacheKey key = cache.key(direct_in[0]);
  pd::MeasureValue planted = direct[0];
  planted.width = 123.0f;
  cache.store(key, planted);
  const auto second = run_measure(r, roots, measure_payload(items));
  EXPECT_EQ(second[0], planted);
  EXPECT_EQ(second[1], first[1]);
}

TEST(Measure, NeedsACacheRoot) {
  pd::JobRegistry r;
  pd::register_builtin_jobs(r, false);
  const pd::Roots roots{};
  const auto payload = measure_payload({{wire::MeasureKind::Math, "x"}});
  EXPECT_THROW(r.find("measure")->run(pd::JobRequest{"measure", roots, payload, {}, kBuild}), pd::JobError);
}
