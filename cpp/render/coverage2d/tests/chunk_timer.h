// THROWAWAY (the composite's prices on the Mac): a device, the 2D node's frames on it, and the GPU time of one bracket of the
// composite, with the device kept awake (graph/check/keep_awake.h) or after a pause.
#pragma once
#include <cstdlib>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "../../../graph/check/frame_admit.h"
#include "../../../graph/check/take.h"
#include "../../view3d/tests/store.h"
#include "chunk_work.h"
#include "groups_fixture.h"
#include "node_fixture.h"
#include "paint_scenes.h"
#include "palladion/gpu/testkit.h"
#include "palladion/graph/check/keep_awake.h"
#include "video_frames.h"

namespace palladion::render::coverage2d {
void probe_cost(gpu::DeviceClass c, const graph::Cost& cost, graph::Cost::Fs ids);  // node_cost.cpp
}

namespace palladion::render::coverage2d::probe {
using L = uint64_t;
namespace check = graph::check;
constexpr L kNoBound = 1'000'000'000'000'000;  // 1,000 s, in ps

inline std::string in_json(std::string_view s) {
  std::string out = "\"";
  for (const char c : s) {
    if (c == '"' || c == '\\') out += '\\', out += c;
    else out += uint8_t(c) < 32 ? ' ' : c;
  }
  return out + "\"";
}
inline std::string list(const std::vector<L>& v) {
  std::string o = "[";
  for (const L n : v) o += (o.size() > 1 ? "," : "") + std::to_string(n);
  return o + "]";
}
inline L median(std::vector<L> v) {
  std::ranges::sort(v);
  return v.empty() ? 0 : v[v.size() / 2];
}
inline L greatest(const std::vector<L>& v) { return v.empty() ? 0 : std::ranges::max(v); }

struct Scene {
  std::string name;
  test::Frame frame;
  test::Size size;
  regions::ResourceFn resources;
  bool ids = false;  // the form that writes the picture of ids too
};
inline regions::ResourceFn nothing() {
  return [](const ir::Hash&) { return std::span<const uint8_t>{}; };
}

// Every tile alike, a drawing of `entries` layers over the whole frame: `edged` of them with one upright edge through each
// tile, no two through one pixel (15 at most); `complex` more whose edges share pixels, `batches` times 32 of them a tile (8 at
// most); and the others plain. In `held` groups, one in another. `dense`: two draws more, in one tile alone, which has 8 batches
// then, and every list of complex tiles starts as many groups a tile as the worst of them has.
struct Layers {
  uint32_t entries = 1, edged = 0, complex = 0, batches = 1, held = 0, width = 1920, height = 1080, dense = 0;
};
inline test::Frame layers(const Layers& m) {
  if (m.edged > 15 || m.batches < 1 || m.batches > 8 || m.complex == 1 || m.edged + m.complex > m.entries) throw std::invalid_argument("no such layers");
  const float x0 = -.5f * float(m.width), y0 = -.5f * float(m.height), y1 = -y0;
  std::vector<scene::Draw2> draws;
  const auto add = [&](std::vector<uint8_t> verbs, std::vector<scene::Vec2> at) {
    const uint32_t k = uint32_t(draws.size());
    draws.push_back(overlay2d::test::fill(scene::make_path32(std::move(verbs), std::move(at)), {1, 0, 0, 1, 0, 0}, {.9f, .5f, .01f * float(k % 100), .5f}, .3f, k + 1));
  };
  const auto stripes = [&](float first, float wide, float every) {
    std::vector<uint8_t> verbs;
    std::vector<scene::Vec2> at;
    for (float x = first - every; x < float(m.width); x += every) {
      verbs.insert(verbs.end(), {uint8_t(curve::Verb::Move), uint8_t(curve::Verb::Line), uint8_t(curve::Verb::Line), uint8_t(curve::Verb::Line), uint8_t(curve::Verb::Close)});
      const float a = x0 + x, b = a + wide;
      at.insert(at.end(), {{a, y0 - 9}, {b, y0 - 9}, {b, y1 + 9}, {a, y1 + 9}});
    }
    add(std::move(verbs), std::move(at));
  };
  for (uint32_t k = m.edged + m.complex; k < m.entries; ++k) stripes(-99, float(m.width) + 999, 9999);
  for (uint32_t k = 0; k < m.edged; ++k) stripes(float(k) + .3f, 16, 32);
  for (uint32_t k = 0; k < m.complex; ++k) stripes(.2f + .5f * float(k) / float(m.complex), 8.f / float(m.batches), 16.f / float(m.batches));
  for (uint32_t k = 0; k < 2 * m.dense; ++k) {
    std::vector<uint8_t> verbs;
    std::vector<scene::Vec2> at;
    for (int i = 0; i < 8; ++i) {
      verbs.insert(verbs.end(), {uint8_t(curve::Verb::Move), uint8_t(curve::Verb::Line), uint8_t(curve::Verb::Line), uint8_t(curve::Verb::Line), uint8_t(curve::Verb::Close)});
      const float a = x0 + 80.3f + .2f * float(k) + 2 * float(i), b = a + 1;
      at.insert(at.end(), {{a, y1 - 96}, {b, y1 - 96}, {b, y1 - 80}, {a, y1 - 80}});
    }
    add(std::move(verbs), std::move(at));
  }
  std::vector<scene::DrawGroup> groups;
  for (uint32_t k = 0; k < m.held; ++k) groups.push_back({.first = k, .last = uint32_t(draws.size()) - k, .opacity = .6f});
  scene::DescriptionBuilder b;
  b.view(overlay2d::test::view(float(m.width), float(m.height)));
  b.overlay_step(std::move(draws), std::nullopt, std::nullopt, std::move(groups));
  return b.finish();
}

// "FILE.pldn@FRAME" (1080p and 4K), "stack:KIND", "heap:DEPTHxPOINTSxTILES[:held]", or
// "layers:ENTRIES,EDGED,COMPLEX,BATCHES,HELD[,WIDTH,HEIGHT[,DENSE]]"; any with "+ids" behind it. `small`: a dry run's pictures.
inline std::vector<Scene> scenes_of(const std::string& what, bool small) {
  if (what.ends_with("+ids")) {
    auto out = scenes_of(what.substr(0, what.size() - 4), small);
    for (Scene& s : out) s.name += "+ids", s.ids = true;
    return out;
  }
  if (const auto at = what.find(".pldn@"); at != std::string::npos) {
    const auto from = what.rfind('/') + 1;
    testing::Video video(from ? what.substr(0, from - 1) : ".", what.substr(from, at - from));
    const auto frame = video.frame(std::stoi(what.substr(at + 6)));
    std::vector<Scene> out;
    for (const test::Size s : small ? std::vector<test::Size>{{640, 360}} : std::vector<test::Size>{{1920, 1080}, {3840, 2160}}) out.push_back({what.substr(from, at - from), frame, s, video.resources()});
    return out;
  }
  if (what.starts_with("stack:")) {
    const auto s = testing::stacked(std::stoi(what.substr(6)));
    return {{what, testing::frame_of(s), {uint32_t(s.width), uint32_t(s.height)}, nothing()}};
  }
  if (test::Heaps h; std::sscanf(what.c_str(), "heap:%ux%ux%u", &h.depth, &h.points, &h.tiles) == 3) {
    h.held = what.ends_with(":held");
    return {{what, test::heaps(h), {1920, 1080}, nothing()}};
  }
  if (Layers m; std::sscanf(what.c_str(), "layers:%u,%u,%u,%u,%u,%u,%u,%u", &m.entries, &m.edged, &m.complex, &m.batches, &m.held, &m.width, &m.height, &m.dense) >= 5) {
    if (small) m.width = std::min(m.width, 320u), m.height = std::min(m.height, 192u);
    return {{what, layers(m), {m.width, m.height}, nothing()}};
  }
  throw std::invalid_argument("no such scene: " + what);
}

enum class How { Awake, Idle, Plain };  // behind the filler; a second after anything else; neither (a CPU driver has no filler)
inline const char* name_of(How h) { return h == How::Awake ? "awake" : h == How::Idle ? "idle" : "plain"; }

struct Machine {
  std::shared_ptr<gpu::Device> device;
  std::optional<view3d::TestStore> resident;
  std::optional<check::KeepAwake> awake;
  std::shared_ptr<const graph::RegistrySnapshot> registry;
  std::shared_ptr<const graph::Pipelines> pipelines;
  bool cpu = false;
  std::chrono::milliseconds pause{1000};

