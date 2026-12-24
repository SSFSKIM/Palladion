// A wire package through the build job's stages, then the frames a render would ask for first,
// in the middle and last. Every refusal is a pass, and so is a C++ exception, which the daemon
// turns into the job's error (job_queue.cpp); what is not: a crash, a sanitizer's report, a hang,
// memory without bound, and a package the build accepted that its own reader refuses.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <new>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/verifier.h"

#include "mapped.h"

namespace {

using namespace palladion;

// With PLD_FUZZ_SHOW, what became of each input: how far the search really gets (README.md).
void show(const char* outcome, const ir::Diagnostics& d) {
  static const bool on = std::getenv("PLD_FUZZ_SHOW") != nullptr;
  if (!on) return;
  if (d.items().empty()) std::fprintf(stderr, "outcome: %s\n", outcome);
  else std::fprintf(stderr, "outcome: %s %s: %s\n", outcome, std::string(d.items().front().code->code).c_str(), d.items().front().message.c_str());
}

[[noreturn]] void defect(const char* what, const ir::Diagnostics& d) {
  std::fprintf(stderr, "defect: %s\n", what);
  for (const ir::Diagnostic& x : d.items()) std::fprintf(stderr, "  %s\n", x.message.c_str());
  std::abort();
}

// A kept input stays useful after the schema's version moves: the schema only ever gains fields, so
// its package is still one, under a number the build would refuse at the door.
void renumber(std::span<std::uint8_t> wire) {
  std::uint64_t at = 0, size = 0;
  if (wire.size() < ir::kHeaderSize) return;
  std::memcpy(&at, wire.data() + 16, 8), std::memcpy(&size, wire.data() + 24, 8);
  if (at % ir::kAlignment != 0 || at > wire.size() || size > wire.size() - at) return;
  flatbuffers::Verifier verifier(wire.data() + at, size, ir::verifier_options());
  if (!schema::VerifyScenePackageBuffer(verifier)) return;
  std::uint8_t* const version = flatbuffers::GetMutableRoot<flatbuffers::Table>(wire.data() + at)
                                    ->GetAddressOf(schema::ScenePackage::VT_SCHEMA_VERSION);
  if (version) std::memcpy(version, &ir::kSchemaVersion, sizeof ir::kSchemaVersion);
}

void run(std::span<const std::uint8_t> wire) {
  ir::Diagnostics d;
  daemon::jobs::BuildOptions options;
  options.threads = 1;
  if (const char* blobs = std::getenv("PALLADION_BLOB_ROOT")) options.blob_root = blobs;
  const std::optional<ir::BuiltPackage> built = daemon::jobs::build_package(wire, d, options);
  if (!built) {
    if (!d.has_errors()) defect("a build that failed said nothing", d);
    show("build refused", d);
    return;
  }
  ir::Diagnostics reading;
  const std::optional<ir::Container> c = ir::parse_container(built->file, ir::Verify::Full, reading);
  if (!c) defect("a package the build made does not parse", reading);
  const std::optional<eval::SceneEvaluator> e = eval::SceneEvaluator::create(*c, reading);
  if (!e) return show("evaluator refused", reading);
  const std::int64_t n = e->duration();
  for (const std::int64_t frame : {std::int64_t(0), n / 2, n - 1}) {
    ir::Diagnostics drawing;
    if (n <= 0) return show("no frames", reading);
    if (e->snapshot(frame, {frame == 0 ? 1u : 2u}, drawing)) show("frame", drawing);
    else if (drawing.has_errors()) return show("frame refused", drawing);  // the slowest right answer: once is enough
    else defect("a frame that failed said nothing", drawing);
  }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  std::uint8_t* const wire = fuzz::copy_as_mapped(data, size);
  renumber({wire, size});
  try {
    run({wire, size});
  } catch (const std::exception& e) {
    if (std::getenv("PLD_FUZZ_SHOW")) std::fprintf(stderr, "outcome: exception %s\n", e.what());
  }
  std::free(wire);
  return 0;
}
