// Kept layers made on the GPU (engine.layer2d, layer.h): each LAYER.wire's parts at two cells a pixel of a frame HEIGHT
// pixels high, as nodes of a graph. Says how far their cells are from the CPU's, what the tiles are, how near the first
// size was, and what the passes take. For times: alone on the machine, with the clocks held and without validation, as
// pld-n5-compose-times.
//
//   pld-n5-layer-make LAPS HEIGHT LAYER.wire...
//
// HEIGHT may be flat:HEIGHT, light:HEIGHT or floor:HEIGHT: then each is drawn as a card that changes (engine.cards2d) in a
// frame so high, as it lies there, as a drawing on a plane seen straight on, or on a floor that goes to the horizon; and
// each pass is said with what it took, and with what it is priced at on apple_tile, all its dispatches together and the longest.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

#include "../src/front_cost.h"
#include "layer_wires.h"
#include "palladion/gpu/testkit.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/render/coverage2d/drawn_cards.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/regions/context.h"

using namespace palladion;
using namespace render::coverage2d;
namespace {
constexpr char kCapture[] = "check.layer.capture", kPicture[] = "check.layer.picture";

// Copies a layer's words to where the host can read them, and a frame's picture that lists such copies and is empty.
void register_check(graph::Registry& r) {
  using namespace graph;
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error(error);
  };
  const ProductType table{Domain::Data, Structure::Records, graph::Coverage::None, {}};
  PortDecl in;
  in.name = "layer", in.domain = Domain::Data, in.structure = Structure::Records;
  ParamDecl bytes;
  bytes.name = "bytes", bytes.type = ParamType::U32;
  NodeKind capture;
  capture.id = kCapture, capture.stage = Stage::Data, capture.inputs = {in}, capture.params = {bytes}, capture.output = fixed(table);
  require(r.add_kind(std::move(capture), &error));
  NodeKind picture;
  in.name = "captures", in.list = true;
  picture.id = kPicture, picture.stage = Stage::Frame, picture.inputs = {in};
  picture.output = fixed(ProductType{Domain::DisplayLinear, Structure::PerPixel, graph::Coverage::None, {}});
  require(r.add_kind(std::move(picture), &error));
  Component words;
  words.name = "words", words.kind = gpu::SlotKind::Bytes, words.record_bytes = 4, words.memory = gpu::Memory::Readback;
  require(r.add_form({"check.layer.words", {words}, ""}, &error));
  words.memory = gpu::Memory::Scratch;
  require(r.add_form({"check.layer.picture", {words}, ""}, &error));
  Implementation c;
  c.kind = c.id = kCapture;
  c.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  c.forms = {"check.layer.words", "", {{kLayerForm}}};
  c.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = "capture", p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(Port::Main), gpu::Access::Write, gpu::kStageCopy}};
    f.passes.push_back(std::move(p));
    return f;
  };
  c.exec.outputs = [](const SizeContext& s) { return std::vector<std::vector<uint64_t>>{{s.nodes.front()->params[0].u}}; };
  c.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  c.exec.record = [](RecordContext& rc) { rc.list.copy(rc.pass, 0, 0, rc.nodes.front()->params[0].u); };
  require(r.add_implementation(c, &error));
  Implementation p = c;
  p.kind = p.id = kPicture;
  p.forms = {"check.layer.picture", "", {{"check.layer.words"}}};
  p.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate q;
    q.name = "picture", q.kind = gpu::PassKind::Fill;
    q.uses = {{SlotRef::output(Port::Main), gpu::Access::Write, gpu::kStageCopy}};
    f.passes.push_back(std::move(q));
    return f;
  };
  p.exec.outputs = {};
  p.exec.record = [](RecordContext& rc) { rc.list.fill(rc.pass, 0, uint64_t(rc.width) * rc.height * 4, 0); };
  require(r.add_implementation(p, &error));
  for (const auto cls : c.classes) require(r.prefer(kCapture, cls, {kCapture}, &error)), require(r.prefer(kPicture, cls, {kPicture}, &error));
  for (const auto cls : c.classes) require(r.prefer(kLayerKind, cls, {kGroup}, &error)), require(r.prefer(kCardsKind, cls, {kGroup}, &error));
}

