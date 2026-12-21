// Independent specification of the bounded product worlds. No core,
// graph, device or driver dependencies; no observed order as input.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace palladion::render::loop::products {
using Bytes = std::uint64_t;
constexpr unsigned bit(unsigned i) { return 1u << i; }
enum class Availability { Absent, Hit, Claimed };
enum class Reply { Keep, Publish, Read };
enum class Wait { None, Budget, Device };
struct Scenario {
  unsigned n = 0, roots = 0;
  std::array<unsigned, 4> inputs{};
  std::array<Bytes, 4> bytes{};
  std::array<Availability, 4> state{};
  Bytes limit = 0;
  int refuse = -1;  // device refuses this product if its reservation fits
  unsigned takeover = 0;  // after this many replies (zero: none)
  bool reverse = false;
  unsigned carried = 0;
  Bytes charge(unsigned i) const { return ((bytes[i] + 255) / 256) * 256; }
};
struct Point {
  unsigned key = 0, generation = 0;
  Reply reply = Reply::Keep;
  bool acquired = false, never = false;
  Bytes held = 0, used = 0, request = 0;
  Wait ticket = Wait::None, arm = Wait::None;
  std::set<std::pair<unsigned, unsigned>> pins;
};
struct Path {
  std::vector<Point> asks;
  unsigned evictable = 0;
  bool verdict = true;
  Wait result = Wait::None;
  Bytes request = 0;
};

// Every dependency-consistent order: an exposed product may be asked
// next. Read or carry prunes that edge, not another route to the same
// input. Keep as well as Publish exposes its inputs. The observer never
// supplies an order (or any other value) to this exploration.
inline std::vector<Path> derive(const Scenario& s, bool stopAtRefusal = false) {
  std::vector<Path> out;
  Point initial;
  Path path;
  for (unsigned i = 0; i < s.n; ++i) {
    if (s.state[i] != Availability::Absent) initial.used += s.charge(i);
    if (s.state[i] == Availability::Hit) path.evictable |= bit(i);
  }
  const auto visit = [&](auto&& self, unsigned available, unsigned seen, bool owns, bool stale, Point prev) -> void {
    available &= ~(seen | s.carried);
    if (!available || (stopAtRefusal && prev.ticket != Wait::None)) {
      path.verdict = !stale;
      path.result = prev.never ? Wait::None : prev.ticket;
      path.request = path.result == Wait::None ? 0 : prev.request;
      out.push_back(path);
      return;
    }
    for (unsigned i = 0; i < s.n; ++i) {
      if (!(available & bit(i))) continue;
      Point p = prev;
      p.key = i;
      p.reply = Reply::Keep;
      p.acquired = false;
      p.generation = 0;
      if (!stale && p.ticket == Wait::None) {
        p.generation = 1;
        if (s.state[i] != Availability::Absent) p.reply = Reply::Read;
        else {
          p.acquired = true;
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
          p.pins.emplace(i, 1);
        }
      }
      path.asks.push_back(p);
      const bool hasClaim = owns || p.acquired;
      const bool taken = stale || (s.takeover == path.asks.size() && hasClaim);
      self(self, available | (p.reply == Reply::Read ? 0u : s.inputs[i]), seen | bit(i), hasClaim, taken, p);
      path.asks.pop_back();
    }
  };
  visit(visit, s.roots, 0, false, false, initial);
  return out;
}

// Field -> divergence. Preserve every key, generation, byte and point in
// order. In particular, never sort the actual walk or drop a Keep.
inline std::string compare(const std::vector<Path>& expected, const Path& got) {
  for (const auto& want : expected) {
    if (want.asks.size() != got.asks.size() ||
        !std::equal(want.asks.begin(), want.asks.end(), got.asks.begin(),
                    [](const Point& a, const Point& b) { return a.key == b.key; })) continue;
    for (unsigned i = 0; i < want.asks.size(); ++i) {
      const Point& a = want.asks[i];
      const Point& b = got.asks[i];
      const std::string where = " at ask " + std::to_string(i);
      if (a.acquired != b.acquired) return "D1 acquisition" + where;
      if (a.generation != b.generation || a.reply != b.reply) return "generation/answer" + where;
      if (a.held != b.held || a.used != b.used) return "D1 charge" + where;
      if (a.ticket != b.ticket || a.arm != b.arm || a.request != b.request || a.never != b.never)
        return "D2 refusal" + where;
      if (a.pins != b.pins) return "D4 pins" + where;
    }
    if (want.verdict != got.verdict) return "D3 verdict";
    if (want.result != got.result || want.request != got.request) return "D2 result";
    if (want.evictable != got.evictable) return "D4 worker return";
    return {};
  }
  return "order or missing ask";
}
}  // namespace palladion::render::loop::products
