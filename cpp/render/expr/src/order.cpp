#include <algorithm>
#include <bit>
#include <queue>
#include <tuple>

#include "palladion/render/expr/lowering.h"

namespace palladion::render::expr {
namespace {

using U = std::uint32_t;

struct Value {  // what a node leaves: a loop, one for each of its states
  U of = 0;  // the part whose it is
  U weight = 0;  // numbers that it is, with its tangents
  U readers = 0;
  bool end = false;  // whether something past the scope's nodes reads it
};
struct Part {  // a node of the scope; a loop with its results, which are its states under other names and no work
  U node = 0;  // its place among the scope's nodes
  std::vector<U> also;  // its results' places
  U first = 0, values = 1;  // its values
  std::vector<U> reads;  // others' values, each once
  U depth = 0;
};
struct Parts {
  std::vector<Part> parts;
  std::vector<Value> values;
};

Parts parts_of(const Lowered& l, U s) {
  const Scope& sc = l.scopes[s];
  const auto& nodes = l.graph.nodes;
  Parts out;
  std::vector<U> value(nodes.size(), kNone), part(nodes.size(), kNone);  // by node
  for (U i = 0; i < sc.nodes.size(); ++i) {
    const U x = sc.nodes[i];
    const eval::ExprNode& n = nodes[x];
    if (n.op == ExprOp::LoopResult && part[n.a] != kNone) {
      out.parts[part[n.a]].also.push_back(i);
      value[x] = out.parts[part[n.a]].first + n.index;
      continue;
    }
    part[x] = U(out.parts.size()), value[x] = U(out.values.size());
    Part p{.node = i, .also = {}, .first = value[x], .values = 1, .reads = {}};
    switch (n.op) {
      case ExprOp::Const: case ExprOp::Param: case ExprOp::LoopIndex: case ExprOp::LoopState: case ExprOp::LoopResult: out.values.push_back({part[x]}); break;  // there without them
      case ExprOp::Loop:
        for (const std::uint8_t t : l.scopes[sc.body[x]].state_tangents) out.values.push_back({part[x], 1 + U(std::popcount(t))});
        p.values = U(out.values.size()) - p.first;
        break;
      default: out.values.push_back({part[x], 1 + U(std::popcount(sc.tangents[x]))});
    }
    out.parts.push_back(std::move(p));
  }
  const auto end = [&](U x) {
    if (value[x] != kNone) out.values[value[x]].end = true;
  };
  if (s == 0) {
    for (const U x : l.outputs) end(x);
  } else {
    const auto& args = nodes[sc.loop].args;
    for (std::size_t k = args.size() / 2; k < args.size(); ++k) end(args[k]);
  }
  for (Part& p : out.parts) {
    // A loop reads what its body does, and the loops in that.
    std::vector<std::pair<U, U>> bodies;  // a scope, and a loop of it
    const auto read = [&](U scope, U x) {
      for (const U o : nodes[x].operands())
        if (value[o] != kNone && l.home(scope, o) == s) p.reads.push_back(value[o]);
      if (nodes[x].op == ExprOp::Loop) bodies.emplace_back(scope, x);
    };
    read(s, sc.nodes[p.node]);
    while (!bodies.empty()) {
      const U b = l.scopes[bodies.back().first].body[bodies.back().second];
      bodies.pop_back();
      for (const U x : l.scopes[b].nodes) read(b, x);
    }
    std::ranges::sort(p.reads);
    p.reads.erase(std::ranges::unique(p.reads).begin(), p.reads.end());
    for (const U v : p.reads) ++out.values[v].readers, p.depth = std::max(p.depth, out.parts[out.values[v].of].depth + 1);
  }
  return out;
}

// The most that is held at once, in an order from the first to the last.
std::uint64_t held(const Parts& of, const std::vector<U>& order) {
  std::vector<U> left(of.values.size());
  for (U v = 0; v < left.size(); ++v) left[v] = of.values[v].readers;
  std::uint64_t now = 0, most = 0;
  for (const U i : order) {
    const Part& p = of.parts[i];
    for (U v = p.first; v < p.first + p.values; ++v) now += of.values[v].weight;
    most = std::max(most, now);
    for (const U v : p.reads)
      if (!--left[v] && !of.values[v].end) now -= of.values[v].weight;
    for (U v = p.first; v < p.first + p.values; ++v)  // a state that nothing reads
      if (!left[v] && !of.values[v].end) now -= of.values[v].weight;
  }
  return most;
}

// From the last to the first: of the parts that nobody before them waits for, always the one whose place there lets go of most,
// which is its values, less what of its operands is held from there on. Of equals the one that is `deepest`, or else the one that
// was free last; and of those the later one in the graph, so that the graph alone decides.
std::vector<U> from_the_end(const Parts& of, bool deepest) {
  const auto& [parts, values] = of;
  const U n = U(parts.size());
  std::vector<U> left(n, 0), since(n, 0), out(n);  // left: how often its values are read by those that have no place yet
  std::vector<std::int64_t> more(n, 0);  // numbers that are held for it, before it and not after
  std::vector<std::uint8_t> kept(values.size()), done(n, 0);
  std::vector<std::vector<U>> readers(values.size());
  for (U v = 0; v < values.size(); ++v) kept[v] = values[v].end, left[values[v].of] += values[v].readers, more[values[v].of] -= values[v].weight;
  for (U i = 0; i < n; ++i)
    for (const U v : parts[i].reads) readers[v].push_back(i), more[i] += values[v].end ? 0 : values[v].weight;
  using Turn = std::tuple<std::int64_t, U, U>;  // the greatest is next
  std::priority_queue<Turn> free;
  const auto offer = [&](U i) { free.emplace(-more[i], deepest ? parts[i].depth : since[i], i); };
  U turns = 0;
  for (U i = 0; i < n; ++i)
    if (!left[i]) offer(i);
  for (U k = n; k > 0;) {
    const auto [least, rank, i] = free.top();
    free.pop();
    if (done[i] || least != -more[i]) continue;  // offered again since, for less
    done[i] = 1, out[--k] = i, ++turns;
    for (const U v : parts[i].reads) {
      if (!kept[v]) {
        kept[v] = 1;
        for (const U r : readers[v])
          if (!done[r] && values[v].weight) {
            more[r] -= values[v].weight;
            if (!left[r]) offer(r);
          }
      }
      if (const U o = values[v].of; !--left[o]) since[o] = turns, offer(o);
    }
  }
  return out;
}

std::vector<U> as_it_is(const Parts& of) {
  std::vector<U> out(of.parts.size());
  for (U i = 0; i < out.size(); ++i) out[i] = i;
  return out;
}

}  // namespace

std::vector<U> lightest_order(const Lowered& l, U s) {
  const Parts of = parts_of(l, s);
  std::vector<U> best = as_it_is(of), out;
  const std::uint64_t own = held(of, best);
  std::uint64_t least = own;
  for (const bool deepest : {true, false}) {
    std::vector<U> other = from_the_end(of, deepest);
    if (const std::uint64_t h = held(of, other); h < least) least = h, best = std::move(other);
  }
  const auto& nodes = l.scopes[s].nodes;
  if (least == own) return nodes;
  for (const U i : best) {
    out.push_back(nodes[of.parts[i].node]);
    for (const U k : of.parts[i].also) out.push_back(nodes[k]);
  }
  return out;
}

std::uint64_t held_at_once(const Lowered& l, U s) {
  const Parts of = parts_of(l, s);
  return held(of, as_it_is(of));
}

}  // namespace palladion::render::expr
