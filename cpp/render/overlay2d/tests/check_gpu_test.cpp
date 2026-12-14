// pld-overlay2d-check: engine.overlay2d's identity harness (D13a, D8, D21's forced cut, the poison test and the
// negative controls). On a GPU it compares, per logical step, the node's Y5 records and the opening ids, byte for
// byte, with today's GpuResolve on the same physical device for the same frame; on the trace device
// (PALLADION_GPU_EXECUTOR=trace-apple / trace-vulkan) it runs the node's whole flow and compares nothing (no kernel
// runs there).
//
// Corpus: the fixtures (fixtures.h) and the frames of each package in PLD_OVERLAY2D_PACKAGES ("<package>@<W>x<H>[,...]",
// built by strips_corpus.py), under each shutter-step count of PLD_OVERLAY2D_STEPS ("1,8"), and D20's descriptions of
// the PDL capture in PLD_OVERLAY2D_PDL (W-math, one step, at each scale of PLD_OVERLAY2D_PDL_SCALES, "1,2" by default).
// PLD_OVERLAY2D_FRAMES picks the frames of each package and capture entry:
// - "all" (the default): every frame (the identity arms, run without validation once the covering battery passed);
// - "cover": the covering subset (the validated battery). Each frame's shape signature is read on a trace device of
//   the GPU's class: the passes its unit records, its section count and absent steps, and per section whether it has
//   a command, whether it writes the ids, its dispatches' grid shapes (one- or two-dimensional, per list) and its
//   chunk counts under the forced cut (in powers of two, per list), from `dispatches`, which is what `record` records.
//   The subset is the first frame, the middle frame and the first frame of each distinct signature; its line gives
//   both signature counts, and a subset that misses a signature fails.
// Lines on stdout, each flushed: per entry, what it compared against what its descriptions say it should and what
// differed (colour words, b_s words, ids), with the seconds spent in the node's runs, the oracle's and the comparison;
// the first mismatches of each entry with their frame, step, pixel, word and both values; the validation as the
// device reads it.
// Run through cpp/gpu/testkit/run_battery.sh (one process per executor), as n4-motion's check is.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <sstream>

#include "capture.h"
#include "frame_fixture.h"
#include "oracle.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/scene/frame_program.h"
#include "palladion/shaders/pld_overlay2d_control_shaders.h"
#include "wmath.h"

namespace palladion::render::overlay2d::test {
namespace {

using namespace graph;
namespace tk = gpu::testkit;

/// The node's planes for one frame, through today's graph with the capture as its composite.
Planes run_node(gpu::Device& dev, std::shared_ptr<const RegistrySnapshot> reg,
                std::shared_ptr<const scene::FrameDescription> d, const Resources& resources, std::uint32_t steps,
                std::uint32_t width, std::uint32_t height, std::string& error,
                std::shared_ptr<const graph::Pipelines> warmed = {}) {
  Planes p;
  p.steps = steps;
  p.width = width;
  p.height = height;
  const std::uint64_t plane = std::uint64_t(width) * height;
  FrameSetup f(dev, std::move(reg), std::move(d), resources, true, Answer::Keep, steps, width, height, {},
               std::move(warmed));
  if (!f.error.empty()) {
    error = f.error;
    return p;
  }
  const Instantiated in = instantiate(f.ic);
  if (!in.instance) {
    error = in.error;
    return p;
  }
  if (in.instance->units.size() != 1) {
    error = "expected one unit";
    return p;
  }
  const Unit& u = in.instance->units[0];
  auto a = dev.admit(dev.frameBudget(), u.reservation);
  if (!a.frame) {
    error = "not admitted: " + a.what;
    return p;
  }
  if (!prepare(*in.instance, 0, *a.frame, f.ic, &error)) return p;
  auto rec = dev.record(a.frame, u.graph, u.bindings, u.labels);
  if (rec->state() != gpu::RecordingState::Recording) {
    error = "refused: " + rec->refusal();
    return p;
  }
  if (!record(*in.instance, 0, *rec, dev, f.ic, &error)) return p;
  p.y5.assign(plane * 4 * steps, 0);
  p.ids.assign(plane, 0);
  int captured = 0;
  rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
    for (std::uint32_t i = 0; i < u.graph.slots.size(); ++i) {
      if (u.graph.slots[i].memory != gpu::Memory::Readback) continue;
      const auto bytes = raw->readback(i);
      if (bytes.size() == p.y5.size() * 4) {
        std::memcpy(p.y5.data(), bytes.data(), bytes.size());
        captured |= 1;
      } else if (bytes.size() == p.ids.size() * 4) {
        std::memcpy(p.ids.data(), bytes.data(), bytes.size());
        captured |= 2;
      }
    }
  });
  gpu::Serial last = 0;
  for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) {
    const gpu::SegmentRef seg{rec, s};
    last = dev.submit({&seg, 1});
    if (!last) error = "submit refused: " + rec->refusal();
  }
  gpu::Completion done;
  try {
    done = dev.wait(last);
  } catch (const std::exception& x) {  // wait throws on a Failed or Invalidated submission: the frame failed
    a.frame->release();
    error = std::string("not completed: ") + x.what();
    return p;
  }
  a.frame->release();
  if (done.outcome != gpu::Outcome::Completed) error = "not completed: " + done.what;
  else if (captured != 3) error = "not captured";
  return p;
}

