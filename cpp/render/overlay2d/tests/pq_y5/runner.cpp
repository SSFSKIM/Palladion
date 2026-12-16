#include "runner.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/overlay2d/node.h"
#include "palladion/render/regions/composite.h"
#include "palladion/scene/encoder.h"
#include "palladion/shaders/pld_pq_y5_shader.h"

namespace palladion::pq {
namespace {
using namespace graph;
namespace ov = render::overlay2d;

constexpr char kBase[] = "pq.dense", kStrip[] = "pq.strip", kRead[] = "pq.read", kGather[] = "pq.gather";
constexpr char kStripForm[] = "pq.strip.v1", kCapture[] = "pq.capture.v1";

struct Source {
  ov::Section section;
  ir::Hash key;
  explicit Source(const StripBuffer& b) {
    // Mirrors private frame_data.cpp:finish. Hash only scene-independent
    // content; no address, ordinal of execution, or relation to history.
    section.strips = b;
    auto& u = section.uniforms;
    u.tiles_x = b.tiles_x;
    u.wide_w = b.wide_w;
    u.width = b.width;
    u.height = b.height;
    scene::Encoder h("pq.y5.source.v1");
    h.u32(u.tiles_x).u32(u.wide_w).u32(u.width).u32(u.height).u32(b.sample_bits);
    auto append = [&](const std::vector<unsigned>& v) {
      h.count(v).raw(v.data(), v.size()*4);
      auto off = section.words;
      section.words += v.size();
      require(section.words <= UINT32_MAX, "section exceeds 32-bit addressing");
      return uint32_t(off);
    };
    u.tile_base = append(b.tiles);
    u.cmd_base = append(b.commands);
    u.data_base = append(b.data);
    u.simple_base = append(b.simple);
    u.simple_n = b.simple.size();
    u.complex_base = append(b.complex);
    u.complex_n = b.complex.size();
    u.sample_bits = b.sample_bits;
    section.paints = b.paints.size();
    section.work = ov::work_of(b);
    key = h.count(b.paints).raw(b.paints.data(), b.paints.size()*sizeof(Paint)).done();
  }
};

struct Request {
  const Source& dense;
  const Source* strip;
  const Rank* rank;
  const ov::Section& section(bool sparse) const { return (sparse ? *strip : dense).section; }
};
const Request& request(const void* p) { return *static_cast<const Request*>(p); }

struct Gather {
  uint64_t dense, strip, directory, result;
  uint32_t width, height, tiles_x, n;
};
using layout = kernels::push::gather::gY;
static_assert(sizeof(Gather) == layout::size && offsetof(Gather, tiles_x) == layout::offset::tilesX &&
              offsetof(Gather, result) == layout::offset::result);

void install(Registry& r, const NodeKind& kind, Implementation impl) {
  std::string error;
  require(r.add_kind(kind, &error), error);
  impl.kind = impl.id = kind.id;
  impl.group.clear();
  require(r.add_implementation(impl, &error), error);
  for (auto cls : impl.classes) require(r.prefer(kind.id, cls, {impl.id}, &error), error);
}

// Keep the existing resolve's fragment, modules, costs, cuts and pipelines.
// Only the source of the prepared Section and the extent of the strip
// differ. No production pass accepts an undersized overlay.
void producer(Registry& r, bool sparse) {
  NodeKind kind;
  kind.id = sparse ? kStrip : kBase;
  kind.stage = Stage::Layer;
  kind.params = {{"section", ParamType::Hash, 1, {}, false}};
  kind.output = fixed({Domain::SrgbEncoded, Structure::PerPixel, Coverage::Overlay, {0, {}, 0}});
  kind.reuse = sparse ? Reuse::Frame : Reuse::Shared;
  auto i = *r.implementation(ov::kKind, ov::kImplementation);
  i.forms = {sparse ? kStripForm : render::regions::kOverlay, "", {}};
  i.exec.outputs = [sparse](const SizeContext& c) {
    auto& u = request(c.frame).section(sparse).uniforms;
    return std::vector<std::vector<uint64_t>>{{uint64_t(u.width)*u.height*16}};
  };
  i.exec.sizes = [sparse](const SizeContext& c) {
    const auto& sec = request(c.frame).section(sparse);
    Sizes sizes;
    sizes.slots = {std::max<uint64_t>(4, sec.words*4), std::max<uint64_t>(1, sec.paints)*sizeof(Paint)};
    sizes.counts = ov::counts(sec.work);
    if (c.slot_bytes_limit && std::max({sizes.slots[0], sizes.slots[1],
         uint64_t(sec.uniforms.width)*sec.uniforms.height*16}) > c.slot_bytes_limit)
      sizes.error = "test expects an unsplit section";
    return sizes;
  };
  i.exec.cpu = [sparse](const CpuContext& c) {
    auto words = reinterpret_cast<uint32_t*>(c.stream[0].data());
    auto paints = reinterpret_cast<Paint*>(c.stream[1].data());
    ov::pack(request(c.frame).section(sparse), {words, c.stream[0].size()/4},
             {paints, c.stream[1].size()/sizeof(Paint)});
  };
  i.exec.record = [sparse](RecordContext& c) {
    auto& sec = request(c.frame).section(sparse);
    auto* e = c.open();
    if (!e) return;
    ov::ResolvePush p{};
    p.u = sec.uniforms;
    p.words = e->address(c.uses[0].at(0));
    p.paints = e->address(c.uses[1].at(0));
    p.overlay = e->address(c.uses[2].at(0));
    for (auto range : ov::chunk_ranges(sec.work, c.chunk.begin, c.chunk.end)) {
      auto q = p;
      if (range.complex) {
        q.u.complex_base += range.first;
        q.u.complex_n = range.count;
      } else {
        q.u.simple_base += range.first;
        q.u.simple_n = range.count;
      }
      auto g = ov::grid(range.count, sec.work.tiles_per_group);
      e->dispatch(c.pipelines[range.complex ? 1 : 0], &q, sizeof q, g.x, g.y);
    }
    e->end();
  };
  install(r, kind, std::move(i));
}

// As in capture.h, the picture root is a diagnostic readback, not a
// new colour conversion. The dense control is a direct copy, not a
// second invocation of the gather shader.
void consumer(Registry& r, bool sparse) {
  using enum gpu::Access;
  NodeKind kind;
  kind.id = sparse ? kGather : kRead;
  kind.stage = Stage::Frame;
  kind.conversion = Conversion::Composite;
  kind.output = fixed({Domain::DisplayLinear, Structure::PerPixel, Coverage::None, {}});
  PortDecl port;
  port.name = "base";
  port.domain = Domain::SrgbEncoded;
  port.coverage = Coverage::Overlay;
  kind.inputs.push_back(port);
  Implementation i;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kCapture, "", {{render::regions::kOverlay}}};
  if (sparse) {
    port.name = "strip";
    kind.inputs.push_back(port);
    kind.params = {{"directory", ParamType::Hash, 1, {}, false}};
    i.forms.inputs.push_back({kStripForm});
    auto module = kernels::gather();
    i.exec.modules = {module};
    i.exec.pipelines = {gpu::ComputePipelineDesc{module, "gather_y5", kGather}};
  }
  i.exec.plan = [sparse](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = sparse ? kGather : kRead;
    p.kind = sparse ? gpu::PassKind::Compute : gpu::PassKind::Copy;
    if (sparse) {
      f.cpu = true;
      f.slots.push_back({"rank", gpu::SlotKind::Bytes, gpu::Memory::Stream});
      p.uses = {{SlotRef::input(0), Read, gpu::kStageCompute},
                {SlotRef::input(1), Read, gpu::kStageCompute},
                {SlotRef::own(0), Read, gpu::kStageCompute},
                {SlotRef::output(), Write, gpu::kStageCompute}};
      // Harness estimate only, like the frame fixture's encode.
      p.cost = Cost{6'500'000, 0, {{std::string(kTexels), 200}}};
    } else {
      p.uses = {{SlotRef::input(0), Read, gpu::kStageCopy}, {SlotRef::output(), Write, gpu::kStageCopy}};
    }
    f.passes.push_back(p);
    return f;
  };
  i.exec.sizes = [sparse](const SizeContext& c) {
    Sizes s;
    if (sparse) s.slots = {request(c.frame).rank->blocks.size()*sizeof(Rank::Block)};
    return s;
  };
  if (sparse) i.exec.cpu = [](const CpuContext& c) {
    auto& blocks = request(c.frame).rank->blocks;
    std::memcpy(c.stream[0].data(), blocks.data(), blocks.size()*sizeof(Rank::Block));
  };
  i.exec.record = [sparse](RecordContext& c) {
    if (!sparse) {
      c.list.copy(c.pass, 0, 0, uint64_t(c.width)*c.height*16);
      return;
    }
    auto* e = c.open();
    if (!e) return;
    auto addr = [&](unsigned k) { return e->address(c.uses[k].at(0)); };
    Gather p{addr(0), addr(1), addr(2), addr(3), c.width, c.height, (c.width+63)/64,
             request(c.frame).strip->section.uniforms.height/4};
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width+7)/8, (c.height+7)/8);
    e->end();
  };
  install(r, kind, std::move(i));
}

