// engine.shutter's cards that are read as pictures (card_pictures.h): no view has them, since where a card lies is known at
// every moment; the pixels ask the cards themselves (shaders/view3d/moment_cards.slang). These are the slots and passes
// that this takes, in the order in which they run beside the node's own:
//
//   addresses   where all of this is, for the kernels
//   bins        a bit for each card that passes each 8 x 8 pixels within the shutter
//   ranks       after each view, before the next one's raster: how many cards lie before what a pixel shows, and a tile
//   (tiles)     the node's own (regions/shutter.slang, csCards), once it knows what a tile's reads can meet: whether the
//               tile has cards, whether they lie over all that the views show there, whether they hide it, or whether
//               something may lie before one of them; and at how many moments they are asked
//   light       of the tiles whose cards lie over all: their light, and what they let through at each moment
//   ranks_under as `ranks`, of the layer under the nearest surfaces
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/graph/exec.h"
#include "shutter_step.h"
#include "palladion/render/view3d/card_pictures.h"

namespace palladion::render::view3d::moment_step {
using U = std::uint32_t;
using Bytes = std::uint64_t;

enum Slot : U { Stream, Ref, Bins, Tiles, Light, Spans, Ranks, Front, Ranks1, Front1, RanksUnder, Behind, Behind1, BehindUnder, Table, kSlots };  // a view's two after the other's
constexpr U ranks(U view) { return Ranks + 2 * view; }
constexpr U front(U view) { return Front + 2 * view; }
constexpr U behind(U view) { return Behind + view; }  // of the cards that lean: one pixel where none does; the third of the layer under
bool leans(const CardPictures&);                      // whether some card does
std::vector<graph::SlotTemplate> slots();

struct Shape {
  U width, height;          // the picture's
  U margin;                 // of the views, on each side
  U room_width, room_height;  // of their textures
  U tiles() const { return ((width + 2 * margin + 15) / 16) * ((height + 2 * margin + 15) / 16); }
};
/// Of the slots from `base` on.
void sizes(const CardPictures&, const Shape&, U base, graph::Sizes&);
void upload(const CardPictures&, const Shape&, std::span<std::byte> to);

enum Pipeline : U { WriteAddresses, SortBins, RankPixels, RankUnder, AskLight, kPipelines };
/// `given`: the views are products of other nodes (engine.shutter.lookup).
std::vector<gpu::ComputePipelineDesc> pipelines(bool given = false);
std::vector<std::shared_ptr<const gpu::ShaderModule>> modules();

/// For a node that only asks which cards pass a pixel, and those (moment_cards.slang): Stream, Ref, Bins and Table of the
/// slots, in this order; how large each is; and what `record_addresses` takes for the others is 0.
inline constexpr std::array kAsks{Stream, Ref, Bins, Table};
std::array<Bytes, 4> asks_bytes(const CardPictures&, const Shape&);
/// The products of the pictures in the order of their numbers, by the inputs of `port`, which the pass names.
std::vector<Bytes> products(const CardPictures&, const shutter_step::Named&, U port);

inline constexpr U kMostSorts = 4096;  // dispatches of the pass that fills the bins: one for each part in view
/// What `ranks` has where a view shows nothing, or was not drawn.
U rank_of_nothing(const CardPictures&);
Bytes bin_bytes(const CardPictures&, const Shape&);
/// What is told of the light on a frame's cards, where some stand in the scene's (CardPictures::swept).
struct SheetLight {
  Bytes corners = 0, places = 0, there = 0;  // at the corners of their tiles, where else it was asked, and there (shadows::add_swept_light's products)
  U room = 0;                                // records of the last
};
SheetLight sheet_light(const shutter_step::Named&, U port);  // of none: nothing
/// `row`: the pass's table, Slot's Table. Their addresses by Slot, as far as Spans; `products`: of the pictures' products, in
/// the order of their numbers.
void record_addresses(gpu::PassEncoder&, gpu::Pipeline*, const graph::TableRow& row, const CardPictures&, const Shape&, std::span<const Bytes> slots, std::span<const Bytes> products, std::span<const float> range,
                      const SheetLight& light = {});
void record_bins(gpu::PassEncoder&, gpu::Pipeline*, const CardPictures&, Bytes ref);
struct RankPush {  // card_moments.slang's
  Bytes cards, tiles;  // `tiles`: those that the dispatch is for, or null for all
  U width, height, view;
  float range;
  U glass, pad;
  Bytes color, depth, layer, ranks, front, behind;
};
struct GivenRankPush {
  Bytes cards, tiles, samples;  // `samples`: the stored view's
  U width, height, view, records, glass, one_light;
  Bytes depth, ow, s, edge, layer, ranks, front, behind;
};
struct GivenUnderPush {
  Bytes cards, tiles;
  U width, height;
  float depth[2];
  Bytes near, ranks, behind;
};
struct LightPush {
  Bytes cards, listed;
  U across, down, margin, pad;
};

}  // namespace palladion::render::view3d::moment_step