using Clock = std::chrono::steady_clock;
double since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }

/// The validation as the device reads it, once per process, beside what the run asked for.
void say_validation(gpu::Device& d) {
  static std::once_flag once;
  std::call_once(once, [&] {
    const gpu::ValidationState v = d.validationState();
    std::printf("[overlay2d] validation as the device reads it: api %d, shader %d (%s); asked %d\n", int(v.api),
                int(v.shader), v.detail.c_str(), int(tk::options().validation));
    std::fflush(stdout);
  });
}

struct Miss {
  std::uint64_t frame = 0;
  std::uint32_t step = 0, x = 0, y = 0, word = 0;
  const char* what = "";
  std::uint32_t node = 0, oracle = 0;
};
constexpr std::size_t kMisses = 4;  // the mismatches printed per entry

struct Differences {
  std::uint64_t frames = 0, steps = 0, pixels = 0, id_planes = 0;  // compared
  std::uint64_t colour = 0, bs = 0, ids = 0;                       // differing 32-bit words (ids: pixels)
  std::vector<Miss> first;
  std::uint64_t ok() const { return colour + bs + ids; }
};

void compare(const Planes& node, const Planes& oracle, std::uint64_t frame, Differences& r) {
  const std::uint64_t plane = std::uint64_t(node.width) * node.height;
  ++r.frames;
  r.steps += node.steps;
  r.pixels += plane * node.steps;
  ++r.id_planes;
  const auto miss = [&](const char* what, std::uint64_t i, std::uint32_t word, std::uint32_t a, std::uint32_t b) {
    if (r.first.size() >= kMisses) return;
    const std::uint64_t px = i % plane;
    r.first.push_back({frame, std::uint32_t(i / plane), std::uint32_t(px % node.width), std::uint32_t(px / node.width),
                       word, what, a, b});
  };
  for (std::uint64_t i = 0; i < plane * node.steps; ++i)
    for (std::uint32_t w = 0; w < 4; ++w) {
      const std::uint32_t a = node.y5[4 * i + w], b = oracle.y5[4 * i + w];
      if (a == b) continue;
      if (w < 2) {
        ++r.colour;
        miss("colour", i, w, a, b);
      } else {
        ++r.bs;
        miss("bs", i, w, a, b);
      }
    }
  for (std::uint64_t i = 0; i < plane; ++i)
    if (node.ids[i] != oracle.ids[i]) {
      ++r.ids;
      miss("ids", i, 0, node.ids[i], oracle.ids[i]);
    }
}

struct Entry {
  std::string name;
  std::vector<std::shared_ptr<const scene::FrameDescription>> frames;
  std::vector<std::uint32_t> pick;  // the frames run, ascending: every one, or the covering subset
  std::uint32_t steps, width, height;
  Resources resources;
  std::shared_ptr<const void> keep;  // what the resources and descriptions pin
};

std::vector<std::uint32_t> steps_list() {
  const char* v = std::getenv("PLD_OVERLAY2D_STEPS");
  std::vector<std::uint32_t> out;
  std::stringstream ss(v && *v ? v : "1");
  for (std::string t; std::getline(ss, t, ',');) out.push_back(std::uint32_t(std::stoul(t)));
  return out;
}

bool covering() {
  const char* v = std::getenv("PLD_OVERLAY2D_FRAMES");
  const std::string m = v && *v ? v : "all";
  if (m != "all" && m != "cover") ADD_FAILURE() << "PLD_OVERLAY2D_FRAMES is all or cover, not " << m;
  return m == "cover";
}

std::shared_ptr<const RegistrySnapshot> harness_registry(const Options& o = {}) {
  return registry(o, register_capture);
}

/// A chunk count's class: 0, or the least power of two at or above it.
std::string chunk_class(std::size_t n) {
  if (n == 0) return "0";
  std::size_t b = 1;
  while (b < n) b <<= 1;
  return std::to_string(b);
}

/// Per list of a section's dispatches: "-" with none, else a character per dispatch, 1 or 2 by its grid's dimensions.
std::string grid_shape(const std::vector<Dispatch>& ds, bool complex) {
  std::string out;
  for (const Dispatch& d : ds)
    if (d.complex == complex) out += d.grid.y > 1 ? '2' : '1';
  return out.empty() ? "-" : out;
}