  explicit Machine(bool on_cpu) : cpu(on_cpu) {
    std::string why;
    device = gpu::testkit::open(gpu::testkit::options(), &why);
    if (!device) throw std::runtime_error("no device: " + why);
    const bool trial = std::getenv("PLD_CHUNK_TRIAL");  // that everything runs, under validation; its times are no measurement
    if (device->validationState().on() != trial) throw std::runtime_error(trial ? "a trial without validation" : "validation is active in a timed run");
    if (!device->facts().timestamps) throw std::runtime_error("the device has no timestamps");
    if ((device->facts().executor == gpu::Executor::Cpu) != cpu) throw std::runtime_error("another executor than the one asked for");
    resident.emplace(*device);
    if (device->deviceClass() == gpu::DeviceClass::AppleTile) awake.emplace(*device);
    else if (!cpu) throw std::runtime_error("the filler has no size for this class (keep_awake.cpp)");
  }
  How kept() const { return awake ? How::Awake : How::Plain; }
  // The Mac's row on whatever device this is, so that a dry run goes the same way.
  CostRow row() const {
    for (const CostRow& r : cost_rows())
      if (r.device_class == gpu::DeviceClass::AppleTile) return r;
    throw std::logic_error("no row");
  }
  graph::Cost mac() const { return row().compose; }
  // From here on; the registry and the pipelines are made anew.
  void price(const graph::Cost& cost, graph::Cost::Fs ids) {
    probe_cost(gpu::DeviceClass::AppleTile, cost, ids), probe_cost(device->deviceClass(), cost, ids);
    std::string why;
    registry = test::registry(test::records());
    pipelines = graph::Pipelines::warm(*registry, *device, nullptr, &why);
    if (!pipelines) throw std::runtime_error(why);
  }
};

struct Lap {
  L handover = 0, empty = 0, work = 0;
};
struct Laps {
  std::vector<L> handover, empty, work;
};

// A scene's frame on the device, whatever its composite is cut and bracketed like.
struct Drawn {
  Machine& m;
  test::NodeFrame node;
  const StepData* step = nullptr;
  test::AxisWork axis;
  L tiles = 0, edged = 0;  // units of the axis: the records, then the edged half; the rest are complex
  bool ids = false;

