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
constexpr Bytes kRefBytes = 96;  // moment_cards.slang's Cards, before the products' addresses
struct Card {
  float turn[kMoments][4], from[kMoments][2];
  U place, pad[3];
};
static_assert(sizeof(Card) == 208);
struct BinPush {
  Bytes cards;
  U card, product, x0, y0, x1, y1, x, y, across, pad;
};
static_assert(sizeof(BinPush) == shaders::push::card_moments::bin::size);
static_assert(sizeof(RankPush) == shaders::push::card_moments::g::size);
static_assert(sizeof(LightPush) == shaders::push::card_moments::l::size);

U words(const CardPictures& p) { return p.tiles ? U(p.cards.size() + 31) / 32 : 0; }
Bytes depths_at(const CardPictures& p) { return p.cards.size() * sizeof(Card); }
Bytes places_at(const CardPictures& p) { return (depths_at(p) + p.cards.size() * 2 * sizeof(float) + 15) & ~Bytes(15); }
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
  out.push_back({"cards.table", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  return out;
}

U rank_of_nothing(const CardPictures& p) { return U(p.cards.size()) << 11 | U(p.cards.size()); }  // moment_cards.slang's kRankBits

Bytes bin_bytes(const CardPictures& p, const Shape& s) {
  const U n = words(p);
  return Bytes((s.width + 7) / 8) * ((s.height + 7) / 8) * std::max(1u, n + (n > 1)) * sizeof(U);
}

void sizes(const CardPictures& p, const Shape& s, U base, graph::Sizes& to) {
  to.slots.resize(base + kSlots), to.extents.resize(base + kSlots, {0, 0});
  to.slots[base + Stream] = places_at(p) + p.words.size() * sizeof(U);
  to.slots[base + Ref] = kRefBytes + p.products() * sizeof(Bytes);
  to.slots[base + Table] = to.slots[base + Ref];
  to.slots[base + Bins] = bin_bytes(p, s);
  to.slots[base + Tiles] = Bytes(2 * s.tiles() + 4) * sizeof(U);
  to.slots[base + Light] = Bytes(s.width) * s.height * 16;
  to.slots[base + Spans] = Bytes(2) * s.tiles() * sizeof(U);
  for (U t : {Ranks, Front, Ranks1, Front1, RanksUnder}) to.extents[base + t] = {s.room_width, s.room_height};
}

void upload(const CardPictures& p, const Shape&, std::span<std::byte> to) {
  const std::size_t n = p.cards.size();
  std::vector<float> depths(2 * n);
  for (std::size_t i = 0; i < n; ++i) {
    const auto& c = p.cards[i];
    Card o{};
    if (!c.shown.empty())
      for (U k = 0; k < kMoments; ++k) {
        const auto cells = coverage2d::maps::inverse(c.moments[k]);
        if (!cells) continue;
        for (int a = 0; a < 4; ++a) o.turn[k][a] = float((*cells)[std::size_t(a)]);
        for (std::size_t a = 0; a < 2; ++a) o.from[k][a] = float(.5 * ((*cells)[a] + (*cells)[2 + a]) + (*cells)[4 + a]);
      }
    o.place = c.table;
    std::memcpy(to.data() + i * sizeof o, &o, sizeof o);
    // Two cards that pass each other in depth within the shutter stay in the first view's order.
    for (std::size_t v = 0; v < 2; ++v) depths[v * n + i] = i ? std::min(depths[v * n + i - 1], c.depths[v]) : c.depths[v];
  }
  std::memcpy(to.data() + depths_at(p), depths.data(), depths.size() * sizeof(float));
  std::memcpy(to.data() + places_at(p), p.words.data(), p.words.size() * sizeof(U));
}

std::vector<std::shared_ptr<const gpu::ShaderModule>> modules() { return {shaders::addresses(), shaders::card_moments()}; }
std::vector<gpu::ComputePipelineDesc> pipelines() {
  std::vector<gpu::ComputePipelineDesc> out{id_step::addresses_pipeline()};
  for (const auto& [entry, label] : {std::pair{"csCardBins", "cards.bins"}, {"csCardRanks", "cards.ranks"}, {"csCardRanksUnder", "cards.ranks.under"}, {"csCardLight", "cards.light"}})
    out.push_back(gpu::ComputePipelineDesc{shaders::card_moments(), entry, std::string("shutter.") + label});
  return out;
}

void record_addresses(gpu::PassEncoder& e, gpu::Pipeline* pipeline, const graph::TableRow& row, const CardPictures& p, const Shape& s, std::span<const Bytes> at, std::span<const Bytes> products, std::span<const float> range) {
  std::vector<Bytes> all{at[Stream], at[Ref] + kRefBytes, at[Stream] + places_at(p), at[Stream] + depths_at(p), at[Bins], at[Tiles], at[Light], at[Spans]};
  const auto pair = [&](U a, U b) { all.push_back(a | Bytes(b) << 32); };
  pair(s.width, s.height), pair(U(p.cards.size()), words(p)), pair(std::bit_cast<U>(range[0]), std::bit_cast<U>(range[1])), pair(0, 0);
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
