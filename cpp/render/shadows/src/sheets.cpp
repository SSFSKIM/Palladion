// Where the light on a frame's sheets is asked (view3d::CardPictures::sheets; shaders/view3d/sheet_places.slang).
#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>

#include "frame.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/shadows/placed.h"
#include "palladion/render/view3d/card_pictures.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::shadows {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;
using view3d::CardPictures;

enum : U { Pictures, Seen, Cells, Shares };             // ports; the last two of kSheetPixels
enum : U { Values, Addresses, Report };                 // own slots
enum : U { Clear, Head, Ask, Say };                     // passes
enum : U { UValues, UAddresses, UPlaces, UDepth, UMore };  // of the third; then the cells and their shares, and the pictures

// How many rays a place and lamp has: at first, and where those disagree. A cell's find what is as thin as a thread, and spread over
// a tile's worth of the sheet they are half a ray a pixel (docs/doperpowers/ledgers/2026-12-26-c12-sheet-light-on-cells.md).
constexpr U rays(U few, U many) { return few | many << 16; }
constexpr U kCellRays = rays(32, 128), kPixelRays = rays(16, 128);

struct Card {
  float depth[3];
  U table;
};
struct Values_ {
  view3d::SurfaceCamera camera;
  U size[2], cards, nodes;
};
static_assert(sizeof(Card) == 16 && sizeof(Values_) == 80 && sizeof(CardPictures::Sheet) == 32);
struct Push {
  A frame, products, cells, pixels = 0;
  U sheet = 0, room = 0, shares = 0, pad = 0;
  A depth = 0;
};
static_assert(sizeof(Push) == view3d::shaders::push::sheet_places::g::size);
struct Tile {
  U bits[2], first, pad;
};

// Behind the places, in whole ones: the product's size is a number of them.
A tiles_bytes(const CardPictures& p) { return (A(std::max(p.sheet_tiles, 1u)) * sizeof(Tile) + sizeof(LightPlace) - 1) / sizeof(LightPlace) * sizeof(LightPlace); }

const CardPictures& pictures_of(const void* frame) {
  const auto* view = regions::FrameContext::from(frame).producers.view.get();
  if (!view || !view->sheets()) throw std::invalid_argument("sheet_light: no card of the frame stands in light");
  return *view->sheets();
}
A values_bytes(const CardPictures& p) { return sizeof(LightPlacesHead) + sizeof(Values_) + p.cards.size() * (sizeof(CardPictures::Sheet) + sizeof(Card)) + p.words.size() * sizeof(U); }
U cells_of(const CardPictures& p) { return std::max(p.sheet_places, 1u); }
bool of_pixels(const NodeShape& n) { return n.inputs.size() > Cells; }
bool of_pixels(const Node& n) { return n.inputs.size() > Cells; }

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  const NodeShape& n = nodes[0];
  const bool pixels = of_pixels(n);
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const std::string name = pixels ? "sheet_light.pixels" : "sheet_light.cells";
  Fragment f;
  f.cpu = true;
  f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"addresses", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  if (pixels) f.slots.push_back({"report", gpu::SlotKind::Bytes, gpu::Memory::Readback});
  PassTemplate ask{name, gpu::PassKind::Compute, 0, Axis::None,
                   {{SlotRef::own(Values), Read, cs}, {SlotRef::own(Addresses), Read, cs}, {SlotRef::output(), ReadWrite, cs}, {SlotRef::input(Seen, 0, view3d::DrawnDepth), Read, cs}}, {}, {}, Addresses};
  if (pixels) {
    ask.uses.push_back({SlotRef::input(Cells), Read, cs});
    for (U k = 0; k < n.inputs[Shares].size(); ++k) ask.uses.push_back({SlotRef::input(Shares, std::int32_t(k)), Read, cs});
  }
  for (U k = 0; k < n.inputs[Pictures].size(); ++k) {
    // One that several cards show is one of the frame's names, but for those drawn for it.
    if (n.inputs[Pictures][k].first_same == k) ask.uses.push_back({SlotRef::input(Pictures, std::int32_t(k)), Read, cs});
  }
  ask.cost = Cost{Cost::Fs::fs(5'000'000), {}, {{"sheet pixels", Cost::Fs::fs(400'000)}}, U(CardPictures::kMost)};  // provisional
  f.passes = {{name + ".clear", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::output(), Write, copy}}, {}, {}},
              {name + ".head", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Values), Read, copy}, {SlotRef::output(), Write, copy}}, {}, {}}, std::move(ask)};
  if (!pixels) return f;
  f.passes.push_back({name + ".report", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::output(), Read, copy}, {SlotRef::own(Report), Write, copy}}, {}, {}});
  f.judged = {{name, {Report}}};
  f.capacities = {"places"};
  return f;
}