/// The composite variants today's FrameRenderer records for `d` at `steps` shutter steps (frame.cpp's step_kind: one
/// step, one[_entity]; several, run_entity or run at step 0, run in the middle, last at the end; 3d where the frame
/// has 3D), each marked "+o" where the composite has an overlay to read and "-o" where it has none. Today's GpuResolve
/// gives no overlay when no step of the frame has a strip command, and records for every step when any step has one
/// (the shader's overlay.x != 0), so the mark is the frame's, `overlay` (from its built sections), not a step's draws.
/// The capture composite records only copies, so this is read from the frame and the request, not from its recording.
std::vector<std::string> composite_variants(const scene::FrameDescription& d, std::uint32_t steps, bool entity,
                                            bool overlay) {
  const bool three = !d.scene3->draws.empty() || !d.scene3->cards.empty();
  std::vector<std::string> out;
  for (std::uint32_t k = 0; k < steps; ++k) {
    const char* kind = steps == 1 ? (entity ? "one_entity" : "one")
                       : k + 1 == steps ? "last"
                       : k == 0 && entity ? "run_entity"
                                          : "run";
    out.push_back(std::string("composite_") + (three ? "3d_" : "2d_") + kind + (overlay ? "+o" : "-o"));
  }
  return out;
}

/// A frame's shape signature (the file's comment), read on `trace` with the harness's registry.
std::string signature(gpu::Device& trace, const std::shared_ptr<const RegistrySnapshot>& reg,
                      const std::shared_ptr<const graph::Pipelines>& warmed, const Entry& e,
                      const std::shared_ptr<const scene::FrameDescription>& d, bool& overlay, std::string& error) {
  FrameSetup f(trace, reg, d, e.resources, true, Answer::Keep, e.steps, e.width, e.height, {}, warmed);
  if (!f.error.empty()) {
    error = f.error;
    return {};
  }
  const Instantiated in = instantiate(f.ic);
  if (!in.instance) {
    error = in.error;
    return {};
  }
  std::vector<std::string> passes;
  for (const Unit& u : in.instance->units)
    for (const std::string& l : u.labels.passes) {
      std::string n;
      for (char c : l)
        if (!(c >= '0' && c <= '9')) n += c;
        else if (n.empty() || n.back() != '#') n += '#';
      passes.push_back(n);
    }
  std::sort(passes.begin(), passes.end());
  std::uint32_t absent = 0;
  std::vector<ir::Hash> seen;
  std::vector<std::string> sections;
  Options finest;
  finest.cut = Cut::Finest;
  for (std::size_t k = 0; k < d->overlay.size(); ++k) {
    if (!d->overlay[k] || d->overlay[k]->draws.empty()) {
      ++absent;
      continue;
    }
    const ir::Hash& h = d->overlay[k]->hash;
    if (std::find(seen.begin(), seen.end(), h) != seen.end()) continue;
    seen.push_back(h);
    const Section* sec = f.data->find(h);
    if (!sec) {
      error = "a section the instance did not build";
      return {};
    }
    const std::vector<Dispatch> plain = dispatches(*sec, Options{}), fine = dispatches(*sec, finest);
    const auto chunks = [&](bool complex) {
      return std::size_t(std::count_if(fine.begin(), fine.end(), [&](const Dispatch& x) { return x.complex == complex; }));
    };
    sections.push_back(std::string(sec->strips.commands.empty() ? "empty" : "draws") + (k == 0 ? "+ids" : "") +
                       " grid " + grid_shape(plain, false) + "/" + grid_shape(plain, true) + " chunks " +
                       chunk_class(chunks(false)) + "/" + chunk_class(chunks(true)));
  }
  std::sort(sections.begin(), sections.end());
  overlay = false;  // today's resolve gives an overlay when any built section has a strip command
  for (const ir::Hash& h : seen)
    if (const Section* sec = f.data->find(h); sec && !sec->strips.commands.empty()) overlay = true;
  std::string out = "described " + std::to_string(d->overlay.size()) + " absent " + std::to_string(absent) +
                    " sections " + std::to_string(sections.size()) + " passes [";
  for (const std::string& p : passes) out += p + ";";
  out += "] composite [";
  for (const std::string& v : composite_variants(*d, e.steps, true, overlay)) out += v + ";";
  out += "]";
  for (const std::string& t : sections) out += " {" + t + "}";
  return out;
}

