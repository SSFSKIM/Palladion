#include "moment_step.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

#include "id_step.h"
#include "palladion/render/coverage2d/maps.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d::moment_step {
namespace {
constexpr U kMoments = CardPictures::kMoments;
constexpr Bytes kRefBytes = 144;  // moment_cards.slang's Cards, before the products' addresses
struct Card {
  float turn[kMoments][4], from[kMoments][2];
  U place, leans, cuts, pad;
  float bend[kMoments][4];
};
static_assert(sizeof(Card) == 336);
struct Plane {
  float depth[2][4], box[4];
  U bit, pad[3];
};
struct Cut {
  float first[4], last[4];
};
struct BinPush {
  Bytes cards;
  U card, product, x0, y0, x1, y1, x, y, across, pad;
};
static_assert(sizeof(BinPush) == shaders::push::card_moments::bin::size);
static_assert(sizeof(RankPush) == shaders::push::card_moments::g::size);
static_assert(sizeof(GivenRankPush) == shaders::push::card_moments::given::size);
static_assert(sizeof(GivenUnderPush) == shaders::push::card_moments::below::size);
static_assert(sizeof(LightPush) == shaders::push::card_moments::l::size);

U words(const CardPictures& p) { return p.tiles ? U(p.cards.size() + 31) / 32 : 0; }
Bytes depths_at(const CardPictures& p) { return p.cards.size() * sizeof(Card); }
Bytes planes_at(const CardPictures& p) { return (depths_at(p) + p.cards.size() * 2 * sizeof(float) + 15) & ~Bytes(15); }
Bytes cuts_at(const CardPictures& p) { return planes_at(p) + p.planes.size() * sizeof(Plane); }
Bytes places_at(const CardPictures& p) {
  std::size_t cuts = 0;
  for (const auto& c : p.cards)
    for (const auto& cut : c.cuts) cuts += 1 + cut.moments.size() / 2;
  return cuts_at(p) + cuts * sizeof(Cut);
}
Bytes swept_at(const CardPictures& p) { return (places_at(p) + p.words.size() * sizeof(U) + 15) & ~Bytes(15); }
}  // namespace