A first_guess(const CardPictures& p) { return std::max<A>(A(p.sheet_tiles) * 4, 4096); }  // some 6 of a hundred pixels
A room_of(const SizeContext& c, const CardPictures& p) { return (std::max<A>(c.learned[0].value_or(first_guess(p)), 1) + 63) / 64 * 64; }

std::vector<std::vector<A>> outputs(const SizeContext& c) {
  const CardPictures& p = pictures_of(c.frame);
  if (!of_pixels(*c.nodes[0])) return {{sizeof(LightPlacesHead) + A(cells_of(p)) * sizeof(LightPlace)}};
  return {{sizeof(LightPlacesHead) + room_of(c, p) * sizeof(LightPlace) + tiles_bytes(p)}};
}
Sizes sizes(const SizeContext& c) {
  Sizes s;
  const CardPictures* p;
  try {
    p = &pictures_of(c.frame);
  } catch (const std::invalid_argument& e) {
    s.error = e.what();
    return s;
  }
  const Node& n = *c.nodes[0];
  const bool pixels = of_pixels(n);
  if (n.inputs[Pictures].size() != p->products()) s.error = "sheet_light: " + std::to_string(n.inputs[Pictures].size()) + " pictures of cards, and the frame has " + std::to_string(p->products());
  s.slots = {values_bytes(*p), (p->products() + (pixels ? n.inputs[Shares].size() : 0)) * sizeof(A)};
  const A room = pixels ? room_of(c, *p) : cells_of(*p);
  if (pixels) s.slots.push_back(sizeof(LightPlacesHead));
  if (room >= placed::kMostPlaces) s.error = "sheet_light: " + std::to_string(room) + " places at which cards are lit, past the " + std::to_string(placed::kMostPlaces) + " of a frame";
  s.counts = {{"sheet pixels", A(p->sheet_tiles) * CardPictures::kSheetTile * CardPictures::kSheetTile, std::nullopt}, {"room", room, std::nullopt}};
  return s;
}
U room_in(const Sizes& s) { return U(s.counts.at(1).total); }

void upload(const CpuContext& c) {
  const Node& n = *c.nodes[0];
  const CardPictures& p = pictures_of(c.frame);
  const auto& view = *regions::FrameContext::from(c.frame).producers.view;
  std::byte* to = c.stream[Values].data();
  const auto put = [&](const void* from, std::size_t bytes) { std::memcpy(to, from, bytes), to += bytes; };
  LightPlacesHead head{};
  if (of_pixels(n)) {
    head.rays = kPixelRays, head.pad[0] = room_in(c.sizes);
  } else {
    const U groups = (cells_of(p) + 63) / 64;
    constexpr U kRow = 1024;  // light_place.slang's kPlaceRow
    head.groups[0] = std::min(groups, kRow), head.groups[1] = (groups + kRow - 1) / kRow, head.groups[2] = 1;
    head.count = cells_of(p), head.rays = kCellRays;
  }
  put(&head, sizeof head);
  const Values_ values{view3d::surface_camera(view.source->view->steps[0], view.width, view.height), {view.width, view.height}, U(p.cards.size()), of_pixels(n) ? U(n.inputs[Shares].size()) : 0};
  put(&values, sizeof values);
  put(p.sheets.data(), p.sheets.size() * sizeof p.sheets[0]);
  for (const auto& k : p.cards) {
    const Card card{{k.leans ? k.plane[0] : 0, k.leans ? k.plane[1] : 0, k.leans ? k.plane[2] : k.depth}, k.table};
    put(&card, sizeof card);
  }
  put(p.words.data(), p.words.size() * sizeof(U));
}