/// The scenes a run must cover: PLD_OVERLAY2D_SCENES (comma-separated, as examples/SUPPORTED lists them), less those
/// PLD_OVERLAY2D_SKIPPED names ("<scene>:<reason>;..."), each skip printed with its reason. Prints the expected and the
/// run lists and fails on a difference; with no expected list it prints the run list and says so.
void check_scenes(const std::vector<std::string>& run) {
  const auto split = [](const char* v, char sep) {
    std::vector<std::string> out;
    std::stringstream ss(v ? v : "");
    for (std::string t; std::getline(ss, t, sep);)
      if (!t.empty()) out.push_back(t);
    return out;
  };
  const auto join = [](const std::vector<std::string>& v) {
    std::string o;
    for (const std::string& t : v) o += (o.empty() ? "" : ",") + t;
    return o;
  };
  const char* listed = std::getenv("PLD_OVERLAY2D_SCENES");
  std::vector<std::string> expected = split(listed, ','), skipped;
  for (const std::string& item : split(std::getenv("PLD_OVERLAY2D_SKIPPED"), ';')) {
    const std::size_t colon = item.find(':');
    const std::string name = item.substr(0, colon), why = colon == std::string::npos ? "" : item.substr(colon + 1);
    EXPECT_FALSE(why.empty()) << "a skip without a reason: " << name;
    std::printf("{\"scene_skipped\": \"%s\", \"reason\": \"%s\"}\n", name.c_str(), why.c_str());
    skipped.push_back(name);
    std::erase(expected, name);
  }
  std::vector<std::string> sorted_run = run, sorted_expected = expected;
  std::sort(sorted_run.begin(), sorted_run.end());
  std::sort(sorted_expected.begin(), sorted_expected.end());
  std::printf("{\"scenes_expected\": \"%s\", \"scenes_run\": \"%s\", \"scenes_skipped\": \"%s\"%s}\n",
              join(sorted_expected).c_str(), join(sorted_run).c_str(), join(skipped).c_str(),
              listed ? "" : ", \"note\": \"no expected list (PLD_OVERLAY2D_SCENES unset)\"");
  std::fflush(stdout);
  if (listed) EXPECT_EQ(sorted_run, sorted_expected) << "the scenes run are not the scenes expected";
}