std::vector<graph::SlotTemplate> slots() {
  const auto texture = [](const char* role, gpu::Format format) { return graph::SlotTemplate{role, gpu::SlotKind::Texture, gpu::Memory::Scratch, format, gpu::kTexSampled | gpu::kTexStorage}; };
  std::vector<graph::SlotTemplate> out{{"cards", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"cards.addresses"}, {"cards.bins"}, {"cards.tiles"}, {"cards.light"}, {"cards.spans"}};
  for (int v = 0; v < 2; ++v) {
    out.push_back(texture("cards.ranks", gpu::Format::R32Uint));
    if (v) out.back().usage |= gpu::kTexColorTarget;  // cleared as one: the second view is drawn in some tiles
    out.push_back(texture("cards.front", gpu::Format::RGBA16Float));
  }
  out.push_back(texture("cards.ranks.under", gpu::Format::R32Uint));
  for (const char* role : {"cards.behind", "cards.behind", "cards.behind.under"}) out.push_back(texture(role, gpu::Format::RG32Uint));
  out.push_back({"cards.table", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  return out;
}

bool leans(const CardPictures& p) { return !p.planes.empty(); }

U rank_of_nothing(const CardPictures& p) { return U(p.cards.size()) << 11 | U(p.cards.size()); }  // moment_cards.slang's kRankBits

Bytes bin_bytes(const CardPictures& p, const Shape& s) {
  const U n = words(p);
  return Bytes((s.width + 7) / 8) * ((s.height + 7) / 8) * std::max(1u, n + (n > 1)) * sizeof(U);
}

void sizes(const CardPictures& p, const Shape& s, U base, graph::Sizes& to) {
  to.slots.resize(base + kSlots), to.extents.resize(base + kSlots, {0, 0});
  to.slots[base + Stream] = swept_at(p) + p.swept.size() * sizeof(CardPictures::Swept);
  to.slots[base + Ref] = kRefBytes + p.products() * sizeof(Bytes);
  to.slots[base + Table] = to.slots[base + Ref];
  to.slots[base + Bins] = bin_bytes(p, s);
  to.slots[base + Tiles] = Bytes(2 * s.tiles() + 4) * sizeof(U);
  to.slots[base + Light] = Bytes(s.width) * s.height * (p.swept.empty() ? 16 : 32);  // moment_cards.slang's CardsLit behind them
  to.slots[base + Spans] = Bytes(2) * s.tiles() * 4 * sizeof(U);
  for (U t : {Ranks, Front, Ranks1, Front1, RanksUnder}) to.extents[base + t] = {s.room_width, s.room_height};
  for (U v = 0; v < 3; ++v) to.extents[base + behind(v)] = {leans(p) ? s.room_width : 1, leans(p) ? s.room_height : 1};
}

std::array<Bytes, 4> asks_bytes(const CardPictures& p, const Shape& s) {
  graph::Sizes all;
  sizes(p, s, 0, all);
  std::array<Bytes, 4> to{};
  for (std::size_t i = 0; i < to.size(); ++i) to[i] = all.slots[kAsks[i]];
  return to;
}

std::vector<Bytes> products(const CardPictures& p, const shutter_step::Named& by, U port) {
  const auto& list = by.c.nodes.front()->inputs[port];
  return p.addresses([&](std::size_t i) {
    std::size_t same = 0;
    while (list[same].node != list[i].node) ++same;
    return by.address(graph::SlotRef::input(port, std::int32_t(same)));
  });
}

SheetLight sheet_light(const shutter_step::Named& by, U port) {
  if (by.c.nodes.front()->inputs[port].empty()) return {};
  const auto at = [&](int k) { return graph::SlotRef::input(port, k); };
  const auto& g = by.c.graph;
  return {by.address(at(0)), by.address(at(1)), by.address(at(2)), U(g.slots[g.uses[g.passes[by.c.pass].firstUse + by.use(at(2))].slot].bytes / 16)};
}

void upload(const CardPictures& p, const Shape& s, std::span<std::byte> to) {
  const std::size_t n = p.cards.size();
  std::vector<float> depths(2 * n);
  std::vector<Cut> cuts;
  // Of a place in the picture; the shader's pixels are counted at their middles, the first at 0, and a view's from its margin on.
  const auto at_middle = [](const std::array<double, 3>& d, double margin, float (&to)[4]) {
    to[0] = float(d[0]), to[1] = float(d[1]), to[2] = float(d[2] + (d[0] + d[1]) * (.5 - margin)), to[3] = 0;
  };
  for (std::size_t i = 0; i < n; ++i) {
    const auto& c = p.cards[i];
    Card o{};
    if (!c.cuts.empty()) {
      o.cuts = U(cuts.size()) << 8 | U(c.cuts.size());
      for (const auto& cut : c.cuts) {
        Cut& to = cuts.emplace_back();
        at_middle(cut.first, 0, to.first), at_middle(cut.last, 0, to.last);
        to.first[3] = cut.nearer ? 1.f : 0.f;
        if (!cut.moments.empty()) {
          to.last[3] = 1;
          for (U j = 0; j < kMoments; j += 2) {
            Cut& pair = cuts.emplace_back();
            at_middle(cut.moments[j], 0, pair.first), at_middle(cut.moments[j + 1], 0, pair.last);
          }
        }
      }
    }
    if (c.leans) o.leans = c.behind + 1;
    if (c.leans || !c.shown.empty())
      for (U k = 0; k < kMoments; ++k) {
        const CellsAt at = cells_at(c, k);
        std::ranges::copy(at.turn, o.turn[k]), std::ranges::copy(at.from, o.from[k]);
        if (c.leans) std::ranges::copy(at.bend, o.bend[k]);
      }
    o.place = c.table;
    std::memcpy(to.data() + i * sizeof o, &o, sizeof o);
    // Only those that keep one order have ranks. Fill the gaps of the others with the depth just before them.
    for (std::size_t v = 0; v < 2; ++v) depths[v * n + i] = c.leans ? (i ? depths[v * n + i - 1] : INFINITY) : c.depths[v];
  }
  std::memcpy(to.data() + depths_at(p), depths.data(), depths.size() * sizeof(float));
  std::vector<Plane> planes;
  for (const auto& c : p.planes) {
    Plane& o = planes.emplace_back();
    for (std::size_t v = 0; v < 2; ++v) at_middle(c.depth[v], s.margin, o.depth[v]);
    for (std::size_t a = 0; a < 4; ++a) o.box[a] = float(c.box[a] - .5 + s.margin);
    o.bit = c.bit;
  }
  std::memcpy(to.data() + planes_at(p), planes.data(), planes.size() * sizeof(Plane));
  std::memcpy(to.data() + cuts_at(p), cuts.data(), cuts.size() * sizeof(Cut));
  std::memcpy(to.data() + places_at(p), p.words.data(), p.words.size() * sizeof(U));
  std::memcpy(to.data() + swept_at(p), p.swept.data(), p.swept.size() * sizeof(CardPictures::Swept));
}

std::vector<std::shared_ptr<const gpu::ShaderModule>> modules() { return {shaders::addresses(), shaders::card_moments()}; }
std::vector<gpu::ComputePipelineDesc> pipelines(bool given) {
  std::vector<gpu::ComputePipelineDesc> out{id_step::addresses_pipeline()};
  for (const auto& [entry, label] : {std::pair{"csCardBins", "cards.bins"}, {given ? "csCardRanksGiven" : "csCardRanks", "cards.ranks"}, {given ? "csCardRanksUnderGiven" : "csCardRanksUnder", "cards.ranks.under"}, {"csCardLight", "cards.light"}})
    out.push_back(gpu::ComputePipelineDesc{shaders::card_moments(), entry, std::string("shutter.") + label});
  return out;
}

void record_addresses(gpu::PassEncoder& e, gpu::Pipeline* pipeline, const graph::TableRow& row, const CardPictures& p, const Shape& s, std::span<const Bytes> at, std::span<const Bytes> products, std::span<const float> range, const SheetLight& light) {
  std::vector<Bytes> all{at[Stream], at[Ref] + kRefBytes, at[Stream] + places_at(p), at[Stream] + depths_at(p), at[Bins], at[Tiles], at[Light], at[Spans], at[Stream] + planes_at(p), at[Stream] + cuts_at(p)};
  const auto pair = [&](U a, U b) { all.push_back(a | Bytes(b) << 32); };
  pair(s.width, s.height), pair(U(p.cards.size()), words(p)), pair(std::bit_cast<U>(range[0]), std::bit_cast<U>(range[1])), pair(U(p.planes.size()), light.room);
  all.push_back(p.swept.empty() ? 0 : at[Stream] + swept_at(p)), all.insert(all.end(), {light.corners, light.places, light.there});
  all.insert(all.end(), products.begin(), products.end());
  if (row.bytes.empty()) return;  // the recording has stopped
  std::memcpy(row.bytes.data(), all.data(), all.size() * sizeof(Bytes));
  const abi::Addresses push{row.address, at[Ref], U(all.size()), 0};
  e.dispatch(pipeline, &push, sizeof push, (push.words + abi::kAddressWords - 1) / abi::kAddressWords);
}

void record_bins(gpu::PassEncoder& e, gpu::Pipeline* pipeline, const CardPictures& p, Bytes ref) {
  for (U i = 0; i < p.cards.size(); ++i)
    for (const auto& s : p.cards[i].shown) {
      const BinPush push{ref, i, s.product, s.x0, s.y0, s.x1, s.y1, s.x, s.y, s.across, 0};
      e.dispatch(pipeline, &push, sizeof push, ((s.x1 - s.x0 + 15) / 16 + 7) / 8, (s.y1 - s.y0 + 7) / 8);
    }
}

}  // namespace palladion::render::view3d::moment_step