void record(RecordContext& c) {
  const Node& n = *c.nodes[0];
  const bool pixels = of_pixels(n);
  const CardPictures& p = pictures_of(c.frame);
  if (c.template_index == Clear) {
    if (!pixels) return void(c.list.fill(c.pass, 0, c.sizes.output_bytes[0][0], ~0u));
    const A at = sizeof(LightPlacesHead) + A(room_in(c.sizes)) * sizeof(LightPlace);
    return void(c.list.fill(c.pass, at, c.sizes.output_bytes[0][0] - at, 0));
  }
  if (c.template_index == Head || c.template_index == Say) return void(c.list.copy(c.pass, 0, 0, sizeof(LightPlacesHead)));
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const TableRow row = c.table(*e);
  if (row.bytes.empty()) return;  // the recording has stopped
  const auto address = [&](std::size_t use) { return e->address(c.uses[use][0]); };
  std::size_t at = UMore + (pixels ? 1 + n.inputs[Shares].size() : 0);
  std::vector<A> all(n.inputs[Pictures].size());
  for (std::size_t k = 0; k < all.size(); ++k) {
    std::size_t same = 0;
    while (n.inputs[Pictures][same].node != n.inputs[Pictures][k].node) ++same;
    all[k] = same == k ? address(at++) : all[same];
  }
  Push push{};
  push.shares = U(all.size());
  for (std::size_t k = 0; pixels && k < n.inputs[Shares].size(); ++k) all.push_back(address(UMore + 1 + k));
  std::memcpy(row.bytes.data(), all.data(), all.size() * sizeof(A));
  push.frame = address(UValues) + sizeof(LightPlacesHead), push.products = row.address, push.depth = e->handle(c.uses[UDepth][0]);
  push.cells = address(pixels ? U(UMore) : U(UPlaces)), push.room = room_in(c.sizes);
  if (pixels) push.pixels = address(UPlaces);
  for (U k = 0; k < p.sheets.size(); ++k) {
    const auto& s = p.sheets[k];
    if (!s.size) continue;
    push.sheet = k;
    e->dispatch(c.pipelines[pixels ? 1 : 0], &push, sizeof push, s.across(), s.down());
  }
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  LightPlacesHead head;
  std::memcpy(&head, words[0].data(), sizeof head);
  Judgement j;
  head.count > head.pad[0] ? j.overflowed(0, head.count) : j.needed(0, head.count);
  return j;
}

}  // namespace

std::vector<Input> add_sheet_light(GraphBuilder& b, const scene::FrameDescription& d, const CardPictures& pictures, const std::vector<Input>& cards, NodeRef seen,
                                   std::span<const CastScenes> scenes, U step, bool whole) {
  const scene::Scene3& s = *d.scene3;
  if (pictures.sheets.empty() || scenes.empty() || !view3d::nodes_hold(s)) return {};
  // What casts lies by the lamps that a node of the pixels' shares takes, which are more where it takes many.
  const auto sets = view3d::share_nodes(s, view3d::many_lamps(s) ? 64 : view3d::kNodeLamps), nodes = view3d::share_nodes(s);
  std::vector<CastScenes> in_way;
  for (const auto& lamps : nodes) in_way.push_back(scenes[std::size_t(std::ranges::find_if(sets, [&](const auto& set) { return std::ranges::contains(set, lamps[0]); }) - sets.begin())]);
  if (nodes.empty()) return {};
  const Params what{Value::of(d.view->hash), Value::of(s.hash), Value::u32(step)};
  const NodeRef cells = b.add(kSheetCells, what, {cards, {Input::of(seen)}});
  std::vector<Input> shares, out;
  for (const NodeRef n : add_placed_light(b, d, cells, in_way, step, whole, cells_of(pictures))) shares.push_back(Input::of(n));
  const NodeRef pixels = b.add(kSheetPixels, what, {cards, {Input::of(seen)}, {Input::of(cells)}, shares});
  out = {Input::of(cells), Input::of(pixels)};
  out.insert(out.end(), shares.begin(), shares.end());
  for (const NodeRef n : add_placed_light(b, d, pixels, in_way, step, whole, U(first_guess(pictures)))) out.push_back(Input::of(n));
  return out;
}

