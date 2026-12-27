#include "lines_step.h"

#include <algorithm>
#include <stdexcept>

#include "palladion/render/view3d/raster_step.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d::lines_step {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

struct DrawPush {  // shutter.slang's, with THREADS
  Address tables, params, views, lists, kinds, head, draws[2];
  float scale;
  U flags, step, shown;
  Address depth[2];
};
static_assert(sizeof(DrawPush) == regions::shaders::push::shutter_lines::g::size && sizeof(DrawPush) <= gpu::kPushBytes);

struct MeanPush {  // lines_mean.slang's
  U width, height;
  Address parts[kParts], to;
};
static_assert(sizeof(MeanPush) == shaders::push::lines_mean::g::size);

const ViewLines& lines_of(const void* frame) {
  const auto& l = regions::FrameContext::from(frame).producers.lines;
  if (!l || l->head.steps != 1) throw std::invalid_argument("the frame context holds no lines of its whole shutter (view3d::ViewLines)");
  return *l;
}
bool there(const ViewLines& l, bool shown) { return shown ? l.shown : l.light; }
}  // namespace

std::optional<U> product_of(const NodeShape& n, U port) {
  const auto& list = n.inputs.at(port);
  const auto it = std::ranges::find_if(list, [](const auto& e) { return e.form == kLinesForm; });
  return it == list.end() ? std::nullopt : std::optional(U(it - list.begin()));
}

void add_slots(Fragment& f, const Where& at, bool given) {
  for (U s = 0; s < kSlots; ++s)
    if (at.picture(s).space == SlotRef::Space::Own) f.slots.push_back({s < LightMore ? "lines.light" : s == LightMore ? "lines.light.shares" : s < ShownMore ? "lines.shown" : "lines.shown.shares", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled});
  for (U v = 0; given && v < kViews; ++v) f.slots.push_back({"lines.motions", gpu::SlotKind::Bytes, gpu::Memory::Stream});
}

