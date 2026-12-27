// Rows that a package's shader works out (schema ShaderPoint.DataRow): the kernel of one maker recorded on plain buffers. Who
// poses the points, works out the maps and the eye, and decides which columns are wanted and when is the caller; nothing here
// knows of a scene, a table or a frame.
//
// One thread is one call of the author's code and gives `BakedShader.run` rows that follow one another. What it hands on it
// writes straight to the columns, so a dispatch may be cut between any two calls and the bytes stay the same. Everything here
// is 32 bits wide, and every number of a column is a float32, whole ones too.
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/exec.h"
#include "palladion/render/package/package.h"

namespace palladion::render::package {

/// The posed points of one mesh, by a field of the maker's Params that is a Points; one after another in the order of those
/// fields, at RowsRun::points. As the kernel reads it.
struct PointsInput {
  std::uint64_t positions = 0;  // a packed float3 of the place, and a packed float3 of the normal 12 bytes on, every `stride` bytes
  std::uint64_t engine_of = 0;  // by the author's number of a point, the engine's (uint32); 0: they are the same
  std::uint32_t count = 0;      // how many the author has. With 0 every read gives zeros
  std::uint32_t stride = 24;    // bytes, a multiple of 4
  float to_row[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};  // three rows of four: from the mesh's space to the maker's frame
  float normal_to_row[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};     // three rows of three; what it gives needs no length of 1
  std::uint32_t unused = 0;
};
static_assert(sizeof(PointsInput) == 112);

/// The eye that looks, at RowsRun::eye. As the kernel reads it.
struct EyeInput {
  /// Four rows of four, times (x, y, z, 1) in the maker's frame: (X, Y, depth, w). X/w and Y/w are the place in the frame, in
  /// half heights of it from its middle, x to the right and y up. `depth`: metres before the eye along the way it looks, not
  /// divided. `w`: the depth for a perspective, 1 for a parallel view; at 0 or below it lies behind the eye.
  float projection[16] = {};
  float from[4] = {};  // (x, y, z, 1): the eye's place in the maker's frame; of a parallel view (x, y, z, 0): the way it looks, of length 1
};
static_assert(sizeof(EyeInput) == 80);

/// Where an output of the maker goes, by its place in BakedShader.outputs. As the kernel reads it.
struct alignas(8) RowsColumn {
  std::uint64_t base = 0;     // of row 0, a multiple of 4; 0: nobody wants it
  std::uint32_t stride = 0;   // bytes from one row to the next, a multiple of 4 that holds the output's numbers
  float least[4] = {};        // by number of it, what a value is held between as it is written, whole ones too
  float greatest[4] = {};
  /// What each number of a row that isn't put holds, or that is put as not there. Of a type without `there` the build has tried
  /// some calls and not all, so whoever draws from such a column gives it no number here and knows the gap by that.
  float absent = 0;
};
static_assert(sizeof(RowsColumn) == 48);

/// One maker at one moment, for one eye.
struct RowsRun {
  std::uint32_t code = 0;    // the maker's place among Package::shaders()
  std::uint32_t rows = 0;    // of the table, a multiple of BakedShader.run
  std::uint32_t seed = 0;    // ShaderCall::seed
  std::uint64_t params = 0;  // the numbers of its fields one after another, as scene::params_words gives them; 0 where it has none
  std::uint64_t points = 0;  // a PointsInput for each of its fields that is a Points, in their order; 0 where it has none
  std::uint64_t eye = 0;     // an EyeInput; 0 where no field of it is an Eye
  std::span<const RowsColumn> columns;  // one for each of BakedShader.outputs
};

/// Whether `run` can be recorded; `why` says what is wrong with it.
bool supported(const Package& package, const RowsRun& run, std::string* why = nullptr);

/// The calls it takes: rows / run.
std::uint32_t rows_calls(const Shader& shader, std::uint32_t rows);

/// What one pass that records a run is planned by (graph::PassTemplate::cost, `cut` and Sizes::counts): the axis is the maker's
/// calls, each of which any cut may stand between.
inline constexpr std::string_view kRowsCalls = "calls";
graph::Cost rows_cost(gpu::DeviceClass cls);
graph::CutAxis rows_cut();
std::vector<graph::Count> rows_counts(const Shader& shader, std::uint32_t rows);

/// The bytes of memory that record() writes the columns' places to and the kernel reads them from: a pass's table
/// (graph::PassTemplate::table, RecordContext::table).
std::uint64_t rows_table_bytes(const Shader& shader);

/// Records the calls [begin, end) of a run into a compute pass that is open; `end` 0: all of them. `pipeline` is that of the
/// shader's module (rows_pipeline). A row that no call puts holds each column's `absent`, so a pass writes each row of its
/// calls whole. Nothing where `table` is empty, as in a recording that has stopped. Throws std::logic_error where supported()
/// says no.
void record(gpu::PassEncoder& encoder, gpu::Pipeline* pipeline, const Package& package, const RowsRun& run, const graph::TableRow& table,
            std::uint32_t begin = 0, std::uint32_t end = 0);
gpu::ComputePipelineDesc rows_pipeline(const Shader& shader);

}  // namespace palladion::render::package