/// The corpus: the fixtures, then each package's frames at each step count; under "cover", each entry's frames are
/// its covering subset, chosen from signatures read on a trace device of `cls`.
std::vector<Entry> corpus(PathStore& store, gpu::DeviceClass cls) {
  std::vector<Entry> out;
  for (Fixture& f : fixtures(store))
    out.push_back({"fixture " + f.name, {f.d}, {0}, f.steps, 160, 90, [&store](const ir::Hash& h) { return store(h); }, {}});
  const char* v = std::getenv("PLD_OVERLAY2D_PACKAGES");
  std::stringstream ss(v ? v : "");
  const bool cover = covering();
  std::unique_ptr<gpu::Device> trace;
  std::shared_ptr<const RegistrySnapshot> reg;
  std::shared_ptr<const graph::Pipelines> warmed;
  if (cover) {
    trace = gpu::trace::TraceDevice::running(cls);
    reg = harness_registry();
    std::string error;
    warmed = graph::Pipelines::warm(*reg, *trace, nullptr, &error);
    if (!warmed) ADD_FAILURE() << "the trace device's pipelines: " << error;
  }
  const auto pick_frames = [&](Entry& e) {
    const std::uint32_t frames = std::uint32_t(e.frames.size());
    if (!cover || !warmed) {
      for (std::uint32_t i = 0; i < frames; ++i) e.pick.push_back(i);
    } else if (frames) {
      const auto t0 = Clock::now();
      std::map<std::string, std::pair<std::uint32_t, std::uint32_t>> shapes;  // signature -> (first frame, frames)
      std::vector<std::string> of(frames);
      std::set<std::string> with_ids, without_ids;  // the composite variants the entry reaches, by the ids request
      for (std::uint32_t i = 0; i < frames; ++i) {
        std::string error;
        bool overlay = false;
        of[i] = signature(*trace, reg, warmed, e, e.frames[i], overlay, error);
        for (const std::string& v : composite_variants(*e.frames[i], e.steps, true, overlay)) with_ids.insert(v);
        for (const std::string& v : composite_variants(*e.frames[i], e.steps, false, overlay)) without_ids.insert(v);
        if (!error.empty()) ADD_FAILURE() << e.name << " frame " << i << ": its signature: " << error;
        auto [it, fresh] = shapes.try_emplace(of[i], i, 0);
        ++it->second.second;
      }
      std::set<std::uint32_t> pick{0, frames / 2};
      for (const auto& [sig, firstAndCount] : shapes) pick.insert(firstAndCount.first);
      e.pick.assign(pick.begin(), pick.end());
      std::set<std::string> covered;
      for (std::uint32_t i : e.pick) covered.insert(of[i]);
      std::printf("{\"subset\": \"%s\", \"frames\": %u, \"signatures\": %zu, \"subset_frames\": %zu, "
                  "\"subset_signatures\": %zu, \"seconds\": %.1f}\n",
                  e.name.c_str(), frames, shapes.size(), e.pick.size(), covered.size(), since(t0));
      for (const auto& [sig, firstAndCount] : shapes)
        std::printf("{\"signature\": \"%s\", \"first\": %u, \"frames\": %u, \"shape\": \"%s\"}\n", e.name.c_str(),
                    firstAndCount.first, firstAndCount.second, sig.c_str());
      const auto list = [](const std::set<std::string>& v) {
        std::string o;
        for (const std::string& t : v) o += (o.empty() ? "" : ",") + t;
        return o;
      };
      std::printf("{\"composite_variants\": \"%s\", \"with_ids\": \"%s\", \"without_ids\": \"%s\"}\n",
                  e.name.c_str(), list(with_ids).c_str(), list(without_ids).c_str());
      std::fflush(stdout);
      EXPECT_EQ(covered.size(), shapes.size()) << e.name << ": the subset misses a signature";
    }
  };
  std::vector<std::string> run_scenes;
  for (std::string item; std::getline(ss, item, ',');) {
    const std::size_t at = item.rfind('@'), x = item.rfind('x');
    const std::string path = item.substr(0, at);
    // The scene's name: the package's directory (strips_corpus.py writes <out>/<scene>/scene.pldn).
    const std::filesystem::path pp(path);
    const std::string scene_name = pp.has_parent_path() ? pp.parent_path().filename().string() : path;
    const std::uint32_t w = std::uint32_t(std::stoul(item.substr(at + 1, x - at - 1)));
    const std::uint32_t h = std::uint32_t(std::stoul(item.substr(x + 1)));
    ir::Diagnostics diags;
    auto scene = scene::OpenedScene::open_file(path, diags);
    if (!scene) {
      ADD_FAILURE() << "package does not open: " << path;
      continue;
    }
    run_scenes.push_back(scene_name);
    for (std::uint32_t n : steps_list()) {
      Entry e{scene_name + " steps " + std::to_string(n), {}, {}, n, w, h,
              [scene](const ir::Hash& k) -> std::span<const std::uint8_t> {
                const auto r = scene->evaluator().resource(k);
                return r ? *r : std::span<const std::uint8_t>{};
              },
              scene};
      scene::Worker worker(scene);
      for (std::int64_t fr = 0; fr < scene->duration(); ++fr) {
        ir::Diagnostics fd;
        auto d = worker.describe(fr, n, fd);
        if (!d) ADD_FAILURE() << path << " frame " << fr << " refused by N1";
        else e.frames.push_back(std::move(d));
      }
      pick_frames(e);
      out.push_back(std::move(e));
    }
  }
  check_scenes(run_scenes);
  // D20: a PDL capture (W-math) as descriptions, one step, at each render scale of PLD_OVERLAY2D_PDL_SCALES ("1,2":
  // 1080p and 4K for W-math). Named "W-math" on its lines; nothing derived from the capture is printed but counts.
  if (const char* pdl = std::getenv("PLD_OVERLAY2D_PDL"); pdl && *pdl) {
    std::shared_ptr<PdlDescriptions> run;
    try {
      run = std::make_shared<PdlDescriptions>(perf::pdl::read(pdl));
    } catch (const std::exception&) {
      ADD_FAILURE() << "PLD_OVERLAY2D_PDL does not open";
    }
    const char* sv = std::getenv("PLD_OVERLAY2D_PDL_SCALES");
    std::stringstream sc(sv && *sv ? sv : "1,2");
    for (std::string t; run && std::getline(sc, t, ',');) {
      const float scale = std::stof(t);
      Entry e{"W-math scale " + t + " steps 1", {}, {}, 1, std::uint32_t(run->width(scale)),
              std::uint32_t(run->height(scale)), [](const ir::Hash&) { return std::span<const std::uint8_t>{}; }, run};
      for (std::uint32_t fr = 0; fr < run->frames(); ++fr) e.frames.push_back(run->frame(fr));
      pick_frames(e);
      out.push_back(std::move(e));
    }
  }
  return out;
}

/// The reference a GPU arm compares against: today's GpuResolve (the oracle) on the same physical device; or, where
/// the oracle cannot open on lavapipe, or PLD_OVERLAY2D_REFERENCE=determinism asks, the production node itself (the
/// plan's determinism fallback: the node against a second run of itself, the forced cut and the controls against the
/// production node), said on a line. None on a device that runs no kernels, unless determinism is asked.
struct Reference {
  std::unique_ptr<Oracle> oracle;
  bool determinism = false;
  explicit operator bool() const { return oracle || determinism; }
};

