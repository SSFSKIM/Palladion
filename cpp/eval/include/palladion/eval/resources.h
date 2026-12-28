// Typed checks of the resources a node's geometry names (PathData, SampledFunction,
// MeshData): one rule shared by the build's validation stage, which refuses a
// malformed payload before it writes the .pldn, and by scene evaluation.
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>

#include "palladion/eval/expr_ops.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// What is wrong with the bytes as the named type, or empty when they are well formed:
/// a verified FlatBuffer whose counts agree (a path's verbs with its points; a
/// sampled function's dims, samples and finite domain; a mesh's counts and indices).
std::string path_data_problem(std::span<const std::uint8_t> bytes);
std::string sampled_function_problem(std::span<const std::uint8_t> bytes);
std::string mesh_data_problem(std::span<const std::uint8_t> bytes);
/// What holds of a mesh whose points are given over time (package.fbs SampledMesh): counts that agree, every triangle's vertices
/// and every vertex's point among those there are, and an author's number for each point or none.
std::string shape_mesh_problem(std::span<const std::uint8_t> bytes);
/// A figure's rig and what bends a mesh (resources.fbs RigProgram, SkinData): that every step, operand and stage names what is there.
std::string rig_program_problem(std::span<const std::uint8_t> bytes);
std::string skin_data_problem(std::span<const std::uint8_t> bytes);
/// An image: at least a pixel, and four bytes for each, or a file of them, which is not opened.
std::string image_data_problem(std::span<const std::uint8_t> bytes);
/// The same of an ImageData of numbers, and of one as the picture of a FieldSet.
std::string number_data_problem(std::span<const std::uint8_t> bytes);
std::string field_set_problem(const schema::FieldSet& set, std::span<const std::uint8_t> bytes);
/// Of one as the heights of a Form's piece, and of an image that is read as numbers: a FormPaint's strokes, a field's grain.
std::string form_picture_problem(const schema::FormPiece& piece, std::span<const std::uint8_t> bytes);
std::string image_numbers_problem(std::span<const std::uint8_t> bytes);
/// Of one as the picture of a sky (package.fbs Light.picture): halves alone, three a pixel, twice as wide as high, each finite
/// and not below 0.
std::string sky_picture_problem(std::span<const std::uint8_t> bytes);
/// A sampled function as a Sampled expression reads it (C3 B2), stricter than a
/// SampledCurve's: any dims >= 1, 2 to 2^24 samples (a surface finds its place in f32), a finite domain with min < max
/// and a finite width, every sample finite and every difference of neighbouring samples
/// of a component finite (so the value rule's arithmetic never overflows to NaN).
std::string sampled_expression_problem(std::span<const std::uint8_t> bytes);
/// The table of bytes that pass sampled_expression_problem, or nothing.
std::optional<SampledTable> sampled_table(std::span<const std::uint8_t> bytes);

/// Every Sampled expression node of `package`: its resource by
/// sampled_expression_problem (each resource checked once) and its component below
/// the table's dims (PACKAGE_INVALID naming the expression node). The build runs
/// it (check_geometry_resources) and so does loading a built package. `resource(i)` is
/// resource i's bytes, for i below `count`.
bool check_sampled_expressions(const schema::ScenePackage& package, std::uint32_t count,
                               const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource,
                               ir::Diagnostics& diagnostics);
/// Every resource a Path2D or Surface source of `package` names, by those rules;
/// adds PACKAGE_INVALID naming the node for each one that fails; and
/// check_sampled_expressions.
bool check_geometry_resources(const schema::ScenePackage& package, std::uint32_t count,
                              const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource,
                              ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