// ---- of a frame with a shutter
namespace swept {
enum : U { Pictures, Cells, Light };                                    // ports; the last two of kSweptPixels
enum : U { UValues, UAddresses, UPlaces, UMore };                       // of the third pass; then the cells and their light, and the pictures
constexpr U kFewRays = rays(8, 64);                                     // a moment: a quarter of a sharp frame's, eight times over
struct Frame {
  U cards, thens, draws;
  float faint;
};
struct Push {
  A frame, products, cells, pixels = 0, light = 0;
  U sheet = 0, card = 0, room = 0, pad = 0;
};
static_assert(sizeof(Push) == view3d::shaders::push::sheet_moments::g::size && sizeof(CardPictures::Swept) == 32 && sizeof(CardPictures::Then) == 112);
bool of_pixels(const NodeShape& n) { return n.inputs.size() > Cells; }
bool of_pixels(const Node& n) { return n.inputs.size() > Cells; }

const CardPictures& pictures_of(const void* frame) {
  const auto* view = regions::FrameContext::from(frame).producers.view.get();
  const CardPictures* p = view ? view->pictures.at(0) : nullptr;
  if (!p || p->swept.empty()) throw std::invalid_argument("sheet_light: no card of the moving frame stands in light");
  return *p;
}
A values_bytes(const CardPictures& p) { return sizeof(LightPlacesHead) + sizeof(Frame) + p.swept.size() * sizeof p.swept[0] + p.thens.size() * sizeof p.thens[0] + p.words.size() * sizeof(U); }
A first_guess(const CardPictures& p) { return std::max<A>(A(p.sheet_tiles) * 4, 4096); }
A room_of(const SizeContext& c, const CardPictures& p) { return (std::max<A>(c.learned[0].value_or(first_guess(p)), 1) + 63) / 64 * 64; }

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  const NodeShape& n = nodes[0];
  const bool pixels = of_pixels(n);
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const std::string name = pixels ? "sheet_light.swept.pixels" : "sheet_light.swept.cells";
  Fragment f;
  f.cpu = true;
  f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"addresses", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  if (pixels) f.slots.push_back({"report", gpu::SlotKind::Bytes, gpu::Memory::Readback});
  PassTemplate ask{name, gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::own(Values), Read, cs}, {SlotRef::own(Addresses), Read, cs}, {SlotRef::output(), ReadWrite, cs}}, {}, {}, Addresses};
  if (pixels) ask.uses.push_back({SlotRef::input(Cells), Read, cs}), ask.uses.push_back({SlotRef::input(Light), Read, cs});
  for (U k = 0; k < n.inputs[Pictures].size(); ++k)
    if (n.inputs[Pictures][k].first_same == k) ask.uses.push_back({SlotRef::input(Pictures, std::int32_t(k)), Read, cs});
  ask.cost = Cost{Cost::Fs::fs(5'000'000), {}, {{"sheet tiles", Cost::Fs::fs(pixels ? 25'600'000 : 400'000)}}, U(CardPictures::kMost)};  // provisional
  f.passes = {{name + ".clear", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::output(), Write, copy}}, {}, {}},
              {name + ".head", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Values), Read, copy}, {SlotRef::output(), Write, copy}}, {}, {}}, std::move(ask)};
  if (!pixels) return f;
  f.passes.push_back({name + ".report", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::output(), Read, copy}, {SlotRef::own(Report), Write, copy}}, {}, {}});
  f.judged = {{name, {Report}}};
  f.capacities = {"places"};
  return f;
}
std::vector<std::vector<A>> outputs(const SizeContext& c) {
  const CardPictures& p = pictures_of(c.frame);
  if (!of_pixels(*c.nodes[0])) return {{sizeof(LightPlacesHead) + A(cells_of(p)) * sizeof(LightPlace)}};
  return {{sizeof(LightPlacesHead) + room_of(c, p) * sizeof(LightPlace) + tiles_bytes(p)}};
}
Sizes sizes(const SizeContext& c) {
  Sizes s;
  const CardPictures* p;
  try {
    p = &pictures_of(c.frame);
  } catch (const std::invalid_argument& e) {
    s.error = e.what();
    return s;
  }
  const Node& n = *c.nodes[0];
  const bool pixels = of_pixels(n);
  if (n.inputs[Pictures].size() != p->products()) s.error = "sheet_light: " + std::to_string(n.inputs[Pictures].size()) + " pictures of cards, and the frame has " + std::to_string(p->products());
  s.slots = {values_bytes(*p), p->products() * sizeof(A)};
  const A room = pixels ? room_of(c, *p) : cells_of(*p);
  if (pixels) s.slots.push_back(sizeof(LightPlacesHead));
  if (room >= placed::kMostPlaces) s.error = "sheet_light: " + std::to_string(room) + " places at which cards are lit, past the " + std::to_string(placed::kMostPlaces) + " of a frame";
  s.counts = {{"sheet tiles", p->sheet_tiles, std::nullopt}, {"room", room, std::nullopt}};
  return s;
}
void upload(const CpuContext& c) {
  const Node& n = *c.nodes[0];
  const CardPictures& p = pictures_of(c.frame);
  const auto& view = *regions::FrameContext::from(c.frame).producers.view;
  std::byte* to = c.stream[Values].data();
  const auto put = [&](const void* from, std::size_t bytes) { std::memcpy(to, from, bytes), to += bytes; };
  LightPlacesHead head{};
  head.rays = kFewRays;
  if (of_pixels(n)) {
    head.pad[0] = room_in(c.sizes);
  } else {
    const U groups = (cells_of(p) + 63) / 64;
    constexpr U kRow = 1024;  // light_place.slang's kPlaceRow
    head.groups[0] = std::min(groups, kRow), head.groups[1] = (groups + kRow - 1) / kRow, head.groups[2] = 1;
    head.count = cells_of(p);
  }
  put(&head, sizeof head);
  const Frame values{U(p.swept.size()), U(p.thens.size()), view.source->scene3->draw_count, .002f};
  put(&values, sizeof values);
  put(p.swept.data(), p.swept.size() * sizeof p.swept[0]);
  put(p.thens.data(), p.thens.size() * sizeof p.thens[0]);
  put(p.words.data(), p.words.size() * sizeof(U));
}
void record(RecordContext& c) {
  const Node& n = *c.nodes[0];
  const bool pixels = of_pixels(n);
  const CardPictures& p = pictures_of(c.frame);
  if (c.template_index == Clear) {
    if (!pixels) return void(c.list.fill(c.pass, 0, c.sizes.output_bytes[0][0], ~0u));
    const A at = sizeof(LightPlacesHead) + A(room_in(c.sizes)) * sizeof(LightPlace);
    return void(c.list.fill(c.pass, at, c.sizes.output_bytes[0][0] - at, 0));
  }
  if (c.template_index == Head || c.template_index == Say) return void(c.list.copy(c.pass, 0, 0, sizeof(LightPlacesHead)));
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const TableRow row = c.table(*e);
  if (row.bytes.empty()) return;  // the recording has stopped
  const auto address = [&](std::size_t use) { return e->address(c.uses[use][0]); };
  std::size_t at = UMore + (pixels ? 2 : 0);
  std::vector<A> all(n.inputs[Pictures].size());
  for (std::size_t k = 0; k < all.size(); ++k) {
    std::size_t same = 0;
    while (n.inputs[Pictures][same].node != n.inputs[Pictures][k].node) ++same;
    all[k] = same == k ? address(at++) : all[same];
  }
  std::memcpy(row.bytes.data(), all.data(), all.size() * sizeof(A));
  Push push{};
  push.frame = address(UValues) + sizeof(LightPlacesHead), push.products = row.address, push.cells = address(pixels ? U(UMore) : U(UPlaces)), push.room = room_in(c.sizes);
  if (pixels) push.pixels = address(UPlaces), push.light = address(UMore + 1);
  std::vector<bool> asked(regions::FrameContext::from(c.frame).description->scene3->cards.size());
  for (U k = 0; k < p.swept.size(); ++k) {
    const auto& s = p.swept[k];
    if (!s.size || asked[p.cards[k].card]) continue;  // a card's pieces have one light
    asked[p.cards[k].card] = true;
    push.sheet = k, push.card = p.cards[k].card;
    if (pixels) e->dispatch(c.pipelines[1], &push, sizeof push, s.across(), s.down(), CardPictures::kMoments);
    else e->dispatch(c.pipelines[0], &push, sizeof push, (s.across() + 7) / 8, (s.down() + 7) / 8, CardPictures::kMoments);
  }
  e->end();
}
}  // namespace swept