struct Run {
  std::vector<std::vector<uint32_t>> words;  // by part
  std::map<std::string, uint64_t> ns;        // by pass
  uint64_t all = 0;
  gpu::BumpCounterWords pack;
};

struct World {
  gpu::Device& device;
  std::shared_ptr<const graph::RegistrySnapshot> reg;
  std::shared_ptr<const graph::Pipelines> pipelines;
  std::optional<graph::ResolvedPreset> preset;
  schema::PresetSettingsT settings;

  explicit World(gpu::Device& d) : device(d) {
    graph::Registry r;
    graph::register_graph_tuning(r);
    register_layer2d(r), register_cards2d(r);
    register_check(r);
    reg = r.freeze();
    std::string error;
    pipelines = graph::Pipelines::warm(*reg, device, nullptr, &error);
    if (!pipelines) throw std::runtime_error(error);
    auto p = graph::builtin_preset("preview", *reg);
    if (!p) throw std::runtime_error("no preview preset");
    p->settings->shutter_steps = 1, p->settings->output_width = 16, p->settings->output_height = 16;
    if (!p->tuning) p->tuning = std::make_unique<schema::TuningT>();
    auto t = std::make_unique<schema::TuningEntryT>();
    t->name = "timed", t->value = 1;
    p->tuning->entries.push_back(std::move(t));
    settings = *p->settings;
    preset = graph::resolve_preset(*p, *reg, device.deviceClass(), device.facts(), &error);
    if (!preset) throw std::runtime_error(error);
  }

  Run run(const std::vector<LayerName>& names, std::shared_ptr<const LayerData> data, const CpuResources& resources, bool each, uint64_t demand = 0) {
    std::vector<Product> products;
    for (const LayerName& n : names) {
      const LayerInput* in = data->build(n, resources);
      if (!in || !in->facts->error.empty()) throw std::runtime_error(in ? in->facts->error : "no such layer");
      products.push_back({kLayerKind, layer_params(n), 4ull * (in->facts->place.first() + std::min<uint64_t>(in->facts->most_words, std::max<uint64_t>(in->facts->words, demand)))});
    }
    render::regions::Producers producers;
    producers.layers = data;
    return run(products, producers, resources, each, demand);
  }
  Run run(std::shared_ptr<const DrawnCards> cards, const CpuResources& resources, bool each) {
    std::vector<Product> products;
    for (const auto& m : cards->makers()) products.push_back({kCardsKind, m.params(), std::max<uint64_t>(m.bytes, 16)});
    render::regions::Producers producers;
    producers.drawn = cards;
    return run(products, producers, resources, each, 0);
  }