std::shared_ptr<const RegistrySnapshot> make_registry() {
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  ov::register_overlay2d(r);
  Component y;
  y.name = "records";
  y.kind = gpu::SlotKind::Bytes;
  y.record_bytes = 16;
  std::string error;
  require(r.add_form({kStripForm, {y}, "roundHalf"}, &error), error);
  y.memory = gpu::Memory::Readback;
  require(r.add_form({kCapture, {y}, "exact"}, &error), error);
  for (bool sparse : {false, true}) {
    producer(r, sparse);
    consumer(r, sparse);
  }
  return r.freeze();
}
} // namespace

struct Runner::State {
  gpu::Device& dev;
  std::shared_ptr<const RegistrySnapshot> reg = make_registry();
  std::shared_ptr<const Pipelines> pipelines;
  LocalResolver store;
  std::unique_ptr<Source> pin;

  explicit State(gpu::Device& d) : dev(d), store(d, d.derivedBudget()) {
    std::string why;
    pipelines = Pipelines::warm(*reg, dev, nullptr, &why);
    require(bool(pipelines), why);
  }

  Capture execute(const Request& req, bool oracle, bool interrupt) {
    const auto& b = req.dense.section.strips;
    std::string why;
    auto preset = builtin_preset("preview", *reg);
    require(bool(preset), "preview unavailable");
    preset->settings->shutter_steps = 1;
    preset->settings->output_width = b.width;
    preset->settings->output_height = b.height;
    auto resolved = resolve_preset(*preset, *reg, dev.deviceClass(), dev.facts(), &why);
    require(bool(resolved), why);
    GraphBuilder builder(*reg);
    auto base = builder.add(kBase, {Value::of(req.dense.key)});
    if (req.strip) {
      auto strip = builder.add(kStrip, {Value::of(req.strip->key)});
      auto& blocks = req.rank->blocks;
      auto digest = scene::Encoder("pq.y5.rank.v1").count(blocks).raw(blocks.data(), blocks.size()*8).done();
      builder.picture(builder.add(kGather, {Value::of(digest)}, {{Input::of(base)}, {Input::of(strip)}}));
    } else {
      builder.picture(builder.add(kRead, {}, {{Input::of(base)}}));
    }
    auto built = builder.build();
    if (!built.graph) throw std::runtime_error(built.errors.at(0).to_string());
    auto canon = canonical(*built.graph);
    auto lowered = lower(canon.shape, *resolved, *reg);
    require(bool(lowered.plan), lowered.error);
    LocalResolver fresh(dev, dev.derivedBudget());
    fresh.policy = [](const ProductRequest&) { return Answer::Keep; };
    InstanceContext ic;
    ic.graph = &*built.graph;
    ic.canonical = &canon;
    ic.plan = lowered.plan.get();
    ic.registry = reg;
    ic.preset = &*resolved;
    ic.resolver = oracle ? &fresh : &store;
    ic.pipelines = pipelines;
    ic.device = &dev;
    ic.frame = &req;
    ic.count_dispatches = true;
    auto result = instantiate(ic);
    require(bool(result.instance), result.error);
    const Instance& in = *result.instance;
    Capture out;
    for (auto& a : in.answers) {
      out.published |= a.asked && a.answer == Answer::Publish;
      out.read_base |= a.asked && a.answer == Answer::Read;
    }
    if (interrupt) {
      // Admission succeeded, then the stream reservation proves too small.
      // The reader must be refused and the pending publication cannot hit.
      auto& u = in.units.at(0);
      require(u.kind == Unit::Kind::Producer && in.units.size() == 2, "expected a cold publisher");
      auto small = u.reservation;
      small.stream = 0;
      auto a = dev.admit(dev.frameBudget(), small);
      require(bool(a.frame), a.what);
      bool ready = prepare(in, 0, *a.frame, ic, &why);
      a.frame->release();
      require(!ready && why.find("holds no stream region") != std::string::npos, "missing refusal: " + why);
      require(in.answers.at(*u.product).product->state() == gpu::ProductState::Empty &&
              !check_reads(in, 1).empty(), "interrupted base became readable");
      return out;
    }
    // The diagnostic capture waits each unit. No timing or pipelining.
    size_t captured = 0;
    out.y5.resize(size_t(b.width)*b.height*4);
    for (uint32_t ui = 0; ui < in.units.size(); ++ui) {
      auto& u = in.units[ui];
      for (auto wi : u.works) {
        const auto& name = in.works[wi].implementation;
        out.dense_work += name == kBase;
        out.strip_work += name == kStrip;
        out.gathers += name == kGather;
      }
      auto a = dev.admit(dev.frameBudget(), u.reservation);
      require(bool(a.frame), a.what);
      struct Release {
        gpu::Frame& f;
        ~Release() { f.release(); }
      } release{*a.frame};
      require(prepare(in, ui, *a.frame, ic, &why), why);
      auto rec = dev.record(a.frame, u.graph, u.bindings, u.labels);
      require(rec->state() == gpu::RecordingState::Recording, rec->refusal());
      require(record(in, ui, *rec, dev, ic, &why), why);
      require(u.graph.segments.size() == 1, "probe expects a single unjudged segment per unit");
      rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
        for (uint32_t i = 0; i < u.graph.slots.size(); ++i) {
          if (u.graph.slots[i].memory != gpu::Memory::Readback) continue;
          auto bytes = raw->readback(i);
          if (bytes.size() == out.y5.size()*4) {
            std::memcpy(out.y5.data(), bytes.data(), bytes.size());
            ++captured;
          }
        }
      });
      gpu::SegmentRef segment{rec, 0};
      auto serial = dev.submit({&segment, 1});
      require(serial != 0, rec->refusal());
      auto done = dev.wait(serial);
      require(done.outcome == gpu::Outcome::Completed, done.what);
    }
    require(captured == 1, "expected one complete Y5 readback");
    return out;
  }
};

Runner::Runner(gpu::Device& d) : state(std::make_unique<State>(d)) {}
Runner::~Runner() = default;
void Runner::evict() { state->store.forget(); }

Capture Runner::run(const StripBuffer* base, const StripBuffer* patch, const Rank* rank,
                    bool oracle, bool interrupt) {
  if (oracle) {
    require(base && !patch && !rank && !interrupt, "fresh oracle must be dense");
    Source current(*base);
    return state->execute({current, nullptr, nullptr}, true, false);
  }
  if (base) {
    evict();
    state->pin = std::make_unique<Source>(*base);
  }
  require(bool(state->pin) && bool(patch) == bool(rank), "no source or incomplete override");
  std::optional<Source> override;
  if (patch) {
    const auto& dense = state->pin->section.strips;
    require(patch->width == 64 && patch->height > 0 && patch->height % 4 == 0 &&
            unsigned(patch->height) <= state->dev.facts().limits.maxTextureExtent, "bad strip extent");
    require(rank->blocks.size() == (size_t(dense.tiles_x)*dense.tiles_y + 31)/32, "bad rank extent");
    override.emplace(*patch);
  }
  return state->execute({*state->pin, patch ? &*override : nullptr, rank}, false, interrupt);
}
} // namespace palladion::pq