  Drawn(Machine& machine, const Scene& s)
      : m(machine), node(*m.device, m.registry, s.frame, s.resources, s.size, 1, {}, nullptr, m.pipelines, s.ids, LightSteps::Cpu, &*m.resident), ids(s.ids) {
    if (!node.error.empty()) throw std::runtime_error(s.name + ": " + node.error);
    step = node.data->build(node.d->overlay.at(0)->hash, *node.context);
    if (!step || !step->error.empty()) throw std::runtime_error(s.name + ": the overlay could not be drawn");
    axis = test::axis_work({&step, 1});
    tiles = L(step->lists.tiles_x) * ((step->lists.height + kTile - 1) / kTile), edged = step->lists.stored_tiles();
    node.ic.empty_bracket = node.ic.handover_bracket = true;
    node.ic.bracket_only = [](const graph::Work& w) { return w.implementation == kRecords; };
  }
  graph::Instantiated make(std::shared_ptr<const graph::probe::Probe> p, bool whole_pass = false) {
    node.ic.time_each_pass = whole_pass, node.ic.time_each_dispatch = !whole_pass;
    graph::probe::set(std::move(p));
    auto in = graph::instantiate(node.ic);
    graph::probe::set({});
    return in;
  }
  // One frame; what was between its two last stamps. Throws gpu::SubmissionFailed where the device ends it.
  Lap lap(const graph::Instance& in, How how) {
    if (in.units.size() != 1) throw std::runtime_error("expected one unit");
    const graph::Unit& u = in.units[0];
    test::Recorded r = test::record_unit(node, in, 0);
    struct Release {
      test::Recorded& r;
      ~Release() {
        r.recording.reset();
        if (r.frame) r.frame->release();
      }
    } release{r};
    if (!r.error.empty()) throw std::runtime_error(r.error);
    std::vector<gpu::SegmentRef> segments;
    for (uint32_t s = 0; s < u.graph.segments.size(); ++s) segments.push_back({r.recording, s});
    if (how == How::Idle) std::this_thread::sleep_for(m.pause);
    if (how == How::Awake) {
      std::string error;
      if (!m.awake->execute(segments, check::HeldOthers{1, r.frame->reserved()}, error)) throw std::runtime_error(error);
    } else {
      const gpu::Serial s = m.device->submit(segments);
      if (!s) throw std::runtime_error("submit refused: " + r.recording->refusal());
      const auto done = m.device->wait(s);
      if (done.outcome != gpu::Outcome::Completed) throw std::runtime_error("not completed: " + done.what);
    }
    std::vector<uint32_t> stamps;
    for (uint32_t p = 0; p < u.passes.size(); ++p)
      if (u.passes[p].kind == graph::PassSite::Kind::Timestamp) stamps.push_back(p);
    if (stamps.size() != 6) throw std::runtime_error("expected the hand-over's, the empty and one more bracket, not " + std::to_string(stamps.size()) + " stamps");
    Lap out;
    const auto read = [&](size_t k, const char* what, check::BracketKind kind) {
      const auto got = check::readBracket(std::string("the ") + what + " bracket", kind, *r.recording, stamps[k], stamps[k + 1], gpu::kTimestampNotYet);
      if (!got.value) throw std::runtime_error(got.error);
      return *got.value;
    };
    out.handover = read(0, "hand-over", check::BracketKind::Empty), out.empty = read(2, "empty", check::BracketKind::Empty), out.work = read(4, "work", check::BracketKind::Work);
    return out;
  }
  Laps laps(const graph::Instance& in, How how, uint32_t n, uint32_t warm) {
    Laps out;
    for (uint32_t k = 0; k < n + warm; ++k) {
      const Lap l = lap(in, how);
      if (k >= warm) out.handover.push_back(l.handover), out.empty.push_back(l.empty), out.work.push_back(l.work);
    }
    m.device->wait(m.device->mark());
    if (m.device->errorCount()) throw std::runtime_error("the device reports errors");
    return out;
  }
  // The pass cut at `ends`, the chunk that ends at `end` alone bracketed.
  std::shared_ptr<graph::probe::Probe> chunk(std::vector<L> ends, L end) const {
    auto p = std::make_shared<graph::probe::Probe>();
    p->pass = kComposePass, p->ends = std::move(ends), p->limits = {kNoBound, 0};
    p->timed = [end](const graph::PassTemplate& t, const graph::PassSite& s) { return t.name == kComposePass && s.chunk.end == end; };
    return p;
  }
  graph::Instance must(graph::Instantiated in) {
    if (!in.instance) throw std::runtime_error("refused: " + in.error);
    return std::move(*in.instance);
  }
  // What units begin to end hold, a chunk's.
  std::string holds(L begin, L end) const {
    std::string o = "{\"units\":" + std::to_string(end - begin) + ",\"ids\":" + std::to_string(ids ? end - begin : 0);
    for (const auto& [name, of] : axis.of) {
      L n = 0;
      const bool depth = name == kEdgedDepth || name == kComplexDepth;
      for (L u = begin; u < end; ++u) n = depth ? std::max(n, of[u]) : n + of[u];
      o += ",\"" + name + "\":" + std::to_string(n);
    }
    return o + "}";
  }
};
inline const graph::PassCut& compose_cut(const graph::Instance& in) {
  for (const graph::Work& w : in.works)
    if (w.implementation == kRecords)
      for (size_t p = 0; p < w.cuts.size(); ++p)
        if (w.fragment->passes[p].name == kComposePass) return w.cuts[p];
  throw std::runtime_error("the frame has no composite of the records member");
}
}  // namespace palladion::render::coverage2d::probe
