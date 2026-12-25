// Row C of N2 (a throwaway branch): the GPU time of single chunks and whole passes of two passes alone, on real frames:
// the 2D composite (coverage2d.compose) and the 3D view's tail. Run it alone on the machine, without validation.
//   pld-source-chunk-times compose|tail PACKAGE NAME FRAME WIDTH HEIGHT LAPS OUT.jsonl hardware|cpu
// It appends a line for each thing timed: every lap's nanoseconds, and what the chunk or page holds. chunk_times.py reads them. No more than five
// brackets are in a submission: Metal's stamps from the 13th commit on read high (kCalibrationMaxCommits).
//   compose  a chunk: the heaviest tile of each half of the axis, the heaviest runs of 8 to 4096 tiles, the records, each
//            half and the whole pass in one dispatch call; and the whole pass at several chunk lengths ("pass": all of its
//            chunks in one bracket), whose difference is what a chunk costs.
//   tail     a page: the first and the last of each class of lists that the frame has; and all pages together, at
//            several page lengths (dispatch_ns), whose difference is what a page costs.
// Heavier chunks follow lighter ones, and none is tried once one took kMostNs.
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <sstream>
#include <stdexcept>

#include "../../coverage2d/tests/chunk_work.h"
#include "palladion/eval/scene.h"
#include "palladion/graph/instance.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"

using namespace palladion;
using namespace palladion::render;
using U = std::uint32_t;
using L = std::uint64_t;

namespace {
constexpr L kMostNs = 150'000'000;
constexpr U kWarm = 3;  // laps that aren't read

struct Bracket {
  U open = 0, close = 0;
  std::string name;  // empty: nothing between
  graph::Chunk chunk;  // of its first dispatch
  L dispatches = 0, estimate_ps = 0;
};
struct Timed {
  std::vector<std::vector<Bracket>> units;
};

struct Machine {
  std::shared_ptr<gpu::Device> device;
  std::shared_ptr<const scene::OpenedScene> scene;
  source::Brought brought;
  std::shared_ptr<source::SceneWorkers> workers;
  std::shared_ptr<const graph::RegistrySnapshot> registry;
  std::shared_ptr<const graph::ResolvedPreset> preset;
  std::shared_ptr<const graph::Pipelines> pipelines;
  std::unique_ptr<loop::Engine> engine;
  U width = 0, height = 0;
  std::string implementation;  // whose passes are bracketed
  bool per_pass = false;
  loop::JobId last = 0;
  std::map<std::string, L> estimate_ns;  // of the last run, by label: what the rules charge what was timed

  std::mutex m;
  std::map<std::pair<loop::JobId, U>, Timed> made;
  std::shared_ptr<const std::map<std::string, std::pair<L, L>>> counts;  // of the last instance: a count's total and worst
  struct Waiting {
    gpu::Serial serial;
    U pos;
    std::shared_ptr<gpu::Recording> recording;
    std::vector<Bracket> brackets;
  };
  std::vector<Waiting> waiting;