std::vector<Input> add_swept_light(GraphBuilder& b, const scene::FrameDescription& d, const CardPictures& pictures, const std::vector<Input>& cards, std::span<const CastScenes> scenes, U step, U light) {
  const scene::Scene3& s = *d.scene3;
  if (pictures.swept.empty()) return {};
  std::vector<CastScenes> in_way;
  if (!scenes.empty() && view3d::nodes_hold(s)) {
    const auto sets = view3d::share_nodes(s, view3d::many_lamps(s) ? 64 : view3d::kNodeLamps);
    for (const auto& lamps : view3d::share_nodes(s)) in_way.push_back(scenes[std::size_t(std::ranges::find_if(sets, [&](const auto& set) { return std::ranges::contains(set, lamps[0]); }) - sets.begin())]);
  }
  const Params what{Value::of(d.view->hash), Value::of(s.hash)};
  const auto lit = [&](NodeRef places, U expected) {
    std::vector<NodeRef> shares;
    if (!in_way.empty()) shares = add_placed_light(b, d, places, in_way, step, true, expected);
    return view3d::add_sheet_paper(b, d, places, shares, light, expected);
  };
  const NodeRef cells = b.add(kSweptCells, what, {cards});
  const NodeRef corners = lit(cells, cells_of(pictures));
  const NodeRef pixels = b.add(kSweptPixels, what, {cards, {Input::of(cells)}, {Input::of(corners)}});
  return {Input::of(corners), Input::of(pixels), Input::of(lit(pixels, U(swept::first_guess(pictures))))};
}

