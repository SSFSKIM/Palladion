// The identity harnesses' shared part (pld-overlay2d-check, and the frame-level harness built beside #402): the
// corpus (fixtures, packages, the W-math capture) with its covering subset, a node run through the capture graph,
// the node-level comparison, the scene check and the reference. See check_gpu_test.cpp's header for the variables.
#pragma once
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
                std::shared_ptr<const graph::Pipelines> warmed = {}, int wide_w = 64,
                std::vector<std::pair<std::string, std::uint64_t>> tuning = {}) {
  Planes p;
  p.steps = steps;
  p.width = width;
  p.height = height;
  const std::uint64_t plane = std::uint64_t(width) * height;
  FrameSetup f(dev, std::move(reg), std::move(d), resources, true, Answer::Keep, steps, width, height,
               std::move(tuning), std::move(warmed), wide_w);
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
  // PLD_OVERLAY2D_SAY_CHUNKS=1 prints how many chunks the lowering cut the resolve into, per frame run.
  if (const char* say = std::getenv("PLD_OVERLAY2D_SAY_CHUNKS"); say && *say == '1')
    std::fprintf(stderr, "{\"resolve_chunks\": %zu, \"width\": %u, \"height\": %u}\n", overlay_passes(u).size(), width,
                 height);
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

/// A list's uncut dispatch: "-" with no tile, else 1 or 2 by its grid's dimensions (today's grid).
std::string grid_shape(const Work& w, bool complex) {
  const ListWork& l = complex ? w.complex : w.simple;
  if (l.tiles == 0) return "-";
  return grid(l.tiles, w.tiles_per_group).y > 1 ? "2" : "1";
}

/// The fused form's uncut dispatch (node.h's ResolveForm::Fused): both lists' groups on one grid, 1 or 2 rows by their sum, so
/// a frame whose complex groups start on the grid's second row is its own class.
std::string fused_grid_shape(const Work& w) {
  const std::uint64_t groups = std::uint64_t(w.simple.groups) + w.complex.groups;
  return groups == 0 ? "-" : groups > 65535 ? "2" : "1";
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
    // Forced to the finest chunk, a list records one dispatch per workgroup.
    const auto chunks = [&](bool complex) { return std::size_t(complex ? sec->work.complex.groups : sec->work.simple.groups); };
    sections.push_back(std::string(sec->strips.commands.empty() ? "empty" : "draws") + (k == 0 ? "+ids" : "") +
                       " grid " + grid_shape(sec->work, false) + "/" + grid_shape(sec->work, true) + " fused " +
                       fused_grid_shape(sec->work) + " chunks " +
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
        auto d = worker.describe(fr, {n}, fd);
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

/// The reference a GPU arm compares against: today's GpuResolve (the oracle) on the same physical device, an oracle that
/// cannot open failing the run; or, only when PLD_OVERLAY2D_REFERENCE=determinism asks (check.sh sets it on lavapipe
/// alone, where today's cpp/rhi cannot open), the production node itself (the plan's determinism fallback: the node
/// against a second run of itself, the forced cut and the controls against the production node), said on a line.
/// Never automatic: a device whose oracle failed to open for a new cause would pass with the weaker check unseen. None
/// on a device that runs no kernels, unless determinism is asked.
struct Reference {
  std::unique_ptr<Oracle> oracle;
  bool determinism = false;
  explicit operator bool() const { return oracle || determinism; }
};

Reference reference_for(gpu::Device& d) {
  Reference r;
  const char* v = std::getenv("PLD_OVERLAY2D_REFERENCE");
  const std::string asked = v ? v : "";
  if (!asked.empty() && asked != "determinism") {
    ADD_FAILURE() << "PLD_OVERLAY2D_REFERENCE is unset or determinism, not '" << asked << "'";
    return r;
  }
  std::string why;
  if (asked == "determinism") {
    r.determinism = true;
    why = "asked";
  } else if (tk::runsKernels(d)) {
    r.oracle = Oracle::open(tk::executor(), tk::options().validation, why);
    if (!r.oracle) ADD_FAILURE() << why;
  }
  std::printf("{\"reference\": \"%s\"}\n", r.determinism ? "determinism (asked): the node against itself only; not "
                                                          "compared with today's resolve"
                                                        : r.oracle ? "today's resolve" : "none (no kernels run)");
  std::fflush(stdout);
  return r;
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
