#include <algorithm>
#include <bit>
#include <queue>
#include <tuple>

#include "palladion/render/expr/lowering.h"

namespace palladion::render::expr {
namespace {

using U = std::uint32_t;

struct Part {  // a node of the scope, by its place among them
  std::vector<U> reads;  // others of the scope, each once
  U readers = 0, depth = 0;
  U weight = 0;  // numbers that its value is, with its tangents
  bool end = false;  // whether something past the scope's nodes reads it
};

std::vector<Part> parts_of(const Lowered& l, U s) {
  const Scope& sc = l.scopes[s];
  const auto& nodes = l.graph.nodes;
  std::vector<U> at(nodes.size(), kNone);
  for (U i = 0; i < sc.nodes.size(); ++i) at[sc.nodes[i]] = i;
  std::vector<Part> out(sc.nodes.size());
  const auto end = [&](U x) {
    if (at[x] != kNone) out[at[x]].end = true;
  };
  if (s == 0) {
    for (const U x : l.outputs) end(x);
  } else {
    const auto& args = nodes[sc.loop].args;
    for (std::size_t k = args.size() / 2; k < args.size(); ++k) end(args[k]);
  }
  for (U i = 0; i < out.size(); ++i) {
    const eval::ExprNode& n = nodes[sc.nodes[i]];
    Part& p = out[i];
    // A loop reads what its body does, and the loops in that.
    std::vector<std::pair<U, U>> bodies;  // a scope, and a loop of it
    const auto read = [&](U scope, U x) {
      for (const U o : nodes[x].operands())
        if (at[o] != kNone && l.home(scope, o) == s) p.reads.push_back(at[o]);
      if (nodes[x].op == ExprOp::Loop) bodies.emplace_back(scope, x);
    };
    read(s, sc.nodes[i]);
    while (!bodies.empty()) {
      const U b = l.scopes[bodies.back().first].body[bodies.back().second];
      bodies.pop_back();
      for (const U x : l.scopes[b].nodes) read(b, x);
    }
    std::ranges::sort(p.reads);
    p.reads.erase(std::ranges::unique(p.reads).begin(), p.reads.end());
    for (const U o : p.reads) ++out[o].readers, p.depth = std::max(p.depth, out[o].depth + 1);
    switch (n.op) {
      case ExprOp::Const: case ExprOp::Param: case ExprOp::LoopIndex: case ExprOp::LoopState: case ExprOp::LoopResult: break;  // there without them
      case ExprOp::Loop:
        for (const std::uint8_t t : l.scopes[sc.body[sc.nodes[i]]].state_tangents) p.weight += 1 + U(std::popcount(t));
        break;
      default: p.weight = 1 + U(std::popcount(sc.tangents[sc.nodes[i]]));
    }
  }
  return out;
}

// The most that is held at once, in an order from the first to the last.
std::uint64_t held(const std::vector<Part>& parts, const std::vector<U>& order) {
  std::vector<U> left(parts.size());
  for (U i = 0; i < parts.size(); ++i) left[i] = parts[i].readers;
  std::uint64_t now = 0, most = 0;
  for (const U i : order) {
    now += parts[i].weight, most = std::max(most, now);
    for (const U o : parts[i].reads)
      if (!--left[o] && !parts[o].end) now -= parts[o].weight;
  }
  return most;
}

// From the last to the first: of the nodes that nobody before them waits for, always the one whose place there lets go of most,
// which is its value, less what of its operands is held from there on. Of equals the one that is `deepest`, or else the one that was
// free last; and of those the later one in the graph, so that the graph alone decides.
std::vector<U> from_the_end(const std::vector<Part>& parts, bool deepest) {
  const U n = U(parts.size());
  std::vector<U> left(n), since(n, 0), out(n);
  std::vector<std::int64_t> more(n);  // numbers that are held for it, before it and not after
  std::vector<std::uint8_t> kept(n, 0), done(n, 0);
  std::vector<std::vector<U>> readers(n);
  for (U i = 0; i < n; ++i) {
    left[i] = parts[i].readers, kept[i] = parts[i].end, more[i] = -std::int64_t(parts[i].weight);
    for (const U o : parts[i].reads) readers[o].push_back(i), more[i] += parts[o].end ? 0 : parts[o].weight;
  }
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
    for (const U o : parts[i].reads) {
      if (!kept[o]) {
        kept[o] = 1;
        for (const U r : readers[o])
          if (!done[r] && parts[o].weight) {
            more[r] -= parts[o].weight;
            if (!left[r]) offer(r);
          }
      }
      if (!--left[o]) since[o] = turns, offer(o);
    }
  }
  return out;
}

}  // namespace

std::vector<U> lightest_order(const Lowered& l, U s) {
  const std::vector<Part> parts = parts_of(l, s);
  std::vector<U> best(parts.size());
  for (U i = 0; i < parts.size(); ++i) best[i] = i;
  std::uint64_t least = held(parts, best);
  for (const bool deepest : {true, false}) {
    std::vector<U> other = from_the_end(parts, deepest);
    if (const std::uint64_t h = held(parts, other); h < least) least = h, best = std::move(other);
  }
  for (U& i : best) i = l.scopes[s].nodes[i];
  return best;
}

std::uint64_t held_at_once(const Lowered& l, U s) {
  std::vector<U> as_it_is(l.scopes[s].nodes.size());
  for (U i = 0; i < as_it_is.size(); ++i) as_it_is[i] = i;
  return held(parts_of(l, s), as_it_is);
}

}  // namespace palladion::render::expr