Reference reference_for(gpu::Device& d) {
  Reference r;
  const char* v = std::getenv("PLD_OVERLAY2D_REFERENCE");
  const std::string asked = v && *v ? v : "oracle";
  if (asked != "oracle" && asked != "determinism") ADD_FAILURE() << "PLD_OVERLAY2D_REFERENCE is oracle or determinism";
  std::string why;
  if (asked == "determinism") {
    r.determinism = true;
    why = "asked";
  } else if (tk::runsKernels(d)) {
    r.oracle = Oracle::open(tk::executor(), tk::options().validation, why);
    if (!r.oracle && tk::executor() == "lavapipe") r.determinism = true;
    else if (!r.oracle) ADD_FAILURE() << why;
  }
  if (r.determinism) {
    std::printf("{\"reference\": \"determinism\", \"why\": \"%s\"}\n", why.c_str());
    std::fflush(stdout);
  }
  return r;
}

/// Runs the corpus on `dev` with `reg`, against the oracle when there is one; returns the totals and prints a line per
/// entry, then its first mismatches.
Differences run_corpus(gpu::Device& dev, std::shared_ptr<const RegistrySnapshot> reg, const Reference& ref,
                       const char* arm) {
  Oracle* oracle = ref.oracle.get();
  const bool compared = bool(ref);
  say_validation(dev);
  PathStore store;
  Differences total;
  std::string error;
  const auto warmed = graph::Pipelines::warm(*reg, dev, nullptr, &error);
  if (!warmed) {
    ADD_FAILURE() << "pipelines: " << error;
    return total;
  }
  std::shared_ptr<const RegistrySnapshot> production;
  std::shared_ptr<const graph::Pipelines> production_warmed;
  if (ref.determinism) {
    production = harness_registry();
    production_warmed = graph::Pipelines::warm(*production, dev, nullptr, &error);
    if (!production_warmed) {
      ADD_FAILURE() << "the production node's pipelines: " << error;
      return total;
    }
  }
  const auto start = Clock::now();
  const std::uint64_t warms = setup_warms();
  std::uint64_t run_total = 0;
  for (const Entry& e : corpus(store, dev.deviceClass())) {
    Differences r;
    std::uint64_t expected_steps = 0, frames_run = 0;
    double node_s = 0, oracle_s = 0, compare_s = 0;
    for (std::uint32_t i : e.pick) {
      const auto& d = e.frames[i];
      std::string why;
      auto t = Clock::now();
      const Planes node = run_node(dev, reg, d, e.resources, e.steps, e.width, e.height, why, warmed);
      node_s += since(t);
      EXPECT_TRUE(why.empty()) << e.name << " frame " << i << ": " << why;
      if (!why.empty()) continue;
      ++frames_run;  // recorded, submitted, completed and captured, compared or not
      expected_steps += e.steps;
      if (!compared) continue;
      t = Clock::now();
      Planes want;
      if (oracle) {
        want = oracle->run(*d, e.steps, e.width, e.height, e.resources, tier0::Mode::Hybrid64);
      } else {
        // Test-only: PLD_OVERLAY2D_FAIL_REFERENCE=1 fails each reference run's submission (where the backend has the
        // hook), to show a failed reference leaves the frame out.
        if (const char* v = std::getenv("PLD_OVERLAY2D_FAIL_REFERENCE"); v && std::string(v) == "1")
          tk::armNext(dev, tk::Hook::FailSubmission);
        want = run_node(dev, production, d, e.resources, e.steps, e.width, e.height, why, production_warmed);
        if (!why.empty()) {  // the frame failed: reported, and left out of the comparison and its totals
          ADD_FAILURE() << e.name << " frame " << i << ": the reference run: " << why;
          oracle_s += since(t);
          continue;
        }
      }
      oracle_s += since(t);
      t = Clock::now();
      compare(node, want, i, r);
      compare_s += since(t);
    }
    run_total += frames_run;
    std::printf("{\"arm\": \"%s\", \"entry\": \"%s\", \"frames_run\": %llu, \"frames\": %llu, \"frames_expected\": %zu, "
                "\"frames_in_entry\": %zu, \"steps\": %llu, \"steps_expected\": %llu, \"pixels\": %llu, "
                "\"pixels_expected\": %llu, \"id_planes\": %llu, \"colour_words_differing\": %llu, "
                "\"bs_words_differing\": %llu, \"ids_differing\": %llu, \"node_s\": %.2f, \"oracle_s\": %.2f, "
                "\"compare_s\": %.2f}\n",
                arm, e.name.c_str(), (unsigned long long)frames_run, (unsigned long long)r.frames, e.pick.size(),
                e.frames.size(), (unsigned long long)r.steps, (unsigned long long)(compared ? expected_steps : 0),
                (unsigned long long)r.pixels,
                (unsigned long long)(compared ? expected_steps * std::uint64_t(e.width) * e.height : 0),
                (unsigned long long)r.id_planes, (unsigned long long)r.colour, (unsigned long long)r.bs,
                (unsigned long long)r.ids, node_s, oracle_s, compare_s);
    for (const Miss& m : r.first)
      std::printf("{\"arm\": \"%s\", \"entry\": \"%s\", \"mismatch\": \"%s\", \"frame\": %llu, \"step\": %u, \"x\": %u, "
                  "\"y\": %u, \"word\": %u, \"node\": \"0x%08x\", \"oracle\": \"0x%08x\"}\n",
                  arm, e.name.c_str(), m.what, (unsigned long long)m.frame, m.step, m.x, m.y, m.word, m.node, m.oracle);
    std::fflush(stdout);
    if (compared) {
      EXPECT_EQ(r.frames, e.pick.size()) << e.name << ": coverage";
      EXPECT_EQ(r.steps, expected_steps) << e.name << ": coverage";
    }
    total.frames += r.frames;
    total.steps += r.steps;
    total.pixels += r.pixels;
    total.id_planes += r.id_planes;
    total.colour += r.colour;
    total.bs += r.bs;
    total.ids += r.ids;
  }
  std::printf("{\"arm\": \"%s\", \"frames_run\": %llu, \"frame_pipeline_warms\": %llu, \"seconds\": %.1f}\n",
              arm, (unsigned long long)run_total, (unsigned long long)(setup_warms() - warms), since(start));
  std::fflush(stdout);
  EXPECT_EQ(setup_warms(), warms) << arm << ": the arm's frames warmed pipelines of their own";
  return total;
}

