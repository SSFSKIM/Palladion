// palladiond's K9 jobs driven in process (register_jobs), on requests the daemon must refuse
// before it opens a device: a package file that no longer holds the package the request names,
// a package whose scene has no frame, a blob table the build path would refuse, a sheet too
// large to allocate.
#include <gtest/gtest.h>

#include <filesystem>

#include <flatbuffers/flatbuffers.h>

#include "jobs_fixture.h"

namespace {

using namespace palladion::daemon::jobs::test;

TEST(Jobs, AChangedPackageIsRefusedAndNothingIsWritten) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string old_hash = write_package(pkg, sliding_square(6));
  const std::string new_hash = write_package(pkg, sliding_square(8));
  ASSERT_NE(old_hash, new_hash);

  const fs::path out = daemon.dir / "render";
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateRenderRequestDirect(b, schema_id(), pkg.c_str(), 0, out.c_str(), nullptr, true, false,
                                        old_hash.c_str()));
  const auto* r = daemon.call<W::RenderReply>("render", b);
  EXPECT_FALSE(r->outcome()->ok());
  EXPECT_TRUE(has_code(r->outcome(), "PACKAGE_CHANGED"));
  EXPECT_NE(diagnostics(r->outcome()).find(new_hash), std::string::npos) << "the message names the file's hash";
  EXPECT_FALSE(fs::exists(out)) << "a refused render wrote something";

  // The same for every job that names a package, and for a request that names no hash.
  for (const std::string& hash : {old_hash, std::string()}) {
    flatbuffers::FlatBufferBuilder l;
    l.Finish(W::CreateLintRequestDirect(l, schema_id(), pkg.c_str(), hash.c_str()));
    EXPECT_TRUE(has_code(daemon.call<W::LintReply>("lint", l)->outcome(), "PACKAGE_CHANGED")) << hash;
    flatbuffers::FlatBufferBuilder k;
    k.Finish(W::CreateBlobsRequestDirect(k, schema_id(), pkg.c_str(), hash.c_str()));
    EXPECT_TRUE(has_code(daemon.call<W::BlobsReply>("blobs", k)->outcome(), "PACKAGE_CHANGED")) << hash;
  }
  flatbuffers::FlatBufferBuilder ok;
  ok.Finish(W::CreateLintRequestDirect(ok, schema_id(), pkg.c_str(), new_hash.c_str()));
  EXPECT_TRUE(daemon.call<W::LintReply>("lint", ok)->outcome()->ok());
}

TEST(Jobs, AFramelessPackageIsRefusedByEveryFrameJob) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "empty.pldn";
  const std::string hash = write_package(pkg, sliding_square(0));
  const fs::path out = daemon.dir / "out";
  flatbuffers::FlatBufferBuilder d;
  d.Finish(W::CreateDumpRequestDirect(d, schema_id(), pkg.c_str(), out.c_str(), nullptr, hash.c_str()));
  expect_refused([&] { daemon.call<W::DumpReply>("dump", d); }, "no frames");
  flatbuffers::FlatBufferBuilder s;
  s.Finish(W::CreateSheetRequestDirect(s, schema_id(), pkg.c_str(), 0, out.c_str(), 12, 4, 480, hash.c_str()));
  expect_refused([&] { daemon.call<W::SheetReply>("sheet", s); }, "no frames");
  flatbuffers::FlatBufferBuilder r;
  r.Finish(W::CreateRenderRequestDirect(r, schema_id(), pkg.c_str(), 0, out.c_str(), nullptr, true, false, hash.c_str()));
  expect_refused([&] { daemon.call<W::RenderReply>("render", r); }, "no frames");
  const std::vector<std::uint32_t> at = {0, 0};
  flatbuffers::FlatBufferBuilder p;
  p.Finish(W::CreatePickRequestDirect(p, schema_id(), pkg.c_str(), 0, 0, &at, hash.c_str()));
  expect_refused([&] { daemon.call<W::PickReply>("pick", p); }, "no frames");
  EXPECT_FALSE(fs::exists(out));
}

TEST(Jobs, BlobsValidatesAsTheBuildDoes) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "blobless.pldn";
  // A blob entry with no digest: the container verifies, the build path's checks do not.
  const std::string hash = write_package(pkg, with_blob_without_digest(sliding_square(4)));
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateBlobsRequestDirect(b, schema_id(), pkg.c_str(), hash.c_str()));
  const auto* r = daemon.call<W::BlobsReply>("blobs", b);
  EXPECT_FALSE(r->outcome()->ok());
  EXPECT_FALSE(diagnostics(r->outcome()).empty());

  // A wire (unbuilt) container is refused as the other package readers refuse it.
  const fs::path wire = daemon.dir / "wire.pldn";
  et::Package p;
  p.t().root = p.frames(4, "hold");
  const std::string wire_hash = write_package(wire, p.wire());
  flatbuffers::FlatBufferBuilder w;
  w.Finish(W::CreateBlobsRequestDirect(w, schema_id(), wire.c_str(), wire_hash.c_str()));
  const auto* rw = daemon.call<W::BlobsReply>("blobs", w);
  EXPECT_FALSE(rw->outcome()->ok());
  EXPECT_TRUE(has_code(rw->outcome(), "PACKAGE_INVALID")) << diagnostics(rw->outcome());
  EXPECT_NE(diagnostics(rw->outcome()).find("build it first"), std::string::npos);
}

TEST(Jobs, AnOversizedSheetIsRefusedBeforeItIsAllocated) {
  Daemon daemon;
  const fs::path pkg = daemon.dir / "scene.pldn";
  const std::string hash = write_package(pkg, sliding_square(4));
  const fs::path out = daemon.dir / "sheet.png";
  for (const auto& [cells, width] : {std::pair{0xFFFFFFFFu, 480u}, std::pair{12u, 0xFFFFFFFFu}, std::pair{4096u, 480u}}) {
    flatbuffers::FlatBufferBuilder s;
    s.Finish(W::CreateSheetRequestDirect(s, schema_id(), pkg.c_str(), 0, out.c_str(), cells, cells, width, hash.c_str()));
    expect_refused([&] { daemon.call<W::SheetReply>("sheet", s); }, "a sheet takes at most");
  }
  EXPECT_FALSE(fs::exists(out));
}

}  // namespace
