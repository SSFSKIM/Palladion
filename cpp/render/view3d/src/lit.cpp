#include "palladion/ir/light.h"
#include "palladion/render/view3d/sent_grid.h"
#include "palladion/render/view3d/lit.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>

#include "lit_step.h"
#include "palladion/graph/graph.h"
#include "palladion/render/light/lamps.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/surfaces.h"

namespace palladion::render::view3d {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;

std::vector<U> casting_lamps(const scene::Scene3& s) {
  std::vector<U> out;
  for (U k = 0; k < s.lamps.size(); ++k) {
    const scene::Lamp& l = s.lamps[k];
    const bool shines = std::ranges::any_of(l.value.values, [](const auto& v) { return !ir::same_light(v, scene::LampValue{}); });
    if (l.casts_shadows && shines && ir::is_lamp(l.kind)) out.push_back(k);
  }
  return out;
}

bool has(const scene::Scene3& s, schema::LightKind kind) {
  return std::ranges::any_of(s.lamps, [&](const scene::Lamp& l) { return l.kind == kind; });
}
bool has_panel(const scene::Scene3& s) {
  return std::ranges::any_of(s.lamps, [](const scene::Lamp& l) { return l.kind != schema::LightKind::Directional || l.window(); });
}
bool needs_whole(const scene::Scene3& s) {
  return s.lamps.size() > kMaxLights || has_panel(s) || reach_bytes(s) || lit_apart(s) || has_layers(s) || std::ranges::any_of(s.lamps, [](const scene::Lamp& l) {
           return (l.kind == schema::LightKind::Directional && l.angular_size != 0 && l.angular_size != float(ir::kSunAngularSize)) ||
                  std::ranges::any_of(l.value.values, [](const scene::LampValue& v) { return v.specular != 1 || v.diffuse != 1; });
         });
}
// engine.view3d has a sky by its mean and its slopes, and mirrors what it has in the direction of a surface's normal.
bool needs_lit(const scene::Scene3& s) { return needs_whole(s) || sky_by_side(s); }

namespace {
// Whether a draw is in a lamp's way, by its row; what the lamp stands in is in it, and its rays go on through that.
bool in_way(const scene::Scene3& s, U lamp, U draw) {
  return s.lamps_of.empty() || (s.lamps_at(draw).casts >> lamp & 1) || std::ranges::binary_search(s.lamps[lamp].stands_in, draw);
}
// Whether two lamps have the same in their way. Draws are looked at only where their row doesn't tell.
bool same_way(const scene::Scene3& s, U a, U b) {
  const bool stands = !s.lamps[a].stands_in.empty() || !s.lamps[b].stands_in.empty();
  for (std::size_t r = 0; r < s.draw_lamps.size(); ++r) {
    const std::uint64_t casts = s.draw_lamps[r].casts;
    const bool alike = (casts >> a & 1) == (casts >> b & 1);
    if (alike && ((casts >> a & 1) || !stands)) continue;
    if (!stands) return false;
    for (U d = 0; d < s.draw_count; ++d)
      if (s.lamps_of[d] == r + 1 && in_way(s, a, d) != in_way(s, b, d)) return false;
  }
  return true;
}
}  // namespace

ManyPlaces ManyPlaces::of(U width, U height) {
  ManyPlaces t;
  t.across = (width + 7) / 8, t.down = (height + 7) / 8;
  const Bytes tiles = Bytes(t.across) * t.down;
  t.blocks = kManyTileBytes * tiles, t.alone = t.blocks + 4 * kManyBlockBytes * tiles;
  return t;
}
bool many_lamps(const scene::Scene3& s) {
  // By the lamps that there are and not by those that shine now, so that a frame in which one goes on is made as the one before.
  if (!kManyDrawn || casting_lamps(s).empty()) return false;
  return has(s, schema::LightKind::Ball) || s.lamps.size() > kMaxLights || share_nodes(s).size() > kMostNodes;
}

bool nodes_hold(const scene::Scene3& s) { return s.lamps.size() <= kMaxLights && share_nodes(s).size() <= kMostNodes; }

std::vector<std::vector<U>> share_nodes(const scene::Scene3& s, U most) {
  std::vector<std::vector<U>> out;
  for (const U lamp : casting_lamps(s)) {
    const auto at = std::ranges::find_if(out, [&](const std::vector<U>& node) { return node.size() < most && same_way(s, node[0], lamp); });
    if (at == out.end()) out.push_back({lamp});
    else at->push_back(lamp);
  }
  return out;
}
std::vector<std::uint8_t> share_casters(const scene::Scene3& s, std::span<const U> lamps) {
  if (s.lamps_of.empty()) return {};
  std::vector<std::uint8_t> out(s.draw_count);
  for (U d = 0; d < s.draw_count; ++d) out[d] = in_way(s, lamps[0], d);
  if (std::ranges::all_of(out, [](std::uint8_t in) { return in != 0; })) out.clear();
  return out;
}

std::array<U, 2> shares_where(const scene::Scene3& s) {
  std::array<U, 2> out{};
  U node = 0;
  for (const auto& lamps : share_nodes(s)) {
    for (U k = 0; k < lamps.size(); ++k)
      if (lamps[k] < 8) out[lamps[k] >> 2] |= (1 + kNodeLamps * node + k) << 8 * (lamps[k] & 3);
    ++node;
  }
  return out;
}

namespace {
constexpr std::size_t kReachRows = 2;  // reach.slang's
bool lights_apart(const scene::Scene3& s) {
  return std::ranges::any_of(s.draw_lamps, [&](const ir::DrawLamps& r) { return r.lights != ir::all_lamps(s.lamps.size()); });
}
}  // namespace
std::size_t reach_bytes(const scene::Scene3& s) {
  return lights_apart(s) ? (4 * (kReachRows + 4 * (1 + s.draw_lamps.size())) + 2 * s.lamps_of.size() + 15) / 16 * 16 : 0;
}
void put_reach(const scene::Scene3& s, std::byte* to) {
  if (!lights_apart(s)) return;
  const std::size_t rows = s.draw_lamps.size() + 1;
  std::vector<U> words(kReachRows + 4 * rows);
  words[0] = U(words.size());
  for (std::size_t r = 0; r < rows; ++r) {
    const std::uint64_t all = ir::all_lamps(s.lamps.size());
    const ir::DrawLamps at = r ? s.draw_lamps[r - 1] : ir::DrawLamps{all, all};
    const U row[4]{U(at.lights), U(at.lights >> 32), U(at.casts), U(at.casts >> 32)};
    std::ranges::copy(row, words.begin() + std::ptrdiff_t(kReachRows + 4 * r));
  }
  std::memset(to, 0, reach_bytes(s));
  std::memcpy(to, words.data(), words.size() * 4);
  std::memcpy(to + words.size() * 4, s.lamps_of.data(), s.lamps_of.size() * 2);
}

namespace lit_step {
namespace {
// lamps_of.slang's.
struct Round {  // LitRound there
  Bytes rest = 0, part = 0, a = 0, b = 0;  // an address, handles; 0: all of it arrives
  U room = 0, size = 0;                    // records of the first; the picture's, width | height << 16
  Bytes knots = 0;                         // an address; 0: the textures have every pixel's
};
struct Mirror {  // LitMirror there
  Bytes rest = 0, first = 0;
  U room = 0, pad[3] = {};
};
struct Lit {
  Bytes camera = 0;
  U lamps = 0, kinds = 0;
  Surfaces surfaces;
  LampShares shares;
  ManyShares many;
  Round around;
  U material_room = 0;                          // records of the next
  U reach = 0;                                  // bytes from `camera`
  Bytes material_rest = 0, material_first = 0;  // an address, a handle
  Bytes moved = 0;                              // an address, or null
  Mirror mirror, thrown;
  Bytes through_heads = 0, through_entries = 0, through_looks = 0;
  Bytes sheets = 0, sheet_pixels = 0;  // LitSheets: addresses, and of each node of lamps its cells' shares and its pixels'
  Bytes sheet_shares[kMostNodes][2]{};
  U sheet_room = 0, pad = 0;  // of the pixels'
  Bytes sent = 0, linear = 0;  // handles
};
static_assert(sizeof(Lit) == kLitWords * sizeof(Bytes));
struct FrontLit {  // Front there, by a draw's class (surfaces.h, kFrontSurfaces); of the clear solids', what is seen in them
  Surfaces surfaces[kFrontClasses];
  LampShares shares[kFrontClear];
  ManyShares many[2];
  Round around[kFrontClear];
  Mirror clear;
};
static_assert(sizeof(FrontLit) == kFrontWords * sizeof(Bytes));
constexpr U kCone = 1u << 7;   // of Lit::kinds: a ball is held to a cone
constexpr U kDrawn = 1u << 11;  // of Lit::kinds: a surface's gloss is drawn out
constexpr U kApart = 1u << 10;  // of Lit::kinds: what is mirrored of the light from all round is another than the matte parts get
constexpr U kFrontOf[kFrontClasses] = {1u << 8, 1u << 9, 1u << 14};  // of Lit::kinds: the FrontLit has its class
constexpr U kMany = 1u << 12;  // of Lit::kinds: `many` has the lamps' shares, and not `shares`; and the next bit of the FrontLit's

// The classes whose nearest surfaces the frame has, in order: a product each in the port. The clear solids' where the node is told what
// is seen in them; else their fragments are thin films.
std::vector<U> classes(const FrameData& f, bool clear) {
  std::vector<U> out;
  for (U of = 0; of < (clear ? kFrontClasses : kFrontClear); ++of)
    if (f.front(of).count || f.front_copies(of)) out.push_back(of);
  return out;
}
constexpr U kSeen[] = {SurfacesK, SurfacesS, SurfacesMore, SurfacesRest}, kShare[] = {LampSharesLight, LampSharesRest}, kManyShare[] = {ManyLight, ManyRest, ManyTables},
            kRound[] = {AroundLightPart, AroundA, AroundB, AroundRest}, kMirror[] = {MirrorLight, MirrorRest}, kMade[] = {MaterialsFirst, MaterialsRest}, kThrough[] = {ThroughHeads, ThroughEntries, ThroughLooks};

void read(PassTemplate& pass, const NodeShape& node, U port, std::span<const U> components, U stage) {
  if (port >= node.inputs.size()) return;  // engine.materials' has two
  for (U e = 0; e < node.inputs[port].size(); ++e) {
    if (node.inputs[port][e].form == kSentGridForm) {
      if (e + 1 != node.inputs[port].size()) throw std::logic_error("a lit view's grid of what surfaces send on is not the last of its port");
      pass.uses.push_back({SlotRef::input(port, std::int32_t(e), 0), gpu::Access::Read, stage});
      continue;
    }
    for (const U component : components) pass.uses.push_back({SlotRef::input(port, std::int32_t(e), component), gpu::Access::Read, stage});
    if (node.inputs[port][e].form == kKnottedForm) pass.uses.push_back({SlotRef::input(port, std::int32_t(e), AroundKnots), gpu::Access::Read, stage});
  }
}
void read_shares(PassTemplate& pass, const NodeShape& node, U port, U stage) {
  const bool many = port < node.inputs.size() && !node.inputs[port].empty() && node.inputs[port][0].form == kManySharesForm;
  read(pass, node, port, many ? std::span<const U>(kManyShare) : std::span<const U>(kShare), stage);
}
}  // namespace

void uses(PassTemplate& pass, const NodeShape& node) {
  read(pass, node, Seen, kSeen, gpu::kStageCompute);
  if (constexpr U moved[] = {SurfacesMoved}; !node.inputs[Formulas].empty()) read(pass, node, Seen, moved, gpu::kStageCompute);
  read_shares(pass, node, Shares, gpu::kStageCompute);
  read(pass, node, AllRound, kRound, gpu::kStageCompute);
  read(pass, node, Mirrored, kMirror, gpu::kStageCompute);
  read(pass, node, Thrown, kMirror, gpu::kStageCompute);
  if (node.kind != kLit && node.kind != kLitClean) read(pass, node, Materials, kMade, gpu::kStageCompute);  // theirs there are the pictures of cards
}
// What the view's surfaces send on, once for a pass and stage.
void read_grid(PassTemplate& pass, const NodeShape& node, U stage) {
  if (node.inputs[AllRound].empty() || node.inputs[AllRound].back().form != kSentGridForm) return;
  const SlotRef sent = SlotRef::input(AllRound, std::int32_t(node.inputs[AllRound].size()) - 1, 0);
  if (std::ranges::none_of(pass.uses, [&](const UseTemplate& u) { return u.slot == sent && u.stages == stage; })) pass.uses.push_back({sent, gpu::Access::Read, stage});
}
void front_uses(PassTemplate& pass, const NodeShape& node, U stage) {
  read(pass, node, Front, kSeen, stage);
  read_shares(pass, node, FrontShares, stage);
  read(pass, node, FrontAround, kRound, stage);
  read(pass, node, Clear, kMirror, stage);
  if (const U port = through_port(node.kind)) read(pass, node, port, kThrough, stage);
  read_grid(pass, node, stage);
}
void sheet_uses(PassTemplate& pass, const NodeShape& node) {
  constexpr U one[] = {0};
  const U port = sheets_port(node.kind);
  if (!port || node.inputs.at(port).empty()) return;
  read(pass, node, port, one, gpu::kStageCompute);
  read_grid(pass, node, gpu::kStageCompute);
}
U sheets_port(std::string_view kind) { return kind == kLit || kind == kLitClean ? U(Materials) + 2 : kind == kMaterialLit || kind == kMaterialLitClean ? U(Materials) + 4 : 0; }
U through_port(std::string_view kind) { return kind == kMaterialLit || kind == kMaterialLitClean || kind == kWideMaterialLit || kind == kShutterMaterialGlass ? U(Materials) + 1 : 0; }
bool makes_through(std::string_view kind) { return kind == kThroughMaterials || kind == kWideThroughMaterials; }

std::string refusal(const SizeContext& c, const FrameData& f) {
  const std::size_t have = c.nodes.front()->inputs.at(Shares).size(), want = many_lamps(*f.source->scene3) ? 1 : share_nodes(*f.source->scene3).size();
  const std::size_t n = c.nodes.front()->inputs.at(AllRound).size(), grid = sends(*f.source->scene3);
  if (n < grid) return "a lit view has no grid of what its surfaces send on (engine.sent_grid), which its frame says it has";
  if (n - grid > (f.view3d.around.empty() ? 0u : 1u))
    return "a lit view has " + std::to_string(n - grid) + " products of the light from all round, which its frame does not say it has";
  if (const auto& in = c.nodes.front()->inputs; in.at(Mirrored).size() > n - grid)
    return "a lit view has " + std::to_string(in[Mirrored].size()) + " products of what is mirrored of the light from all round, and " + std::to_string(n - grid) + " of that light";
  if (const auto& in = c.nodes.front()->inputs; in.size() > Front) {
    const std::size_t front = in[Front].size(), shares = in[FrontShares].size(), around = in[FrontAround].size(), clear = in[Clear].size();
    const auto which = classes(f, clear != 0);
    if (front && front != which.size())
      return "a lit view has " + std::to_string(front) + " products of its nearest transparent surfaces, not one for each class that it has";
    if (clear && (clear > 1 || !front || which.back() != kFrontClear))
      return "a lit view has " + std::to_string(clear) + " products of what is seen in its clear solids";
    if ((shares && shares != (front - clear) * want) || (around && (around != front - clear || f.view3d.around.empty())))
      return "a lit view's transparent surfaces have " + std::to_string(shares) + " products of lamps' shares and " + std::to_string(around) + " of the light from all round, which are not theirs";
  }
  if (!have || (have == want && have <= kMostNodes)) return "";
  return "a lit view has " + std::to_string(have) + " products of its lamps' shares, not " + std::to_string(want) + " of at most " + std::to_string(kMostNodes);
}

std::string needed(const FrameData& f) {
  return has_panel(*f.source->scene3) ? "tier1.lamps: a Rectangle or a Ball light is drawn where shadows are, by engine.lit3d alone" : "";
}

namespace {
light::Vec3 unit_of(const scene::Vec3& v) {
  const double n = std::hypot(double(v[0]), double(v[1]), double(v[2]));
  return n > 0 ? light::Vec3{float(v[0] / n), float(v[1] / n), float(v[2] / n)} : light::Vec3{};
}
// The see-through draws that stand in light's way, as boxes: which one a lamp stands in. The smallest, where it is in several.
struct SeenThrough {
  struct Box {
    std::array<double, 12> to{};  // the scene's space to that where the box is 0 to 1, by rows
    double size = 0;
    U draw = 0;
  };
  std::vector<Box> boxes;
  SeenThrough(const FrameData& f, U step) {
    const scene::Scene3& s = *f.source->scene3;
    if (std::ranges::none_of(s.lamps, [](const scene::Lamp& l) { return l.kind == schema::LightKind::Ball || l.kind == schema::LightKind::Rectangle; })) return;
    s.each_draw([&](U k, const scene::Draw3& d) {
      if (!d.translucent || !d.casts_shadows || d.kind != scene::Draw3::Kind::Mesh) return;
      const regions::Box& has = f.mesh(k).bounds;
      const scene::Mat4 m = seen_from(d.model.at(std::min<std::size_t>(step, d.model.size() - 1)), s.origin);
      std::array<std::array<double, 3>, 3> side{};
      std::array<double, 3> from{m[12], m[13], m[14]};
      for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r) side[c][r] = m[4 * c + r] * (double(has.hi[c]) - has.lo[c]), from[r] += m[4 * c + r] * double(has.lo[c]);
      const auto cross = [](const std::array<double, 3>& a, const std::array<double, 3>& b) {
        return std::array<double, 3>{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
      };
      const auto dot = [](const std::array<double, 3>& a, const std::array<double, 3>& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
      const double size = dot(side[0], cross(side[1], side[2]));
      if (!(std::abs(size) > 0)) return;  // flat, or of no size: nothing stands in it
      Box b{{}, std::abs(size), k};
      for (int c = 0; c < 3; ++c) {
        const auto up = cross(side[(c + 1) % 3], side[(c + 2) % 3]);
        for (int r = 0; r < 3; ++r) b.to[4 * c + r] = up[r] / size;
        b.to[4 * c + 3] = -dot(up, from) / size;
      }
      boxes.push_back(b);
    });
  }
  U of(const light::Vec3& at) const {
    const Box* in = nullptr;
    for (const Box& b : boxes) {
      bool here = true;
      for (int c = 0; here && c < 3; ++c) {
        const double x = b.to[4 * c] * at[0] + b.to[4 * c + 1] * at[1] + b.to[4 * c + 2] * at[2] + b.to[4 * c + 3];
        here = x > 0 && x < 1;
      }
      if (here && (!in || b.size < in->size)) in = &b;
    }
    return in ? in->draw + 1 : 0;
  }
};
bool lobes(const FrameData& f) { return has_panel(*f.source->scene3) || !f.view3d.around.empty(); }
}  // namespace

namespace {
// The camera, the lamps and the light from all round, and then the lobes' table.
Bytes with_lobes(const FrameData& f) {
  return camera_lamps_bytes(f) + (f.view3d.around.empty() ? 0 : sizeof(AroundLight)) +
         (lobes(f) ? light::lobe_table().size_bytes() : 0);
}
// And what is mirrored of that light, where it is another; before the reach of the lamps, which comes last.
Bytes with_glints(const FrameData& f) { return with_lobes(f) + (f.view3d.glints.empty() ? 0 : sizeof(GlintLight)); }
// And the table for gloss that is drawn out.
Bytes plain_bytes(const FrameData& f) { return with_glints(f) + (drawn_out(*f.source->scene3) ? (light::drawn_table().size_bytes() + 15) / 16 * 16 : 0); }
}  // namespace
// The records of its sheets come last.
static Bytes sheets_at(const FrameData& f) { return plain_bytes(f) + reach_bytes(*f.source->scene3); }
Bytes bytes(const FrameData& f) { return sheets_at(f) + (f.sheets() ? f.sheets()->sheets.size() * sizeof(CardPictures::Sheet) : 0); }
Bytes glints_at(const FrameData& f) { return f.view3d.glints.empty() ? sizeof(SurfaceCamera) + f.view3d.lights * sizeof(light::LampRecord) : with_lobes(f); }
Bytes reach_at(const FrameData& f) { return reach_bytes(*f.source->scene3) ? plain_bytes(f) : 0; }

bool whole(const FrameData& f) { return needs_whole(*f.source->scene3); }
WholeAt whole_at(const FrameData& f, Bytes records) {
  WholeAt out;
  out.lamps = U(records + sizeof(SurfaceCamera)) | (f.view3d.glints.empty() ? 0u : 1u);
  if (lobes(f)) out.lobes = U(records + with_lobes(f) - light::lobe_table().size_bytes());
  if (reach_bytes(*f.source->scene3)) out.reach = U(records + plain_bytes(f));
  return out;
}

Bytes camera_lamps_bytes(const FrameData& f) { return sizeof(SurfaceCamera) + f.view3d.lights * sizeof(light::LampRecord); }
void put_camera_lamps(const FrameData& f, U k, U light, U width, std::byte* to, std::optional<U> stand) {
  const auto& cameras = f.source->view->steps;
  const SurfaceCamera camera = surface_camera(cameras[std::min<std::size_t>(k, cameras.size() - 1)], f.width, f.height, (width - f.width) / 2);
  std::memcpy(to, &camera, sizeof camera);
  to += sizeof camera;
  // The step's own light, exposed as the step has it, with the size that the scene gives the lamp.
  const StepUniforms& step = f.view3d.steps.at(light);
  const U then = std::min(stand.value_or(light), f.view3d.steps3d - 1);
  const SeenThrough through(f, then);
  for (U l = 0; l < f.view3d.lights; ++l) {
    const scene::Lamp& of = f.source->scene3->lamps[l];
    // Where it stands: at a step at which it is out, as in the mean of the steps, where it was or will be.
    const scene::LampValue* v = &of.value.at(then);
    if (ir::same_light(*v, scene::LampValue{})) v = &*std::ranges::find_if_not(of.value.values, [](const auto& x) { return ir::same_light(x, scene::LampValue{}); });
    const light::Vec3 much = f.view3d.lamp_light.at(std::size_t(light) * f.view3d.lights + l);
    const light::LampRecord whole =
        of.kind == schema::LightKind::Rectangle ? light::rectangle(v->place, of.width, of.height, of.two_sided, much, 1, 1)
        : of.kind == schema::LightKind::Ball
            ? light::ball(v->at, v->radius, {-v->direction[0], -v->direction[1], -v->direction[2]}, v->angle, v->softness, much, 1, 1)
        : of.window() ? light::window(unit_of(v->direction), of.width, of.height, much, 1, 1)
            : light::directional(!stand && l < kMaxLights ? light::Vec3{step.lightDir[l][0], step.lightDir[l][1], step.lightDir[l][2]} : unit_of(v->direction), much, 1, of.angular_size, 1);
    const scene::LampValue& shines = stand ? of.value.at(std::min(light, f.view3d.steps3d - 1)) : *v;
    light::LampRecord lamp = light::with_parts(whole, shines.diffuse, shines.specular);
    if (!of.window() && (lamp.kind == light::kRectangle || lamp.kind == light::kSphere)) lamp.flags |= through.of(lamp.at) << light::kWithinFrom;
    std::memcpy(to, &lamp, sizeof lamp);
    to += sizeof lamp;
  }
}
void put(const FrameData& f, U k, U light, U width, std::byte* to, std::optional<U> stand) {
  put_camera_lamps(f, k, light, width, to, stand);
  to += camera_lamps_bytes(f);
  if (!f.view3d.around.empty()) std::memcpy(to, &f.view3d.around.at(light), sizeof(AroundLight)), to += sizeof(AroundLight);
  if (const auto table = light::lobe_table(); lobes(f)) std::memcpy(to, table.data(), table.size_bytes()), to += table.size_bytes();
  if (!f.view3d.glints.empty()) {
    GlintLight glints = f.view3d.glints.at(light);
    f.put_sky(glints.picture);
    std::memcpy(to, &glints, sizeof glints), to += sizeof glints;
  }
  if (drawn_out(*f.source->scene3)) std::memcpy(to, light::drawn_table().data(), light::drawn_table().size_bytes()), to += plain_bytes(f) - with_glints(f);
  put_reach(*f.source->scene3, to);
  if (const auto* p = f.sheets()) std::memcpy(to + reach_bytes(*f.source->scene3), p->sheets.data(), p->sheets.size() * sizeof(CardPictures::Sheet));
}

// All of it but what arrives and at what.
static Lit lamps_of(const FrameData& f, Bytes camera) {
  Lit lit;
  lit.camera = camera, lit.lamps = f.view3d.lights;
  if (has(*f.source->scene3, schema::LightKind::Rectangle) || std::ranges::any_of(f.source->scene3->lamps, &scene::Lamp::window)) lit.kinds |= 1u << light::kRectangle;
  if (has(*f.source->scene3, schema::LightKind::Ball)) lit.kinds |= 1u << light::kSphere;
  const auto cone = [](const scene::LampValue& v) { return v.direction != scene::Vec3{}; };
  if (std::ranges::any_of(f.source->scene3->lamps, [&](const scene::Lamp& l) { return l.kind == schema::LightKind::Ball && std::ranges::any_of(l.value.values, cone); }))
    lit.kinds |= kCone;
  if (!f.view3d.around.empty()) lit.kinds |= 1u << light::kSky;
  if (!f.view3d.glints.empty()) lit.kinds |= kApart;
  if (drawn_out(*f.source->scene3)) lit.kinds |= kDrawn;
  if (reach_bytes(*f.source->scene3)) lit.reach = U(plain_bytes(f));
  return lit;
}
std::vector<Bytes> head_of_places(const FrameData& f, Bytes camera, std::span<const Bytes> shares, Bytes sent) {
  Lit lit = lamps_of(f, camera);
  if (sent) lit.sent = sent, lit.linear = f.smooth();
  if (!shares.empty()) lit.shares.where = shares_where(*f.source->scene3);
  for (std::size_t k = 0; k < shares.size() && k < kMostNodes; ++k) lit.sheet_shares[k][0] = shares[k];
  std::vector<Bytes> words(kLitWords);
  std::memcpy(words.data(), &lit, sizeof lit);
  return words;
}

std::vector<Bytes> head(const RecordContext& c, const gpu::PassEncoder& e, const FrameData& f, Bytes camera) {
  const auto use = [&](U port, U element, U component) {
    const auto it = std::ranges::find(c.tmpl.uses, SlotRef::input(port, std::int32_t(element), component), &UseTemplate::slot);
    return c.uses[std::size_t(it - c.tmpl.uses.begin())].at(0);
  };
  Lit lit = lamps_of(f, camera);
  const auto& in = c.nodes.front()->inputs;
  const auto surfaces = [&](U port, U k) {
    return Surfaces{e.address(use(port, k, SurfacesRest)), e.handle(use(port, k, SurfacesK)), e.handle(use(port, k, SurfacesS)), e.handle(use(port, k, SurfacesMore))};
  };
  const auto bytes_of = [&](U at) { return c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + at].slot].bytes; };
  const auto round = [&](U port, U k) {
    const U rest = use(port, k, AroundRest);
    const U light = use(port, k, AroundLightPart);
    const auto& of = c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + light].slot];
    const bool knotted = std::ranges::contains(c.tmpl.uses, SlotRef::input(port, std::int32_t(k), AroundKnots), &UseTemplate::slot);
    return Round{e.address(rest), e.handle(light), e.handle(use(port, k, AroundA)), e.handle(use(port, k, AroundB)), U(bytes_of(rest) / kAroundBytes),
                 of.texture.width | of.texture.height << 16, knotted ? e.address(use(port, k, AroundKnots)) : 0};
  };
  const auto beside = [&](U port) {
    const U rest = use(port, 0, MirrorRest);
    return Mirror{e.address(rest), e.handle(use(port, 0, MirrorLight)), U(bytes_of(rest) / kMirrorBytes)};
  };
  const auto shares = [&](U port, U first, U nodes) {  // no more than `refusal` lets by
    LampShares out;
    out.room = nodes ? std::numeric_limits<U>::max() : 0;
    if (nodes) out.where = shares_where(*f.source->scene3);
    for (U k = 0; k < nodes; ++k) {
      const U rest = use(port, first + k, LampSharesRest);
      out.room = U(std::min<Bytes>(out.room, bytes_of(rest) / 4));
      out.part[k] = {e.address(rest), e.handle(use(port, first + k, LampSharesLight))};
    }
    return out;
  };
  const bool many = many_lamps(*f.source->scene3);
  const auto many_of = [&](U port, U element) {
    const U rest = use(port, element, ManyRest), tables = use(port, element, ManyTables);
    const ManyPlaces t = ManyPlaces::of(c.width, c.height);
    return ManyShares{e.address(tables), e.address(rest), e.handle(use(port, element, ManyLight)), U(bytes_of(rest) / 8), U(t.blocks), U(t.alone), U((bytes_of(tables) - t.alone) / kManyAloneBytes), t.across, t.down};
  };
  if (std::ranges::contains(c.tmpl.uses, SlotRef::input(Seen, 0, SurfacesRest), &UseTemplate::slot)) lit.surfaces = surfaces(Seen, 0);  // engine.shutter.glass reads their raster alone
  if (c.nodes.front()->kind->id == "engine.materials.tiles") {
    // Only light at the copy's place is shadowed: there are no screen-space shares.
    if (!in[2].empty()) lit.shares.where = shares_where(*f.source->scene3);
    std::vector<Bytes> words(kLitWords);
    std::memcpy(words.data(), &lit, sizeof lit);
    return words;
  }
  if (const auto it = std::ranges::find(c.tmpl.uses, SlotRef::input(Seen, 0, SurfacesMoved), &UseTemplate::slot); it != c.tmpl.uses.end())
    if (const U moved = c.uses[std::size_t(it - c.tmpl.uses.begin())].at(0); bytes_of(moved) > sizeof(U)) lit.moved = e.address(moved);
  // Beside those of many the lamps' places alone, for what is asked at places of their own (materials.cpp).
  const auto where = [&](LampShares& of) { if (nodes_hold(*f.source->scene3)) of.where = shares_where(*f.source->scene3); };
  if (many && !in.at(Shares).empty()) lit.many = many_of(Shares, 0), lit.kinds |= kMany, where(lit.shares);
  else lit.shares = shares(Shares, 0, U(in.at(Shares).size()));
  const bool grid = sends(*f.source->scene3);
  if (in.at(AllRound).size() > grid) lit.around = round(AllRound, 0);
  if (grid) lit.sent = e.handle(use(AllRound, U(in[AllRound].size()) - 1, 0)), lit.linear = f.smooth();
  if (!in.at(Mirrored).empty()) lit.mirror = beside(Mirrored);
  if (in.size() > Thrown && !in[Thrown].empty()) lit.thrown = beside(Thrown);
  // A kind that has these ports and others of its own (engine.shutter's glass) has something else there.
  if (in.size() > Materials && !in[Materials].empty() && c.nodes.front()->kind->inputs[Materials].name == kMaterialsPort) {
    const U rest = use(Materials, 0, MaterialsRest);
    lit.material_rest = e.address(rest), lit.material_first = e.handle(use(Materials, 0, MaterialsFirst)), lit.material_room = U(bytes_of(rest) / 16);
  }
  if (const U port = through_port(kind_of(*c.nodes.front())); port && !in.at(port).empty()) {
    lit.through_heads = e.address(use(port, 0, ThroughHeads)), lit.through_entries = e.address(use(port, 0, ThroughEntries)), lit.through_looks = e.address(use(port, 0, ThroughLooks));
  }
  if (f.sheets()) lit.sheets = camera + sheets_at(f);
  if (const U port = sheets_port(kind_of(*c.nodes.front())); port && port < in.size() && !in[port].empty()) {
    lit.sheet_pixels = e.address(use(port, 1, 0));
    const U nodes = U(in[port].size() - 2) / 2;
    lit.sheet_room = std::numeric_limits<U>::max();
    for (U k = 0; k < nodes && k < kMostNodes; ++k) {
      const U own = use(port, 2 + nodes + k, 0);
      lit.sheet_shares[k][0] = e.address(use(port, 2 + k, 0)), lit.sheet_shares[k][1] = e.address(own), lit.sheet_room = U(std::min<Bytes>(lit.sheet_room, bytes_of(own) / 8));
    }
  }
  std::vector<Bytes> words(head_words(*c.nodes.front()));
  if (const U fronts = in.size() > Front ? U(in[Front].size()) : 0) {
    FrontLit front;
    const U clear = U(in.at(Clear).size()), each = fronts > clear ? U(in.at(FrontShares).size()) / (fronts - clear) : 0;
    const auto which = classes(f, clear != 0);
    for (U k = 0; k < fronts; ++k) {
      const U of = which[k];
      lit.kinds |= kFrontOf[of];
      front.surfaces[of] = surfaces(Front, k);
      if (of == kFrontClear) {
        front.clear = beside(Clear);
        continue;
      }
      if (many && each) front.many[of] = many_of(FrontShares, k), lit.kinds |= kMany << 1, where(front.shares[of]);
      else front.shares[of] = shares(FrontShares, k * each, each);
      if (!in.at(FrontAround).empty()) front.around[of] = round(FrontAround, k);
    }
    std::memcpy(words.data() + words.size() - kLitWords - kFrontWords, &front, sizeof front);
    for (U glass = 0; glass < 2 && makes_through(kind_of(*c.nodes.front())); ++glass) {
      Lit of = lit;
      of.surfaces = front.surfaces[glass], of.shares = front.shares[glass], of.many = front.many[glass], of.around = front.around[glass], of.moved = 0;
      of.kinds = (lit.kinds & ~kMany) | (lit.kinds & kMany << 1 ? kMany : 0);
      std::memcpy(words.data() + glass * kLitWords, &of, sizeof of);
    }
  }
  std::memcpy(words.data() + words.size() - kLitWords, &lit, sizeof lit);
  return words;
}

}  // namespace lit_step

