// Independent specification of the bounded product worlds. No core,
// graph, device or driver dependencies; no observed order as input.
#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace palladion::render::loop::products {
using Bytes = std::uint64_t;
constexpr unsigned bit(unsigned i) { return 1u << i; }
enum class Availability { Absent, Hit, Claimed };
enum class Reply { Keep, Publish, Read };
enum class Wait { None, Budget, Device };
enum class Decision { Superseded, Accepted, Waiting, Never, Impossible };
struct Scenario {
  unsigned n = 0, roots = 0;
  std::array<unsigned, 4> inputs{};
  std::array<Bytes, 4> bytes{};
  std::array<Availability, 4> state{};
  Bytes limit = 0;
  int refuse = -1;  // device refuses this product if its reservation fits
  unsigned takeover = 0;  // after this many replies (zero: none)
  bool takeoverParked = false;  // after the scheduler has consumed a Device Wait
  bool reverse = false;
  unsigned carried = 0;
  Bytes charge(unsigned i) const { return ((bytes[i] + 255) / 256) * 256; }
};
// The fixture has at most four keys. Zero is no live generation;
// nonzero entries retain the exact generation, not a count or key mask.
using Generations = std::array<std::uint64_t, 4>;
enum class Drain { None, Once, RoomMismatch, TickMismatch, Unbalanced };
struct Restart {
  Generations former{}, winner{};
  unsigned adopted = 0, taken = 0;
  bool reads = false, waiters = false, linked = true;
};
struct Point {
  unsigned key = 0, generation = 0;
  Reply reply = Reply::Keep;
  bool acquired = false, never = false;
  Bytes held = 0, used = 0, request = 0;
  Wait ticket = Wait::None, arm = Wait::None;
  Generations pins{};
};
struct Path {
  std::vector<Point> asks;
  unsigned evictable = 0;
  unsigned retiredStillHeld = 0, claimedStillHeld = 0;
  Drain drain = Drain::None;
  Restart restart;
  bool noted = false;
  Decision decision = Decision::Superseded;
  bool retiredPark = false;
  Bytes postedHeld = 0, postedLimit = 0;
  Wait result = Wait::None;
  Bytes request = 0;
};

// The plan specifies root and input order. Low bits are earlier wires.
// A unit consumes its inputs depth first. Publish defers descent to a
// separate producer unit at the FIFO tail. Keep descends now. Neither
// Read nor a carried edge exposes dependencies along that path.
inline Path derive(const Scenario& s, bool stopAtRefusal = false, bool inlinePublish = false) {
  Path path;
  path.asks.reserve(s.n);
  Point p;
  for (unsigned i = 0; i < s.n; ++i) {
    if (s.state[i] != Availability::Absent) p.used += s.charge(i);
    if (s.state[i] == Availability::Hit) path.evictable |= bit(i);
  }
  std::array<unsigned, 5> units{s.roots};  // frame, then <= 4 producers
  unsigned count = 1, seen = s.carried;
  bool owns = false, stale = false;
  const auto visit = [&](auto&& self, unsigned inputs) -> void {
    while (inputs && !(stopAtRefusal && p.ticket != Wait::None)) {
      const unsigned i = std::countr_zero(inputs);
      inputs &= ~bit(i);
      if (seen & bit(i)) continue;
      seen |= bit(i);
      p.key = i;
      p.reply = Reply::Keep;
      p.acquired = false;
      p.generation = 0;
      if (!stale && p.ticket == Wait::None) {
        p.generation = 1;
        if (s.state[i] != Availability::Absent) p.reply = Reply::Read;
        else {
          owns = p.acquired = true;
          const auto bytes = s.charge(i);
          if (bytes > s.limit) p.never = true;
          else if (p.used + bytes > s.limit || int(i) == s.refuse) {
            p.ticket = p.arm = p.used + bytes > s.limit ? Wait::Budget : Wait::Device;
            p.request = bytes;
          } else {
            p.used += bytes;
            p.reply = Reply::Publish;
          }
        }
        if (p.reply != Reply::Keep) {
          p.held += s.charge(i);
          p.pins[i] = 1;
        }
      }
      path.asks.push_back(p);
      stale |= owns && s.takeover == path.asks.size();
      if (p.reply == Reply::Publish && !inlinePublish) units[count++] = s.inputs[i];
      else if (p.reply != Reply::Read) self(self, s.inputs[i]);
    }
  };
  for (unsigned i = 0; i < count; ++i) visit(visit, units[i]);
  if (!p.never && p.ticket != Wait::None) {
    path.result = p.ticket;
    path.request = p.request;
    path.postedHeld = p.held;
    path.postedLimit = s.limit;
  }
  // Unvisited/pruned store entries affect the refusal, not finality.
  // The request has to coexist only with the required accepted prefix.
  path.noted = !stale;
  if (stale) path.decision = Decision::Superseded;
  else if (p.never) path.decision = Decision::Never;
  else if (p.ticket == Wait::None) path.decision = Decision::Accepted;
  else if (p.ticket == Wait::Budget && p.held + p.request > s.limit) path.decision = Decision::Impossible;
  else path.decision = Decision::Waiting;
  path.retiredPark = s.takeoverParked;
  if (stale || s.takeoverParked) {
    // Each acquisition owns a claim, including the refused creation.
    // The winner takes the first. Only a consumed Wait has adopted the
    // remaining claims. Neither restart inherits old reads or waiters.
    auto& r = path.restart;
    for (const auto& point : path.asks) {
      if (!point.acquired) continue;
      if (!r.taken) {
        r.taken = bit(point.key);
        r.winner[point.key] = point.generation + 1;
      } else if (s.takeoverParked) {
        r.adopted |= bit(point.key);
        r.former[point.key] = point.generation;
      }
    }
    if (path.result != Wait::None) path.drain = Drain::Once;
  }
  return path;
}

