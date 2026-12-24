// Drives palladiond's K9 jobs in process (register_jobs) over packages built from composed
// scenes (K1's helper, cpp/eval/tests/scene_build.h), each test in its own directory.
#pragma once
#include <gtest/gtest.h>

#include <array>
#include <filesystem>
#include <functional>
#include <optional>
#include <random>
#include <string>
#include <utility>

#include <flatbuffers/flatbuffers.h>

#include "palladion/daemon/jobs/jobs.h"
#include "palladion/daemon/jobs/wire/jobs_generated.h"
#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "scene_build.h"

namespace palladion::daemon::jobs::test {

namespace W = palladion::daemon::jobs::wire;
namespace fs = std::filesystem;
namespace S = palladion::schema;
namespace et = palladion::eval::test;
namespace ir = palladion::ir;

using palladion::daemon::JobError;

inline const char* schema_id() { return jobs_schema_id().data(); }

/// A square that slides for `frames` frames (none: a scene that lasts no frame), in a frame of
/// `frame` units (et::Package's 16:9 when not given).
/// `gradient`: painted by one, which the present renderer does not draw.
inline std::vector<std::uint8_t> sliding_square(std::int64_t frames, std::optional<std::array<double, 2>> frame = {},
                                                bool gradient = false) {
  et::Package p;
  if (frame) p.pkg->composition->frame_size = std::make_unique<S::Vec2>((*frame)[0], (*frame)[1]);
  const std::uint32_t sq = p.path(0, et::unit_square());
  p.base(sq, S::PropertyId::FillColor, et::constant({0.2, 0.6, 1.0}));
  p.base(sq, S::PropertyId::FillOpacity, et::constant({1.0}));
  p.base(sq, S::PropertyId::Scale, et::constant({0.5, 0.5, 1.0}));
  if (gradient)
    p.paint_with(sq, true, p.gradient<S::LinearGradientT>(p.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}}}), {-0.5, 0, 0}, {0.5, 0, 0}));
  const std::uint32_t slide = p.frames(frames, "slide");
  p.t().root = slide;
  if (frames > 0) p.tween(sq, S::PropertyId::Translation, slide, et::constant({-3, 0, 0}), et::constant({3, 0, 0}));
  ir::Diagnostics d;
  std::optional<ir::BuiltPackage> built = ir::build_package(p.wire(), d);
  if (!built) throw std::runtime_error("the test package does not build: " + et::messages(d));
  return std::move(built->file);
}

/// A square that slides over 30 frames, beside a generated clip keyed "shots/mid" over the
/// solved span [10, 20) (no blob: unbound, and nothing draws it).
inline std::vector<std::uint8_t> square_with_clip() {
  et::Package p(30);
  const std::uint32_t sq = p.path(0, et::unit_square());
  p.base(sq, S::PropertyId::FillColor, et::constant({0.2, 0.6, 1.0}));
  p.base(sq, S::PropertyId::FillOpacity, et::constant({1.0}));
  p.base(sq, S::PropertyId::Scale, et::constant({0.5, 0.5, 1.0}));
  const std::uint32_t slide = p.frames(30, "slide");
  const std::uint32_t lead = p.frames(10, "lead"), mid = p.frames(10, "clip");
  p.t().root = p.par({slide, p.seq({lead, mid})});
  p.tween(sq, S::PropertyId::Translation, slide, et::constant({-3, 0, 0}), et::constant({3, 0, 0}));
  auto c = std::make_unique<S::GeneratedClipT>();
  c->key = "shots/mid";
  c->interval = mid;
  c->duration = 10 * p.frame;
  p.pkg->composition->generated.push_back(std::move(c));
  ir::Diagnostics d;
  std::optional<ir::BuiltPackage> built = ir::build_package(p.wire(), d);
  if (!built) throw std::runtime_error("the test package does not build: " + et::messages(d));
  return std::move(built->file);
}

/// A keys request's descriptor: the index form.
inline flatbuffers::Offset<W::FrameDescriptor> at_index(flatbuffers::FlatBufferBuilder& b, std::int64_t f) {
  return W::CreateFrameDescriptor(b, f);
}
/// A keys request's descriptor: the anchor form.
inline flatbuffers::Offset<W::FrameDescriptor> at_anchor(flatbuffers::FlatBufferBuilder& b, const char* key,
                                                         W::FrameEdge edge, std::int64_t offset) {
  return W::CreateFrameDescriptorDirect(b, 0, key, edge, offset);
}

