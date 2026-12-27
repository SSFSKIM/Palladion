#include "palladion/render/package/rows.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

#include "palladion/render/package/node.h"
#include "palladion/shaderc/kernels.h"

namespace palladion::render::package {
namespace {

namespace S = schema;
using graph::Cost;

constexpr std::uint32_t kGroup = shaderc::kRowsGroup, kAcross = shaderc::kRowsAcross;

/// As the kernel's PldPush has them.
struct Push {
  std::uint64_t params, points, eye, columns;
  std::uint32_t first, calls, runs, seed;
};
static_assert(sizeof(Push) == 48);

std::uint32_t outputs_of(const Shader& s) { return s.row->outputs() ? s.row->outputs()->size() : 0; }

/// Why it cannot be recorded, or nothing.
std::string problem(const Package& package, const RowsRun& run) {
  if (run.code >= package.shaders().size()) return "the package has " + std::to_string(package.shaders().size()) + " shaders, and not number " + std::to_string(run.code);
  const Shader& s = package.shaders()[run.code];
  const std::string who = "\"" + s.name + "\" ";
  if (s.point != S::ShaderPoint::DataRow) return who + "gives no rows";
  if (run.rows % s.row->run()) return who + "gives " + std::to_string(s.row->run()) + " rows at a call, and " + std::to_string(run.rows) + " are no multiple of that";
  const std::uint32_t outputs = outputs_of(s);
  if (run.columns.size() != outputs) return who + "gives " + std::to_string(outputs) + " columns, and " + std::to_string(run.columns.size()) + " are told of";
  for (std::uint32_t k = 0; k < outputs; ++k) {
    const RowsColumn& c = run.columns[k];
    if (c.base && (c.base % 4 || c.stride % 4 || c.stride < 4u * s.row->outputs()->Get(k)->size())) return who + "is given a column " + s.row->outputs()->Get(k)->name()->str() + " that its numbers do not fit";
  }
  bool numbers = false, points = false, eye = false;
  if (s.row->fields())
    for (const S::ShaderField* f : *s.row->fields()) (f->type() == S::ShaderFieldType::Points ? points : f->type() == S::ShaderFieldType::Eye ? eye : numbers) = true;
  if (numbers && !run.params) return who + "is given no numbers";
  if (points && !run.points) return who + "is given no posed points";
  if (eye && !run.eye) return who + "is given no eye";
  return {};
}

}  // namespace

bool supported(const Package& package, const RowsRun& run, std::string* why) {
  std::string p = problem(package, run);
  const bool ok = p.empty();
  if (why) *why = std::move(p);
  return ok;
}

std::uint32_t rows_calls(const Shader& shader, std::uint32_t rows) { return rows / shader.row->run(); }

/// Beside the price of an operation among all that a card does at once (operation_price) that of one among those of a single thread, which a
/// dispatch takes however few calls it has: `longest`, of one call. Taken at 1 and 2 ns an operation and 100 ns a point that is read,
/// which no row has been fitted to.
Cost rows_cost(gpu::DeviceClass cls) {
  const std::uint64_t op = operation_price(cls).value(), alone = cls == gpu::DeviceClass::AppleTile ? 2'000'000 : 1'000'000;
  Cost c;
  c.fixed = Cost::Fs::fs(5'000'000'000);
  c.counts = {{"operations", Cost::Fs::fs(op)}, {"reads", read_price()}, {"longest", Cost::Fs::fs(alone)}, {"longest reads", Cost::Fs::fs(100'000'000)}};
  return c;
}
/// What a write of an output counts for, as the builder has it for those that a call puts (shaderc Work); each row of a call is cleared first.
constexpr std::uint64_t kWrite = 24;
graph::CutAxis rows_cut() { return {std::string(kRowsCalls), kGroup, std::nullopt}; }
std::vector<graph::Count> rows_counts(const Shader& shader, std::uint32_t rows) {
  const std::uint64_t calls = rows_calls(shader, rows), operations = shader.row->operations() + 32 + kWrite * shader.row->run() * outputs_of(shader), reads = shader.row->texture_reads();
  std::vector<graph::Count> all{{std::string(kRowsCalls), calls, 1}, {"operations", operations * calls, operations}, {"reads", reads * calls, reads}, {"longest", operations, operations}, {"longest reads", reads, reads}};
  all[3].per_dispatch = all[4].per_dispatch = true;
  return all;
}

std::uint64_t rows_table_bytes(const Shader& shader) { return std::max(outputs_of(shader), 1u) * sizeof(RowsColumn); }

gpu::ComputePipelineDesc rows_pipeline(const Shader& shader) { return {shader.module, shader.module->entries[0].name, "package.rows." + shader.name}; }

void record(gpu::PassEncoder& encoder, gpu::Pipeline* pipeline, const Package& package, const RowsRun& run, const graph::TableRow& table, std::uint32_t begin, std::uint32_t end) {
  if (const std::string p = problem(package, run); !p.empty()) throw std::logic_error("rows by a shader: " + p);
  if (table.bytes.empty()) return;
  const std::uint32_t calls = rows_calls(package.shaders()[run.code], run.rows);
  if (!end) end = calls;
  if (begin > end || end > calls) throw std::logic_error("rows by a shader: calls " + std::to_string(begin) + " to " + std::to_string(end) + " of " + std::to_string(calls));
  if (table.bytes.size() < run.columns.size_bytes()) throw std::logic_error("rows by a shader: a table of " + std::to_string(table.bytes.size()) + " bytes for its columns");
  std::memcpy(table.bytes.data(), run.columns.data(), run.columns.size_bytes());
  const std::uint32_t n = end - begin, groups = (n + kGroup - 1) / kGroup;
  if (!n) return;
  const Push push{run.params, run.points, run.eye, table.address, begin, n, calls, run.seed};
  encoder.dispatch(pipeline, &push, sizeof push, std::min(groups, kAcross), (groups + kAcross - 1) / kAcross);
}

}  // namespace palladion::render::package
