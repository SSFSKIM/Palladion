// A package's frames through the loop, as they are and in a passage (film.h): faded to a colour, or, with a second
// package, dissolved into the same frames of that one.
//   pld-source-fade PACKAGE[,OTHER] WIDTH HEIGHT STEPS FIRST COUNT check|stores|rate|film [tiles]
// check: each frame's bytes in the passage against the mix of the two pictures' own bytes, within one code but where the
//   light was cut at white or black; and, of a dissolve, the bytes where one picture has all but a 2^-24th of the weight
//   against that picture's own; and the first few, each in a job of its own. Under the API's validation.
// stores: the frames as they are and the passage, each twice: with every shared product stored, and with those alone that
//   the engine's rule stores (Engine::keeps). The bytes are the same, and both lists of what was stored are printed.
// rate: the frames as they are and the passage in turn, five times, each in an engine of its own: frames a second, and the
//   GPU's time a frame with one in flight.
// film: COUNT frames of the one, COUNT of the passage and COUNT of the other (of a fade: of the one again), as one job, or
//   a cut in the passage's place; three times each, with what begins a shot told to the loop (StreamSpec::starts) and not.
//   Which positions were drawn more than once, for want of which capacities; the rate; and how long the GPU stood idle
//   around the second's beginning.
// tiles: the composite that reads a view's active tiles alone (setup.h, Parts::reads).
// On Mesa's CPU driver, or the device that $PALLADION_GPU_ADAPTER names.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include "keys.h"
#include "loop_rate.h"
#include "palladion/ir/container.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/source/film.h"
#include "palladion/render/source/setup.h"
#include "works.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using namespace std::chrono_literals;
using source::Mix;
using U = std::uint32_t;

