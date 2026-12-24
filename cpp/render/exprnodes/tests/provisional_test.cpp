// The provisional prices (cost.cpp) against today's Prepass record on the mini: every recorded pass of every expression,
// under each evaluator, is estimated at or above its time with a margin. Prints, per evaluator, the largest
// measured-to-estimated ratio and the figure per sample-operation that the record needs.
#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <map>
#include <string>

#include "palladion/eval/testing/reference_exprs.h"
#include "palladion/render/expr/tape.h"
#include "world.h"

namespace palladion::render::exprnodes::test {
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

TEST(ExprProvisional, ThePricesBoundTodaysRecord) {
  const std::vector<Row> rows = record();
  ASSERT_GT(rows.size(), 100u) << "the record is missing";
  struct Ops {
    std::uint64_t n[2];  // by Evaluator
    std::uint32_t params;
  };
  std::map<std::string, Ops> ops;
  auto exprs = pt::reference_expressions();
  exprs.push_back(pt::epicycles(200));
  for (const auto& e : exprs) {
    std::string error;
    auto l = expr::lower(e.graph, e.outputs, e.params, error);
    ASSERT_TRUE(l) << e.id << ": " << error;
    auto t = expr::compile_tape(*l, error);
    ASSERT_TRUE(t) << e.id << ": " << error;
    ops[e.id] = {{tape_operations(t->words), operations_of(*l)}, e.params};
  }
  double worst[2] = {0, 0}, needed_op[2] = {0, 0};
  std::size_t checked = 0;
  for (const Row& r : rows) {
    const auto it = ops.find(r.expr);
    if (it == ops.end()) continue;  // expr_surface's own rows: its formula is the scene's (the E17-E20 rows cover it)
    std::uint32_t u = 64, v = 96;
    if (r.samples == 1048576) u = it->second.params == 2 ? 1024 : 1048576, v = it->second.params == 2 ? 1024 : 1;
    const Work work{streams_layout(u, v, 1), it->second.n[int(r.ev)]};
    for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
      graph::PassCut cut = priced(p, coefficients(r.ev), {work});
      if (p != Pass::Evaluate && work.layout.seam_words) cut.dispatches = 2;  // the record's seam had a dispatch of its own
      const double measured = r.ms[int(p)] * 1e9, estimated = double(cut.at(cut.extent));
      worst[int(r.ev)] = std::max(worst[int(r.ev)], measured / estimated);
      if (p == Pass::Evaluate) {
        const double samples = double(work.layout.count) * double(work.operations);
        const double others = estimated - samples * double(coefficients(r.ev).operation_fs.value()) / 1000;
        needed_op[int(r.ev)] = std::max(needed_op[int(r.ev)], (measured - others) / samples);
      }
      EXPECT_LE(measured, estimated) << r.expr << " " << r.samples << " pass " << int(p);
      ++checked;
    }
  }
  EXPECT_GT(checked, 300u);
  for (int ev = 0; ev < 2; ++ev) {
    EXPECT_LE(worst[ev], 0.75) << "the prices keep a margin over the record";
    std::printf("{\"evaluator\": \"%s\", \"largest_measured_over_estimated\": %.3f, \"op_ps_needed\": %.2f}\n",
                ev ? "kernel" : "tape", worst[ev], needed_op[ev]);
  }
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
