// The shaders a scene uses (package.fbs Shader), as the writer of its frames reads them: made once, when it is opened.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

#include "palladion/eval/shaders.h"
#include "palladion/eval/tables.h"
#include "palladion/scene/description.h"
#include "palladion/scene/made_rows.h"
#include "program.h"

namespace palladion::scene::detail {

/// A SampledField node that shaders read.
struct FieldPrep {
  std::uint32_t node = 0;
  std::shared_ptr<const eval::RowTable> rows;
  std::vector<std::uint32_t> axes;  // the words of its axes: the counts, the first places, the steps
  std::uint32_t past = 0;           // the form's bits of them
  std::uint32_t flow = 0xFFFFFFFFu;
  struct Column {
    schema::ColumnKind kind;
    std::uint8_t width;
    std::uint32_t rate;
    std::int32_t maker = -1;  // of a Made one, its place in ShaderPlan::shaders
    std::array<float, 4> least{}, greatest{};
  };
  std::vector<Column> columns;
  bool copied = false;              // whether a made column has smaller copies
  FieldSample shape;                // of each sample, but for where it lies
  std::vector<Hash> resources;      // the package's, by their index
  /// Those that frames asked for already, by column and sample.
  struct Kept {
    std::mutex lock;
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::shared_ptr<const FieldSample>> samples;
  };
  std::unique_ptr<Kept> kept = std::make_unique<Kept>();
  std::shared_ptr<const FieldSample> sample(std::uint32_t column, std::uint32_t k) const;
};

struct Making {
  struct Source {
    std::uint32_t node;
    Hash mesh;
    bool reordered;
    std::string name;
  };
  std::string name;
  std::vector<Source> sources;
  std::vector<MadeRows::Column> columns;
  std::uint32_t frame = eval::kNone;
  bool eye = false;
};

struct ShaderPrep {
  std::shared_ptr<const Making> making;
  std::uint32_t node = 0;
  /// The call but for what the scene animates: its values, its reach, and what its textures' shaders make.
  ShaderCall fixed;
  /// The numbers of its fields in order: `size` of them from the ShaderElement of `node`, its component `row` on.
  struct Value {
    std::uint32_t node = 0;
    S::ShaderFieldType type = S::ShaderFieldType::Float;
    std::uint8_t size = 1;
    bool held = false;  // to [low, high]
    bool bare = false;  // of what a formula goes by (eval::kGivenField): any 32-bit number as it is, no number and -0 included
    double low = 0, high = 0;
    enum Whose : std::uint8_t { Scene, Way, Light, Rest } whose = Scene;  // or what whoever asks a Matter states of the body (Stated)
    std::uint8_t row = 0;  // of Rest that row of its matrix; of Scene its first component there
  };
  std::vector<Value> values;
  std::vector<std::int32_t> made;  // per texture, the place in ShaderPlan::shaders of what makes it, or -1
  /// Its fields that are numbers on a grid.
  struct Grid {
    std::shared_ptr<const FieldPrep> field;
    std::uint32_t column = 0;
    std::uint32_t first = 0;  // of its textures
  };
  std::vector<Grid> grids;
  /// Its textures that are footage: each one's place among them, and the Footage node.
  std::vector<std::pair<std::uint32_t, std::uint32_t>> footage;
};

/// A group of textures that a surface's kernel reads (eval::KernelInfo::Field).
struct KernelField {
  std::shared_ptr<const FieldPrep> field;
  std::uint32_t column = 0;
};

struct ShaderPlan {
  std::span<const eval::NodePrep> nodes;
  std::vector<ShaderPrep> shaders;     // each after those whose textures it reads
  std::vector<std::uint32_t> effects;  // the scene's, by their places there
  std::map<std::uint32_t, std::vector<KernelField>> surfaces;  // by node, as its KernelInfo has them
  std::map<std::uint32_t, std::uint32_t> lamps;  // Lamp::named of the Light nodes that they name
  std::int64_t place(std::uint32_t node) const;  // of a Shader node, there; or -1
  /// `take(word, component, value)` for each number that ShaderValue node `value` gives Shader node `node`: its place among those that the
  /// shader is called with, and which of the node's own it is. One node may give a field in several (is_whole_array).
  template <class Take>
  void each_word(std::uint32_t node, std::uint32_t value, Take&& take) const {
    std::uint32_t at = 0;
    for (const ShaderPrep::Value& v : shaders[std::size_t(place(node))].values) {
      for (std::uint32_t x = 0; v.node == value && v.whose == ShaderPrep::Value::Scene && x < v.size; ++x) take(at + x, v.row + x, v);
      at += v.size;
    }
  }
  /// Likewise of the light that the body states (Stated::light): none of a type that always says its own.
  std::array<std::uint32_t, 2> light_words(std::uint32_t node) const;
};

/// Nothing, with the diagnostics, where the build has not compiled one of them. It keeps `e`'s nodes in view: `e` outlives it.
std::optional<ShaderPlan> shader_plan(const EvalImpl& e, ir::Diagnostics& diagnostics);

/// A component of a node's property at the instant asked about.
using PropertyAt = std::function<double(std::uint32_t node, S::PropertyId property, std::uint32_t component)>;

/// What a Footage node that is a view shows then. Without one a call names it by its moment, which is enough to try a shader.
using ViewAt = std::function<std::shared_ptr<const ViewUse>(std::uint32_t node)>;

/// What the frame whose first instant `value` tells of does to its whole picture. False in `finite` where a value or a reach is
/// no finite number: a frame with one has no picture.
std::vector<std::shared_ptr<const ShaderCall>> effects_at(const ShaderPlan& plan, const PropertyAt& value, bool& finite, const ViewAt& view = {});
/// What holds for a whole body, for a Matter that leaves it unsaid (package.fbs, `inside.way`, `inside.light` and `inside.rest`): how far light goes in
/// it, in metres of the body at rest, and the light it sends; and where the surface lies in the body at rest (eval::RestPlace). A Matter that never leaves it unsaid is given none of it, so that its call
/// is the same whatever a body states. Its colour is not here: a surface's is its own BaseColor (Draw3::material).
struct Stated {
  std::array<double, 3> way{}, light{};
  eval::RestPlace rest = eval::kRestPlace;
};
/// A surface or volume in a blurred frame. Only the writer holds the mutable call, until it seals the frame.
/// The numeric fields come from the user's evaluated paint at its own time; textures and implicit body fields
/// keep their one stated instant.
struct Shading {
  std::uint32_t user;
  const ShaderPrep* prep;
  std::shared_ptr<ShaderCall> call;
  void take(std::size_t moment, const PropertyAt& value);
};

/// The call that gives a surface its material then: that of Shader node `node`, which the plan holds. A value that is no finite
/// number is said in the call (ShaderCall::finite).
std::shared_ptr<const ShaderCall> material_at(const ShaderPlan& plan, std::uint32_t node, const PropertyAt& value, const ViewAt& view = {}, const Stated& stated = {}, Shading* shading = nullptr);

/// Adds what surface `node`'s kernel reads of fields then, eval::KernelInfo::texture_count of them. `tables` are the outputs of
/// KernelInfo::values.
void surface_fields_at(const ShaderPlan& plan, std::uint32_t node, const eval::KernelInfo& kernel, std::span<const double> tables, const PropertyAt& value,
                       std::vector<FrameTexture>& out, const ViewAt& view = {});

}  // namespace palladion::scene::detail