void register_sheets(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_sheets: " + error); };
  coverage2d::ensure_layer_form(r);
  view3d::register_sheet_paper(r);
  for (const bool pixels : {false, true}) {
    NodeKind k;
    k.id = pixels ? kSheetPixels : kSheetCells;
    k.stage = Stage::Data;
    PortDecl pictures, seen, cells, shares;
    pictures = r.kind(view3d::kLit)->inputs.at(8);  // as the view that reads them has it
    pictures.name = "pictures";
    seen.name = "seen";
    cells.name = "cells", cells.structure = Structure::Records;
    shares.name = "shares", shares.structure = Structure::Records, shares.list = true;
    k.inputs = {pictures, seen};
    if (pixels) k.inputs.push_back(cells), k.inputs.push_back(shares);
    for (const auto& [name, type] : {std::pair{"view", ParamType::Hash}, {"scene", ParamType::Hash}, {"step", ParamType::U32}}) {
      ParamDecl p;
      p.name = name, p.type = type;
      k.params.push_back(p);
    }
    k.output = fixed({Domain::Data, Structure::Records, Coverage::None, {}});
    k.reuse = Reuse::Frame;  // read by the places' own numbers
    require(r.add_kind(std::move(k), &error));
    Implementation i;
    i.kind = pixels ? kSheetPixels : kSheetCells;
    i.id = "tiles";
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.forms = {kLightPlacesForm, "", {{coverage2d::kLayerForm}, {view3d::kDrawnForm}}};
    if (pixels) i.forms.inputs.push_back({kLightPlacesForm}), i.forms.inputs.push_back({kPlacedLightForm});
    auto& x = i.exec;
    x.modules = {view3d::shaders::sheet_places()};
    for (const char* entry : {"csSheetCells", "csSheetPixels"}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[0], entry, std::string("sheet_light.") + entry});
    x.plan = plan, x.outputs = outputs, x.sizes = sizes, x.cpu = upload, x.record = record;
    if (pixels) x.judge = judge;
    const std::string kind = i.kind;
    require(r.add_implementation(std::move(i), &error));
    require(r.prefer(kind, gpu::DeviceClass::VulkanCore, {"tiles"}, &error));
  }
  for (const bool pixels : {false, true}) {
    NodeKind k;
    k.id = pixels ? kSweptPixels : kSweptCells;
    k.stage = Stage::Data;
    PortDecl pictures = r.kind(view3d::kLit)->inputs.at(8), cells, light;
    pictures.name = "pictures";
    cells.name = "cells", cells.structure = Structure::Records;
    light.name = "light", light.structure = Structure::Records;
    k.inputs = {pictures};
    if (pixels) k.inputs.push_back(cells), k.inputs.push_back(light);
    for (const char* name : {"view", "scene"}) {
      ParamDecl p;
      p.name = name, p.type = ParamType::Hash;
      k.params.push_back(p);
    }
    k.output = fixed({Domain::Data, Structure::Records, Coverage::None, {}});
    k.reuse = Reuse::Frame;
    require(r.add_kind(std::move(k), &error));
    Implementation i;
    i.kind = pixels ? kSweptPixels : kSweptCells;
    i.id = "tiles";
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.forms = {kLightPlacesForm, "", {{coverage2d::kLayerForm}}};
    if (pixels) i.forms.inputs.push_back({kLightPlacesForm}), i.forms.inputs.push_back({view3d::kSheetPaperForm});
    auto& x = i.exec;
    x.modules = {view3d::shaders::sheet_moments()};
    for (const char* entry : {"csSweptCells", "csSweptPixels"}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[0], entry, std::string("sheet_light.") + entry});
    x.plan = swept::plan, x.outputs = swept::outputs, x.sizes = swept::sizes, x.cpu = swept::upload, x.record = swept::record;
    if (pixels) x.judge = judge;
    const std::string kind = i.kind;
    require(r.add_implementation(std::move(i), &error));
    require(r.prefer(kind, gpu::DeviceClass::VulkanCore, {"tiles"}, &error));
  }
}

}  // namespace palladion::render::shadows