  struct Product {
    const char* kind;
    graph::Params params;
    uint64_t bytes;
  };
  Run run(const std::vector<Product>& products, const render::regions::Producers& producers, const CpuResources& resources, bool each, uint64_t demand) {
    const auto must = [](bool ok, const std::string& why) {
      if (!ok) throw std::runtime_error(why);
    };
    scene::DescriptionBuilder empty;
    scene::View view;
    view.frame_size = {16, 16};
    view.steps.assign(1, scene::CameraStep{});
    empty.view(view);
    const auto frame = empty.finish();
    const render::regions::FrameContext context(frame, settings, resources, producers);
    graph::GraphBuilder b(*reg);
    std::vector<graph::Input> list;
    for (const Product& p : products) {
      const auto made = p.kind == kCardsKind ? b.add(p.kind, p.params, {std::vector<graph::Input>{}}) : b.add(p.kind, p.params);
      list.push_back(graph::Input::of(b.add(kCapture, {graph::Value::u32(uint32_t(p.bytes))}, {{graph::Input::of(made)}})));
    }
    b.picture(b.add(kPicture, {}, {list}));
    auto built = b.build();
    must(bool(built.graph), built.graph ? "" : built.errors.at(0).to_string());
    const auto canonical = graph::canonical(*built.graph);
    const auto lowered = graph::lower(canonical.shape, *preset, *reg);
    must(bool(lowered.plan), lowered.error);
    graph::LocalResolver resolver(device, device.derivedBudget());
    resolver.policy = [](const graph::ProductRequest&) { return graph::Answer::Keep; };
    graph::InstanceContext ic;
    ic.graph = &*built.graph, ic.canonical = &canonical, ic.plan = lowered.plan.get(), ic.registry = reg, ic.preset = &*preset;
    ic.resolver = &resolver, ic.pipelines = pipelines, ic.device = &device, ic.frame = context.context();
    ic.time_each_pass = each;
    if (demand)
      for (const graph::Node& n : built.graph->nodes())
        for (const char* member : {"coverage2d.layer", "coverage2d.layer.groups"}) ic.demands[{kLayerKind, member, "words", preset->key, n.hash}] = demand;
    const auto in = graph::instantiate(ic);
    must(bool(in.instance), in.error);
    Run out;
    std::string error;
    for (uint32_t ui = 0; ui < in.instance->units.size(); ++ui) {
      const graph::Unit& u = in.instance->units[ui];
      auto a = device.admit(device.frameBudget(), u.reservation);
      must(bool(a.frame), "not admitted: " + a.what);
      must(graph::prepare(*in.instance, ui, *a.frame, ic, &error), error);
      const auto rec = device.record(a.frame, u.graph, u.bindings, u.labels);
      must(rec->state() == gpu::RecordingState::Recording, rec->refusal());
      must(graph::record(*in.instance, ui, *rec, device, ic, &error), error);
      std::vector<uint8_t> taken(u.graph.slots.size(), 0);
      rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
        for (uint32_t s = 0; s < u.graph.slots.size(); ++s) {
          if (taken[s] || u.graph.slots[s].memory != gpu::Memory::Readback) continue;
          const auto got = raw->readback(s);
          if (got.empty()) continue;
          taken[s] = 1;
          const std::string& label = u.labels.slots[s];
          if (label.find("pack found") != std::string::npos && got.size() >= sizeof out.pack) std::memcpy(&out.pack, got.data(), sizeof out.pack);
          if (label.find(kCapture) != std::string::npos) {
            // Captures are listed as the canonical graph numbers them: told apart by size and, where two are equal, order.
            std::vector<uint32_t> w(got.size() / 4);
            std::memcpy(w.data(), got.data(), got.size());
            out.words.push_back(std::move(w));
          }
        }
      });
      gpu::Serial last = 0;
      for (uint32_t s = 0; s < u.graph.segments.size(); ++s) {
        const gpu::SegmentRef seg{rec, s};
        last = device.submit({&seg, 1});
        must(last != 0, "submit refused: " + rec->refusal());
        const auto done = device.wait(last);
        must(done.outcome == gpu::Outcome::Completed, "unit " + std::to_string(ui) + ", segment " + std::to_string(s) + " not completed: " + done.what);
      }
      device.wait(device.mark());
      for (uint32_t q = 0, open = UINT32_MAX; q < u.passes.size(); ++q) {
        if (u.passes[q].kind != graph::PassSite::Kind::Timestamp) continue;
        if (open == UINT32_MAX) {
          open = q;
          continue;
        }
        const auto x = rec->timestamp(open), y = rec->timestamp(q);
        const std::string& label = u.labels.passes[open + 1];
        if (x && y && label.find("capture") == std::string::npos && label.find(kPicture) == std::string::npos) {
          const auto at = label.find("coverage2d.");
          const auto name = label.substr(at == std::string::npos ? 0 : at);
          out.ns[name.substr(0, name.find_first_of(" #["))] += *y - *x, out.all += *y - *x;
        }
        open = UINT32_MAX;
      }
      a.frame->release();
    }
    return out;
  }
};