void register_lit_kind(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_lit_kind: " + error); };
  const NodeKind* view = r.kind("engine.view3d");
  if (!view || !r.kind(kSurfaces)) throw std::logic_error("register_lit_kind: after the engine's kinds and the surfaces'");
  Component light;
  light.name = "light", light.format = gpu::Format::R32Uint, light.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  Component rest;
  rest.name = "rest", rest.kind = gpu::SlotKind::Bytes, rest.record_bytes = 4, rest.defined_by = "light";
  // Both are read by the places of the surfaces' records.
  require(r.add_form({.id = kLampSharesForm, .components = {light, rest}, .rounding = "", .lies_as_inputs = true}, &error));
  Component changes = light, others_change = rest;
  changes.name = "first", changes.format = gpu::Format::RG32Uint;
  others_change.record_bytes = 8, others_change.defined_by = "first";
  require(r.add_form({.id = kLampChangesForm, .components = {changes, others_change}, .rounding = "", .lies_as_inputs = true}, &error));
  Component six, others_six, tables;
  six.name = "light", six.format = gpu::Format::RG32Uint, six.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  others_six.name = "rest", others_six.kind = gpu::SlotKind::Bytes, others_six.record_bytes = 8, others_six.defined_by = "light";
  tables.name = "tables", tables.kind = gpu::SlotKind::Bytes, tables.record_bytes = 4, tables.defined_by = "light";
  require(r.add_form({.id = kManySharesForm, .components = {six, others_six, tables}, .rounding = "", .lies_as_inputs = true}, &error));
  Component first;
  first.name = "light", first.format = gpu::Format::RGBA16Float, first.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  Component a, b, others;
  a.name = "open", a.format = gpu::Format::RGBA16Float, a.usage = first.usage, a.defined_by = "light";
  b = a, b.name = "open 2";
  others.name = "rest", others.kind = gpu::SlotKind::Bytes, others.record_bytes = kAroundBytes, others.defined_by = "light";
  require(r.add_form({.id = kAroundForm, .components = {first, a, b, others}, .rounding = "", .lies_as_inputs = true}, &error));
  Component knots;
  knots.name = "knots", knots.kind = gpu::SlotKind::Bytes, knots.record_bytes = 16;
  first.defined_by = a.defined_by = b.defined_by = others.defined_by = "knots";
  require(r.add_form({.id = kKnottedForm, .components = {first, a, b, others, knots}, .rounding = "", .lies_as_inputs = true}, &error));
  Component made;
  made.name = "first", made.format = gpu::Format::RGBA32Uint, made.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  Component made_others;
  made_others.name = "rest", made_others.kind = gpu::SlotKind::Bytes, made_others.record_bytes = 16, made_others.defined_by = "first";
  Component marks, illumination;
  marks.name = "marks", marks.kind = gpu::SlotKind::Bytes, marks.record_bytes = 8;
  illumination = marks, illumination.name = "illumination", illumination.defined_by = "marks";
  require(r.add_form({.id = kMaterialsForm, .components = {made, made_others, marks, illumination}, .rounding = "", .lies_as_inputs = true}, &error));
  Component heads, entries, looks;
  heads.name = "heads", heads.kind = gpu::SlotKind::Bytes, heads.record_bytes = 4;
  entries.name = "entries", entries.kind = gpu::SlotKind::Bytes, entries.record_bytes = 16, entries.defined_by = "heads";
  looks = entries, looks.name = "looks";
  require(r.add_form({.id = kThroughForm, .components = {heads, entries, looks, marks, illumination}, .rounding = "", .lies_as_inputs = true}, &error));
  ensure_place_forms(r);
  others.record_bytes = kMirrorBytes;
  first.defined_by = "", a.defined_by = others.defined_by = "light";
  a.name = "near", a.format = gpu::Format::R16Float;
  require(r.add_form({.id = kMirrorForm, .components = {first, others, a}, .rounding = "", .lies_as_inputs = true}, &error));
  NodeKind k;
  k.id = kLit;
  k.stage = view->stage, k.conversion = view->conversion;
  PortDecl seen, shares, around, mirrored, front, front_shares, front_around, clear, thrown;
  seen.name = "seen";
  shares.name = "shares", shares.list = true;
  around.name = "around", around.list = true;
  mirrored.name = "mirrored", mirrored.list = true;
  front.name = "front", front.list = true;
  front_shares.name = "front_shares", front_shares.list = true;
  front_around.name = "front_around", front_around.list = true;
  clear.name = "clear", clear.list = true;
  thrown.name = "thrown", thrown.list = true;
  PortDecl bodies = view->inputs.back();
  k.inputs = {view->inputs.at(0), seen, shares, around, mirrored, front, front_shares, front_around, clear, thrown, bodies};
  k.params = view->params, k.output = view->output;
  k.ids = view->ids, k.reuse = view->reuse;
  NodeKind wide = k;
  PortDecl materials;
  materials.name = lit_step::kMaterialsPort, materials.list = true;
  k.inputs.insert(k.inputs.end() - 1, view->inputs.at(1));  // the cards' pictures, which lie before the bodies in every kind that has both
  PortDecl sheets;
  sheets.name = "sheets", sheets.structure = Structure::Records, sheets.list = true;
  k.inputs.push_back(sheets);  // lit_step::sheets_port
  PortDecl through;
  through.name = "through", through.list = true;
  if (const NodeKind* of = r.kind(kClean))
    for (const char* id : {kLitClean, kMaterialLitClean}) {
      NodeKind clean = k;
      const bool made = id == std::string_view(kMaterialLitClean);
      clean.id = id, clean.params = of->params;
      if (made) clean.inputs.insert(clean.inputs.end() - 3, {materials, through});
      require(r.add_kind(std::move(clean), &error));
    }
  NodeKind shaded = k;
  shaded.id = kMaterialLit;
  shaded.inputs.insert(shaded.inputs.end() - 3, {materials, through});
  require(r.add_kind(std::move(k), &error));
  const NodeKind* surfaces = r.kind(kWideSurfaces);
  wide.id = kWideLit;
  wide.stage = surfaces->stage, wide.conversion = surfaces->conversion;
  wide.output = as_port(lit_step::Seen);
  ParamDecl lit_as;
  lit_as.name = "light", lit_as.type = ParamType::U32;
  wide.params.push_back(lit_as);
  wide.inputs.resize(lit_step::Materials);  // nothing walked through is in it; and those of transparent surfaces are always empty
  wide.ids = false, wide.reuse = surfaces->reuse;
  NodeKind shaded_wide = wide;
  require(r.add_kind(std::move(wide), &error));
  shaded_wide.id = kWideMaterialLit;
  shaded_wide.inputs = shaded.inputs, shaded_wide.inputs.resize(shaded_wide.inputs.size() - 3);  // nor cards, nor their light, nor what is walked through
  std::vector<PortDecl> lit_ports(shaded_wide.inputs.begin(), shaded_wide.inputs.end() - 1);  // what makes materials reads none, but what the
  lit_ports.back().name = "changes";                                                         // shares go through there
  require(r.add_kind(std::move(shaded), &error));
  require(r.add_kind(std::move(shaded_wide), &error));
  PortDecl earlier;
  earlier.name = "earlier", earlier.list = true;
  lit_ports.push_back(earlier);
  PortDecl casts;
  casts.name = "casts", casts.structure = Structure::Records, casts.list = true;
  std::vector<ParamDecl> placed(3);
  placed[0].name = "placed", placed[1].name = "placed_opaque", placed[2].name = "placed_sheer";
  for (ParamDecl& p : placed) p.type = ParamType::U32, p.shape = true;
  for (const bool wide_view : {false, true}) {
    NodeKind m = *r.kind(wide_view ? kWideSurfaces : kSurfaces);
    m.reuse = Reuse::Frame;  // it names its fragments' triangles by their places in the frame
    m.id = wide_view ? kWideThroughMaterials : kThroughMaterials;
    m.inputs = lit_ports;
    PortDecl textures;
    textures.name = "textures", textures.list = textures.tables = true;
    m.inputs.push_back(casts), m.inputs.push_back(textures);
    if (wide_view) m.params.push_back(lit_as);
    m.params.insert(m.params.end(), placed.begin(), placed.end());
    require(r.add_kind(std::move(m), &error));
  }
  for (const bool painted : {false, true})
    for (const bool wide_view : {false, true}) {
      NodeKind m = *r.kind(wide_view ? kWideSurfaces : kSurfaces);
      m.reuse = Reuse::Frame;  // it lies in the order of those very surfaces, which another making of them has otherwise
      m.id = painted ? wide_view ? kWideLitMaterials : kLitMaterials : wide_view ? kWideMaterials : kMaterials;
      PortDecl textures;
      textures.name = "textures", textures.list = textures.tables = true;
      m.inputs = painted ? lit_ports : std::vector<PortDecl>{view->inputs.at(0), seen};
      if (painted) m.inputs.push_back(casts);
      m.inputs.push_back(textures);
      if (painted && wide_view) m.params.push_back(lit_as);
      if (painted) m.params.insert(m.params.end(), placed.begin(), placed.end());
      require(r.add_kind(std::move(m), &error));
    }
  register_sent_grid(r);
}

}  // namespace palladion::render::view3d
