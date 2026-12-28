// The GPU time of the 2D node on the videos' frames (video_frames.h, from
// packages.py's packages) and the first frame of captures, 1080p and 4K:
// each member's, on the same frame in turns. Untimed, it proves nothing:
// run it alone on the machine, with the clocks held (tools/measure
// --hold-clocks), without validation (PALLADION_GPU_NO_VALIDATION=1).
//
//   pld-n5-compose-times LAPS PACKAGES|- [CAPTURE...|knot:POINTS[xCOPIES][:held]...|heap:DEPTHxPOINTSxTILES[xRADIUS][:heavy][:held]...|any:KIND:DRAWS[:HEIGHT]...|paint:NAME|stack:KIND|FILE.draws|FILE.blurs|FILE.wire|FILE.pldn@FRAME...]
//
// A knot is a line of POINTS turning about inside 40 pixels, so all of it is in
// a few tiles: the front passes' slowest kernel. COPIES of it are apart.
//
// heap:DEPTHxPOINTSxTILES[xRADIUS] is DEPTH draws in each of TILES tiles, a polygon of POINTS corners each (heaps), or with
// 0 corners over the whole frame; :heavy, with one of 300 in each tile below them; :held, in a group, as a knot may be too.
// any:KIND:DRAWS is a frame of so many draws in any paint, most of them of KIND: blends, soft, images,
// fields, nets, forms or edges (PaintScenes::scene); in a frame of few tiles, HEIGHT pixels high, it shows what a deep tile takes by itself.
//
// paint:NAME is one of kPaints: gradients and blends over whole frames, beside
// the same frame in solid colours.
//
// :repeat publishes each receiver field in warmup, :alternate=other.wire draws
// alternating lamp positions without reusing either, :inline keeps the old
// single places pass for comparison. PLD_N5_ARM picks one arm.
// FILE.wire may end in :1080 or :2160 for that height alone, and in :gradients or :pictures for a frame that has plain
// colours in their place, or in :shaded for one whose forms are shaded by a limb before each,
// and :torn for one whose borders of light run along its strokes.
//
// PLD_N5_PARTS=K draws each of the front passes' lists in K dispatches, whatever its price asks (front_cost.h).
//
// A line per file, scale and arm: least, median and p90 of LAPS, over the
// whole node and over each of its passes, in microseconds; before them the frame's
// own counts, and what the front passes are priced at on apple_tile: by pass, in how many dispatches, and the longest one's
// microseconds. No ids are asked for, as in a video, but with PLD_N5_IDS. The pictures lie in resident
// memory, or with PLD_N5_UPLOAD in the frame's own.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>

#include "../../view3d/tests/store.h"
#include "../src/front_cost.h"
#include "blurs_file.h"
#include "cpu_corpus.h"
#include "draws_file.h"
#include "node_fixture.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/coverage2d/soft.h"
#include "paint_scenes.h"
#include "video_frames.h"
#include "form_stream.h"
#include "groups_fixture.h"
#include "wire_file.h"

using namespace palladion::render::coverage2d;
namespace graph = palladion::graph;
namespace regions = palladion::render::regions;

