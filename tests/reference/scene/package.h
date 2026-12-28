// A package's scene at one instant, taken from the package and the evaluator alone. What this renderer does not draw is
// found here and named.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"
#include "frame.h"
#include "palladion/ir/container.h"
#include "palladion/reference/flat_frame.h"

namespace palladion::reference::scene {

struct Reading {
  World world;
  /// The kinds of content that show at the instant and are not drawn, and the nodes of each.
  std::map<std::string, std::vector<std::string>> undrawn;
  /// Of the formula surfaces: how far their triangles lie from them at the most, in pixels; and how many there are.
  double departure = 0;
  std::size_t formulas = 0;
  /// Of each of Choices::hidden, how many surfaces it hid.
  std::map<std::string, std::size_t> hidden;
  /// Of the package's formulas: how many readings of samples (common.fbs SamplesBetween) are of a curve, and how many tables of steps. All
  /// others are mixed straight.
  std::size_t curves = 0, steps = 0;
  /// Of numbers on grids and in tables, a component each: how many cpp/eval reads, having been found to do so as the page has it; how many this
  /// renderer writes out, whose slopes it has otherwise; the largest difference of a value, and of a slope among the first, as shares.
  std::array<double, 4> compared{};
  /// The 2D over the view, or none; the same one as an instant before that shows the same.
  std::shared_ptr<const Over> overlay;
  /// And with Choices::finished what of it is fixed to the frame, over the finished picture.
  std::shared_ptr<const Over> fixed;
  /// Of the cards: how far the chords of their curves lie from them at the most, in pixels.
  double chords = 0;
  /// Of the 2D: the curves that the evaluator gives as chords of its own, and how far those lie from them at the most, in
  /// pixels. No error holds it: at a sharp edge it is as many times 255 codes, times the contrast.
  std::size_t traced = 0;
  double traced_departure = 0;
  /// With Choices::all_light, the fills that the author stated, which are left out.
  std::vector<std::string> stated_fills;
  /// Whether the package says how much of what surfaces send on there is (World::surfaces_send), by an automatic fill. One without may
  /// be a scene that says nothing of it, which is 1, or one whose author wants none: only its script can tell.
  bool says_what_surfaces_send = false;
  /// The surfaces, by World::bodies' node, that shut in the camera at this instant: in a frame at one of whose instants one does so
  /// it is seen from both sides at all of them (seen_within).
  std::set<std::uint32_t> around_the_eye;
  /// Of the surfaces whose look the package's own code says: the types' names, the module that they are written against, and what
  /// of that module they use beyond what the page states, which this renderer then shares with what it judges.
  struct Shaders {
    std::set<std::string> types, shared;
    std::string module;  // its hash
  } shaders;
};

/// Has the surfaces of `around` seen from both sides, but for copies.
void seen_within(World& world, const std::set<std::uint32_t>& around);

class Clips;

struct Choices {
  /// Where the pictures of footage on surfaces come from; without it they are refused.
  const Clips* clips = nullptr;
  std::optional<double> fill_reach;  // metres; without it the package's, or 1.2
  bool fill_whole = false;  // Fill::whole
  Fill::Rule fill_rule = Fill::Rule::Third;
  int mirror_steps = 0;     // World::steps
  Primaries primaries = Primaries::Rec2020;  // World::primaries
  bool all_light = false;   // World::all_light: no fill, and a sky sends nothing on
  std::optional<double> surfaces_send;  // World::surfaces_send, in place of the package's
  bool grid = false;        // a formula as the triangles its u_samples by v_samples make, not as itself
  int finer = 1;            // a formula's triangles this many times closer together than they need be
  // What the frame is drawn at: how fine a formula's triangles must be.
  int width = 0, height = 0;
  int threads = 1;
  /// The frame is a view's, laid down on another (palladion/reference/picture.h View::laid): width and height are that one's.
  std::optional<std::array<double, 6>> laid;
  /// How the shutter is open, for the views that lie on the frame, and how far one may be off, in codes.
  Open open;
  double view_tolerance = 0.1;
  /// Of a frame whose shutter is open for a while: from when to when. A line may be seen for a part of it, or held to a smear.
  std::optional<std::array<std::int64_t, 2>> shutter;
  /// Kinds that are neither drawn nor looked into, only named: may_leave_out's.
  std::set<std::string> leave_out;
  /// Surfaces that are not there for anything, to see what is theirs: by name, or shader:TYPE for those that wear such a shader.
  std::set<std::string> hidden;
  /// Each drawing of a card as a sheet by itself, lit alone and laid on those below it as light, as engines did until
  /// c12/card-pictures.
  bool card_paths = false;
  /// Where the files lie that a package names by what they hold: the points of meshes that change over time.
  std::string blobs;
  /// Every card is a drawing, which mirrors: a package does not tell it from an annotation, which does not.
  bool cards_mirror = false;
  /// The frame's finish is laid on by whoever asked (finish_of), so it is not among what isn't drawn.
  bool finished = false;
  /// And that finish changes something in this frame: what is fixed to the frame then comes by itself, and what lies under the
  /// finish may be brighter than white.
  bool under_finish = false;
};

/// Whether nothing of a frame is 3D at any of its instants: then it is a picture (palladion/reference/flat_frame.h), and
/// needs no camera.
bool is_flat(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::span<const std::int64_t> times);
/// Refuses a package with numbers that this build's cpp/eval reads otherwise between their samples than the package says. A Reader asks it
/// itself; for a frame of drawings alone, whose values come from the evaluator without one, the program does.
void refuse_read_otherwise(const ir::Container& package);

/// Whether the scene has 3D at any moment: a surface, a card in the world, a light or mist in the air, a picture of the sky. What it
/// shows without a look then gives bloom from white on: in a frame without 3D every place, by finish_of with `flat`.
bool has_solids(const ir::Container& package);
/// The finish of a frame that starts at `opens`, or none where it changes nothing. One that changes nothing itself stands for the bend
/// above white alone, which a scene that may go there has at every moment: on PQ (`pq`) every one that says a finish, and so
/// everywhere one that has 3D as well: what is fixed to the frame lies over the picture in all frames of such a scene.
std::optional<Finish> finish_of(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t opens, bool pq = false, bool flat = false);

/// Reads the instants of a frame, and gives them the shapes they have in common.
class Reader {
 public:
  /// All three outlive it.
  Reader(const ir::Container& package, const eval::SceneEvaluator& evaluator, const Choices& choices);
  ~Reader();
  /// With `opening`, what the engine holds over a frame's shutter is as it was then: the exposure, the surfaces'
  /// materials and opacities, and the cards' drawings.
  Reading at(std::int64_t flicks, std::optional<std::int64_t> opening = {});

 private:
  struct Kept;
  const ir::Container& package_;
  const eval::SceneEvaluator& evaluator_;
  const Choices& choices_;
  std::unique_ptr<Kept> kept_;
};

/// The names `undrawn` can hold that a frame may be drawn without (pld-exact-frame --leave-out), each with what it is.
const std::map<std::string, std::string>& may_leave_out();

}  // namespace palladion::reference::scene