/// `package` with a blob entry that has no digest, laid out again as a built container.
inline std::vector<std::uint8_t> with_blob_without_digest(const std::vector<std::uint8_t>& package) {
  ir::Diagnostics d;
  std::optional<ir::Container> c = ir::parse_container(package, ir::Verify::Full, d);
  if (!c) throw std::runtime_error("the test package does not parse");
  S::ScenePackageT t;
  c->package()->UnPackTo(&t);
  t.blobs.push_back(std::make_unique<S::BlobT>());
  flatbuffers::FlatBufferBuilder b;
  b.Finish(S::ScenePackage::Pack(b, &t));
  std::vector<std::span<const std::uint8_t>> resources;
  std::vector<ir::Hash> hashes;
  for (std::size_t i = 0; i < c->resources.size(); ++i) {
    resources.push_back(c->resource(i));
    hashes.push_back(c->resources[i].hash);
  }
  return ir::serialize_container({b.GetBufferPointer(), b.GetSize()}, resources, hashes, c->flags, c->package_hash);
}

/// Writes `package` to `path` and returns the hash its header holds.
inline std::string write_package(const fs::path& path, const std::vector<std::uint8_t>& package) {
  std::string error;
  if (!ir::write_file_atomic(path, package, error)) throw std::runtime_error(error);
  ir::Diagnostics d;
  return ir::parse_container(package, ir::Verify::Structure, d)->package_hash.hex();
}

inline std::string diagnostics(const W::Outcome* o) {
  std::string s;
  for (std::uint32_t i = 0; o && o->diagnostics() && i < o->diagnostics()->size(); ++i)
    s += o->diagnostics()->Get(i)->str() + "\n";
  return s;
}

inline bool has_code(const W::Outcome* o, const std::string& code) {
  return diagnostics(o).find("\"" + code + "\"") != std::string::npos;
}

/// Runs `f`, which must throw a JobError whose message holds `what`.
template <class F>
void expect_refused(F&& f, const std::string& what) {
  try {
    f();
    ADD_FAILURE() << "not refused; expected: " << what;
  } catch (const JobError& e) {
    EXPECT_NE(std::string(e.what()).find(what), std::string::npos) << e.what();
  }
}

struct Daemon {
  JobRegistry registry;
  fs::path dir;
  Roots roots;
  std::vector<JobReply> replies;  // the tables call() returns read from these
  std::uint64_t arrival = 0;      // of the requests from here on
  std::function<palladion::daemon::Waiting()> waiting;  // who a job is told waits for its worker, where given
  bool hold_after = false;        // what a job leaves for after its reply is the test's to run, from its reply

  Daemon() {
    register_jobs(registry);
    std::random_device rd;
    dir = fs::temp_directory_path() / ("pld_jobs_test_" + std::to_string(rd()));
    fs::create_directories(dir);
    roots.output = dir;
  }
  ~Daemon() {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }

  template <class T>
  const T* call(const std::string& job, flatbuffers::FlatBufferBuilder& b, std::vector<Bytes> resources = {}) {
    const JobRegistry::Job* j = registry.find(job);
    if (!j) throw std::logic_error("no job " + job);
    const std::span<const std::uint8_t> payload(b.GetBufferPointer(), b.GetSize());
    EXPECT_TRUE(j->verify(payload));
    static const std::string build_id(64, '0');
    JobRequest q{job, roots, payload, resources, build_id};
    q.arrival = arrival;
    if (waiting) q.waiting = &waiting;
    replies.push_back(j->run(q));
    if (!hold_after && replies.back().after) std::exchange(replies.back().after, nullptr)();
    flatbuffers::Verifier v(replies.back().payload.data(), replies.back().payload.size());
    EXPECT_TRUE(v.VerifyBuffer<T>(nullptr));
    return flatbuffers::GetRoot<T>(replies.back().payload.data());
  }
};

}  // namespace palladion::daemon::jobs::test