namespace {

struct Arm {
  const char* name;
  Options::Members members = Options::Members::Records;
  bin::See see = bin::See::Auto;  // whether hidden draws are left out of the front passes
};

double at(std::vector<uint64_t> v, double q) {
  std::ranges::sort(v);
  return v.empty() ? -1 : double(v[size_t(q * double(v.size() - 1) + .5)]) / 1000;
}

// What the tiles of each list hold, and how much of it one affine change of what lies below could stand for: a run is
// entries after one another that cover the tile, each a colour, a gradient or a blurred picture laid by a blend that is
// linear in what is below it, or a group of such entries alone, without a mask.
void what_tiles_hold(const std::string& name, test::Size size, const TileLists& l, const CpuStep& step, const StreamBytes& n) {
  const auto view = step.view();
  const auto draws = step.paints();
  std::vector<uint32_t> list(n.tiles / 4), w(n.words / 4), p(n.paints / 4);
  write_streams(l, step, std::as_writable_bytes(std::span(list)), std::as_writable_bytes(std::span(w)), std::as_writable_bytes(std::span(p)));
  for (const auto& [which, of] : {std::pair{"edged", &l.edged}, {"few", &l.few}, {"many", &l.many}, {"drawn", &l.drawn}}) {
    if (!of->count) continue;
    std::map<std::string, double> kinds;
    double runs = 0, in_runs = 0, others = 0, marks = 0, complex = 0, one = 0;
    for (uint32_t i = 0; i < of->count; ++i) {
      const uint32_t* r = view.words.data() + list[of->first + 2 * i + 1];
      const uint32_t* e = r + (r[1] & 1 ? 10 : 2);
      if (r[1] & 1) for (int k = 0; k < 8; ++k) complex += std::popcount(r[2 + k]);
      struct Level {
        bool all = true, mask = false;  // all of it so far is of runs
        double own = 0, runs = 0, others = 0;
        bool open = false;
      };
      std::vector<Level> at(1);
      const auto smooth = [&](Level& a, double much) { a.runs += !a.open, a.open = true, a.own += much; };
      const auto rough = [&](Level& a) { a.open = false, a.all = false, a.others += 1; };
      for (uint32_t j = 0; j < r[0]; ++j) {
        if (e[j] >> 30 == 3) {
          ++marks;
          const uint32_t kind = (e[j] >> 28) & 3;
          if (kind != 2) {
            at.push_back({}), at.back().mask = kind == 1;
            continue;
          }
          Level done = at.back();
          at.pop_back();
          if (done.mask) {
            const Level in = at.back();
            at.pop_back();
            done.all = done.all && in.all, done.own += in.own, done.runs += in.runs, done.others += in.others;
          }
          const bool linear = BLEND_LINEAR(draws.groups->ends[e[j] & 0xfffffffu].blend) || draws.groups->ends[e[j] & 0xfffffffu].blend == BLEND_PLUS;
          if (done.all && linear) smooth(at.back(), done.own + 1);
          else rough(at.back()), at.back().own += done.own, at.back().runs += done.runs, at.back().others += done.others;
          continue;
        }
        const Paint& d = draws[e[j] & 0x3fffffffu];
        const bool edge = e[j] >> 31, linear = BLEND_LINEAR(d.blend()) || d.blend() == BLEND_PLUS;
        const bool even = d.kind() == PAINT_SOLID || (!PAINT_DRAWN(d.what) && (d.kind() == PAINT_LINEAR || d.kind() == PAINT_RADIAL || (d.kind() == PAINT_PICTURE && !(d.what & PICTURE_OWN))));
        ++kinds[std::to_string(d.kind()) + (d.what & PAINT_RARE ? "r" : "") + (d.what & PAINT_BENT ? "n" : "") + (d.what & PAINT_EDGE ? "s" : "") + (d.what & PAINT_PLACED ? "p" : "") +
                (linear ? "" : "b" + std::to_string(d.blend())) + (edge ? "|" : "")];
        if (edge || !linear || !even) rough(at.back());
        else smooth(at.back(), 1);
      }
      runs += at[0].runs, in_runs += at[0].own, others += at[0].others, one += at[0].runs == 1 && !at[0].others;
    }
    const double t = of->count;
    std::printf("{\"file\": \"%s\", \"height\": %u, \"list\": \"%s\", \"tiles\": %.0f, \"complex_pixels\": %.1f, \"marks\": %.2f, \"runs\": %.2f, \"in_runs\": %.2f, \"others\": %.2f, \"one_run\": %.0f, \"kinds\": {",
                name.c_str(), size.height, which, t, complex / t, marks / t, runs / t, in_runs / t, others / t, one);
    const char* sep = "";
    for (const auto& [k, v] : kinds) std::printf("%s\"%s\": %.2f", sep, k.c_str(), v / t), sep = ", ";
    std::printf("}}\n");
  }
}

std::vector<std::pair<const char*, parts::Timed>> prices(const bin::Upload& u) {
  using namespace parts;
  std::vector<std::pair<const char*, Timed>> out;
  for (const auto& [kernel, name] : {std::pair{BinDraws, "draws"}, {BinPrep, "bases"}, {BinCurves, "chords"}, {BinCount, "count"}, {BinRows, "rows"}, {BinScan, "offsets"}, {BinPlace, "place"},
                                     {Records, "records"}, {FineOne, "tiles"}, {FineBatch, "batches"}, {FineAny, "any"}, {FlatIds, "flat_ids"}, {FoldTiles, "fold"}, {FoldDeep, "fold_deep"}, {FoldAny, "fold_any"}, {CoverDraws, "cover"},
                                     {CoverPixels, "pixels"}, {CoverDeep, "cover_deep"}, {LayTiles, "lay"}, {Edged, "levels"}})
    if (u.folds || kernel < kKernels) out.push_back({name, timed(kernel, u)});
  return out;
}

}  // namespace

