// The build stages K1 owns (C1 FD3), as library calls the daemon's build job (K9)
// sequences; library `pld_ir_build`. A build turns a wire container into a closed
// package. FD3's order, with the stages other children insert:
//
//   auto build = PackageBuild::from_wire(wire, d);  // 1. verify the wire; ids
//   validate_stage(*build, d);                      // 2. binding times, sinks, track shape
//   //   K3: typeset and measure intrinsics
//   solve_stage(*build, d);                         // 4. the timing solve
//   resolve_stage(*build, d);                       // 5. tracks on solved times
//   //   K3/K9: lay out key poses
//   moving_stage(*build, d, threads);               // 7. the bakes: stateful domains and captured outlines
//   //   K9: the shaders the scene brings, compiled
//   light_stage(*build, d, {threads});              //    the light that surfaces send on
//   //   K9: check every named blob
//   entity_stage(*build, d);                        //    the entity table (FD5)
//   build->finish(d);                               // 8. the .pldn bytes
//
// Each stage reads the package (view()), writes what it decides into the package's
// `baked` table (object()) and its resources (add_resource), and returns false
// after adding its diagnostics (FD5); a failed stage stops the build. A later stage
// reads an earlier one's results from `baked`, as a renderer reads them from the
// package. build_package runs K1's stages in this order.
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/eval/surface_answers.h"
#include "palladion/ir/blobs.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"

namespace palladion::eval {
class StepCallout;  // step_bake.h: the builder the step stage calls for external StepClips
struct ExternalOutcome;
class KeptSentLight;  // sent_light_kept.h
class OpensShaderSays;  // shader_says.h
struct ReadGraph;  // reads.h
}  // namespace palladion::eval

namespace palladion::ir {

struct BuiltPackage {
  std::vector<std::uint8_t> file;  // the .pldn bytes
  Hash ir_hash;                    // canonical hash of the package's ScenePackage
  Hash package_hash;
};

class PackageBuild {
 public:
  /// Stage 1: parses and verifies the wire container, checks the IR's structure and
  /// every resource reference, and assigns node ids. `wire` must outlive the build:
  /// its resources are read in place.
  static std::optional<PackageBuild> from_wire(std::span<const std::uint8_t> wire, Diagnostics& diagnostics);

  /// The package as an object tree, for a stage to write into; invalidates view().
  schema::ScenePackageT& object();
  /// The package packed with every default stored (repacked after object()).
  const schema::ScenePackage& view();
  /// Adds a resource and returns the index a ResourceRef names it by in this build; a closed package (closed_so_far, finish) has its own indices.
  std::uint32_t add_resource(std::vector<std::uint8_t> bytes);
  /// The resources a ResourceRef names until finish(): the wire's, then added ones.
  std::size_t resource_count() const { return resources_.size(); }
  std::span<const std::uint8_t> resource(std::uint32_t i) const { return resources_[i]; }

  /// A build of `package` over this one's resources, for what is worked out of a scene beside this one. What it adds has
  /// the indices from resource_count() on. This one must outlive it.
  PackageBuild beside(std::unique_ptr<schema::ScenePackageT> package) const;

  /// The package as built so far, closed: the resources nothing refers to dropped, the rest
  /// hashed, sorted by hash and equal ones merged, every reference rewritten, the IR hashed
  /// and the container laid out. For a stage that evaluates the scene it is building (the
  /// outlines' bakes); it makes none of finish()'s checks, and the build keeps its package and
  /// its resource indices and goes on.
  std::optional<BuiltPackage> closed_so_far(Diagnostics& diagnostics);

  /// The same package to be evaluated and not written: its resources are the build's own bytes, which stay as they are, and
  /// its package hash is zero. A scene's textures may be tens of megabytes, and every stage that bakes asks for this anew.
  struct Standing {
    Standing() = default;
    Standing(Standing&&) = default;  // never copied: `container` lies over `ir`
    std::vector<std::uint8_t> ir;
    Container container;
  };
  std::optional<Standing> standing(Diagnostics& diagnostics);