// Field -> divergence. Preserve every key, generation, byte and point in
// order. In particular, never sort the actual walk or drop a Keep.
inline std::string compare(const Path& want, const Path& got) {
  if (want.asks.size() != got.asks.size()) return "order or missing ask";
  for (unsigned i = 0; i < want.asks.size(); ++i) {
    const Point& a = want.asks[i];
    const Point& b = got.asks[i];
    const std::string where = " at ask " + std::to_string(i);
    if (a.key != b.key) return "order" + where;
    if (a.acquired != b.acquired) return "D1 acquisition" + where;
    if (a.generation != b.generation || a.reply != b.reply) return "generation/answer" + where;
    if (a.held != b.held || a.used != b.used) return "D1 charge" + where;
    if (a.ticket != b.ticket || a.arm != b.arm || a.request != b.request || a.never != b.never)
      return "D2 refusal" + where;
    if (a.pins != b.pins) return "D4 pins" + where;
  }
  if (want.result != got.result || want.request != got.request) return "D2 result";
  if (want.postedHeld != got.postedHeld || want.postedLimit != got.postedLimit) return "posted charge or limit";
  if (want.noted != got.noted) return "D3 verdict";
  if (want.decision != got.decision)
    return want.decision == Decision::Superseded ? "D3 verdict" : "finality decision";
  if (want.retiredPark != got.retiredPark) return "D3 parked request";
  if (want.drain != got.drain) {
    if (got.drain == Drain::RoomMismatch) return "D3 Room accounting";
    if (got.drain == Drain::TickMismatch) return "D3 Tick lost subscription";
    return "D3 retirement count";
  }
  const auto& a = want.restart;
  const auto& b = got.restart;
  if (a.reads != b.reads) return "D3 reads survived restart";
  if (a.waiters != b.waiters) return "D3 waiters survived restart";
  if (a.former != b.former || a.winner != b.winner || a.adopted != b.adopted || a.taken != b.taken || !b.linked)
    return "D3 ownership after takeover";
  if (want.evictable != got.evictable) return "D4 worker return";
  if (want.claimedStillHeld != got.claimedStillHeld) return "D4 claimed generation held by worker";
  if (want.retiredStillHeld != got.retiredStillHeld) return "D4 retired generation still held";
  return {};
}
}  // namespace palladion::render::loop::products