PassTemplate pass(Which which, const Where& at, std::vector<UseTemplate> reads) {
  const auto fixed = Cost::Fs::fs(8'000'000'000ull);
  if (which == Refs) {
    PassTemplate p{"", gpu::PassKind::Compute, 0, Axis::None, {{at.refs, ReadWrite, gpu::kStageCompute}}, {}, {}};
    for (U s = 0; s < kSlots; ++s) p.uses.push_back({at.picture(s), Read, gpu::kStageCompute});
    if (at.depths) p.uses.push_back({(*at.depths)[0], Read, gpu::kStageCompute});
    p.cost = Cost{fixed, {}, {}, kRefBytes / kOverlayRef};
    return p;
  }
  if (which == Mean) {
    PassTemplate p{"", gpu::PassKind::Compute, 0, Axis::None, {{at.mean(false), Write, gpu::kStageCompute}, {at.mean(true), Write, gpu::kStageCompute}}, {}, {}};
    for (const U first : {U(Light), U(Shown)})
      for (U k = 0; k < kParts; ++k) p.uses.push_back({at.picture(first + k), Read, gpu::kStageCompute});
    p.cost = Cost{fixed, {}, {{"pixels", Cost::Fs::fs(30'000)}}, 2};
    return p;
  }
  PassTemplate p{"", gpu::PassKind::Render, 0, Axis::None, {}, {}, {}};
  const U first = which == DrawShown ? Shown : Light;
  for (U k = 0; k <= kParts; ++k) p.uses.push_back({at.picture(first + k), Write, gpu::kStageColorTarget});
  p.uses.push_back({at.lines, Read, gpu::kStageVertex | gpu::kStageFragment});
  const auto read = [&](SlotRef s) {
    if (std::ranges::none_of(p.uses, [&](const UseTemplate& u) { return u.slot == s; })) p.uses.push_back({s, Read, gpu::kStageFragment});
  };
  for (const SlotRef& s : {at.tables, at.values, at.refs, at.lists, at.kinds, at.motions[0], at.motions[1]}) read(s);
  if (at.depths) read((*at.depths)[0]), read((*at.depths)[1]);
  for (const UseTemplate& u : reads) read(u.slot);
  p.cost = Cost{fixed, {}, {{"line quads", Cost::Fs::fs(20'000'000)}}};
  return p;
}

void picture_uses(PassTemplate& p, const Where& at) {
  const auto read = [&](SlotRef s) {
    if (std::ranges::none_of(p.uses, [&](const UseTemplate& u) { return u.slot == s; })) p.uses.push_back({s, Read, gpu::kStageCompute});
  };
  for (U s = 0; s < kSlots; ++s) read(at.picture(s));
  if (at.depths) read((*at.depths)[0]);
}

void sizes(const SizeContext& c, const Where& at, bool given, Sizes& s) {
  const auto& all = regions::FrameContext::from(c.frame).producers.lines;
  if (!all || all->head.steps != 1) {
    s.error = "the shutter's lines have no prepared data of the whole shutter";
    return;
  }
  const U end = at.own() + (given ? U(kViews) : 0);
  s.slots.resize(end, 0), s.extents.resize(end, {0, 0});
  // Where the shares are given out they are as large as the picture, whether there is anything in them or not, and all of a pass's targets are alike.
  for (U k = 0; k < kSlots; ++k)
    if (const SlotRef slot = at.picture(k); slot.space == SlotRef::Space::Own) s.extents[slot.index] = at.given_out || there(*all, k >= Shown) ? std::array<U, 2>{c.width, c.height} : std::array<U, 2>{1, 1};
  for (U v = 0; given && v < kViews; ++v) s.slots[at.own() + v] = motion_bytes(*regions::FrameContext::from(c.frame).producers.shutter, v);
  s.counts.push_back({"line quads", 2 * Address(all->head.points), std::nullopt});
}

void upload(const CpuContext& c, const Where& at) {
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& data = *f.producers.shutter;
  for (U v = 0; v < kViews; ++v) put_motions(data, v, {f.width() + 2 * data.margin, f.height() + 2 * data.margin}, c.stream[at.own() + v]);
}

void record(RecordContext& c, Which which, const Where& at, gpu::Pipeline* pipeline, U flags) {
  const ViewLines& all = lines_of(c.frame);
  if (which == Refs) {
    auto* e = c.open();
    if (!e) return;
    const Address to = c.address(*e, at.refs) + (kViews + 1) * (at.depths ? 112 : kGivenRef) + kRefsEnd + (1 + 2 * (kViews + 1)) * kOverlayRef;
    std::vector<Address> words;
    for (const U first : {U(Light), U(Shown)})
      for (U k = 0; k < kParts; ++k) words.push_back(c.handle(*e, at.picture(first + k)));
    const Address parallel = all.head.perspective ? 0 : 1;
    words.insert(words.end(), {c.handle(*e, at.picture(LightMore)), c.handle(*e, at.picture(ShownMore)), Address(all.light) | Address(all.shown) << 1 | parallel << 32,
                               at.depths ? c.handle(*e, (*at.depths)[0]) : 0});
    for (U k = 0; 2 * k < words.size(); ++k) {
      const OverlayPush p{to + k * kOverlayRef, words[2 * k], words[2 * k + 1]};
      e->dispatch(pipeline, &p, sizeof p, 1);
    }
    e->end();
    return;
  }
  if (which == Mean) {
    auto* e = c.open();
    if (!e) return;
    for (const bool shown : {false, true}) {
      if (!there(all, shown)) continue;
      MeanPush p{c.width, c.height, {}, c.handle(*e, at.mean(shown))};
      for (U k = 0; k < kParts; ++k) p.parts[k] = c.handle(*e, at.picture((shown ? U(Shown) : U(Light)) + k));
      e->dispatch(pipeline, &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
    }
    e->end();
    return;
  }
  const bool shown = which == DrawShown;
  const gpu::Attachment targets[] = {{.use = 0}, {.use = 1}, {.use = 2}, {.use = 3}, {.use = 4}};
  static_assert(std::size(targets) == kParts + 1);
  auto* e = c.list.render(c.pass, targets, {});
  if (!e) return;
  if (there(all, shown)) {
    const U steps = c.nodes.front()->params[5].u;  // both nodes'
    DrawPush p{};
    p.tables = c.address(*e, at.tables), p.params = c.address(*e, at.values), p.views = c.address(*e, at.refs), p.lists = c.address(*e, at.lists), p.kinds = c.address(*e, at.kinds);
    p.head = c.address(*e, at.lines);
    for (U v = 0; v < kViews; ++v) {
      p.draws[v] = c.address(*e, at.motions[v]);
      if (at.depths) p.depth[v] = c.handle(*e, (*at.depths)[v]);
    }
    p.scale = part(0, steps).scale, p.flags = flags, p.shown = shown;
    e->draw(pipeline, &p, sizeof p, 6 * all.head.points);
  }
  e->end();
}

std::vector<gpu::RenderPipelineDesc> pipelines(std::span<const std::shared_ptr<const gpu::ShaderModule>> modules) {
  std::vector<gpu::RenderPipelineDesc> out;
  for (const auto& module : modules) {
    auto line = raster_step::pipeline("shutter.lines");
    line.module = module, line.vertex = "vsLine", line.fragment = "fsLine", line.samples = 1, line.depth = gpu::Format::Undefined;
    line.colors = {kParts + 1, {gpu::Format::RGBA16Float, true, gpu::BlendFactor::One, gpu::BlendFactor::OneMinusSrcAlpha}};
    out.push_back(line);
  }
  return out;
}

}  // namespace palladion::render::view3d::lines_step