  /// Stage 8: the package closed (closed_so_far), once it holds what the stages owe it.
  /// PACKAGE_INVALID for a captured outline with no bake, or a glyph left in `deferred_choices`: the
  /// build did not run the bake stage; and, while `laid_out` is unset, for a node the layout stage
  /// places, as the declarations stand here: a node that states avoid, or a container a declared
  /// pose with sets lays out (named at the container): the build did not run the layout stage
  /// (jobs::layout_stage), which ir does not link. It does not catch a stage that ran and left a
  /// node without a row: that is for the stage's own tests. First, a redraw slot (C3's redraw floor)
  /// that a stage wrote or changed after validation is checked as validation checks one
  /// (eval::check_redraw_slots).
  std::optional<BuiltPackage> finish(Diagnostics& diagnostics);

  /// Build-only metrics for layout, by typeset node and TypesetResult.items index.
  /// The typesetter's tight ink boxes in frame units (x0, y0, x1, y1; all NaNs for
  /// no ink). The closed package needs only the outlines and the solved layout.
  std::map<std::uint32_t, std::vector<std::array<double, 4>>> glyph_ink;

  /// The glyphs whose constant Choice validation could not evaluate (it reads a world or a
  /// box; C3 AD9): written by validate_stage, checked by bake_stage once the package is laid
  /// out and typeset, which keeps only those it could not check yet (a glyph not yet bound). Empty, the bake stage does no such work.
  std::vector<std::uint32_t> deferred_choices;

  /// The read graph validate_stage made, which resolve_stage takes: no stage between them changes what it is made of
  /// (the nodes, tracks, reads and expressions). A build under the self-check makes it again and compares.
  std::shared_ptr<eval::ReadGraph> read_order;

  /// Whether the layout stage (jobs::layout_stage) has placed the scene: set by that stage when it
  /// succeeds, whether or not it found anything to place; a test that writes Baked.layout by hand
  /// in its place sets it. ir runs no layout stage (it does not link the typesetting library).
  bool laid_out = false;

  /// The resources whose PathData points a redraw slot's scan found finite in this build (C3's redraw
  /// floor; eval::PathPointsMemo), by index: a build's resources never change, so validation's scan
  /// serves finish's.
  std::vector<char> redraw_points_finite;