TEST(Overlay2dCheck, NodeLevelIdentityWithTodaysResolve) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  if (tk::runsKernels(*d)) {
    ASSERT_EQ(d->validationState().api, tk::options().validation) << "the layer is as the run asked";
  }
  const Reference ref = reference_for(*d);
  const Differences r = run_corpus(*d, harness_registry(), ref, "node");
  EXPECT_EQ(r.colour, 0u);
  EXPECT_EQ(r.bs, 0u);
  EXPECT_EQ(r.ids, 0u);
  if (ref) EXPECT_GT(r.frames, 0u);
  EXPECT_TRUE(tk::noErrors(*d));
  if (ref.oracle) EXPECT_EQ(ref.oracle->errors(), 0u) << "the oracle's device reported errors";
}

TEST(Overlay2dCheck, AForcedCutToTheFinestChunkGivesEqualBytes) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  const Reference ref = reference_for(*d);
  Options o;
  o.cut = Cut::Finest;
  const Differences r = run_corpus(*d, harness_registry(o), ref, "finest-cut");
  EXPECT_EQ(r.ok(), 0u);
  EXPECT_TRUE(tk::noErrors(*d));
  if (ref.oracle) EXPECT_EQ(ref.oracle->errors(), 0u) << "the oracle's device reported errors";
}

// D8: a section with no command writes zero records over every wide tile of its steps, and zero ids when it opens.
TEST(Overlay2dCheck, AnOverlayThatDrawsNothingWritesZeros) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  PathStore store;
  const auto reg = harness_registry();
  std::uint32_t checked = 0;
  for (const Fixture& f : fixtures(store)) {
    std::vector<std::uint32_t> nothing;
    if (f.name == "draws-nothing") nothing = {0};
    else if (f.name == "draws-nothing-opening-and-middle") nothing = {0, 4};
    else continue;
    std::string error;
    const Planes p = run_node(*d, reg, f.d, [&](const ir::Hash& h) { return store(h); }, f.steps, 160, 90, error);
    ASSERT_TRUE(error.empty()) << f.name << ": " << error;
    const std::uint64_t plane = std::uint64_t(p.width) * p.height;
    std::uint64_t words = 0, ids = 0;
    for (std::uint32_t k : nothing)
      for (std::uint64_t i = plane * 4 * k; i < plane * 4 * (k + 1); ++i) words += p.y5[i] != 0;
    for (std::uint32_t v : p.ids) ids += v != 0;
    std::printf("{\"arm\": \"d8\", \"entry\": \"fixture %s\", \"steps_checked\": %zu, \"nonzero_words\": %llu, "
                "\"nonzero_ids\": %llu}\n",
                f.name.c_str(), nothing.size(), (unsigned long long)words, (unsigned long long)ids);
    std::fflush(stdout);
    EXPECT_EQ(words, 0u) << f.name;
    EXPECT_EQ(ids, 0u) << f.name << ": the opening step draws nothing";
    ++checked;
  }
  EXPECT_EQ(checked, 2u);
  EXPECT_TRUE(tk::noErrors(*d));
}