void require(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

constexpr std::array<float, 3> kColour = {.1f, .6f, .9f};
constexpr U kAll = 1u << 24;

struct Package {
  std::string name;
  std::shared_ptr<const scene::OpenedScene> scene;
  // Its frames from `first` on; keyed so that a still run is one position, as the daemon plans them.
  source::Shot shot(std::int64_t first, U count, const eval::Shutter& shutter) const {
    source::Shot s;
    s.name = name, s.duration = scene->duration(), s.draws_3d = scene->draws_3d();
    s.open = [scene = scene] { return std::make_shared<source::SceneWorkers>(scene); };
    if (!count) return s;
    s.frames.resize(count);
    std::iota(s.frames.begin(), s.frames.end(), first);
    source::SceneWorkers planning(scene);
    s.keys = source::digests(planning, first, count, shutter);
    return s;
  }
};

struct Film {
  std::vector<source::Shot> shots;
  std::vector<source::Passage> passages;
};
struct Drawn {
  double seconds = 0;
  std::uint64_t gpu_ns = 0;        // all frames', where asked for
  std::uint64_t idle_ns = 0, longest_ns = 0;  // the GPU's around `around`
  std::uint32_t frames = 0;
  std::map<std::string, U> works, stored;  // by the implementations that ran
  std::map<U, std::map<std::string, std::uint64_t>> lacked;  // by position
  std::vector<U> again;
  std::vector<std::vector<std::uint8_t>> bytes;  // where kept
};

class Program {
 public:
  Program(gpu::Device& device, const ir::Hash& build, media::VideoFormat format, U steps, bool tiles, bool finish)
      : shutter{steps}, device_(device), format_(format) {
    const auto change = [&](schema::PresetT& p) {
      p.settings->output_width = format.width, p.settings->output_height = format.height, p.settings->shutter_steps = steps;
    };
    source::Parts parts;
    if (tiles) parts.reads = regions::ViewReads::ActiveTiles;
    job_ = source::make_job(device, build, "preview", change, parts);
    if (finish) {  // as the daemon's
      job_.registry = source::add_finish(*job_.registry);
      job_.preset = source::make_preset("preview", *job_.registry, device, change);
      job_.pipelines = source::warm_pipelines(*job_.registry, *job_.preset, device, job_.pipelines.get());
    }
  }

  Drawn draw(const Film& f, bool keep = false, bool timed = false, bool publishAll = false) {
    Drawn out;
    source::Works works;
    loop::EngineOptions options;
    options.publishAll = publishAll;
    works.hook(options);
    std::optional<source::rate::GpuTimes> times;
    if (timed || around) times.emplace(device_), times->hook(options);
    loop::Engine engine(device_, options);
    loop::EngineJob job = job_;
    const auto film = std::make_shared<source::FilmSource>(
        f.shots, source::FilmSource::With{.registry = job.registry, .preset = job.preset, .store = engine.residents()}, f.passages);
    media::LoopRawSinkOptions raw;
    raw.format = format_;
    raw.deliver = [&](U, std::span<const std::uint8_t> bytes) {
      if (keep) out.bytes.emplace_back(bytes.begin(), bytes.end());
      return ++out.frames, true;
    };
    std::string why;
    job.sinks.push_back(media::createLoopRawSink(raw, &why));
    require(job.sinks.back() != nullptr, why);
    job.spec.id = 1;
    if (timed) job.spec.window = 1;
    job.spec.streams.push_back({.positions = film->positions(), .starts = together ? std::vector<U>{} : film->starts()});
    job.source = film;
    const auto start = std::chrono::steady_clock::now();
    engine.add(std::move(job));
    if (!engine.wait(1, 3600s) || !engine.settle(60s)) {
      std::cerr << "the job did not end\n";
      std::_Exit(2);
    }
    out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    require(engine.failure(1) == loop::Failure::None, engine.failureText(1));
    std::uint32_t asked = 0;
    for (U p = 0; p < film->positions(); ++p) asked += film->frames(0, p);
    require(!device_.errorCount() && out.frames == asked, "GPU errors, or frames missing");
    out.works = works.drawn(), out.again = works.again(1), out.stored = works.stored(), out.lacked = works.lacked(1);
    if (times) times->finish(), out.gpu_ns = times->busy();
    if (around) {
      const U last = film->positions() - 1, at = std::min(around, last);  // equal frames are one position
      std::tie(out.idle_ns, out.longest_ns) = times->idle(at - std::min(at, 10u), std::min(at + 20, last));
    }
    return out;
  }

  const eval::Shutter shutter;
  bool together = false;  // the loop isn't told where a shot begins
  U around = 0;           // the position whose neighbourhood `idle_ns` is of; none: not timed

 private:
  gpu::Device& device_;
  const media::VideoFormat format_;
  loop::EngineJob job_;
};

// `count` frames from the first package's frame `a` and the second's `b`: weights rising from the one to the other, or one
// weight for all.
std::vector<Mix> mixes(std::int64_t a, std::optional<std::int64_t> b, U count, U weight = 0) {
  std::vector<Mix> out;
  for (U k = 0; k < count; ++k)
    out.push_back({Mix::Frame{0, a + k}, b ? std::optional(Mix::Frame{1, *b + k}) : std::nullopt, kColour, weight ? weight : k + 1, weight ? kAll : count + 1});
  return out;
}

void print(const Drawn& d) {
  for (const auto& [id, n] : d.works) std::printf("  %4u %s\n", n, id.c_str());
}

int check(Program& program, const std::vector<Package>& packages, std::int64_t first, U count) {
  Film film;
  for (const Package& p : packages) film.shots.push_back(p.shot(first, count, program.shutter));
  const bool two = packages.size() > 1;
  const std::optional<std::int64_t> other = two ? std::optional(first) : std::nullopt;
  const U last = U(packages.size());
  film.passages.push_back({last, mixes(first, other, count)});
  if (two) film.passages.push_back({last, mixes(first, other, count, 1)}), film.passages.push_back({last, mixes(first, other, count, kAll - 1)});
  const Drawn d = program.draw(film, true);
  print(d);
  const auto& frames = d.bytes;
  int worst = 0;
  std::uint64_t off = 0, cut = 0, all = 0;
  for (U k = 0; k < count; ++k) {
    const auto& own = frames[k];
    const auto& got = frames[last * count + k];
    const double w = double(k + 1) / (count + 1);
    for (std::size_t i = 0; i < own.size(); ++i) {
      if (i % 4 == 3) continue;
      const double b = two ? frames[count + k][i] : 255. * kColour[i % 4];
      const int want = int(std::lround(own[i] + (b - own[i]) * w)), off_by = int(got[i]) - want;
      const auto was_cut = [&](double v) { return (v == 255 && off_by > 0) || (v == 0 && off_by < 0); };
      ++all;
      if (was_cut(own[i]) || (two && was_cut(b))) cut += std::abs(off_by) > 1;
      else worst = std::max(worst, std::abs(off_by)), off += std::abs(off_by) > 1;
    }
  }
  std::printf("%u frames: at most %d codes from the mix of the pictures' own bytes, %llu of %llu channels by more than one; %llu of light that the bytes cut\n",
              count, worst, (unsigned long long)off, (unsigned long long)all, (unsigned long long)cut);
  // Alone in its job a frame draws both pictures itself, whatever they share, and stores nothing.
  U unlike = 0;
  for (U k = 0; k < std::min(count, 4u); ++k) {
    Film one;
    for (const Package& p : packages) one.shots.push_back(p.shot(0, 0, program.shutter));
    one.passages.push_back({0, {film.passages[0].frames[k]}});
    const Drawn lone = program.draw(one, true);
    if (!k) std::printf("a frame of it alone\n"), print(lone);
    unlike += lone.bytes.at(0) != frames[last * count + k];
  }
  std::printf("%u of %u frames differ from themselves drawn in a job of their own\n", unlike, std::min(count, 4u));
  off += unlike;
  for (U side = 0; two && side < 2; ++side) {
    std::uint64_t differ = 0;
    int most = 0;
    for (U k = 0; k < count; ++k)
      for (std::size_t i = 0; i < frames[k].size(); ++i) {
        const int by = std::abs(int(frames[side * count + k][i]) - int(frames[(3 + side) * count + k][i]));
        differ += by != 0, most = std::max(most, by);
      }
    std::printf("the %s picture almost alone: %llu channels differ from its own frames', by %d codes at most\n", side ? "second" : "first",
                (unsigned long long)differ, most);
    off += most > 1 || differ * 100'000 > all;
  }
  return off != 0;
}

int stores(Program& program, const std::vector<Package>& packages, std::int64_t first, U count) {
  Film plain, passage;
  for (const Package& p : packages) plain.shots.push_back(p.shot(first, count, program.shutter)), passage.shots.push_back(p.shot(0, 0, program.shutter));
  passage.passages.push_back({0, mixes(first, packages.size() > 1 ? std::optional(first) : std::nullopt, count)});
  std::size_t unlike = 0;
  for (const Film* f : {&plain, &passage}) {
    std::array<Drawn, 2> d{program.draw(*f, true, false, true), program.draw(*f, true)};
    for (const bool rule : {false, true}) {
      std::printf("%s, %s:\n", f == &plain ? "the frames as they are" : "the passage", rule ? "stored by the rule" : "everything stored");
      for (const auto& [id, n] : d[rule].works) std::printf("  %4u %s, %u stored\n", n, id.c_str(), d[rule].stored[id]);
    }
    std::size_t off = 0;
    for (std::size_t k = 0; k < d[0].bytes.size(); ++k) off += d[0].bytes[k] != d[1].bytes.at(k);
    std::printf("%zu of %zu frames differ\n", off, d[0].bytes.size());
    unlike += off;
  }
  return unlike != 0;
}

void rate(Program& program, const std::vector<Package>& packages, std::int64_t first, U count) {
  Film plain, faded;
  for (const Package& p : packages) plain.shots.push_back(p.shot(first, count, program.shutter)), faded.shots.push_back(p.shot(0, 0, program.shutter));
  faded.passages.push_back({0, mixes(first, packages.size() > 1 ? std::optional(first) : std::nullopt, count)});
  std::array<std::vector<double>, 2> fps, ms;
  for (int turn = 0; turn < 6; ++turn)
    for (const bool mixed : {bool(turn % 2), !(turn % 2)}) {
      const Film& f = mixed ? faded : plain;
      const Drawn d = program.draw(f), alone = program.draw(f, false, true);
      if (!turn) {  // the first warms, and says what ran
        std::printf("%s, %u frames\n", mixed ? "passage" : "plain", alone.frames), print(alone);
        continue;
      }
      fps[mixed].push_back(d.frames / d.seconds), ms[mixed].push_back(double(alone.gpu_ns) / alone.frames / 1e6);
    }
  for (const bool mixed : {false, true}) {
    std::ranges::sort(fps[mixed]), std::ranges::sort(ms[mixed]);
    std::printf("%s: %.1f frames/s (%.1f to %.1f); GPU %.3f ms a frame (%.3f to %.3f)\n", mixed ? "passage" : "plain", fps[mixed][2], fps[mixed].front(),
                fps[mixed].back(), ms[mixed][2], ms[mixed].front(), ms[mixed].back());
  }
}

void film(Program& program, const std::vector<Package>& packages, std::int64_t first, U count) {
  Film f;
  f.shots = {packages.front().shot(first, count, program.shutter), packages.back().shot(first + count, count, program.shutter)};
  f.passages.push_back({1, mixes(first + count, packages.size() > 1 ? std::optional(first) : std::nullopt, count)});
  Film cut;
  cut.shots = f.shots;
  program.around = count;
  for (int turn = 0; turn < 12; ++turn) {
    const bool passage = turn % 2;
    program.together = (turn / 2 + turn / 4) % 2;  // either is first in turn
    const Drawn d = program.draw(passage ? f : cut);
    std::printf("%u frames, %s from %u, %s: %.1f frames/s; GPU idle %.2f ms around it, %.2f at once; %zu positions drawn again:", d.frames,
                passage ? "the passage's" : "the other's", count, program.together ? "its window at once" : "its first frame ahead",
                d.frames / d.seconds, double(d.idle_ns) / 1e6, double(d.longest_ns) / 1e6, d.again.size());
    for (const U p : d.again) std::printf(" %u", p);
    std::printf("\n");
    std::map<std::string, std::vector<std::pair<U, std::uint64_t>>> lacked;
    for (const auto& [p, needs] : d.lacked)
      for (const auto& [id, demand] : needs) lacked[id].push_back({p, demand});
    for (const auto& [id, at] : lacked) {
      std::printf("  too small, %s:", id.c_str());
      for (const auto& [p, demand] : at) std::printf(" %u:%llu", p, (unsigned long long)demand);
      std::printf("\n");
    }
    if (turn < 2) print(d);
  }
}
}  // namespace