int main(int argc, char** argv) try {
  if (argc < 3) throw std::invalid_argument("usage: LAPS PACKAGES [CAPTURE...]");
  const int laps = std::stoi(argv[1]);
  std::string why;
  const auto device = palladion::gpu::testkit::open(palladion::gpu::testkit::options(), &why);
  if (!device) throw std::runtime_error("no device: " + why);
  if (!device->facts().timestamps) throw std::runtime_error("the device has no timestamps");
  const auto validation = device->validationState();
  std::printf("{\"validation\": %s}\n", validation.api || validation.shader ? "true" : "false");

  palladion::render::view3d::TestStore resident(*device);
  palladion::render::loop::ResidentStore* const store = std::getenv("PLD_N5_UPLOAD") ? nullptr : &resident;
  std::vector<Arm> arms{{"records"}, {"front", Options::Members::Both, bin::See::Never}, {"seen", Options::Members::Both, bin::See::Always}};
  if (const char* arm=std::getenv("PLD_N5_ARM")) {
    std::erase_if(arms,[&](const Arm& a){return std::string_view(a.name)!=arm;});
    if (arms.empty()) throw std::invalid_argument("unknown PLD_N5_ARM");
  }
  struct Warm {
    std::shared_ptr<const graph::RegistrySnapshot> reg;
    std::shared_ptr<const graph::Pipelines> pipelines;
  };
  std::vector<Warm> warm;
  for (const Arm& a : arms) {
    Options o;
    o.members = a.members, o.front_from = 0, o.steps_everywhere = true, o.exact = std::getenv("PLD_N5_EXACT") != nullptr;
    if (const char* parts = std::getenv("PLD_N5_PARTS")) o.front_parts = uint32_t(std::stoul(parts));
    auto reg = test::registry(o);
    auto pipelines = graph::Pipelines::warm(*reg, *device, nullptr, &why);
    if (!pipelines) throw std::runtime_error(why);
    warm.push_back({std::move(reg), std::move(pipelines)});
  }

  const auto measure = [&](const std::string& name, const test::Frame& frame, test::Size size,
                           const palladion::render::regions::ResourceFn& resources) {
    std::optional<palladion::render::coverage2d::testing::WireFrame> alternate;
    if (auto at=name.find(":alternate=");at!=std::string::npos)
      alternate=palladion::render::coverage2d::testing::read_wire(name.substr(at+11));
    const bool repeat=name.find(":repeat")!=std::string::npos;
    const bool products=name.find(":inline")==std::string::npos;
    // Two setups an arm: the node in one bracket, and each pass in its own.
    std::vector<std::array<std::unique_ptr<test::NodeFrame>, 2>> frames;
    std::vector<std::map<std::string, std::vector<uint64_t>>> times(arms.size());
    for (int turn=0;turn<=(alternate ? 1 : 0);++turn) for (size_t i = 0; i < arms.size(); ++i) {
      auto& pair = frames.emplace_back();
      bin::see_as = arms[i].see;
      for (int each = 0; each < 2; ++each) {
        pair[size_t(each)] = std::make_unique<test::NodeFrame>(
            *device, warm[i].reg, turn ? alternate->frame : frame, turn ? alternate->resources() : resources, size, 1,
            test::Tuning{{"timed", 1}}, nullptr, warm[i].pipelines, std::getenv("PLD_N5_IDS") != nullptr, LightSteps::Cpu, store, nullptr, false, false, products);
        auto& made=*pair[size_t(each)];
        made.ic.time_each_pass = each == 1;
        if (!each && made.data->fields()) {
          // Independent field products have no barriers between them. A
          // timestamp at each product would serialize the very work being timed.
          made.ic.empty_bracket=true;
          made.ic.bracket_only=[](const graph::Work& w){return w.implementation!="coverage2d.gather";};
        }
        if (repeat) made.share_fields();
      }
    }
    for (int lap = alternate ? -2 : -1; lap < laps; ++lap)
      for (size_t k = 0; k < arms.size(); ++k) {
        const size_t i = lap % 2 ? arms.size() - 1 - k : k;
        bin::see_as = arms[i].see;
        for (int each = 0; each < 2; ++each) {
          std::string error;
          const auto p = test::run(*frames[i+(alternate && lap%2 ? arms.size() : 0)][size_t(each)], error);
          if (!error.empty()) throw std::runtime_error(name + ", " + arms[i].name + ": " + error);
          if (lap < 0) continue;
          std::map<std::string,uint64_t> lap_times;
          int field=0;
          for (const auto& [label, ns] : p.times) {
            if (label.find("capture") != std::string::npos || label=="empty") continue;
            if (label=="coverage2d.field_group") lap_times[label]+=ns;
            const auto from = label.find("coverage2d.");
            const auto key=each ? label.substr(from == std::string::npos ? 0 : from) : "node";
            if (key=="coverage2d.gather") lap_times[key+"."+std::to_string(field++)]=ns;
            if (key=="coverage2d.gather" || key=="node") lap_times[key]+=ns;
            else times[i][key].push_back(ns);
          }
          for(const auto& [label,ns]:lap_times) times[i][label].push_back(ns);
        }
      }
    // What a frame costs the host before anything is recorded: the least of
    // a few, with a stream's stores kept as in a render.
    for (const bin::See see : {bin::See::Never, bin::See::Always}) {
      bin::see_as = see;
      const char* const how = see == bin::See::Never ? "front" : "seen";
      const auto& f = *frames[0][0];
      const auto outlines = std::make_shared<OutlineStore>();
      const auto paths = std::make_shared<bin::PathStore>();
      const auto soft = std::make_shared<SoftStore>();
      double least = 1e30, named = 1e30;
      PictureHistory history;
      for (int k = 0; k < 8; ++k) {
        std::optional<KeepPictures> keep;
        if (store) keep.emplace(*store, history, int(size.width), int(size.height), resources);
        const auto start = std::chrono::steady_clock::now();
        const auto data = FrameData::make(frame, outlines, nullptr, paths, {}, soft, keep ? &*keep : nullptr);
        named = std::min(named, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count());
        const auto begin = std::chrono::steady_clock::now();
        const auto* front = data->front(frame->overlay[0]->hash, regions::FrameContext(frame, f.settings, resources));
        least = std::min(least, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - begin).count());
        if (k) continue;
        const auto& u = front->upload;
        std::printf("{\"file\": \"%s\", \"height\": %u, \"arm\": \"%s\", \"front_refusal\": \"%s\", \"draws\": %zu, \"paths\": %zu, "
                    "\"path_bytes\": %llu, \"work_bytes\": %llu, \"verbs\": %u, \"chords\": %u, \"tile_segments\": %u, \"path_tiles\": %u, \"incidences\": %u, \"edged\": %llu, \"edge_pixels\": %llu, \"held\": %u, \"covers\": %u, \"pixels\": %u, \"step_words\": %u, \"steps_weight\": %llu, \"max_steps_weight\": %llu, \"path_words\": %u, \"max_chords\": %u, \"max_incidences\": %u, \"max_width\": %u, \"deep_tiles\": %u, \"room_words\": %u, \"rank_pairs\": %u, \"entries\": %u, \"table_bytes\": %zu, \"first_us\": %.0f}\n",
                    name.c_str(), size.height, how, u.refusal.c_str(), u.draws.size(), u.paths.size(), 4ull * u.path_words,
                    4ull * u.bounds.work_words, u.bounds.verbs, u.bounds.chords, u.bounds.max_tile_segments, u.bounds.path_tiles, u.bounds.incidences, (unsigned long long)u.bounds.edged, (unsigned long long)u.bounds.edge_pixels, u.bounds.held, u.bounds.covers, u.bounds.pixels, u.bounds.step_words, (unsigned long long)u.bounds.steps_weight, (unsigned long long)u.bounds.max_steps_weight, u.path_words, u.bounds.max_chords, u.bounds.max_incidences, u.bounds.max_width, u.bounds.deep_tiles, u.bounds.room_words, u.bounds.rank_pairs, u.bounds.max_entries, 4 * u.table_words(), least);
        std::printf("{\"file\": \"%s\", \"height\": %u, \"arm\": \"%s\", \"priced\": {", name.c_str(), size.height, how);
        for (const auto& [pass, t] : prices(u))
          std::printf("%s\"%s\": [%u, %.1f]", pass == std::string_view("draws") ? "" : ", ", pass, t.parts, double(t.ns) / 1000);
        std::printf("}}\n");
      }
      std::printf("{\"file\": \"%s\", \"height\": %u, \"arm\": \"%s\", \"front_host_us\": %.0f, \"describe_us\": %.0f}\n", name.c_str(), size.height, how, least, named);
    }
    const StepData* s = frames[0][0]->data->build(frame->overlay[0]->hash,*frames[0][0]->context);
    if (!s || !s->error.empty()) throw std::runtime_error(s ? s->error : "missing step for host counts");
    const TileLists& l = s->lists;
    const StreamBytes n = stream_bytes(l, *s->drawn);
    std::printf("{\"file\": \"%s\", \"width\": %u, \"height\": %u, \"empty\": %u, \"flat\": %u, \"edged\": %u, \"few\": %u, \"many\": %u, \"drawn\": %u, \"lit\": %u, \"brush\": %u, \"creased\": %u, \"complex\": %u, "
                "\"entries\": %llu, \"deepest\": %u, \"payload\": %llu, \"batches\": %llu, \"batch_entries\": %llu, "
                "\"masks\": %llu, \"stream_bytes\": %zu}\n",
                name.c_str(), size.width, size.height, l.empty.count, l.flat.count, l.edged.count, l.few.count, l.many.count, l.drawn.count, l.lit.count, l.brush.count, l.creased.count, l.complex.count,
                (unsigned long long)l.edged_work.entries, l.edged_work.worst.entries, (unsigned long long)l.edged_work.payload,
                (unsigned long long)l.complex_work.batches, (unsigned long long)l.complex_work.batch_entries,
                (unsigned long long)l.complex_work.payload, n.tiles + n.words + n.paints);
    {
      // How deep the tiles that are drawn lie, by what their entries are painted with: wholly covered tiles, then edged.
      const auto view = s->drawn->view();
      const auto draws = s->drawn->paints();
      std::array<double, 8> deep{};
      std::array<double, 5> rare{};  // tiles with one of: a rare blend, then a rare gradient, picture, image; any
      double tiles = 0, ends = 0;
      const std::vector<uint32_t> list = [&] {
        std::vector<uint32_t> t(n.tiles / 4), w(n.words / 4), p(n.paints / 4);
        write_streams(l, *s->drawn, std::as_writable_bytes(std::span(t)), std::as_writable_bytes(std::span(w)), std::as_writable_bytes(std::span(p)));
        return t;
      }();
      for (const TileList* of : {&l.edged, &l.few, &l.many, &l.drawn, &l.lit, &l.brush, &l.creased})
        for (uint32_t i = 0; i < of->count; ++i) {
          const uint32_t* r = view.words.data() + list[of->first + 2 * i + 1];
          const uint32_t* e = r + (r[1] & 1 ? 10 : 2);
          ++tiles;
          std::array<bool, 5> seen{};
          for (uint32_t j = 0; j < r[0]; ++j)
            if (e[j] >> 30 == 3) seen[0] = seen[0] || (((e[j] >> 28) & 3) == 2 && draws.groups->ends[e[j] & 0xfffffffu].blend > BLEND_MULTIPLY);
            else {
              const Paint& p = draws[e[j] & 0x3fffffffu];
              seen[0] = seen[0] || p.blend() > BLEND_MULTIPLY;
              if (p.what & PAINT_RARE) seen[p.kind() == PAINT_IMAGE ? 3 : p.kind() == PAINT_PICTURE ? 2 : 1] = true;
            }
          for (size_t k = 0; k < 4; ++k) rare[k] += seen[k], seen[4] = seen[4] || seen[k];
          rare[4] += seen[4];
          for (uint32_t j = 0; j < r[0]; ++j) {
            if (e[j] >> 30 == 3) ++ends;
            else ++deep[std::min(draws[e[j] & 0x3fffffffu].kind(), PAINT_PICTURE) + (e[j] >> 31 ? 4 : 0)];
          }
        }
      std::printf("{\"file\": \"%s\", \"height\": %u, \"drawn_tiles\": %.0f, \"level_marks\": %.2f, \"whole\": {\"solid\": %.2f, \"linear\": %.2f, \"radial\": %.2f, "
                  "\"picture\": %.2f}, \"edged\": {\"solid\": %.2f, \"linear\": %.2f, \"radial\": %.2f, \"picture\": %.2f}, "
                  "\"rare_tiles\": {\"any\": %.0f, \"blend\": %.0f, \"gradient\": %.0f, \"picture\": %.0f, \"image\": %.0f}}\n",
                  name.c_str(), size.height, tiles, ends / tiles, deep[0] / tiles, deep[1] / tiles, deep[2] / tiles, deep[3] / tiles, deep[4] / tiles,
                  deep[5] / tiles, deep[6] / tiles, deep[7] / tiles, rare[4], rare[0], rare[1], rare[2], rare[3]);
    }
    what_tiles_hold(name, size, l, *s->drawn, n);
    for (size_t i = 0; i < arms.size(); ++i) {
      std::printf("{\"file\": \"%s\", \"height\": %u, \"arm\": \"%s\"", name.c_str(), size.height, arms[i].name);
      for (const auto& [label, v] : times[i])
        std::printf(", \"%s\": [%.1f, %.1f, %.1f]", label.c_str(), at(v, 0), at(v, .5), at(v, .9));
      std::printf("}\n");
    }
    std::fflush(stdout);
  };
  constexpr test::Size kSizes[]{{1920, 1080}, {3840, 2160}};
  if (std::string_view(argv[2]) != "-") for (const auto& p : palladion::render::coverage2d::testing::kPairs) {
    palladion::render::coverage2d::testing::Video video(argv[2], p.scene);
    for (const auto size : kSizes)
      measure(std::string(p.scene) + "@" + std::to_string(p.frame), video.frame(p.frame), size, video.resources());
  }
  for (int a = 3; a < argc; ++a) {
    const std::string file = argv[a];
    if (file.starts_with("paint:")) {
      for (const auto size : kSizes)
        for (const bool solid : {false, true}) {
          const auto frame = palladion::render::coverage2d::testing::PaintScenes(5).timed(file.substr(6), int(size.width), int(size.height), solid);
          if (!frame) throw std::runtime_error("no such paint: " + file);
          measure(file + (solid ? " solid" : ""), frame, size, [](const palladion::ir::Hash&) { return std::span<const uint8_t>{}; });
        }
      continue;
    }
    if (file.starts_with("stack:")) {  // a small frame of a thousand draws over one another, by its kind; the fifth, of curves
      const int kind = std::stoi(file.substr(6));
      const auto s = kind < 4 ? palladion::render::coverage2d::testing::stacked(kind) : palladion::render::coverage2d::testing::loops();
      measure(file, palladion::render::coverage2d::testing::frame_of(s), {uint32_t(s.width), uint32_t(s.height)}, [](const palladion::ir::Hash&) { return std::span<const uint8_t>{}; });
      continue;
    }
    if (unsigned points = 0, copies = 1; std::sscanf(file.c_str(), "knot:%ux%u", &points, &copies) >= 1) {
      measure(file, test::knots(points, copies, file.ends_with(":held")), kSizes[0], [](const palladion::ir::Hash&) { return std::span<const uint8_t>{}; });
      continue;
    }
    if (test::Heaps h; std::sscanf(file.c_str(), "heap:%ux%ux%ux%f", &h.depth, &h.points, &h.tiles, &h.radius) >= 3) {
      h.held = file.find(":held") != std::string::npos, h.heavy = file.find(":heavy") != std::string::npos;
      measure(file, test::heaps(h), kSizes[0], [](const palladion::ir::Hash&) { return std::span<const uint8_t>{}; });
      continue;
    }
    if (file.starts_with("any:")) {
      const auto end = file.find(':', 4);
      const std::string kind = file.substr(4, end - 4);
      unsigned draws = 0, height = 0;
      std::sscanf(file.c_str() + end, ":%u:%u", &draws, &height);
      const auto is = [&](const char* name) { return kind == name; };
      for (auto size : kSizes) {
        if (height && size.height > 1080) break;
        if (height) size = {height * 16 / 9, height};
        const auto s = palladion::render::coverage2d::testing::PaintScenes(9).scene(file, int(size.width), int(size.height), int(draws), true, false, is("soft"), is("images"),
                                                                                 is("fields"), is("nets"), is("forms"), is("edges"));
        measure(file, s.frame, size, palladion::render::coverage2d::testing::scene_images);
      }
      continue;
    }
    if (file.ends_with(".draws")) {
      for (const auto size : kSizes)
        measure(file.substr(file.rfind('/') + 1), palladion::render::coverage2d::testing::read_draws(file, int(size.width), int(size.height)), size,
                [](const palladion::ir::Hash&) { return std::span<const uint8_t>{}; });
      continue;
    }
    if (const auto end = file.find(".form"); end != std::string::npos) {  // a figure half as large again as at 1080p; or six, three far
      const palladion::render::coverage2d::testing::FormStream in(file.substr(0, end + 5));
      const std::vector<std::array<float, 3>> one{{0, 0, 1}}, six{{-850, 0, .8f}, {0, 0, .8f}, {850, 0, .8f}, {-900, 500, .25f}, {0, 550, .25f}, {900, 500, .25f}};
      for (const auto size : kSizes) measure(file.substr(file.rfind('/') + 1), in.frame(2880, 1620, file.ends_with(":six") ? six : one), size, in.resources());
      continue;
    }
    if (file.ends_with(".blurs")) {
      const auto blurs = palladion::render::coverage2d::testing::read_blurs(file);
      for (const auto size : kSizes)
        measure(file.substr(file.rfind('/') + 1), palladion::render::coverage2d::testing::blurs_frame(blurs, int(size.width), int(size.height)), size,
                [](const palladion::ir::Hash&) { return std::span<const uint8_t>{}; });
      continue;
    }
    if (const auto end = file.find(".pldn@"); end != std::string::npos) {
      const auto from = file.rfind('/') + 1;
      palladion::render::coverage2d::testing::Video video(from ? file.substr(0, from - 1) : ".", file.substr(from, end - from));
      for (const auto size : kSizes) measure(file.substr(from), video.frame(std::stoi(file.substr(end + 6))), size, video.resources());
      continue;
    }
    if (const auto end = file.find(".wire"); end != std::string::npos) {
      const std::string how = file.substr(end + 5);
      const auto has = [&](const char* word) { return how.find(word) != std::string::npos; };
      const auto wire = palladion::render::coverage2d::testing::read_wire(file.substr(0, end + 5));
      auto frame = has(":gradients") || has(":pictures")
                             ? palladion::render::coverage2d::testing::plainer(*wire.frame, has(":gradients"), has(":pictures"))
                         : has(":shaded")                       ? palladion::render::coverage2d::testing::shaded(*wire.frame) : wire.frame;
      if (has(":torn")) frame = palladion::render::coverage2d::testing::torn(*frame);
      for (const auto size : kSizes)
        if ((!has(":1080") && !has(":2160")) || has((":" + std::to_string(size.height)).c_str()))
          measure(file.substr(file.rfind('/', end) + 1), frame, {uint32_t(wire.width(int(size.height))), size.height}, wire.resources());
      continue;
    }
    const corpus::Corpus input(file);
    for (const float scale : {1.f, 2.f}) {
      const auto picture = input.picture(0, scale);
      measure(file.substr(file.rfind('/') + 1), picture.frame, {uint32_t(picture.list.width), uint32_t(picture.list.height)},
              [](const palladion::ir::Hash&) { return std::span<const uint8_t>{}; });
    }
  }
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
