#include "row_checks.h"

#include <algorithm>
#include <set>

#include "palladion/eval/tables.h"

namespace palladion::eval {

namespace S = palladion::schema;

std::string RowChecks::named(std::uint32_t node) const {
  const S::Node& n = *comp_.nodes()->Get(node);
  const std::string type = n.type_name() ? n.type_name()->str() : S::EnumNameNodeKind(n.kind_type());
  return type + (n.key() ? "[" + n.key()->str() + "]" : "") + " (node " + std::to_string(node) + ")";
}

void RowChecks::refuse(const ir::DiagnosticCode& code, std::uint32_t node, const std::string& what) {
  const S::Node& n = *comp_.nodes()->Get(node);
  ir::Diagnostic& x = out_.add(code, named(node) + " " + what);
  x.node_id = n.id();
  if (const auto* p = n.provenance()) {
    if (p->file()) x.file = p->file()->str();
    x.line = p->line();
  }
  ok_ = false;
}

const S::Table* RowChecks::table_of(const ir::DiagnosticCode& code, std::uint32_t node, std::uint32_t table) {
  const S::Table* t = table < comp_.nodes()->size() ? comp_.nodes()->Get(table)->kind_as_Table() : nullptr;
  if (!t) refuse(code, node, "names node " + std::to_string(table) + " as its table, which is no Table");
  return t;
}

void RowChecks::columns(const ir::DiagnosticCode& code, std::uint32_t node, std::uint32_t table, std::span<const Wanted> wanted) {
  const auto* columns = comp_.nodes()->Get(table)->kind_as_Table()->columns();
  const std::uint32_t count = columns ? columns->size() : 0;
  for (const Wanted& w : wanted) {
    if (w.column == kNone) continue;
    const std::string takes = std::string("takes its ") + w.what + " from ";
    if (w.column >= count) {
      refuse(code, node, takes + "column " + std::to_string(w.column) + " of " + named(table) + ", which has " + std::to_string(count));
      continue;
    }
    const S::Column& x = *columns->Get(w.column);
    if (std::ranges::find(w.may, std::pair(x.kind(), std::uint32_t(x.width()))) == w.may.end())
      refuse(code, node, takes + "the column \"" + (x.name() ? x.name()->str() : "") + "\", a " + S::EnumNameColumnKind(x.kind()) + " " +
                             std::to_string(x.width()) + " wide, and it is " + w.is);
  }
}

bool RowChecks::reads_field(std::vector<std::uint32_t> outputs) const {
  std::vector<std::pair<std::uint32_t, std::uint32_t>> columns;
  std::vector<std::vector<std::uint32_t>> expressions{std::move(outputs)};
  std::set<std::pair<std::uint32_t, std::uint32_t>> met;
  bool found = false;
  while (!found && !(expressions.empty() && columns.empty())) {
    if (!columns.empty()) {
      const auto at = columns.back();
      columns.pop_back();
      if (!met.insert(at).second) continue;
      const S::Table* t = comp_.nodes()->Get(at.first)->kind_as_Table();
      const S::ExprRef* f = t->columns() && at.second < t->columns()->size() ? t->columns()->Get(at.second)->formula() : nullptr;
      if (f && f->outputs()) expressions.emplace_back(f->outputs()->begin(), f->outputs()->end());
      continue;
    }
    const std::vector<std::uint32_t> from = std::move(expressions.back());
    expressions.pop_back();
    each_reached(graph_, from, [&](const ExprNode& n) {
      found = found || n.op == ExprOp::Field;
      if (n.op != ExprOp::Column) return;
      const S::ColumnRead& r = *comp_.column_reads()->Get(n.index);
      if (r.component() != kRowItself && r.component() != kRowNumber) columns.push_back({r.table(), r.column()});
    });
  }
  return found;
}

}  // namespace palladion::eval