struct Off {
  double sum = 0, most = 0;
  uint64_t n = 0;
};
// A made part against the CPU's cells: every cell that its tiles say something of, borders too. Of 255.
void compare(const std::vector<uint32_t>& words, const LayerPlace& at, const Cells& cells, Off& off, std::array<uint64_t, 5>& kinds, uint64_t& used, uint64_t& opaque) {
  int shown = 0;
  std::fprintf(stderr, "%u x %u tiles at %d %d, %u x %u drawn\n", at.across, at.down, at.x, at.y, at.drawn_across, at.drawn_down);
  for (uint32_t t = 0; t < at.tiles(); ++t) {
    const uint32_t w = words.at(t), kind = w & 7, *v = words.data() + (w >> 4);
    if (kind > LAYER_PAIRS || (kind && (w >> 4) < at.first())) throw std::runtime_error("a tile's word says nothing known");
    ++kinds.at(kind), opaque += (w & LAYER_OPAQUE) != 0;
    if (kind == LAYER_PAIRS && (w >> 4) + LAYER_PAIRS_WORDS > words.size()) throw std::runtime_error("a tile past the layer's end");
    const uint32_t takes = layer_tile_words(w, v);
    if ((w >> 4) + takes > words.size()) throw std::runtime_error("a tile past the layer's end");
    used += takes;
    if (shown && t % 997) continue;  // enough is said of it
    const auto wide = [](const uint32_t* p, int i) { return float(p[i / 2] >> (16 * (i & 1)) & 0xffff); };
    for (int y = -LAYER_BORDER; y < LAYER_TILE + LAYER_BORDER; ++y)
      for (int x = -LAYER_BORDER; x < LAYER_TILE + LAYER_BORDER; ++x) {
        const int cx = int((t % at.across + at.skip_x) * LAYER_TILE) + x, cy = int((t / at.across + at.skip_y) * LAYER_TILE) + y;
        const bool in = cx >= 0 && cy >= 0 && cx < int(cells.width) && cy < int(cells.height);
        for (int i = 0; i < 4; ++i) {
          float got = 0;
          if (kind == LAYER_ONE) got = wide(v, i);
          else if (kind == LAYER_EIGHTH) {
            const auto of = [](float x) { return std::array{.5f * (x - 1) * (x - 2), x * (2 - x), .5f * x * (x - 1)}; };
            const auto wx = of(float(x) / 8), wy = of(float(y) / 8);
            for (size_t b = 0; b < 3; ++b) for (size_t a = 0; a < 3; ++a) got += wx[a] * wy[b] * wide(v + 2 * (3 * b + a), i);
          } else if (kind >= LAYER_FULL)
            got = wide(v, i) + wide(v + 2, i) * float(layer_cell(w, v, uint32_t(x + LAYER_BORDER), uint32_t(y + LAYER_BORDER)) >> (8 * i) & 255) / 255;
          const double d = std::fabs(got - (in ? float(cells.at(uint32_t(cx), uint32_t(cy), uint32_t(i))) : 0.f)) / 257;
          if (d > 8 && ++shown < 12) std::fprintf(stderr, "tile %u (%u, %u) kind %u cell %d %d channel %d: %.1f for %.1f\n", t, t % at.across, t / at.across, w & 15, x, y, i, double(got) / 257, in ? double(cells.at(uint32_t(cx), uint32_t(cy), uint32_t(i))) / 257 : 0.);
          off.sum += d, off.most = std::max(off.most, d), ++off.n;
        }
      }
  }
}
}  // namespace

