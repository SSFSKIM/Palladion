// The part of engine.surfaces that moves the hits on surfaces given as a formula onto the formula itself
// (shaders/view3d/formula_hits.slang says what comes of it): two passes after the surfaces are found, of a node whose scene
// has such surfaces, and nothing of any other node.
#pragma once
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d {

class FormulaHits {
 public:
  /// Whose answers it takes: the interpreter's, or those of the kernels of a package's formulas (exprnodes/place.h).
  /// `whole`: with the mean of the normals inside a pixel too, which the interpreter leaves out for a preview and a Mac doesn't.
  static FormulaHits tape(bool whole = false);
  static FormulaHits kernels(const exprnodes::Package&);

  const std::vector<std::shared_ptr<const gpu::ShaderModule>>& modules() const { return modules_; }
  /// The tiles' pipeline, and then one for each who answers.
  std::vector<graph::PipelineDesc> pipelines() const;

  /// Who answers for a surface; nobody, and its hits stay on its triangles. By the surface alone, whatever else is there.
  std::optional<std::uint32_t> answers(const exprnodes::Surface&) const;
  /// Whether a node may have such surfaces, by its shape.
  static bool asked(const graph::NodeShape& n) { return !n.inputs.at(0).empty(); }
  enum Pass : std::uint32_t { Clear, Tiles, Move };
  /// Its slots, from `slot` on, and its passes: over the node's product, with what id_step's uses read.
  enum Slot : std::uint32_t { Table, Lists, kSlots };
  void plan(graph::Fragment&, const graph::NodeShape&, std::uint32_t slot, bool apple) const;
  void sizes(const graph::SizeContext&, graph::Sizes&, std::uint32_t slot) const;
  /// The bytes of the product's `moved`, for so many records of its `rest`.
  std::uint64_t moved_bytes(const graph::SizeContext&, std::uint64_t rest) const;
  void upload(const graph::CpuContext&, std::uint32_t slot) const;
  /// `pipelines`: this one's.
  void record(graph::RecordContext&, Pass, std::span<gpu::Pipeline* const> pipelines) const;

 private:
  struct Work;  // of a frame
  Work work(const void* frame, std::uint32_t step) const;
  std::map<ir::Hash, std::uint32_t> kernel_of_;  // by structure; empty: the interpreter answers for all
  std::vector<std::shared_ptr<const gpu::ShaderModule>> modules_;
  bool tape_ = false;
};

}  // namespace palladion::render::view3d
