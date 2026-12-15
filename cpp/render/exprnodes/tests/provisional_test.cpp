// The table's provisional rows (cost.cpp, coefficients()) against today's Prepass record on the mini: every recorded
// pass of every expression, under each evaluator, is estimated at or above its time, and every expression's finest
// chunk stays within apple_tile's default dispatch_ns. Prints, per evaluator, the largest measured-to-estimated ratio
// and the per sample-operation figure the record needs, the derivation's inputs.
#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <map>
#include <string>

#include "palladion/eval/testing/reference_exprs.h"
#include "palladion/graph/registry.h"
#include "palladion/render/exprnodes/cost.h"
#include "palladion/render/exprnodes/package.h"

namespace palladion::render::exprnodes {
namespace {

namespace pt = palladion::eval::testing;

std::string field(const std::string& line, const std::string& key) {
  const std::string k = "\"" + key + "\":";
  const auto at = line.find(k);
  if (at == std::string::npos) return "";
  std::size_t b = at + k.size(), e = b;
  if (line[b] == '"') {
    e = line.find('"', b + 1);
    return line.substr(b + 1, e - b - 1);
  }
  while (e < line.size() && line[e] != ',' && line[e] != '}') ++e;
  return line.substr(b, e - b);
}

struct Row {
  Evaluator ev;
  std::string expr;
  std::uint64_t samples;
  double ms[3];  // evaluate, fix-up, flags
};

std::vector<Row> record() {
  std::vector<Row> rows;
  for (const char* take : {"expr-take1", "expr-take2"}) {
    std::ifstream in(std::string(PLD_SOURCE_DIR) + "/perf/baselines/c1-recomposition/takes/mini/" + take + "/expr.jsonl");
    std::string line;
    while (std::getline(in, line)) {
      if (field(line, "event") != "frame") continue;
      Row r;
      r.ev = field(line, "evaluator") == "tape" ? Evaluator::Tape : Evaluator::Kernel;
      r.expr = field(line, "expr");
      r.samples = std::stoull(field(line, "samples"));
      r.ms[0] = std::stod(field(line, "eval_ms"));
      r.ms[1] = std::stod(field(line, "fixup_ms"));
      r.ms[2] = std::stod(field(line, "flags_ms"));
      rows.push_back(r);
    }
  }
  return rows;
}

TEST(ExprProvisional, TheTableBoundsTodaysRecordAndEveryFinestChunkFits) {
  const std::vector<Row> rows = record();
  ASSERT_GT(rows.size(), 100u) << "the record is missing";
  std::map<std::string, std::pair<std::uint64_t, std::uint32_t>> ops;  // expr -> (operations, params)
  auto exprs = pt::reference_expressions();
  exprs.push_back(pt::epicycles(200));
  for (const auto& e : exprs) {
    std::string error;
    auto l = expr::lower(e.graph, e.outputs, e.params, error);
    ASSERT_TRUE(l) << e.id << ": " << error;
    ops[e.id] = {operations_of(*l), e.params};
    std::printf("{\"expr\": \"%s\", \"operations\": %llu}\n", e.id.c_str(), (unsigned long long)operations_of(*l));
  }
  double worst[2] = {0, 0}, needed_op[2] = {0, 0};
  std::size_t checked = 0;
  for (const Row& r : rows) {
    const auto it = ops.find(r.expr);
    if (it == ops.end()) continue;  // expr_surface's own rows: its formula is the scene's (the E17-E20 rows cover it)
    const auto [n, params] = it->second;
    std::uint32_t u = 64, v = 96;
    if (r.samples == 1048576) u = params == 2 ? 1024 : 1048576, v = params == 2 ? 1024 : 1;
    const StreamsLayout l = streams_layout(u, v, 1);
    const Coefficients c = coefficients(gpu::DeviceClass::AppleTile, r.ev);
    const auto counts = counts_of(l, n);
    for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
      // Uncut, as recorded: one dispatch per grid, each paying the fixed term.
      const std::uint64_t e = extent(p, l), dispatches = rects(p, l, 0, e).size();
      const std::uint64_t fixed = dispatches * c.dispatch_ps[int(p)], unit = c.group_ps[int(p)] * e;
      const std::uint64_t evals = p == Pass::Evaluate ? std::uint64_t(l.count) * n : 0;
      const double est = double(fixed + unit) + double(c.operation_ps) * double(evals);
      const double measured = r.ms[int(p)] * 1e9;
      const double ratio = measured / est;
      worst[int(r.ev)] = std::max(worst[int(r.ev)], ratio);
      if (evals) needed_op[int(r.ev)] = std::max(needed_op[int(r.ev)], (measured - double(fixed + unit)) / double(evals));
      EXPECT_LE(measured, est) << r.expr << " " << r.samples << " pass " << int(p);
      ++checked;
    }
    // The finest chunk on apple_tile at the default bound, at this expression's operation count.
    for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags})
      EXPECT_LE(estimate_ps(p, c, counts, l, 1), graph::kAppleTileDispatchNs * 1000) << r.expr << " pass " << int(p);
  }
  EXPECT_GT(checked, 300u);
  for (int ev = 0; ev < 2; ++ev) EXPECT_LE(worst[ev], 0.75) << "a provisional row keeps a margin over the record";
  for (int ev = 0; ev < 2; ++ev)
    std::printf("{\"evaluator\": \"%s\", \"largest_measured_over_estimated\": %.3f, \"op_ps_needed\": %.2f}\n",
                ev ? "kernel" : "tape", worst[ev], needed_op[ev]);
}

}  // namespace
}  // namespace palladion::render::exprnodes