 private:
  PackageBuild() = default;
  struct Closed {
    std::vector<std::uint8_t> ir;
    std::vector<std::uint32_t> kept;  // of each of its resources, the index in this build
  };
  std::optional<Closed> closed(Diagnostics& diagnostics);
  std::unique_ptr<schema::ScenePackageT> package_;
  std::vector<std::span<const std::uint8_t>> resources_;  // the wire's, then added ones
  std::deque<std::vector<std::uint8_t>> owned_;            // the added resources' bytes
  std::vector<std::optional<Hash>> hashes_;                // by index, those closed_so_far has made: a resource never changes
  std::vector<std::uint8_t> packed_;
  bool stale_ = true;
};

/// Stage 2: expressions and binding times (cpp/eval's validate.h), the shape of
/// tracks and base values (tracks.h's check_tracks), the payload of every
/// geometry resource (resources.h), and a spring that reads what is baked after it
/// (a stepped value: stage 7's order).
bool validate_stage(PackageBuild& build, Diagnostics& diagnostics);
/// Stage 4: places every timing interval on the frame grid (timing.h); writes `baked.solved`.
bool solve_stage(PackageBuild& build, Diagnostics& diagnostics);
/// Stage 5: resolves tracks on `baked.solved` (tracks.h); writes `baked.resolved_from`.
bool resolve_stage(PackageBuild& build, Diagnostics& diagnostics);
/// Stage 7: every bake made on the laid-out scene, in this order, each on the package with the
/// ones before it written:
///   1. the stateful domains (cpp/eval's bake.h): the springs; writes `baked.tracks` and their
///      resources. A spring reads no stepped value and starts from no step clip's end (its
///      refusals: check_springs_before_steps, resolve_tracks).
///   2. the captured outlines (package.fbs OutlineCapture; cpp/eval's outline_capture.h) that take nothing of a
///      step clip or a trail: the matrix each mixes, its two ends taken at its interval's solved start; writes
///      `baked.outlines` and their resources. So a step clip can read the box of a node that changes its shape.
///      An outline made here may be an end of a later one: the evaluator makes them in the order they wait.
///   3. the step clips (C3 AD13; cpp/eval's step_bake.h): iterates each StepClip once per frame
///      on the package built so far and adds its samples to `baked.tracks`. Nothing to do, not
///      even closing the package, without a StepClip. Bakes that read stepped values follow
///      this one. A later stepped domain placed before it (the springs that read, when they
///      are lifted) must change no StepClip's baked bytes; that head tests it.
///   4. the trails (C3 V7; cpp/eval's trail.h): each StepTrail's track's baked samples joined
///      into one polyline, a PathData resource named in `baked.trails`; nothing evaluated, and
///      nothing to do without a StepTrail.
///   5. the captured outlines that are left. Nothing to do, not even closing the package, without one.
/// Then each glyph of `deferred_choices` (a constant Choice that reads a world or a box, which
/// validation cannot evaluate) has its Choice evaluated on the package so far and refused, as
/// validation refuses one, unless it selects an item or is -1 (explicit empty; C3 AD9).
/// `threads` 0 uses the hardware's concurrency; the bytes never depend on it.
/// External StepClips (the builder's samples, step_bake.h) are baked through `step_callout`: the
/// session's builder, or a replay of a recorded session. Without one they are refused by name.
/// `step_outcome`, where given, receives the step stage's outcome: a Rebuild (the builder's
/// moves) or a refusal returns false and writes nothing.
bool moving_stage(PackageBuild& build, Diagnostics& diagnostics, unsigned threads = 0, eval::StepCallout* step_callout = nullptr, eval::ExternalOutcome* step_outcome = nullptr);

/// After the runs' samples are written into the package: what fields hold of how values go over the film (followed.h) that go by them.
/// moving_stage gave them how it began, without which nothing could be evaluated.
bool follow_runs(PackageBuild& build, Diagnostics& diagnostics);

struct LightOptions {
  unsigned threads = 0;
  /// Where the bytes of the package's blobs are, for what is measured of a mesh whose points are in them (sent_light.h).
  const Blobs* blobs = nullptr;
  eval::KeptSentLight* kept = nullptr;  // what was measured before (sent_light_kept.h)
  /// What the package's shaders say (shader_says.h) of what bodies are made of. Without it such a surface sends light back as bright as
  /// its stand-in, and grey.
  const eval::OpensShaderSays* says = nullptr;
  /// And those that surfaces wear (surface_answers.h). Without it each is its one BaseColor.
  eval::OpenSurfaceAnswers answers = {};
  std::uint32_t most_places = 1024;  // that the light which surfaces send on is told at (sent_light.h)
};
/// And what stands on all of that and on the package's compiled shaders, which a build that has any writes before it: how a 3D scene goes
/// from frame to frame (cpp/eval's watch.h), the light that surfaces send on, and what the bakes are for each view that shows the scene
/// otherwise. The bytes depend on neither `threads` nor `kept`.
bool light_stage(PackageBuild& build, Diagnostics& diagnostics, const LightOptions& options = {});

/// Both, for a build of a scene without shaders of its own.
bool bake_stage(PackageBuild& build, Diagnostics& diagnostics, unsigned threads = 0,
                eval::StepCallout* step_callout = nullptr, eval::ExternalOutcome* step_outcome = nullptr, const Blobs* blobs = nullptr);

/// The entity table (FD5) as far as evaluation needs it: entry 0 the null entity,
/// then one entry per node in node order (entry i + 1 names node i, sub-element -1,
/// with the node's provenance), which every draw of the node's own geometry carries
/// in a FrameSnapshot. Sub-element entries (a glyph, a term) are appended after them.
bool entity_stage(PackageBuild& build, Diagnostics& diagnostics);

struct BuildOptions {
  unsigned threads = 0;
  eval::StepCallout* step_callout = nullptr;      // bake_stage's
  eval::ExternalOutcome* step_outcome = nullptr;  // bake_stage's
  const Blobs* blobs = nullptr;                   // light_stage's
};

/// K1's stages in order, from the wire to the package.
std::optional<BuiltPackage> build_package(std::span<const std::uint8_t> wire, Diagnostics& diagnostics,
                                          const BuildOptions& options = {});

/// Structural checks every IR buffer passes before any stage reads it (the schema
/// version is parse_container's): the frame rate (positive, a whole number of Flicks
/// per frame, num and den at most 2^20), parents before children, no empty
/// key or LayoutItem.area (each would repack as absent), expressions in topological
/// order, the blob table sorted. Each stage checks
/// the indices it reads.
bool check_structure(const schema::ScenePackage& package, Diagnostics& diagnostics);

}  // namespace palladion::ir