namespace prefill_layout = controls::push::overlay2d_prefill_ids;
static_assert(prefill_layout::gP::size == sizeof(PrefillPush) &&
              prefill_layout::gP::offset::pattern == offsetof(PrefillPush, pattern) &&
              prefill_layout::gP::offset::ids == offsetof(PrefillPush, ids));

TEST(Overlay2dCheck, TwoPoisonPatternsGiveEqualProducts) {
  {
    // A probe of the executor, opened as every case opens its device (no device: the case fails or skips by name).
    PLD_GPU_OPEN(probe, tk::options());
    PLD_GPU_COMPARES_KERNEL_BYTES(*probe);
  }
  ASSERT_EQ(gpu::pushBytesOf(*controls::overlay2d_prefill_ids(), "prefill_ids"), sizeof(PrefillPush));
  PathStore store;
  const auto all = fixtures(store);
  // Each run's poison reaches the frame-local memory the layer fills; the ids texture, private on Metal, is written with
  // the run's own pattern by the ordered prefill pass, so a pixel the resolve does not store differs between the runs.
  // The ids0 control stores no zero id and must be caught.
  struct Arm {
    const char* name;
    std::shared_ptr<const gpu::ShaderModule> ids;
    bool equal;
  };
  for (const Arm& arm : {Arm{"production", nullptr, true}, Arm{"ids0 control", controls::overlay2d_ids0_resolve_ids(), false}})
    for (const Fixture& f : all) {
      if (f.name != "absent-opening-and-middle" && f.name != "one-step" && f.name != "draws-nothing-opening-and-middle")
        continue;
      // The node resolves the ids only where the opening step draws (has a node); else the capture zero-fills them, no
      // prefill or resolve runs, and even the control's two runs are equal.
      const bool ids_resolved = !f.d->overlay.empty() && f.d->overlay[0] && !f.d->overlay[0]->draws.empty();
      const bool expect_equal = arm.equal || !ids_resolved;
      bool equal = false;
      int call = 0;
      const tk::Case run = [&](gpu::Device& dev) {
        say_validation(dev);
        Options o;
        o.ids = arm.ids;
        o.prefill = controls::overlay2d_prefill_ids();
        o.prefill_pattern = call++ == 0 ? 0xA5A5A5A5u : 0x5A5A5A5Au;
        std::string error;
        const Planes p = run_node(dev, harness_registry(o), f.d, [&](const ir::Hash& h) { return store(h); }, f.steps, 160,
                                  90, error);
        EXPECT_TRUE(error.empty()) << error;
        tk::Captures c(2);
        c[0].resize(p.y5.size() * 4);
        std::memcpy(c[0].data(), p.y5.data(), c[0].size());
        c[1].resize(p.ids.size() * 4);
        std::memcpy(c[1].data(), p.ids.data(), c[1].size());
        return c;
      };
      EXPECT_TRUE(tk::poisonRuns(run, equal)) << arm.name << " " << f.name;
      EXPECT_EQ(call, 2) << "two runs, two patterns";
      EXPECT_EQ(equal, expect_equal) << arm.name << " " << f.name
                                     << (expect_equal ? ": a byte of the product or the ids was not written"
                                                      : ": the control's unstored zero ids were not caught");
      std::printf("{\"arm\": \"poison\", \"modules\": \"%s\", \"entry\": \"fixture %s\", \"equal\": %d}\n", arm.name,
                  f.name.c_str(), int(equal));
      std::fflush(stdout);
    }
}

// Each control moves one observable by one bounded step and must fail its own comparison only.
TEST(Overlay2dCheck, EachNegativeControlFailsItsOwnComparisonOnly) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);  // a control moves bytes only a kernel writes
  const Reference ref = reference_for(*d);
  ASSERT_TRUE(ref) << "no reference to compare the controls with";
  struct Control {
    const char* name;
    std::shared_ptr<const gpu::ShaderModule> plain, ids;
    int observable;  // 0 colour, 1 b_s, 2 ids
  };
  for (const Control& c : {Control{"colour", controls::overlay2d_colour_resolve(), controls::overlay2d_colour_resolve_ids(), 0},
                           Control{"bs", controls::overlay2d_bs_resolve(), controls::overlay2d_bs_resolve_ids(), 1},
                           Control{"ids", controls::overlay2d_ids_resolve(), controls::overlay2d_ids_resolve_ids(), 2}}) {
    Options o;
    o.plain = c.plain;
    o.ids = c.ids;
    const Differences r = run_corpus(*d, harness_registry(o), ref, c.name);
    EXPECT_EQ(r.colour > 0, c.observable == 0) << c.name;
    EXPECT_EQ(r.bs > 0, c.observable == 1) << c.name;
    EXPECT_EQ(r.ids > 0, c.observable == 2) << c.name;
    if (ref.oracle) EXPECT_EQ(ref.oracle->errors(), 0u) << c.name << ": the oracle's device reported errors";
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