int main(int argc, char** argv) try {
  const std::string mode = argc >= 8 ? argv[7] : "";
  const bool tiles = argc == 9 && std::string(argv[8]) == "tiles";
  require((mode == "check" || mode == "stores" || mode == "rate" || mode == "film") && (argc == 8 || tiles),
          "usage: pld-source-fade PACKAGE[,OTHER] WIDTH HEIGHT STEPS FIRST COUNT check|stores|rate|film [tiles]");
  const auto number = [&](int i) { return U(std::stoul(argv[i])); };
  std::vector<Package> packages;
  const std::string paths = argv[1];
  const std::size_t comma = paths.find(',');
  for (const std::string& path : comma == std::string::npos ? std::vector{paths} : std::vector{paths.substr(0, comma), paths.substr(comma + 1)}) {
    ir::Diagnostics diag;
    packages.push_back({packages.empty() ? "the first" : "the second", scene::OpenedScene::open_file(path, diag)});
    for (const auto& item : diag.items()) std::cerr << item.to_json() << '\n';
    require(packages.back().scene != nullptr, path + " does not open");
  }
  const media::VideoFormat format{number(2), number(3), {30, 1}};
  const U first = number(5), count = number(6);
  std::string why;
  gpu::DeviceOptions options;
  options.validation = mode == "check" || mode == "stores";
  options.submissionTiming = mode == "rate" || mode == "film";
  const char* asked = std::getenv("PALLADION_GPU_ADAPTER");
  options.adapter = asked ? asked : "llvmpipe";
  auto device = gpu::Device::create(options, &why);
  require(device != nullptr, why);
  const auto state = device->validationState();
  std::printf("%s%s of %s on %s at %ux%u, %u steps, frames %u to %u, validation: api=%d shader=%d\n", mode.c_str(), tiles ? " by active tiles" : "",
              packages.size() > 1 ? "a dissolve" : "a fade", device->facts().adapter.c_str(), format.width, format.height, number(4), first, first + count - 1,
              state.api, state.shader);
  require(state.api == options.validation, "a check needs validation, and a rate none");
  int bad = 0;
  {
    const bool finish = std::ranges::any_of(packages, [](const Package& p) { return p.scene->may_finish(); });
    Program program(*device, ir::blake3(ir::read_file(argv[0], why).value()), format, number(4), tiles, finish);
    if (mode == "check") bad = check(program, packages, first, count);
    else if (mode == "stores") bad = stores(program, packages, first, count);
    else if (mode == "rate") rate(program, packages, first, count);
    else film(program, packages, first, count);
  }
  device->wait(device->mark());
  require(!device->errorCount(), "GPU errors after teardown");
  return bad;
} catch (const std::exception& e) {
  std::cerr << "fade: " << e.what() << '\n';
  return 1;
}
