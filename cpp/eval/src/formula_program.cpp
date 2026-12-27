#include "formula_program.h"

#include <algorithm>
#include <array>
#include <bit>
#include <new>
#include <unordered_map>

namespace palladion::eval {

using lanes::Kernel;

void Rows::Free::operator()(double* p) const { ::operator delete[](p, std::align_val_t(64)); }

double* Rows::take(std::size_t count) {
  if (count > size_) {
    data_.reset(static_cast<double*>(::operator new[](count * sizeof(double), std::align_val_t(64))));
    size_ = count;
  }
  return data_.get();
}

std::size_t FormulaProgram::bytes() const {
  return ops_.capacity() * sizeof(lanes::Op) + runs_.capacity() * sizeof(lanes::Run) +
         general_.capacity() * sizeof(lanes::GeneralOp) + constants_.capacity() * sizeof(double) +
         chunks_.capacity() * sizeof(Chunk) + formulas_.capacity() * sizeof(Formula) +
         output_rows_.capacity() * sizeof(std::uint32_t);
}

// ------------------------------------------------------------------ writing the formulas down

FormulaProgram::Writer::Name& FormulaProgram::Writer::slot(const Program& p, std::uint32_t i, const Frame& f) {
  const Program::Node& n = p.nodes_[i];
  return n.free ? (*f.slots)[i] : main_[n.graph_index];
}

FormulaProgram::Writer::Name FormulaProgram::Writer::written(ExprOp op, std::uint8_t count, const OpContext& context, const Name* in) {
  bool constant = true;
  for (int k = 0; k < count; ++k) constant = constant && in[k].at == Name::At::Constant;
  if (constant) {  // folded by the rule itself
    double x[kMostOperands] = {};
    for (int k = 0; k < count; ++k) x[k] = in[k].value;
    return {Name::At::Constant, 0, op_row(op).value(x, context)};
  }
  if (op == ExprOp::Select && in[0].at == Name::At::Constant) return in[in[0].value != 0 ? 1 : 2];
  Written w{op, count, context, {}};
  for (int k = 0; k < count; ++k) w.in[k] = in[k];
  ops_.push_back(w);
  return {Name::At::Op, std::uint32_t(ops_.size() - 1), 0};
}

void FormulaProgram::Writer::loop(const Program& p, std::uint32_t i, const Frame& f, Resolver& leaves) {
  const Program::Node& n = p.nodes_[i];
  const std::uint32_t m = n.states;
  std::vector<Name> states(m), next(m);
  for (std::uint32_t j = 0; j < m; ++j) states[j] = slot(p, p.operands_[n.first + j], f);
  std::vector<Name> scratch(p.nodes_.size());
  for (std::uint32_t k = 0; k < n.index; ++k) {
    Frame g{&scratch, static_cast<double>(k), states.data()};
    for (std::uint32_t b : p.bodies_[n.body]) {
      node(p, b, g, leaves);
      if (refused_) return;  // cut short: no states are kept, so the next formula to read it writes it again
    }
    for (std::uint32_t j = 0; j < m; ++j) next[j] = slot(p, p.operands_[n.first + m + j], g);
    std::swap(states, next);
  }
  (n.free ? inner_ : results_)[n.graph_index] = std::move(states);
}

void FormulaProgram::Writer::node(const Program& p, std::uint32_t i, const Frame& f, Resolver& leaves) {
  const Program::Node& n = p.nodes_[i];
  if (!n.free && main_[n.graph_index].at != Name::At::None) return;  // another formula, or this one, wrote it
  if (++spent_ > kMostOps) {
    refused_ = true;
    return;
  }
  const auto constant = [](double v) { return Name{Name::At::Constant, 0, v}; };
  const auto of = [&](const Leaf& leaf) -> Name {
    switch (leaf.kind) {
      case Leaf::Kind::Input: return {Name::At::Input, leaf.input, 0};
      case Leaf::Kind::Constant: return constant(leaf.value);
      case Leaf::Kind::Wire: break;
    }
    nodes(*leaf.program, leaves);
    return main_[leaf.program->nodes_[leaf.program->outputs_[leaf.output]].graph_index];
  };
  Name out;
  switch (n.op) {
    case ExprOp::Loop:
      if (!n.free && results_.count(n.graph_index)) return;
      loop(p, i, f, leaves);
      return;
    case ExprOp::LoopResult: {
      const Program::Node& l = p.nodes_[p.operands_[n.first]];
      out = (l.free ? inner_ : results_).at(l.graph_index)[n.index];
      break;
    }
    case ExprOp::LoopState: out = f.states[n.index]; break;
    case ExprOp::Const: out = constant(n.value); break;
    case ExprOp::LoopIndex: out = constant(f.k); break;
    case ExprOp::Time: out = of(leaves.time()); break;
    case ExprOp::Read: out = of(leaves.read(n.index)); break;
    case ExprOp::Param: out = of(leaves.param(n.index)); break;
    default: {
      Name x[kMostOperands];
      for (std::uint32_t k = 0; k < n.count; ++k) x[k] = slot(p, p.operands_[n.first + k], f);
      out = written(n.op, std::uint8_t(n.count), n.context(), x);
    }
  }
  if (!refused_) slot(p, i, f) = out;
}

bool FormulaProgram::Writer::nodes(const Program& p, Resolver& leaves) {
  Frame f{nullptr, 0, nullptr};
  for (std::uint32_t i : p.top_) {
    node(p, i, f, leaves);
    if (refused_) return false;
  }
  return true;
}

bool FormulaProgram::Writer::add(const Program& program, Resolver& leaves) {
  spent_ = 0;
  refused_ = false;
  if (!nodes(program, leaves)) return false;
  // A refused formula leaves what it had written whole, which the next one may read: a node's name and a loop's
  // states are kept only once they are complete (node(), loop()), and an operation no output reaches is dropped
  // (make()). What it was in the middle of it does not leave.
  firsts_.push_back(std::uint32_t(outputs_.size()));
  for (std::uint32_t o : program.outputs_) outputs_.push_back(main_[program.nodes_[o].graph_index]);
  ends_.push_back(std::uint32_t(ops_.size()));
  return true;
}

// ------------------------------------------------------------------ making the program

namespace {

Kernel kernel_of(ExprOp op, bool first_constant, bool second_constant) {
  switch (op) {
    case ExprOp::Add: return first_constant || second_constant ? Kernel::AddRC : Kernel::AddRR;
    case ExprOp::Sub: return first_constant ? Kernel::SubCR : second_constant ? Kernel::SubRC : Kernel::SubRR;
    case ExprOp::Mul: return first_constant || second_constant ? Kernel::MulRC : Kernel::MulRR;
    case ExprOp::Div: return first_constant ? Kernel::DivCR : second_constant ? Kernel::DivRC : Kernel::DivRR;
    case ExprOp::Neg: return Kernel::Neg;
    case ExprOp::Sqrt: return Kernel::Sqrt;
    case ExprOp::Abs: return Kernel::Abs;
    case ExprOp::Floor: return Kernel::Floor;
    case ExprOp::Ceil: return Kernel::Ceil;
    case ExprOp::Min: return Kernel::Min;
    case ExprOp::Max: return Kernel::Max;
    case ExprOp::Lt: return Kernel::Lt;
    case ExprOp::Le: return Kernel::Le;
    case ExprOp::Eq: return Kernel::Eq;
    case ExprOp::Not: return Kernel::Not;
    case ExprOp::And: return Kernel::And;
    case ExprOp::Or: return Kernel::Or;
    case ExprOp::Select: return Kernel::Select;
    case ExprOp::Sampled: return Kernel::General;
    case ExprOp::Field:
    case ExprOp::ScaleColor:
    case ExprOp::Random: return Kernel::Several;
    default: return op_row(op).arity == 1 ? Kernel::Call1 : Kernel::General;
  }
}
bool takes_constant(Kernel k) {
  return k == Kernel::AddRC || k == Kernel::SubRC || k == Kernel::SubCR || k == Kernel::MulRC || k == Kernel::DivRC ||
         k == Kernel::DivCR;
}

}  // namespace

FormulaProgram FormulaProgram::Writer::make(std::size_t input_count) {
  FormulaProgram out;
  const std::size_t n = ops_.size();
  const std::size_t formulas = firsts_.size();
  const auto outputs_end = [&](std::size_t f) { return f + 1 < formulas ? firsts_[f + 1] : std::uint32_t(outputs_.size()); };

  // The operations an output reaches; another's writing left the rest.
  std::vector<char> live(n, 0);
  for (const Name& o : outputs_)
    if (o.at == Name::At::Op) live[o.index] = 1;
  for (std::size_t i = n; i-- > 0;)
    if (live[i])
      for (int k = 0; k < ops_[i].count; ++k)
        if (ops_[i].in[k].at == Name::At::Op) live[ops_[i].in[k].index] = 1;

  // Chunks: runs of the operations as written (a formula's, with what it is the first to read), and the
  // formulas whose last operation each holds.
  struct Cut {
    std::uint32_t op_end, formula_end;
  };
  std::vector<Cut> cuts;
  std::vector<std::uint32_t> chunk_of(n, 0);
  {
    std::size_t held = 0;
    std::uint32_t f = 0;
    for (std::uint32_t i = 0; i < n; ++i) {
      while (f < formulas && ends_[f] <= i) {  // formula f's operations are all written
        ++f;
        if (held >= kChunk) cuts.push_back({i, f}), held = 0;
      }
      chunk_of[i] = std::uint32_t(cuts.size());
      held += live[i];
      if (held >= 2 * kChunk) cuts.push_back({i + 1, f}), held = 0;  // a long formula is cut where it stands
    }
    cuts.push_back({std::uint32_t(n), std::uint32_t(formulas)});
  }

  // A value another chunk reads, or a formula whose outputs leave in another chunk, keeps a row of its
  // own; any other has a row of its chunk's, which the next chunk writes over.
  std::vector<std::uint32_t> formula_chunk(formulas);
  {
    std::uint32_t c = 0;
    for (std::uint32_t f = 0; f < formulas; ++f) {
      while (f >= cuts[c].formula_end) ++c;
      formula_chunk[f] = c;
    }
  }
  std::vector<char> kept(n, 0);
  for (std::size_t i = 0; i < n; ++i)
    if (live[i])
      for (int k = 0; k < ops_[i].count; ++k)
        if (const Name& x = ops_[i].in[k]; x.at == Name::At::Op && chunk_of[x.index] != chunk_of[i]) kept[x.index] = 1;
  for (std::uint32_t f = 0; f < formulas; ++f)
    for (std::uint32_t o = firsts_[f]; o < outputs_end(f); ++o)
      if (outputs_[o].at == Name::At::Op && chunk_of[outputs_[o].index] != formula_chunk[f]) kept[outputs_[o].index] = 1;

  constexpr std::uint32_t kKept = 0x80000000u;  // a row named before the count of a chunk's rows is known
  std::uint32_t kept_rows = std::uint32_t(input_count), local_rows = 0;
  std::vector<std::uint32_t> row(n, 0);
  std::unordered_map<std::uint64_t, std::uint32_t> constant_at;
  const auto constant = [&](double v) {
    const auto [it, fresh] = constant_at.try_emplace(std::bit_cast<std::uint64_t>(v), std::uint32_t(out.constants_.size()));
    if (fresh) out.constants_.push_back(v);
    return it->second;
  };

  out.output_rows_.resize(outputs_.size());
  for (std::size_t f = 0; f < formulas; ++f) out.formulas_.push_back({firsts_[f], outputs_end(f) - firsts_[f]});

  std::vector<std::uint32_t> waiting(n, 0);                 // operands of this chunk not yet scheduled
  std::vector<std::vector<std::uint32_t>> readers;          // of this chunk's operations, in this chunk
  std::uint32_t begin = 0, formula = 0;
  for (std::uint32_t c = 0; c < cuts.size(); ++c) {
    const std::uint32_t end = cuts[c].op_end;
    std::uint32_t local = 0;
    std::unordered_map<std::uint64_t, std::uint32_t> splat;  // this chunk's rows of constants
    std::vector<lanes::Op> splats;
    const auto splat_row = [&](double v) {
      const auto [it, fresh] = splat.try_emplace(std::bit_cast<std::uint64_t>(v), local);
      if (fresh) splats.push_back({local++, constant(v), 0, 0});
      return it->second;
    };
    const auto row_of = [&](const Name& x) -> std::uint32_t {
      switch (x.at) {
        case Name::At::Constant: return splat_row(x.value);
        case Name::At::Input: return kKept | x.index;
        default: return row[x.index];
      }
    };
    // The order within the chunk: always the kernel with the most operations whose operands are ready,
    // all of them and those they make ready, so that a switch between kernels is rare.
    readers.assign(end - begin, {});
    std::array<std::vector<std::uint32_t>, (std::size_t(ExprOp::MAX) + 1) * 4> ready;
    const auto queue_of = [&](std::uint32_t i) {
      const Written& w = ops_[i];
      const bool a = w.count > 0 && w.in[0].at == Name::At::Constant, b = w.count > 1 && w.in[1].at == Name::At::Constant;
      return std::size_t(w.op) * 4 + (takes_constant(kernel_of(w.op, a, b)) ? (a ? 1 : 2) : 0);
    };
    std::size_t left = 0;
    for (std::uint32_t i = begin; i < end; ++i) {
      if (!live[i]) continue;
      ++left;
      waiting[i] = 0;
      for (int k = 0; k < ops_[i].count; ++k)
        if (const Name& x = ops_[i].in[k]; x.at == Name::At::Op && x.index >= begin) {
          ++waiting[i];
          readers[x.index - begin].push_back(i);
        }
      if (!waiting[i]) ready[queue_of(i)].push_back(i);
    }
    std::vector<lanes::Op> ops;
    std::vector<lanes::Run> runs;
    while (left) {
      std::size_t best = 0;
      for (std::size_t q = 1; q < ready.size(); ++q)
        if (ready[q].size() > ready[best].size()) best = q;
      std::vector<std::uint32_t>& q = ready[best];
      const Written& w0 = ops_[q[0]];
      const Kernel kernel = kernel_of(w0.op, w0.count > 0 && w0.in[0].at == Name::At::Constant,
                                      w0.count > 1 && w0.in[1].at == Name::At::Constant);
      lanes::Run run{kernel, std::uint32_t(ops.size()), 0, op_row(w0.op).value};
      for (std::size_t at = 0; at < q.size(); ++at) {
        const std::uint32_t i = q[at];
        const Written& w = ops_[i];
        lanes::Op op{0, 0, 0, 0};
        if (takes_constant(kernel)) {
          const bool first = w.in[0].at == Name::At::Constant;
          op.a = row_of(w.in[first ? 1 : 0]);
          op.b = constant(w.in[first ? 0 : 1].value);
        } else if (kernel == Kernel::Several) {
          lanes::GeneralOp g{op_row(w.op).value, w.context, {}, w.count};
          for (int k = 0; k < w.count; ++k) g.in[k] = row_of(w.in[k]);
          op.a = std::uint32_t(out.general_.size());
          out.general_.push_back(g);
        } else {
          op.a = row_of(w.in[0]);
          if (w.count > 1) op.b = row_of(w.in[1]);
          if (w.count > 2) op.c = row_of(w.in[2]);
          if (kernel == Kernel::General) {
            if (w.count < 2) op.b = op.a;
            op.c = std::uint32_t(out.general_.size());
            out.general_.push_back({op_row(w.op).value, w.context, {}, 0});
          }
        }
        row[i] = kept[i] ? kKept | kept_rows++ : local++;
        op.out = row[i];
        ops.push_back(op);
        ++run.count;
        --left;
        for (std::uint32_t r : readers[i - begin])
          if (--waiting[r] == 0) ready[queue_of(r)].push_back(r);  // may be this queue: it runs in this run
      }
      q.clear();
      runs.push_back(run);
    }
    Chunk chunk{0, 0, formula, cuts[c].formula_end};
    for (; formula < cuts[c].formula_end; ++formula)
      for (std::uint32_t o = firsts_[formula]; o < outputs_end(formula); ++o) out.output_rows_[o] = row_of(outputs_[o]);
    chunk.run_begin = std::uint32_t(out.runs_.size());
    if (!splats.empty()) {
      out.runs_.push_back({Kernel::Splat, std::uint32_t(out.ops_.size()), std::uint32_t(splats.size()), nullptr});
      out.ops_.insert(out.ops_.end(), splats.begin(), splats.end());
    }
    const std::uint32_t base = std::uint32_t(out.ops_.size());
    for (lanes::Run r : runs) {
      r.begin += base;
      out.runs_.push_back(r);
    }
    out.ops_.insert(out.ops_.end(), ops.begin(), ops.end());
    chunk.run_end = std::uint32_t(out.runs_.size());
    out.chunks_.push_back(chunk);
    local_rows = std::max(local_rows, local);
    begin = end;
  }
  // A chunk's rows first, then the inputs and the kept.
  const auto settle = [&](std::uint32_t& r) {
    if (r & kKept) r = local_rows + (r & ~kKept);
  };
  for (const lanes::Run& r : out.runs_)
    for (std::uint32_t i = r.begin; i < r.begin + r.count; ++i) {
      lanes::Op& op = out.ops_[i];
      settle(op.out);
      if (r.kernel == Kernel::Splat) continue;
      settle(op.a);
      if (!takes_constant(r.kernel)) settle(op.b);
      if (r.kernel == Kernel::Select) settle(op.c);
      if (r.kernel == Kernel::Several)
        for (std::uint32_t& in : out.general_[op.a].in) settle(in);
    }
  for (std::uint32_t& r : out.output_rows_) settle(r);
  out.input_row_ = local_rows;
  out.rows_ = std::size_t(local_rows) + kept_rows;
  return out;
}

}  // namespace palladion::eval
