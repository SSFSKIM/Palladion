#include "step_record.h"

#include <bit>
#include <cstring>

namespace palladion::ir::tools {
namespace {

namespace S = palladion::schema;
constexpr char kMagic[8] = {'P', 'L', 'D', 'S', 'T', 'E', 'P', '1'};

struct Writer {
  std::vector<std::uint8_t> out;
  void u(std::uint64_t v, int bytes) {
    for (int k = 0; k < bytes; ++k) out.push_back(std::uint8_t(v >> (8 * k)));
  }
  void u8(std::uint8_t v) { u(v, 1); }
  void u32(std::uint32_t v) { u(v, 4); }
  void i64(std::int64_t v) { u(std::uint64_t(v), 8); }
  void f64(double v) { u(std::bit_cast<std::uint64_t>(v), 8); }
  void bytes(std::span<const std::uint8_t> b) {
    u32(std::uint32_t(b.size()));
    out.insert(out.end(), b.begin(), b.end());
  }
  void str(const std::string& s) { bytes({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}); }
};

struct Reader {
  std::span<const std::uint8_t> in;
  std::size_t at = 0;
  bool ok = true;
  std::uint64_t u(int bytes) {
    if (in.size() - at < std::size_t(bytes)) {
      ok = false;
      return 0;
    }
    std::uint64_t v = 0;
    for (int k = 0; k < bytes; ++k) v |= std::uint64_t(in[at + std::size_t(k)]) << (8 * k);
    at += std::size_t(bytes);
    return v;
  }
  std::uint8_t u8() { return std::uint8_t(u(1)); }
  std::uint32_t u32() { return std::uint32_t(u(4)); }
  std::int64_t i64() { return std::int64_t(u(8)); }
  double f64() { return std::bit_cast<double>(u(8)); }
  // A count no longer than what is left at `each` bytes an item: a short record fails here.
  std::uint32_t count(std::size_t each) {
    const std::uint32_t n = u32();
    if (ok && std::size_t(n) * each > in.size() - at) ok = false;
    return ok ? n : 0;
  }
  std::vector<std::uint8_t> bytes() {
    const std::uint32_t n = count(1);
    std::vector<std::uint8_t> b(in.begin() + std::ptrdiff_t(at), in.begin() + std::ptrdiff_t(at + n));
    at += n;
    return b;
  }
  std::string str() {
    const auto b = bytes();
    return std::string(b.begin(), b.end());
  }
};

bool same_bits(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

// Where `got` differs from the recorded request `want`, or nothing.
std::string differs(const eval::StepRequest& got, const eval::StepRequest& want) {
  if (got.frame != want.frame || got.kind != want.kind)
    return "the call is frame " + std::to_string(got.frame) + " kind " + std::to_string(int(got.kind)) +
           ", the record's frame " + std::to_string(want.frame) + " kind " + std::to_string(int(want.kind));
  if (got.due.size() != want.due.size())
    return std::to_string(got.due.size()) + " due keys, the record's " + std::to_string(want.due.size());
  for (std::size_t i = 0; i < got.due.size(); ++i) {
    const auto &a = got.due[i], &b = want.due[i];
    bool same = a.track == b.track && a.clip == b.clip && a.j == b.j && a.n == b.n && a.marked == b.marked &&
                a.entry_calls == b.entry_calls && a.heartbeat == b.heartbeat && a.has_start == b.has_start &&
                a.start.size() == b.start.size();
    for (std::size_t c = 0; same && c < a.start.size(); ++c) same = same_bits(a.start[c], b.start[c]);
    if (!same)
      return "due key " + std::to_string(i) + " (track " + std::to_string(a.track) + ", clip " +
             std::to_string(a.clip) + ") differs from the record's";
  }
  if (got.reads.size() != want.reads.size())
    return std::to_string(got.reads.size()) + " declared reads, the record's " + std::to_string(want.reads.size());
  for (std::size_t i = 0; i < got.reads.size(); ++i) {
    const auto &a = got.reads[i], &b = want.reads[i];
    if (a.read != b.read || a.state != b.state || !same_bits(a.value, b.value))
      return "declared read " + std::to_string(a.read) + " differs from the record's";
  }
  return {};
}

eval::StepReply refusal(std::size_t call, const std::string& why) {
  eval::StepReply r;
  r.kind = eval::StepReply::Kind::Refusal;
  r.code = "STEP_REPLY_INVALID";
  r.text = "the recorded builder session diverges from this build at call " + std::to_string(call) + ": " + why +
           " (record a new session)";
  return r;
}

}  // namespace

std::vector<std::uint8_t> encode_record(const Hash& wire, std::span<const RecordedCall> calls) {
  Writer w;
  w.out.assign(std::begin(kMagic), std::end(kMagic));
  w.out.insert(w.out.end(), wire.bytes.begin(), wire.bytes.end());
  for (const RecordedCall& c : calls) {
    const eval::StepRequest& q = c.request;
    w.i64(q.frame);
    w.u8(std::uint8_t(q.kind));
    w.u32(std::uint32_t(q.due.size()));
    for (const auto& d : q.due) {
      w.u32(d.track);
      w.u32(d.clip);
      w.i64(d.j);
      w.i64(d.n);
      w.u8(std::uint8_t((d.marked ? 1 : 0) | (d.entry_calls ? 2 : 0) | (d.heartbeat ? 4 : 0) | (d.has_start ? 8 : 0)));
      w.u32(std::uint32_t(d.start.size()));
      for (double v : d.start) w.f64(v);
    }
    w.u32(std::uint32_t(q.reads.size()));
    for (const auto& r : q.reads) {
      w.u32(r.read);
      w.u8(std::uint8_t(r.state));
      w.f64(r.value);
    }
    w.u32(std::uint32_t(c.queries.size()));
    for (const RecordedQuery& x : c.queries) {
      w.u32(x.read.node);
      w.u8(std::uint8_t(x.read.channel));
      w.u8(std::uint8_t(x.read.property));
      w.u32(x.read.component);
      w.u32(x.read.frame);
      w.u8(std::uint8_t(x.state));
      w.f64(x.value);
    }
    const eval::StepReply& r = c.reply;
    w.u8(std::uint8_t(r.kind));
    w.u32(std::uint32_t(r.values.size()));
    for (const auto& v : r.values) {
      w.u32(std::uint32_t(v.size()));
      for (double x : v) w.f64(x);
    }
    w.bytes(r.moves);
    w.str(r.code);
    w.str(r.text);
  }
  return std::move(w.out);
}

std::optional<Record> decode_record(std::span<const std::uint8_t> bytes, std::string& error) {
  if (bytes.size() < sizeof kMagic || std::memcmp(bytes.data(), kMagic, sizeof kMagic) != 0) {
    error = "not a step record (no PLDSTEP1 header)";
    return std::nullopt;
  }
  Record out;
  if (bytes.size() < sizeof kMagic + out.wire.bytes.size()) {
    error = "a step record cut short in its wire digest";
    return std::nullopt;
  }
  std::memcpy(out.wire.bytes.data(), bytes.data() + sizeof kMagic, out.wire.bytes.size());
  Reader in{bytes, sizeof kMagic + out.wire.bytes.size()};
  while (in.ok && in.at < bytes.size()) {
    RecordedCall c;
    eval::StepRequest& q = c.request;
    q.frame = in.i64();
    q.kind = eval::StepRequest::Kind(in.u8());
    q.due.resize(in.count(29));
    for (auto& d : q.due) {
      d.track = in.u32();
      d.clip = in.u32();
      d.j = in.i64();
      d.n = in.i64();
      const std::uint8_t flags = in.u8();
      d.marked = flags & 1;
      d.entry_calls = flags & 2;
      d.heartbeat = flags & 4;
      d.has_start = flags & 8;
      d.start.resize(in.count(8));
      for (double& v : d.start) v = in.f64();
    }
    q.reads.resize(in.count(13));
    for (auto& r : q.reads) {
      r.read = in.u32();
      r.state = eval::ReadState(in.u8());
      r.value = in.f64();
    }
    c.queries.resize(in.count(23));
    for (RecordedQuery& x : c.queries) {
      x.read.node = in.u32();
      x.read.channel = S::ReadChannel(in.u8());
      x.read.property = S::PropertyId(in.u8());
      x.read.component = in.u32();
      x.read.frame = in.u32();
      x.state = eval::ReadState(in.u8());
      x.value = in.f64();
    }
    eval::StepReply& r = c.reply;
    r.kind = eval::StepReply::Kind(in.u8());
    r.values.resize(in.count(4));
    for (auto& v : r.values) {
      v.resize(in.count(8));
      for (double& x : v) x = in.f64();
    }
    r.moves = in.bytes();
    r.code = in.str();
    r.text = in.str();
    if (in.ok) out.calls.push_back(std::move(c));
  }
  if (!in.ok) {
    error = "a step record cut short in call " + std::to_string(out.calls.size());
    return std::nullopt;
  }
  return out;
}

eval::StepReply RecordingCallout::call(const eval::StepRequest& request, eval::StepQuery& query) {
  struct Recording final : eval::StepQuery {
    eval::StepQuery& inner;
    std::vector<RecordedQuery>& into;
    bool refused = false;
    Recording(eval::StepQuery& q, std::vector<RecordedQuery>& v) : inner(q), into(v) {}
    std::optional<double> query(const eval::ReadKey& read, eval::ReadState state) override {
      const std::optional<double> v = inner.query(read, state);
      if (v) into.push_back({read, state, *v});
      else refused = true;
      return v;
    }
  };
  RecordedCall c;
  c.request = request;
  Recording q(query, c.queries);
  const eval::StepReply reply = inner_.call(request, q);
  c.reply = reply;
  if (q.refused) {
    // The stage refused a query in this call, so this session failed: a reply the builder made
    // past it (a fallback) must not replay to a package. The record keeps a terminal refusal.
    c.reply = eval::StepReply{};
    c.reply.kind = eval::StepReply::Kind::Refusal;
    c.reply.code = "STEP_REPLY_INVALID";
    c.reply.text = "the recorded builder session made a query the stage refused at call " +
                   std::to_string(calls_.size()) + ": a refused session does not replay (record a new session)";
  }
  calls_.push_back(std::move(c));
  return reply;
}

eval::StepReply ReplayCallout::call(const eval::StepRequest& request, eval::StepQuery& query) {
  const std::size_t at = next_++;
  if (at >= calls_.size()) return refusal(at, "the record holds " + std::to_string(calls_.size()) + " calls");
  const RecordedCall& c = calls_[at];
  if (const std::string why = differs(request, c.request); !why.empty()) return refusal(at, why);
  for (const RecordedQuery& x : c.queries) {
    const std::optional<double> v = query.query(x.read, x.state);
    if (!v) return c.reply;  // the stage refused it by name, and the build fails there
    if (!same_bits(*v, x.value))
      return refusal(at, "a query of node " + std::to_string(x.read.node) + " gives " + std::to_string(*v) +
                             ", the record's " + std::to_string(x.value));
  }
  return c.reply;
}

}  // namespace palladion::ir::tools