// A drawing as a card in a frame W x H, `rest` pixels a unit.
static std::optional<DrawnCard> card_of(const std::string& how, const std::shared_ptr<const scene::PictureContent>& content, double rest, int W, int H, const CpuResources& resources) {
  if (how == "flat") {
    DrawnCard c;
    c.content = content, c.to = {rest, 0, 0, -rest, .5 * W, .5 * H};
    const auto box = content_box(*content, resources);
    if (box) c.place = drawn_place(*box, c.to, W, H);
    return c;
  }
  const double units = H / rest, far = how == "floor" ? 20 : 0;
  PlaneMap m;
  m.w = {0, far / units, 1 + .5 * far};  // 1 at the frame's lower edge
  m.x = {rest, .5 * W * m.w[1], .5 * W * m.w[2]};
  if (far > 0) m.y = {0, .3 * H * m.w[1], .3 * H * m.w[2] + .7 * H}, m.keep = {{0, m.w[1], m.w[2] - .1}};
  else m.y = {0, -rest, .5 * H};
  return plane_card(*content, m, W, H, resources);
}
static void draw_cards(World& world, const std::string& how, int H, int laps, std::span<const render::coverage2d::testing::Layer> layers) {
  using namespace parts;
  constexpr std::pair<const char*, Kernel> kPasses[] = {{"draws", BinDraws}, {"bases", BinPrep}, {"chords", BinCurves}, {"count", BinCount}, {"rows", BinRows}, {"offsets", BinScan}, {"place", BinPlace},
                                                        {"records", Records}, {"tiles", FineOne}, {"batches", FineBatch}, {"any", FineAny}, {"fold", FoldTiles}, {"fold_deep", FoldDeep}, {"cover", CoverDraws},
                                                        {"pixels", CoverPixels}, {"cover_deep", CoverDeep}, {"lay", LayTiles}, {"levels", Edged}, {"pack", PackLayer}};
  for (const auto& l : layers) {
    const double units = double(l.wire.frame->view->frame_size[1]);
    const auto content = scene::make_picture_content(l.draws, l.groups);
    const auto resources = l.wire.resources();
    const auto card = card_of(how, content, H / units, l.wire.width(H), H, resources);
    if (!card || !card->place.across) continue;
    DrawnCards::Input in = DrawnCards::lay(*card, resources);
    std::printf("{\"card\": \"%s\", \"how\": \"%s\", \"height\": %d, \"tiles\": %u, \"strips\": %zu, \"segments\": %u, \"entries\": %u, \"incidences\": %u, \"refusal\": \"%s\"", l.name.c_str(), how.c_str(), H, card->place.tiles(), card->rows.size(), in.upload.bounds.max_tile_segments, in.upload.bounds.max_entries, in.upload.bounds.incidences, in.upload.refusal.c_str());
    if (in.upload) {
      std::vector<const bin::Upload*> all{&in.upload};
      const DrawnCards of({*card}, {std::move(in)});
      all = {&of.laid()[0].upload};
      for (const auto& row : of.laid()[0].rows)
        if (row.constants[C_TX]) all.push_back(&row);
      std::map<std::string, uint64_t> least;
      for (int lap = 0; lap < std::max(1, laps); ++lap)
        for (const auto& [pass, ns] : world.run(std::shared_ptr<const DrawnCards>(&of, [](const DrawnCards*) {}), resources, true).ns) {
          const auto [at, fresh] = least.try_emplace(pass, ns);
          at->second = std::min(at->second, ns);
        }
      for (const auto& [pass, ns] : least) {
        uint64_t priced = 0, longest = 0;
        for (const auto& [name, kernel] : kPasses)
          if (pass == "coverage2d." + std::string(name))
            for (const bin::Upload* u : all) {
              const Timed t = timed(kernel, *u);
              priced += t.parts * t.ns, longest = std::max(longest, t.ns);
            }
        std::printf(", \"%s\": [%.0f, %.0f, %.0f]", pass.c_str(), double(ns) / 1000, double(priced) / 1000, double(longest) / 1000);
      }
    }
    std::printf("}\n");
    std::fflush(stdout);
  }
}

