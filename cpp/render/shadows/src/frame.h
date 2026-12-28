// What a node's kernels read of the frame: trace.slang's records.
#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
#include <span>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/render/view3d/takes.h"

namespace palladion::render::shadows {

inline constexpr std::uint32_t kPoints = 256, kMoments = 8;

struct CastLamp {
  float at[3];
  std::uint32_t kind;  // 0 a sun, 1 a rectangle, 2 one that shines both ways, 3 a ball
  float u[3], half_u, v[3], half_v, away[3];
  std::uint32_t inside;  // its bit among put_insides' words, where it stands in something
};
static_assert(sizeof(CastLamp) == 64);
struct CastPoint {
  float lamp[2], pixel[2], moment, pad[3];
};
static_assert(sizeof(CastPoint) == 32);
struct Frame {
  view3d::SurfaceCamera camera;
  std::uint32_t lamps, rays, own, mask, room, list, turning, solid;
  float glass_lo[3];    // what everything translucent that casts lies within
  std::uint32_t apart;  // rays that ask it apart from what is opaque, or 0
  float glass_hi[3];
  std::uint32_t moves;  // bytes from here to put_after's second part
  std::uint32_t sheer;  // whether anything translucent casts: 1; and 2 more where some of it moves in the shutter
  std::uint32_t reach, insides;  // bytes from here to put_reach's words, or of many lamps to many.cpp's Many, and to put_insides'; 0: none
  std::uint32_t answers;  // bytes from here to put_answers' words, or 0
  CastLamp lamp[kMoments][kNodeLamps];
  CastPoint point[2][kPoints];
};
static_assert(sizeof(Frame) == 64 + 80 + 64 * 24 + 32 * 512);

/// A lamp as it stands at a shutter step.
CastLamp cast_lamp(const scene::Lamp&, std::size_t step);

/// What a node asks: of `lamps`, by their places in the frame's list, at a step or, `whole`, over all of them.
struct Asked {
  std::vector<std::uint32_t> lamps;
  std::uint32_t step = 0;
  bool whole = false;
};
void put_lamps(const scene::FrameDescription&, const Asked&, Frame&);
void put_points(Frame&);
/// Where what is translucent lies: of a frame's casters, by the CPU's data of them.
void put_glass(const rays::FrameData*, Frame&);
/// What the casters that light goes through take of it.
view3d::Takes taken_by(const scene::Scene3&);

/// What of a view at `step` moves in the shutter, where it is asked about over all of it.
struct Movers {
  bool any = false;                  // a thing that casts or is lit: a ray is of one moment then
  std::vector<std::uint32_t> draws;   // those whose surfaces move with a transform
  std::vector<std::uint32_t> shapes;  // those that change their shape: none of the others, though they may move as well
  bool copies = false;                // whether some draw is of copies that move: which do so and how the GPU alone knows
};
Movers movers(const scene::FrameDescription&, std::uint32_t step);
/// What follows Frame, as trace.slang has it: `taken` (taken_by's, or empty), and where `m.any` how each mover moves and
/// whose each of view3d::chunk_draws' chunks is. put_after sets Frame::moves, writes past the Frame that will be at `base`,
/// and gives the bytes, a multiple of 16. The view's data is read for `taken`'s images and, where `m.copies`, with `copies`.
std::size_t after_bytes(const view3d::Takes& taken, const Movers& m, std::size_t chunks);
std::size_t put_after(const scene::FrameDescription&, const view3d::FrameData*, std::uint32_t step, const view3d::Takes& taken, const Movers& m,
                      std::span<const std::uint32_t> chunks, const view3d::Copies* copies, Frame&, std::byte* base, std::span<const std::uint64_t> covers = {});

/// The numbers of the draws that some of a node's lamps stand in, each with the lamps' bits (CastLamp::inside): empty where none
/// of them stands in anything. And their words, one for each draw of the frame: how many bytes, a multiple of 16; written.
std::vector<std::array<std::uint32_t, 2>> insides(const scene::Scene3&, const std::vector<std::uint32_t>& lamps);
std::size_t insides_bytes(std::uint32_t draws);
void put_insides(std::span<const std::array<std::uint32_t, 2>>, std::byte* to);

/// Which of a node's lamps are for what: `chunks`, view3d::chunk_draws', with their bits in the place of a draw's number
/// (trace.slang, lightsOf), and all of them of a copy's; empty where each is for everything.
std::vector<std::uint32_t> lights_of(const scene::Scene3&, std::span<const std::uint32_t> lamps, std::span<const std::uint32_t> chunks);
/// Whether some of the lamps are not for everything.
bool lights_some(const scene::Scene3&, std::span<const std::uint32_t> lamps);

/// Whether a lamp that casts differs within the shutter: a shadow then goes past though no thing does.
bool lamps_move(const scene::FrameDescription&);
/// engine.many_lamps' part of add_shares, and its kind.
graph::NodeRef add_many(graph::GraphBuilder&, const scene::FrameDescription&, graph::NodeRef surfaces, std::span<const CastScenes> scenes, std::uint32_t step,
                        bool whole, float opacity);
void register_many(graph::Registry&);

/// The draws that answer light by colours of their own (scene::answers_light): their colours step where a shadow's edge is, so
/// what is left of its grain shows, and they may shine where the lamp stands behind them. Those are asked from its side.
/// Where copies are among them, draw_count too, which stands for every copy.
std::vector<std::uint32_t> answering(const scene::Scene3&);
/// Of each of view3d::chunk_draws' chunks whether its draw is one of them; a multiple of 16 bytes, given back.
std::size_t put_answers(std::span<const std::uint32_t> draws, std::span<const std::uint32_t> chunks, std::byte* to);
std::size_t answers_bytes(std::size_t chunks);

/// from_first.slang's: where the first view of a shutter had what the second shows. Then, where some draw moves between
/// their steps, twelve floats a draw, and view3d::chunk_draws.
struct Was {
  float place[3][4];
  view3d::SurfaceCamera camera;
  std::uint32_t moves, draws, pad[2];
  view3d::abi::CopiedPlaces copies;
};
static_assert(sizeof(Was) == 48 + 64 + 16 + 80);
bool moved(const scene::Scene3&, std::uint32_t step, std::uint32_t from);
/// Of them, whether copies do, whose places the product of engine.copies has.
bool copies_moved(const scene::Scene3&, std::uint32_t step, std::uint32_t from);
/// Those twelve, which leave copies where they are: three rows a draw that take a point of its from where it is at `step` to where it is at `from`.
void put_carries(const scene::Scene3&, std::uint32_t step, std::uint32_t from, std::byte* to);
void put_was(const view3d::SurfaceCamera& first, const scene::Scene3&, std::uint32_t step, std::uint32_t from,
             std::span<const std::uint32_t> chunks, const view3d::Copies* copies, std::byte* to);

/// What a node of the graph is told of all this, so that its key says what its answer hangs on.
ir::Hash hash_of(const void* data, std::size_t bytes);
/// What put_lamps gives, but for the camera and the points; what the lamps stand in, and what each lights.
ir::Hash lamps_hash(const scene::FrameDescription&, const Asked&);
struct Reads {
  ir::Hash through{};  // what the translucent casters take, for the nodes that have some; none where nothing translucent casts
  ir::Hash moving{};   // where what moves is, at each step; none where nothing does or the view asks for one step alone
  bool copies = false;  // whether copies move, whose places the product of engine.copies has
};
Reads reads_of(const scene::FrameDescription&, std::span<const CastScenes>, std::uint32_t step, bool whole);
/// The ports of what is in the way of a node's lamps and of the copies' places. The second throws std::invalid_argument where the frame
/// needs a node that is not there.
std::vector<graph::Input> inputs_of(const CastScenes&), copies_of(const Reads&, std::span<const CastScenes>);
/// The last port of every node here that asks rays: the drawings on unseen sheets (scene::FrameDescription::covers), where one can be in a way. What they show and how
/// fine they are is in Reads::through, so a frame without them has the hashes that it had before the port. Every pass whose rays may read them says so,
/// after all else that it uses. And their handles, which are the last that such a node's CPU work is given.
std::vector<graph::Input> covers_of(const CastScenes&);
graph::PortDecl covers_port();
void use_covers(std::vector<graph::UseTemplate>& uses, const graph::NodeShape&);
std::span<const std::uint64_t> covers_in(const graph::CpuContext&);

/// placed.cpp's part of register_shadows, and clouds.cpp's.
void register_placed(graph::Registry&);
void register_sheets(graph::Registry&);  // sheets.cpp
void register_clouds(graph::Registry&);

}  // namespace palladion::render::shadows