  void open(const std::string& package, const std::string& overlay, bool cpu) {
    ir::Diagnostics diag;
    scene = scene::OpenedScene::open_file(package, diag);
    if (!scene) throw std::runtime_error("no scene in " + package);
    std::string why;
    gpu::DeviceOptions options;
    options.validation = false;
    options.submissionTiming = true;
    if (cpu) options.adapter = "llvmpipe";
    device = gpu::Device::create(options, &why);
    if (!device) throw std::runtime_error("no device: " + why);
    const auto v = device->validationState();
    if (v.on()) throw std::runtime_error("validation is active in a timed run");
    if (!device->facts().timestamps) throw std::runtime_error("the device has no timestamps");
    if ((device->facts().executor == gpu::Executor::Cpu) != cpu) throw std::runtime_error("another executor than the one asked for");
    brought = source::brought_by(scene);
    workers = std::make_shared<source::SceneWorkers>(scene, brought);
    source::Parts parts;
    parts.overlay = overlay;
    parts.lit = parts.cards = false;
    registry = source::add_kernels(*source::make_registry(device->deviceClass(), parts), std::make_shared<const exprnodes::Package>());
    if (brought.finish) registry = source::add_finish(*registry);
    if (brought.shaders) registry = source::add_shaders(*registry, brought.shaders);
    if (brought.rows) registry = source::add_rows(*registry, brought.rows);
  }
  void choose(L dispatch_ns) {  // the preset: 0, the class's own bound
    engine.reset();
    preset = source::make_preset("preview", *registry, *device, [&](schema::PresetT& p) {
      p.settings->output_width = width, p.settings->output_height = height;
      if (dispatch_ns) {
        std::erase_if(p.tuning->entries, [](const auto& t) { return t->name == "dispatch_ns"; });
        auto t = std::make_unique<schema::TuningEntryT>();
        t->name = "dispatch_ns", t->value = dispatch_ns;
        p.tuning->entries.push_back(std::move(t));
      }
    });
    pipelines = source::warm_pipelines(*registry, *preset, *device);
    loop::EngineOptions o;
    o.onContext = [this](graph::InstanceContext& c) {
      c.time_each_dispatch = !per_pass, c.time_each_pass = per_pass, c.empty_bracket = true;
      c.bracket_only = [this](const graph::Work& w) { return w.implementation == implementation; };
    };
    o.onInstance = [this](loop::JobId job, U pos, bool, const graph::Instance& in) {
      Timed t;
      for (const graph::Unit& u : in.units) {
        auto& to = t.units.emplace_back();
        std::optional<Bracket> open;
        for (U p = 0; p < u.passes.size(); ++p)
          if (u.passes[p].kind == graph::PassSite::Kind::Timestamp) {
            if (open) open->close = p, to.push_back(std::move(*open)), open.reset();
            else open.emplace().open = p;
          } else if (open) {
            const graph::PassSite& s = u.passes[p];
            open->estimate_ps += s.estimate_ps;
            if (!open->dispatches++) open->chunk = s.chunk, open->name = in.works[s.work].fragment->passes[s.tmpl].name + "<" + std::to_string(s.repetition) + ">";
          }
      }
      auto c = std::make_shared<std::map<std::string, std::pair<L, L>>>();
      for (const graph::Work& w : in.works)
        if (w.implementation == implementation)
          for (const graph::Count& n : w.sizes.counts) (*c)[n.name] = {n.total, n.worst.value_or(0)};
      const std::lock_guard l(m);
      made[{job, pos}] = std::move(t), counts = std::move(c);
    };
    o.onSubmitted = [this](gpu::Serial serial, const std::vector<loop::SubmittedSegment>& segments) {
      const std::lock_guard l(m);
      for (const auto& s : segments)
        if (!s.segment) waiting.push_back({serial, s.pos, s.recording, made.at({s.job, s.pos}).units.at(s.unit)});
    };
    engine = std::make_unique<loop::Engine>(*device, o);
  }
  static graph::TodayRoots roots() {
    graph::TodayRoots r;
    r.outputs = {graph::OutputKind::Rgba8};
    return r;
  }
  // `laps` and kWarm more of the frame, each a job of its own after everything kept was let go of, since a frame drawn
  // before is not drawn again. A neighbour goes before it in the same job, so that the GPU is at work, and at its clock,
  // when the frame comes. By label, each lap's time. `begin` and `end`: the chunk that must have been timed, or with
  // `dispatches` how many the bracket must hold.
  std::map<std::string, std::vector<L>> run(std::int64_t frame, U laps, const std::shared_ptr<const graph::survey::Timing>& timing,
                                           std::optional<std::pair<L, L>> chunk = {}, L dispatches = 0) {
    {
      const std::lock_guard l(m);
      made.clear(), waiting.clear();
    }
    graph::survey::timing(timing), estimate_ns.clear();
    std::map<std::string, std::vector<L>> out;
    const std::int64_t beside = frame ? frame - 1 : 1;
    for (U lap = 0; lap < laps + kWarm; ++lap) {
      loop::EngineJob job;
      job.registry = registry, job.preset = preset, job.pipelines = pipelines;
      job.source = std::make_shared<source::PackageSource>(workers, std::vector<std::int64_t>{beside, frame}, registry, preset, engine->residents(),
                                                           roots(), source::ViewBounds::Whole, source::Positions::Frames);
      std::string why;
      media::LoopRawSinkOptions raw;
      raw.format.width = width, raw.format.height = height;
      raw.deliver = [](L, auto) { return true; };
      job.sinks.push_back(media::createLoopRawSink(raw, &why));
      if (!job.sinks.back()) throw std::runtime_error(why);
      const loop::JobId id = job.spec.id = ++last;
      job.spec.window = 2;
      job.spec.streams.push_back({2, 0});
      engine->add(std::move(job));
      if (!engine->settle(std::chrono::seconds(300))) {
        std::cerr << "a job did not settle\n";
        std::_Exit(3);
      }
      if (engine->failure(id) != loop::Failure::None) throw std::runtime_error(engine->failureText(id));
      {
        const std::lock_guard l(m);
        std::map<std::string, L> by;  // a retry's stand in place of the first attempt's
        for (const Waiting& w : waiting) {
          if (w.pos != 1) continue;
          if (device->wait(w.serial).outcome != gpu::Outcome::Completed) throw std::runtime_error("a submission did not complete");
          for (const Bracket& b : w.brackets) {
            const auto a = w.recording->timestamp(b.open), z = w.recording->timestamp(b.close);
            if (!a || !z || *a == gpu::kTimestampNotYet || *z == gpu::kTimestampNotYet || *z < *a) throw std::runtime_error("a stamp is missing: " + b.name);
            if (!b.name.empty() && chunk && (b.dispatches != 1 || b.chunk.begin != chunk->first || b.chunk.end != chunk->second)) throw std::runtime_error("another chunk was timed");
            if (!b.name.empty() && dispatches && b.dispatches != dispatches) throw std::runtime_error("the bracket holds " + std::to_string(b.dispatches) + " dispatches, not " + std::to_string(dispatches));
            by[b.name.empty() ? "empty" : b.name] = *z - *a, estimate_ns[b.name] = b.estimate_ps / 1000;
          }
        }
        made.clear(), waiting.clear();
        if (lap >= kWarm)
          for (const auto& [name, ns] : by) out[name].push_back(ns);
      }
      engine->letGoIdle();
      if (!engine->settle(std::chrono::seconds(300))) throw std::runtime_error("the engine did not let go");
    }
    graph::survey::timing({});
    if (device->errorCount()) throw std::runtime_error("the device reports errors");
    return out;
  }
};

std::string list(const std::vector<L>& v) {
  std::string o = "[";
  for (const L n : v) o += (o.size() > 1 ? "," : "") + std::to_string(n);
  return o + "]";
}
// The one label that was timed beside the empty bracket.
std::vector<L> only(const std::map<std::string, std::vector<L>>& got, U laps) {
  if (got.size() == 2)
    for (const auto& [name, v] : got)
      if (name != "empty" && v.size() == laps) return v;
  std::string o = "timed otherwise than once a lap:";
  for (const auto& [name, v] : got) o += " " + name + " x" + std::to_string(v.size());
  throw std::runtime_error(o.substr(0, 600));
}
L median(std::vector<L> v) {
  std::sort(v.begin(), v.end());
  return v.empty() ? 0 : v[v.size() / 2];
}

void compose(Machine& m, const std::string& head, std::int64_t frame, U laps, std::ofstream& to) {
  m.implementation = coverage2d::kRecords;
  m.choose(0);
  // What each unit of the axis holds, from the frame as the loop describes it.
  source::PackageSource from(m.workers, {frame}, m.registry, m.preset, m.engine->residents(), Machine::roots(), source::ViewBounds::Whole, source::Positions::Frames);
  const auto described = from.describe(0, 0);
  if (!described->refusal.empty()) throw std::runtime_error(described->refusal);
  const auto& context = regions::FrameContext::from(described->contexts[0]->context());
  const auto& overlay = context.producers.coverage->drawn()->overlay;
  if (overlay.size() != 1 || !overlay[0]) throw std::runtime_error("the frame has not one overlay");
  const coverage2d::StepData* step = context.producers.coverage->build(overlay[0]->hash, context);
  if (!step || !step->error.empty()) throw std::runtime_error("the overlay could not be drawn");
  const auto axis = coverage2d::test::axis_work({&step, 1});
  const auto& l = step->lists;
  const L tiles = L(l.tiles_x) * ((l.height + 15) / 16), edged = l.edged.count + l.few.count + l.many.count + l.drawn.count, all = axis.units;
  const graph::Cost& row = [&]() -> const graph::Cost& {
    for (const auto& r : coverage2d::cost_rows())
      if (r.device_class == m.device->deviceClass()) return r.compose;
    throw std::runtime_error("no row");
  }();
  std::vector<double> before(all + 1);  // what the units before one weigh, by the row's rates without the depths
  for (L u = 0; u < all; ++u) {
    double w = double(row.unit.value());
    for (const auto& n : row.counts)
      if (n.name != coverage2d::kEdgedDepth && n.name != coverage2d::kComplexDepth) w += double(n.price.value()) * double(axis.of.at(n.name)[u]);
    before[u + 1] = before[u] + w;
  }
  struct Part {
    std::string what;
    L begin, end;
  };
  std::vector<Part> parts{{"records", 0, tiles}, {"all", 0, all}};
  for (const auto& [name, a, z] : {std::tuple{"edged", tiles, tiles + edged}, std::tuple{"complex", tiles + edged, all}}) {
    if (a == z) continue;
    parts.push_back({name, a, z});
    L light = a;
    for (L u = a; u < z; ++u)
      if (before[u + 1] - before[u] < before[light + 1] - before[light]) light = u;
    parts.push_back({std::string(name) + " light 1", light, light + 1});
    for (L length = 1; length < z - a; length *= 8) {
      Part most{std::string(name) + " " + std::to_string(length), a, a};
      for (L at = a / length * length; at < z; at += length) {
        const L x = std::max(at, a), y = std::min(at + length, z);
        if (before[y] - before[x] > before[most.end] - before[most.begin]) most.begin = x, most.end = y;
      }
      parts.push_back(most);
    }
  }
  std::stable_sort(parts.begin(), parts.end(), [&](const Part& x, const Part& y) { return before[x.end] - before[x.begin] < before[y.end] - before[y.begin]; });
  const auto holds = [&](L begin, L end, L chunks = 1) {
    double ns = double(row.fixed.value()) * double(chunks) / 1e6 + (before[end] - before[begin]) / 1e6;
    for (const auto& n : row.counts)
      if (chunks == 1 && (n.name == coverage2d::kEdgedDepth || n.name == coverage2d::kComplexDepth)) {
        const auto& of = axis.of.at(n.name);
        ns += double(n.price.value()) * double(*std::max_element(of.begin() + std::ptrdiff_t(begin), of.begin() + std::ptrdiff_t(end))) / 1e6;
      }
    std::string o = "\"row_ns\":" + std::to_string(L(ns)) + ",\"holds\":{\"units\":" + std::to_string(end - begin);
    for (const auto& [name, of] : axis.of) {
      L n = 0;
      const bool depth = name == coverage2d::kEdgedDepth || name == coverage2d::kComplexDepth;
      for (L u = begin; u < end; ++u) n = depth ? std::max(n, of[u]) : n + of[u];
      o += ",\"" + name + "\":" + std::to_string(n);
    }
    return o + "}";
  };
  m.per_pass = false;
  L slowest = 0;
  for (const Part& p : parts) {
    if (slowest > kMostNs) {
      to << head << ",\"kind\":\"chunk\",\"what\":\"" << p.what << "\",\"skipped\":\"a lighter one took " << slowest << " ns\"}\n";
      continue;
    }
    auto t = std::make_shared<graph::survey::Timing>();
    t->pass = coverage2d::kComposePass;
    std::set<L> bounds{0, p.begin, p.end, all};
    t->bounds.assign(bounds.begin(), bounds.end());
    t->timed = [begin = p.begin](const graph::PassTemplate& pt, const graph::PassSite& s) { return pt.name == coverage2d::kComposePass && s.chunk.begin == begin; };
    const auto got = m.run(frame, laps, t, std::pair{p.begin, p.end});
    const std::vector<L> ns = only(got, laps);
    slowest = std::max(slowest, median(ns));
    to << head << ",\"kind\":\"chunk\",\"what\":\"" << p.what << "\",\"begin\":" << p.begin << ",\"end\":" << p.end << ",\"ns\":" << list(ns)
       << ",\"empty_ns\":" << list(got.at("empty")) << "," << holds(p.begin, p.end) << "}\n" << std::flush;
  }
  m.per_pass = true;
  for (L length = 1; length < 2 * all; length *= 8) {
    if (all / length > 8192) continue;
    if (length >= all / 2 && slowest > kMostNs) break;
    auto t = std::make_shared<graph::survey::Timing>();
    t->pass = coverage2d::kComposePass;
    for (L at = 0; at < all; at += length) t->bounds.push_back(at);
    t->bounds.push_back(all);
    t->timed = [](const graph::PassTemplate& pt, const graph::PassSite&) { return pt.name == coverage2d::kComposePass; };
    const auto got = m.run(frame, laps, t, {}, t->bounds.size() - 1);
    const std::vector<L> ns = only(got, laps);
    to << head << ",\"kind\":\"pass\",\"length\":" << length << ",\"chunks\":" << t->bounds.size() - 1 << ",\"ns\":" << list(ns)
       << ",\"empty_ns\":" << list(got.at("empty")) << "," << holds(0, all, t->bounds.size() - 1) << "}\n" << std::flush;
  }
}

void tail(Machine& m, const std::string& head, std::int64_t frame, U laps, std::ofstream& to) {
  m.implementation = m.device->deviceClass() == gpu::DeviceClass::AppleTile ? "abuf_px_cs.metal" : "abuf_px_cs";
  const char* const roles[] = {"tail32", "tail128", "tail512", "tail4096", "lists"};
  for (const L bound : m.height > 1200 ? std::vector<L>{8'000'000, 25'000'000} : std::vector<L>{8'000'000, 25'000'000, 2'000'000}) {
    m.choose(bound);
    auto t = std::make_shared<graph::survey::Timing>();
    t->timed = [](const graph::PassTemplate& pt, const graph::PassSite&) { return pt.name == "tail"; };
    m.per_pass = true;
    m.run(frame, 1, t);  // which teaches the engine what the lists need
    const auto needs = graph::survey::last_needs(m.implementation);
    const auto got = m.run(frame, laps, t);
    const std::vector<L> ns = only(got, laps);
    std::map<std::string, std::pair<L, L>> counts;
    {
      const std::lock_guard g(m.m);
      counts = *m.counts;
    }
    struct Page {
      U rep;
      std::string role;
      L tickets;
    };
    std::vector<Page> pages;
    std::string asked;
    U rep = 0;
    for (const char* role : roles) {
      const auto [room, quantum] = counts.at(role);
      const L need = needs.contains(role) ? needs.at(role) : 0, n = room ? 1 + (room - 1) / quantum : 0;
      asked += std::string(asked.empty() ? "" : ",") + "\"" + role + "\":[" + std::to_string(need) + "," + std::to_string(quantum) + "," + std::to_string(n) + "]";
      if (need) {
        pages.push_back({rep, role, std::min(need, quantum)});
        if (const L last = (need - 1) / quantum; last) pages.push_back({U(rep + last), role, need - last * quantum});
      }
      rep += U(n);
    }
    to << head << ",\"kind\":\"pass\",\"bound_ns\":" << bound << ",\"pages\":" << counts.at("pages").first << ",\"charged_ns\":" << m.estimate_ns.at("tail<0>") << ",\"ns\":" << list(ns)
       << ",\"empty_ns\":" << list(got.at("empty")) << ",\"needs_quantum_pages\":{" << asked << "}}\n" << std::flush;
    if (rep != counts.at("pages").first) throw std::runtime_error("the pages are laid out otherwise than this program takes them");
    m.per_pass = false;
    for (std::size_t k = 0; k < pages.size(); k += 4) {
      const std::vector<Page> some(pages.begin() + std::ptrdiff_t(k), pages.begin() + std::ptrdiff_t(std::min(pages.size(), k + 4)));
      auto at = std::make_shared<graph::survey::Timing>();
      at->timed = [some](const graph::PassTemplate& pt, const graph::PassSite& s) {
        return pt.name == "tail" && std::ranges::any_of(some, [&](const Page& p) { return p.rep == s.repetition; });
      };
      const auto each = m.run(frame, laps, at);
      if (each.size() != some.size() + 1) throw std::runtime_error("of " + std::to_string(some.size()) + " pages " + std::to_string(each.size() - 1) + " were timed");
      for (const auto& [name, v] : each) {
        if (name == "empty") continue;
        if (v.size() != laps) throw std::runtime_error("a page was not timed once a lap");
        const Page* p = nullptr;
        for (const Page& x : some)
          if (name == "tail<" + std::to_string(x.rep) + ">") p = &x;
        if (!p) throw std::runtime_error("no page is named so: " + name);
        to << head << ",\"kind\":\"page\",\"bound_ns\":" << bound << ",\"role\":\"" << p->role << "\",\"page\":" << p->rep << ",\"charged_ns\":" << m.estimate_ns.at(name) << ",\"tickets\":" << p->tickets
           << ",\"ns\":" << list(v) << ",\"empty_ns\":" << list(each.at("empty")) << "}\n" << std::flush;
      }
    }
  }
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc != 10) throw std::runtime_error("usage: pld-source-chunk-times compose|tail PACKAGE NAME FRAME WIDTH HEIGHT LAPS OUT.jsonl hardware|cpu");
  const std::string what = argv[1], name = argv[3], how = argv[9];
  if ((what != "compose" && what != "tail") || (how != "hardware" && how != "cpu")) throw std::runtime_error("compose or tail, on hardware or cpu");
  Machine m;
  m.width = U(std::stoul(argv[5])), m.height = U(std::stoul(argv[6]));
  const std::int64_t frame = std::stoll(argv[4]);
  const U laps = U(std::stoul(argv[7]));
  m.open(argv[2], what == "compose" ? coverage2d::kRecords : coverage2d::kGroup, how == "cpu");
  if (frame < 0 || frame >= m.scene->duration()) throw std::runtime_error("the scene has " + std::to_string(m.scene->duration()) + " frames");
  std::ofstream to(argv[8], std::ios::app);
  if (!to) throw std::runtime_error("cannot write " + std::string(argv[8]));
  const std::string head = "{\"pass\":\"" + what + "\",\"scene\":\"" + name + "\",\"frame\":" + std::to_string(frame) + ",\"w\":" + std::to_string(m.width) +
                           ",\"h\":" + std::to_string(m.height) + ",\"adapter\":\"" + m.device->facts().adapter + "\"";
  if (what == "compose") compose(m, head, frame, laps, to);
  else tail(m, head, frame, laps, to);
  m.engine.reset();
  if (!to) throw std::runtime_error("the results were not all written");
  std::cout << what << " " << name << " frame " << frame << " at " << m.height << ": done" << std::endl;
  return 0;
} catch (const std::exception& e) {
  std::cerr << "chunk-times: " << e.what() << '\n';
  return 1;
}