int main(int argc, char** argv) try {
  if (argc < 4) throw std::invalid_argument("LAPS HEIGHT LAYER.wire...");
  std::string how = argv[2];
  const size_t colon = how.find(':');
  const int laps = std::stoi(argv[1]), H = std::stoi(how.substr(colon == std::string::npos ? 0 : colon + 1));
  how.resize(colon == std::string::npos ? 0 : colon);
  std::string why;
  const auto device = gpu::testkit::open(gpu::testkit::options(), &why);
  if (!device) throw std::runtime_error("no device: " + why);
  World world(*device);
  std::vector<render::coverage2d::testing::Layer> layers;
  for (int a = 3; a < argc; ++a) layers.push_back(render::coverage2d::testing::read_layer(argv[a]));
  if (!how.empty()) return draw_cards(world, how, H, laps, layers), 0;
  std::map<std::string, double> passes;
  double sum = 0, bytes = 0, room = 0;
  std::printf("%-14s parts   tiles  empty    one  eighth   full opaque   MB  room  again | off by, of 255: mean most | ms, host ms\n", "");
  for (const auto& l : layers) {
    const double rest = H / double(l.wire.frame->view->frame_size[1]);
    const auto content = scene::make_picture_content(l.draws, l.groups);
    const auto resources = l.wire.resources();
    const auto box = content_box(*content, resources);
    if (!box) continue;
    const std::array<float, 2> cells{layer_cells(rest, 1), layer_cells(rest, 1)};
    std::vector<LayerName> names;
    for (const auto& [x, y] : layer_parts(*box, cells)) names.push_back({content->hash, cells, x, y});
    Off off;
    std::array<uint64_t, 5> kinds{};
    int again = 0;
    uint64_t used = 0, opaque = 0, tiles = 0, given = 0;
    double ms = 0, host = 0;
    SoftStore store;
    for (const LayerName& name : names) {
      const auto begin = std::chrono::steady_clock::now();
      const auto data = LayerData::make({content});
      const LayerInput* in = data->build(name, resources);
      host += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
      if (!in->facts->error.empty()) throw std::runtime_error(l.name + ": " + in->facts->error);
      double least = 1e30;
      uint64_t demand = 0;
      for (int lap = 0; lap < std::max(1, laps); ++lap) {
        const Run r = world.run({name}, data, resources, false, demand);
        if (r.pack.overflowed(gpu::BumpForm::Unguarded)) {
          if (demand) throw std::runtime_error("a layer that did not fit the size it asked for");
          demand = r.pack.demand(gpu::BumpForm::Unguarded), ++again;
          --lap;
          continue;
        }
        least = std::min(least, double(r.all) * 1e-6);
        if (lap) continue;
        const auto expected = draw_cells(layer_job(content, cells, in->facts->place), resources, store);
        compare(r.words.at(0), in->facts->place, expected, off, kinds, used, opaque);
        for (const auto& [pass, ns] : world.run({name}, data, resources, true, demand).ns) passes[pass] += double(ns) * 1e-6;
      }
      ms += least, tiles += in->facts->place.tiles(), given += std::min<uint64_t>(in->facts->most_words, std::max<uint64_t>(in->facts->words, demand));
    }
    std::printf("%-14s %5zu %7llu %6llu %6llu %7llu %6llu %6llu %5.1f %5.2f %5d | %7.4f %6.3f | %6.2f %6.1f\n", l.name.c_str(), names.size(), (unsigned long long)tiles,
                (unsigned long long)kinds[0], (unsigned long long)kinds[1], (unsigned long long)kinds[2], (unsigned long long)(kinds[3] + kinds[4]), (unsigned long long)opaque,
                4e-6 * double(used + tiles), double(given) / double(std::max<uint64_t>(used, 1)), again, off.sum / double(off.n), off.most, ms, host);
    std::fflush(stdout);
    sum += ms, bytes += 4e-6 * double(used + tiles), room += 4e-6 * double(given + tiles);
  }
  std::printf("all: %.2f ms, %.1f MB in %.1f\n", sum, bytes, room);
  for (const auto& [pass, ms] : passes) std::printf("  %-28s %.3f ms\n", pass.c_str(), ms);
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
