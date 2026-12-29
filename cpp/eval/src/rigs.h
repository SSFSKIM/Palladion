// Rigs in a scene (package.fbs Rig, SkinnedMesh): the program that a package holds, what of it each read and each skin takes, and those
// numbers at an instant. What the steps mean is palladion/eval/rig.h's.
#pragma once
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/resources.h"
#include "palladion/eval/rig.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/skin.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"
#include "palladion/eval/tables.h"

namespace palladion::eval {

/// The program of a resource, laid out; `problem` says what is wrong with it, as rig_program_problem does.
RigProgram read_rig(const schema::RigProgram& from, std::string& problem);

/// A Rig of a scene.
struct RigPrep {
  RigProgram program;
  std::vector<std::uint32_t> told;        // Rig.inputs
  /// What some of those are told, worked out together: those that go by the same of what else the scene has worked out. A gaze goes by
  /// where the head is, which goes by most of the others: told all at once, they would be worked out anew at every such reading.
  struct Told {
    std::shared_ptr<const Program> values;  // an output for each of `of`
    std::vector<std::uint32_t> of;          // places in `told`
    std::vector<std::uint32_t> reads;       // what `values` read, of Composition.reads
    std::shared_ptr<const RowTables> rows;  // where one of those is a row's of a table
    bool timed = false;
  };
  std::vector<Told> values;
  std::vector<std::uint32_t> outputs;     // the places that RigNumber reads name
  std::uint32_t rest = ~0u;               // Rig.rest, by its place in `told`; ~0: none
  bool timed = false;                     // the inputs go with time, themselves or by what they read
  std::uint32_t reads = 0;                // how many Composition.reads there are
  std::uint64_t id = 0;                   // of this one alone, while the program runs
  std::shared_ptr<const void> here = std::make_shared<char>();  // gone with it, so that what threads keep of it goes too
};

/// What a skin takes of its rig, and what it takes of the skin (resources.fbs RigPart, SkinData).
struct SkinPrep {
  std::shared_ptr<const RigPrep> rig;
  std::uint32_t rig_node = 0;
  RigPartOf part;
  std::vector<std::uint32_t> joints, numbers;  // their places
  ir::Hash skin;
  const schema::SkinData* data = nullptr;      // in the package's bytes, or derived
  std::vector<std::array<std::uint32_t, 2>> lattices;  // of each, its first number and how many points
  std::uint32_t points = 0, vertices = 0, triangles = 0;  // of its mesh
  /// How it stands at the last few times that were asked for (key_pose).
  struct Keys {
    std::mutex mutex;
    std::vector<std::pair<std::int64_t, std::shared_ptr<const std::vector<float>>>> kept;  // the last one asked for at the end
  };
  std::shared_ptr<Keys> keys = std::make_shared<Keys>();
};

/// A skin of the package as it is posed: itself, or what it comes to where it divides faces (skin.h divided_skin), with each slot's mesh.
struct OpenedSkin {
  ir::Hash hash;
  const schema::SkinData* data = nullptr;
  std::vector<std::pair<ir::Hash, const schema::ShapeMesh*>> slots;
};

/// The row of `rig` with the numbers of `part` worked out, at `time` (flicks) and with `reads` as Composition.reads has them. It is this
/// thread's until its next call. A row is used again as far as the inputs have the same values, bit for bit: what it holds follows from
/// them alone. `told`: as far as that the figure is come from its rest to what it is told (Rig.rest).
std::span<const double> rig_row(const RigPrep& rig, const RigPartOf& part, std::int64_t time, std::span<const double> reads, double told = 1);

/// What a skin's stages take at an instant: each joint's matrix, twelve numbers column after column, then its other numbers.
std::shared_ptr<const std::vector<float>> bent_by(const SkinPrep& skin, std::span<const double> row);
/// The same at another time, for who wants a pose near an instant's own and has only the time to go by: what an input is told that goes
/// by anything else the scene has worked out stays as it is at rest.
std::shared_ptr<const std::vector<float>> bent_near(const SkinPrep& skin, std::int64_t time);
/// The box that its points then lie in.
Bounds bent_box(const SkinPrep& skin, std::span<const float> bent);

/// All that a package says of rigs and of what they bend, but the resources, each of which is held to its own rule.
bool check_rigs(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
