// A calibration sitting's artifact (palladion/graph/check/calibrate_io.h).
#include "palladion/graph/check/calibrate_io.h"

#include <zlib.h>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <random>
#include <sstream>

#include "calibrate_io_decision.h"
#include "palladion/graph/check/calibration_checks.h"
#include "palladion/gpu/device_class.h"
#include "palladion/ir/hash.h"

namespace palladion::graph::check {

namespace {

constexpr std::string_view kMagic = "palladion-calibration-artifact";

bool escaped_byte(unsigned char c) {
  return c <= 0x20 || c >= 0x7f || c == '%' || c == '=' || c == ',' || c == ':' || c == ';';
}

std::string esc(std::string_view s) {
  static const char* hex = "0123456789ABCDEF";
  std::string o;
  for (const char ch : s) {
    const auto c = static_cast<unsigned char>(ch);
    if (escaped_byte(c)) {
      o += '%';
      o += hex[c >> 4];
      o += hex[c & 15];
    } else {
      o += ch;
    }
  }
  return o;
}

bool unesc(std::string_view s, std::string* out) {
  out->clear();
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] != '%') {
      if (escaped_byte(static_cast<unsigned char>(s[i]))) return false;
      *out += s[i];
      continue;
    }
    if (i + 2 >= s.size()) return false;
    unsigned v = 0;
    const auto [p, ec] = std::from_chars(s.data() + i + 1, s.data() + i + 3, v, 16);
    if (ec != std::errc() || p != s.data() + i + 3) return false;
    *out += static_cast<char>(v);
    i += 2;
  }
  return true;
}

std::vector<std::string_view> split(std::string_view s, char sep) {
  std::vector<std::string_view> o;
  if (s.empty()) return o;
  std::size_t at = 0;
  for (;;) {
    const std::size_t n = s.find(sep, at);
    o.push_back(s.substr(at, n == std::string_view::npos ? std::string_view::npos : n - at));
    if (n == std::string_view::npos) return o;
    at = n + 1;
  }
}

template <class T>
bool parse_uint(std::string_view s, T* out) {
  if (s.empty()) return false;
  const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), *out);
  return ec == std::errc() && p == s.data() + s.size();
}

std::string u64s(const std::vector<std::uint64_t>& v) {
  std::string s;
  for (std::size_t i = 0; i < v.size(); ++i) s += (i ? "," : "") + std::to_string(v[i]);
  return s;
}

template <class T>
bool parse_list(std::string_view s, std::vector<T>* out) {
  out->clear();
  for (const std::string_view x : split(s, ',')) {
    T v{};
    if (!parse_uint(x, &v)) return false;
    out->push_back(v);
  }
  return true;
}

std::string strings(const std::vector<std::string>& v) {
  std::string s;
  for (std::size_t i = 0; i < v.size(); ++i) s += (i ? "," : "") + esc(v[i]);
  return s;
}

bool parse_strings(std::string_view s, std::vector<std::string>* out) {
  out->clear();
  for (const std::string_view x : split(s, ',')) {
    std::string v;
    if (!unesc(x, &v)) return false;
    out->push_back(std::move(v));
  }
  return true;
}

std::string opt_u64(const std::optional<std::uint64_t>& v) { return v ? std::to_string(*v) : "na"; }

bool parse_opt_u64(std::string_view s, std::optional<std::uint64_t>* out) {
  if (s == "na") {
    out->reset();
    return true;
  }
  std::uint64_t v = 0;
  if (!parse_uint(s, &v)) return false;
  *out = v;
  return true;
}

std::string class_of(const std::optional<gpu::DeviceClass>& c) { return c ? gpu::className(*c) : "na"; }

bool parse_class(std::string_view s, std::optional<gpu::DeviceClass>* out) {
  if (s == "na") {
    out->reset();
    return true;
  }
  *out = gpu::classNamed(std::string(s));
  return out->has_value();
}

bool parse_bool(std::string_view s, bool* out) {
  if (s != "0" && s != "1") return false;
  *out = s == "1";
  return true;
}

std::string double_text(double v) {
  char b[40];
  std::snprintf(b, sizeof b, "%.17g", v);
  return b;
}

bool parse_double(std::string_view s, double* out) {
  if (s.empty()) return false;
  const std::string t(s);
  char* end = nullptr;
  *out = std::strtod(t.c_str(), &end);
  return end == t.c_str() + t.size();
}

/// A line's fields after its kind, each read off by name; what is left is unknown.
class Fields {
 public:
  bool read(std::string_view rest, std::string* error) {
    for (const std::string_view tok : split(rest, ' ')) {
      const std::size_t eq = tok.find('=');
      if (eq == std::string_view::npos || eq == 0) return *error = "a field '" + std::string(tok) + "' is not key=value", false;
      if (!f_.emplace(std::string(tok.substr(0, eq)), tok.substr(eq + 1)).second)
        return *error = "the field " + std::string(tok.substr(0, eq)) + " twice", false;
    }
    return true;
  }
  /// The value of `key`, taken; none (and `error` set) where it is missing.
  std::optional<std::string_view> take(const std::string& key) {
    const auto it = f_.find(key);
    if (it == f_.end()) {
      if (error_.empty()) error_ = "no field " + key;
      return std::nullopt;
    }
    const std::string_view v = it->second;
    f_.erase(it);
    return v;
  }
  template <class F>
  void get(const std::string& key, F&& parse) {
    const std::optional<std::string_view> v = take(key);
    if (v && !parse(*v) && error_.empty()) error_ = "the field " + key + "=" + std::string(*v) + " does not read";
  }
  std::string finish() {
    if (error_.empty() && !f_.empty()) error_ = "an unknown field " + f_.begin()->first;
    return error_;
  }

 private:
  std::map<std::string, std::string_view> f_;
  std::string error_;
};


std::string point_line(const SweepPoint& p, std::size_t index, const std::string& run_id) {
  std::string cols;
  for (std::size_t i = 0; i < p.columns.size(); ++i)
    cols += (i ? "," : "") + esc(p.columns[i].first) + ":" + std::to_string(p.columns[i].second);
  std::string chunk_cols;
  for (std::size_t i = 0; i < p.chunk_columns.size(); ++i) chunk_cols += (i ? ";" : "") + u64s(p.chunk_columns[i]);
  return "point index=" + std::to_string(index) + " run_id=" + esc(run_id) + " shape=" + esc(p.shape) +
         " growing=" + (p.growing ? "1" : "0") + " granularity=" + (p.granularity == RunGranularity::Pass ? "pass" : "node") +
         " extent=" + std::to_string(p.extent) + " chunk_units=" + std::to_string(p.chunk_units) +
         " chunks=" + std::to_string(p.chunks) + " pass=" + std::to_string(p.pass) + " columns=" + cols +
         " per_dispatch_columns=" + strings(p.per_dispatch_columns) +
         " chunk_dispatches=" + u64s(std::vector<std::uint64_t>(p.chunk_dispatches.begin(), p.chunk_dispatches.end())) +
         " declared_dispatches=" + std::to_string(p.declared_dispatches) + " chunk_columns=" + chunk_cols +
         " brackets=" + std::to_string(p.brackets) + " estimate_ps=" + std::to_string(p.estimate_ps) +
         " calibrated=" + (p.calibrated ? "1" : "0") + " samples_ns=" + u64s(p.samples_ns) +
         " median_ps=" + opt_u64(p.median_ps) + " empty_samples_ns=" + u64s(p.empty_samples_ns) +
         " empty_median_ps=" + opt_u64(p.empty_median_ps) + " eligible=" + (p.eligible ? "1" : "0") +
         " device_class=" + class_of(p.device_class) + " executor=" + esc(p.executor) +
         " validated=" + (p.validated ? "1" : "0") + " timestamps=" + (p.timestamps ? "1" : "0") + " device=" + esc(p.device) +
         " refusal=" + esc(p.refusal) + "\n";
}

std::string head_of(std::span<const NamedSpec> specs) {
  const std::string run_id = specs.empty() ? "" : specs.front().spec.run_id;
  const std::optional<gpu::DeviceClass> dc = specs.empty() ? std::nullopt : specs.front().spec.device_class;
  std::string s = std::string(kMagic) + " " + std::to_string(kCalibrationArtifactVersion) + "\n";
  s += "# A calibration sitting's specs and sweep points (palladion/graph/check/calibrate_io.h): a 'point' line each, in "
       "the order calibrate_cost read them; fields key=value, strings percent-escaped, lists ',' (chunk_columns ';' "
       "between chunks), na absent; complete only with its 'end' line.\n";
  s += "run run_id=" + esc(run_id) + " device_class=" + class_of(dc) +
       " publish=" + (specs.empty() ? "" : esc(specs.front().name)) + "\n";
  for (const NamedSpec& n : specs) {
    char h[24];
    std::snprintf(h, sizeof h, "%016llx", (unsigned long long)calibration_spec_hash(n.spec));
    s += "spec name=" + esc(n.name) + " hash=" + h + " " + calibration_spec_text(n.spec) + "\n";
  }
  return s;
}

std::string end_line(std::string_view run, std::size_t points) {
  return "pending run_id=" + esc(run) + "\nend points=" + std::to_string(points) + "\n";
}

std::string digest(std::string_view bytes) {
  return "blake3:" + ir::blake3({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()}).hex();
}

// Project only the first (publishable) spec, including its name, and the ordered point records.
// Neither comparison specs nor notes participate in the fit. These are our own canonical bytes,
// not a reader of untrusted files; the v3 seal still covers every byte.
std::string measured_inputs_digest(std::string_view artifact) {
  std::string inputs;
  for (const auto line : split(artifact, '\n')) {
    if ((inputs.empty() && line.starts_with("spec ")) || line.starts_with("point ")) {
      inputs += line;
      inputs += '\n';
    }
  }
  return digest(inputs);
}

bool append(const std::string& path, std::string_view bytes) {
  std::FILE* f = std::fopen(path.c_str(), "ab");
  if (!f) return false;
  const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
  return std::fclose(f) == 0 && ok;
}


/// The rules an AFTER read voids a run on (cpp/graph/check/gpu_quiet.sh): R1 and R2; or the preflight itself after its samples.
bool parse_rule(std::string_view v) { return v == "R1" || v == "R2" || v == "preflight"; }

/// "" where the point's facts allow its eligibility; else why not, by name.
std::string eligibility_contradiction(const SweepPoint& p) {
  if (!p.eligible || (p.executor == "hardware" && !p.validated && p.timestamps)) return "";
  return "says it is eligible, but was measured on '" + p.executor + "', " + (p.validated ? "validated" : "unvalidated") +
         ", " + (p.timestamps ? "with" : "without") + " timestamps";
}

CostCalibration refused_refit(const std::string& run_id, std::size_t points, const std::string& why) {
  CostCalibration c;
  c.run_id = run_id;
  c.points = points;
  c.refused = true;
  c.provenance = Cost::Provenance::Provisional;
  c.refusal = "refit refused: " + why;
  c.lines.push_back("calibrate " + run_id + ": " + c.refusal);
  return c;
}

std::string specs_disagree(std::span<const NamedSpec> specs) {
  if (specs.empty()) return "no spec";
  for (const NamedSpec& n : specs)
    if (n.spec.run_id != specs.front().spec.run_id || n.spec.device_class != specs.front().spec.device_class)
      return "the specs " + specs.front().name + " and " + n.name + " name different runs or classes";
  return "";
}

}  // namespace

std::string calibration_spec_text(const CalibrationSpec& s) {
  return "terms=" + strings(s.terms) + " dispatches=" + std::to_string(s.dispatches) + " headroom=" + double_text(s.headroom) +
         " run_id=" + esc(s.run_id) + " device_class=" + class_of(s.device_class) + " min_passes=" + std::to_string(s.min_passes);
}

std::string calibration_refused_line(const ArtifactRefusal& r) {
  return "refused when=" + r.when + " rule=" + r.rule + " found=" + esc(r.found) + "\n";
}

std::uint64_t calibration_spec_hash(const CalibrationSpec& s) {
  std::uint64_t h = 0xcbf29ce484222325ull;
  for (const char c : calibration_spec_text(s)) h = (h ^ static_cast<unsigned char>(c)) * 0x100000001b3ull;
  return h;
}

std::string calibration_spec_mismatch(const CalibrationSpec& a, const CalibrationSpec& b) {
  std::string out;
  const auto field = [&](const char* name, const std::string& x, const std::string& y) {
    if (x != y) out += std::string(out.empty() ? "" : "; ") + name + " recorded " + x + ", rebuilt " + y;
  };
  field("terms", strings(a.terms), strings(b.terms));
  field("dispatches", std::to_string(a.dispatches), std::to_string(b.dispatches));
  field("headroom", double_text(a.headroom), double_text(b.headroom));
  field("run_id", esc(a.run_id), esc(b.run_id));
  field("device_class", class_of(a.device_class), class_of(b.device_class));
  field("min_passes", std::to_string(a.min_passes), std::to_string(b.min_passes));
  return out;
}

std::string calibration_row_digest(const Cost& row) {
  std::string text = std::to_string(row.dispatches) + " " + std::to_string(row.fixed.value()) + " " +
                     std::to_string(row.unit.value());
  for (const auto& count : row.counts) text += " " + esc(count.name) + " " + std::to_string(count.price.value());
  return digest(text);
}

std::string calibration_range_digest(const Cost& row) {
  if (!row.swept_run || !row.provisional) return {};
  std::string text = "ranges-v1 " + std::to_string(row.swept_run->min) + " " + std::to_string(row.swept_run->max);
  auto ranges = row.swept;
  std::ranges::sort(ranges, {}, &Cost::Range::term);
  for (const auto& r : ranges)
    text += " " + esc(r.term) + ":" + std::to_string(r.min) + ":" + std::to_string(r.max);
  Cost fallback;
  fallback.fixed = row.provisional->fixed;
  fallback.unit = row.provisional->unit;
  fallback.counts = row.provisional->counts;
  fallback.dispatches = row.dispatches;
  return digest(text + " fallback=" + calibration_row_digest(fallback));
}

std::string CalibrationStatus::line() const {
  const char* name = "unreadable";
  switch (state) {
    case CalibrationState::Unreadable: break;
    case CalibrationState::Refused: name = "refused"; break;
    case CalibrationState::Calibrated: name = "calibrated"; break;
    case CalibrationState::Pending: name = "pending"; break;
    case CalibrationState::Legacy: name = "legacy"; break;
    case CalibrationState::ChainOwed: name = "chain-owed"; break;
  }
  return std::string("status=") + name + " reason=" + esc(reason);
}

// Ordered decision table. Syntax, ordering and decoding belong to the parser; only this table
// grants standing to the records, including permission for the historical numerical refit.
CalibrationStatus verdict::decide(const Key& key, const Reasons& why) {
  using S = CalibrationState;
  const auto [version, seal, sweep, covers, chain, fit, digests, guard, sweep_clear, chain_clear] = key;
  const bool legacy = version != Version::V3;
  const bool guarded = guard == Guard::Refused;
  const bool sweep_ok = sweep_clear == SweepClear::Present;
  const bool chain_ok = chain_clear == ChainClear::Present;
  const bool sealed = seal == Seal::Sealed;
  const bool recorded = sweep == Sweep::Pass || sweep == Sweep::Fail;
  const bool paired = chain == Chain::Pass || chain == Chain::Fail;
  struct Rule {
    bool matches;
    CalibrationStatus result;
  };
  const Rule rules[] = {
      {seal == Seal::Malformed, {S::Unreadable, why.syntax}},
      {digests == Digests::SweepMismatch, {S::Unreadable, "verdict sweep digest mismatch"}},
      {digests == Digests::RowMismatch, {S::Unreadable, "chain-verdict row digest mismatch"}},
      {fit != Fit::Publishable, {S::Unreadable, "verdict does not name the publishable fit"}},
      {chain == Chain::Mismatch, {S::Unreadable, "chain-verdict names another fit"}},
      {(sweep_ok && (legacy || !recorded)) || (chain_ok && (!sweep_ok || !paired)),
       {S::Unreadable, "guard clearance without its verdict"}},
      // Old files never have typed verdicts. Their notes can veto a numerical claim, never authorize publication.
      {legacy && (!sealed || covers != Coverage::None || chain != Chain::Absent || (version == Version::V1 && guarded)),
       {S::Unreadable, "invalid or incomplete legacy artifact"}},
      {legacy && guarded, {S::Legacy, why.guard}},
      {legacy && (sweep == Sweep::LegacyPending || sweep == Sweep::Fail), {S::Legacy, why.sweep}},
      {legacy, {S::Legacy, "no typed verdict in version " + std::to_string(int(version) + 1), true}},
      // V3. A chain supplied after a sweep must have extended its effective coverage to Both.
      {sweep == Sweep::LegacyPending || recorded != (covers != Coverage::None) ||
           (paired && covers != Coverage::Both) || (!sealed && (recorded || guarded)),
       {S::Unreadable, "inconsistent verdict coverage or seal"}},
      {!sealed, {S::Pending, "sweep not sealed"}},
      {guarded, {S::Refused, why.guard}},
      {!recorded, {S::Pending, "sweep verdict pending"}},
      {!sweep_ok, {S::Pending, "after-run sweep guard not cleared"}},
      {paired && !chain_ok, {S::Pending, "after-run chain guard not cleared"}},
      {sweep == Sweep::Fail, {S::Refused, why.sweep}},
      {chain == Chain::Fail, {S::Refused, why.chain}},
      {chain == Chain::Absent, {S::ChainOwed, "chain verdict owed"}},
      {sweep == Sweep::Pass && covers == Coverage::Both && chain == Chain::Pass, {S::Calibrated, "", true}},
  };
  for (const auto& rule : rules)
    if (rule.matches) return rule.result;
  return {S::Unreadable, "unsupported verdict combination"};
}

bool CalibrationArtifactWriter::write(std::string_view line) {
  if (!f_ || std::fwrite(line.data(), 1, line.size(), f_) != line.size() || std::fflush(f_) != 0) return false;
  sealed_bytes_.append(line);  // bind the writer's own bytes, not a later read of a possibly replaced path
  return true;
}

CalibrationArtifactWriter::~CalibrationArtifactWriter() {
  if (f_) std::fclose(f_);
}

bool CalibrationArtifactWriter::open(const std::string& path, std::span<const NamedSpec> specs, std::string* error) {
  const auto fail = [&](const std::string& w) {
    if (error) *error = w;
    return false;
  };
  if (f_) return fail("the writer is already open");
  if (const std::string d = specs_disagree(specs); !d.empty()) return fail(d);
  digest_.clear();
  measurement_digest_.clear();
  sealed_bytes_.clear();
  path_ = path;
  f_ = std::fopen(path.c_str(), "wb");
  if (!f_) return fail("the artifact does not open for writing");
  failed_ = false;  // a new artifact: an earlier artifact's failed write is not this one's (a refused open keeps it)
  run_id_ = specs.front().spec.run_id;
  publish_ = specs.front().name;
  points_ = 0;
  if (!write(head_of(specs))) {
    failed_ = true;
    return fail("the artifact's head does not write");
  }
  return true;
}

bool CalibrationArtifactWriter::add(const SweepPoint& p, std::string* error) {
  if (failed_) {
    if (error) *error = "point " + std::to_string(points_) + " is not written: an earlier write failed";
    return false;
  }
  if (!write(point_line(p, points_, run_id_))) {
    failed_ = true;
    if (error) *error = "point " + std::to_string(points_) + " does not write";
    return false;
  }
  ++points_;
  return true;
}

bool CalibrationArtifactWriter::note(const std::string& text, std::string* error) {
  if (failed_ || !f_ || text.find('\n') != std::string::npos ||
      !write("# note " + text + "\n")) {
    if (error) *error = failed_ || !f_ ? "the writer is not writing" : "a note does not write";
    if (f_ && text.find('\n') == std::string::npos) failed_ = true;
    return false;
  }
  return true;
}

bool append_calibration_note(const std::string& path, const std::string& text, std::string* error) {
  if (text.find('\n') != std::string::npos) {
    if (error) *error = "a note is one line";
    return false;
  }
  const bool ok = append(path, "# note " + text + "\n");
  if (!ok && error) *error = "a note does not append";
  return ok;
}

bool CalibrationArtifactWriter::close(std::string* error, const std::optional<ArtifactRefusal>& refusal) {
  if (!f_) {
    if (error) *error = "the writer is not open";
    return false;
  }
  if (failed_) {
    abandon();
    if (error) *error = "an earlier write failed: the artifact is left without its end line";
    return false;
  }
  const bool ok = write(end_line(run_id_, points_)) && (!refusal || write(calibration_refused_line(*refusal)));
  const bool closed = std::fclose(f_) == 0;
  f_ = nullptr;
  if (ok && closed && !refusal) {
    digest_ = digest(sealed_bytes_);
    measurement_digest_ = measured_inputs_digest(sealed_bytes_);
  }
  sealed_bytes_.clear();
  if (!(ok && closed) && error) *error = "the artifact's end does not write";
  return ok && closed;
}

std::string calibration_chain_attempt() {
  std::random_device random;
  char id[33];
  for (unsigned i = 0; i < 4; ++i) std::snprintf(id + 8 * i, 9, "%08x", random());
  return id;
}

namespace {

std::string verdict_binding(std::string_view run_id, const std::string& digest, std::string_view fit,
                            const std::string& row_digest) {
  return " run_id=" + esc(run_id) + " digest=" + digest + " fit=" + esc(fit) + " row=" + row_digest;
}

std::string verdict_result(std::string_view why) {
  return std::string(why.empty() ? " status=passed reason=" : " status=refused reason=") + esc(why) + "\n";
}

std::string chain_verdict(const std::string& binding, std::string_view why) {
  return "chain-verdict" + binding + " attempt=" + calibration_chain_attempt() + verdict_result(why);
}

}  // namespace

bool CalibrationChainWriter::open(const std::string& path, std::string_view fit, const CalibrationRegistration& declared,
                                   std::string* error) {
  sweep_.reset();
  auto a = read_calibration_artifact(path, error);
  if (!a) return false;
  const auto refuse = [&](const std::string& reason) {
    if (error) *error = std::string(fit) + ": " + reason;
    return false;
  };
  if (path.ends_with(".gz")) return refuse("a committed artifact is read-only; use a decompressed copy");
  if (a->status.state != CalibrationState::ChainOwed || a->inline_chain)
    return refuse("not a cleared sweep awaiting a separate chain");
  if (a->row_name != fit) return refuse("publishable fit mismatch: " + a->row_name);
  if (a->device_class != declared.device_class) return refuse("device class mismatch");
  if (a->run_id != declared.run_id) return refuse("registered run id mismatch");
  if (a->row_digest != declared.row_digest || a->row_digest != calibration_row_digest(declared.row))
    return refuse("lowered row digest differs from the fitted row digest");
  if (const auto why = check_calibration_ranges(declared, *a); !why.empty()) return refuse(why);
  path_ = path;
  sweep_ = std::move(a);
  return true;
}

bool CalibrationChainWriter::verdict(std::string_view failure, std::string* error) {
  if (!sweep_) {
    if (error) *error = "no separate chain awaiting a verdict";
    return false;
  }
  const auto binding = verdict_binding(sweep_->run_id, sweep_->sweep_digest, sweep_->row_name, sweep_->row_digest);
  sweep_.reset();  // no retry on a short append
  if (append(path_, "\n" + chain_verdict(binding, failure))) return true;
  if (error) *error = "the chain verdict does not append";
  return false;
}

bool CalibrationArtifactWriter::verdict(std::string_view fit, const MeasuredRowCheck& check,
                                        std::optional<std::string_view> chain_failure, std::string* error) {
  if (!check.errors_.empty() || !points_ || check.measurement_digest_ != measurement_digest_) {
    if (error) *error = "no passing lowered-charge check for fit " + publish_ + " with this spec and sweep points";
    return false;
  }
  return finish(fit, check.row_, "", chain_failure, error);
}

bool CalibrationArtifactWriter::verdict(std::string_view fit, const Cost& row, std::string_view sweep_failure,
                                        std::optional<std::string_view> chain_failure, std::string* error) {
  if (sweep_failure.empty()) {
    if (error) *error = "a passing verdict requires a lowered-charge check";
    return false;
  }
  return finish(fit, row, sweep_failure, chain_failure, error);
}

bool CalibrationArtifactWriter::finish(std::string_view fit, const Cost& row, std::string_view sweep_failure,
                                        std::optional<std::string_view> chain_failure, std::string* error) {
  if (digest_.empty() || (sweep_failure.empty() && row.provenance != Cost::Provenance::Calibrated)) {
    if (error) *error = digest_.empty() ? "no sealed sweep awaiting a verdict" : "a provisional row cannot pass";
    return false;
  }
  if (fit != publish_) {
    if (error) *error = "the verdict is not for the publishable fit " + publish_;
    return false;
  }
  const auto binding = verdict_binding(run_id_, digest_, fit, calibration_row_digest(row));
  std::string lines = "verdict" + binding + " covers=overcharge" + (chain_failure ? ",chain" : "") + verdict_result(sweep_failure);
  if (chain_failure) lines += chain_verdict(binding, *chain_failure);
  digest_.clear();  // a short write may have appended one verdict; do not append a second
  const bool ok = append(path_, lines);
  if (!ok && error) *error = "the verdict does not append";
  return ok;
}

void CalibrationArtifactWriter::abandon() {
  if (f_) std::fclose(f_);
  f_ = nullptr;
}

bool write_calibration_artifact(const std::string& path, std::span<const NamedSpec> specs,
                                std::span<const SweepPoint> points, std::string* error) {
  CalibrationArtifactWriter w;
  if (!w.open(path, specs, error)) return false;
  for (const SweepPoint& p : points)
    if (!w.add(p, error)) return false;
  return w.close(error);
}

bool write_calibration_artifact(const std::string& path, const CalibrationSpec& spec, std::span<const SweepPoint> points,
                                std::string* error) {
  const NamedSpec n{"fit", spec};
  return write_calibration_artifact(path, std::span<const NamedSpec>(&n, 1), points, error);
}

CostCalibration calibrate_named_cost(std::span<const SweepPoint> points, const NamedSpec& fit) {
  auto result = calibrate_cost(points, fit.spec);
  result.measurement_digest_ = measured_inputs_digest(format_calibration_artifact({&fit, 1}, points));
  return result;
}

std::string format_calibration_artifact(std::span<const NamedSpec> specs, std::span<const SweepPoint> points) {
  std::string s = head_of(specs);
  const std::string run_id = specs.empty() ? "" : specs.front().spec.run_id;
  for (std::size_t i = 0; i < points.size(); ++i) s += point_line(points[i], i, run_id);
  return s + end_line(run_id, points.size());
}

namespace {

// Before version 3 a failure note survived any subsequent pass, while a pending marker was
// cleared by a completed verdict. Preserve that veto only for historical numerical refits.
void legacy_notes(const CalibrationArtifact& a, verdict::Key& key, verdict::Reasons& why) {
  using namespace verdict;
  constexpr std::string_view prefix = "calibrate-filter row failed: ";
  bool pending = false, passed = false, failed = false;
  const auto failure = [&](const std::string& message) {
    if (failed) why.sweep += "; ";
    why.sweep += message;
    failed = true;
  };
  for (const auto& note : a.notes) {
    if (note.starts_with(prefix)) failure(note.substr(prefix.size()));
    if (note == "calibrate-filter row verdict: pending") pending = true;
    if (pending && note == "calibrate-filter row verdict: passed") {
      pending = false;
      passed = true;
    }
    if (pending && note == "calibrate-filter row verdict: failed") {
      pending = false;
      if (!failed) failure("row verdict: failed");
    }
  }
  if (pending) why.sweep += failed ? "; row verdict: pending" : "row verdict: pending";
  std::get<Sweep>(key) = failed ? Sweep::Fail : pending ? Sweep::LegacyPending : passed ? Sweep::Pass : Sweep::Absent;
}

std::optional<CalibrationArtifact> parse_records(std::string_view text, verdict::Key& key, verdict::Reasons& reasons) {
  using namespace verdict;
  CalibrationArtifact r;
  bool versioned = false, run = false, ended = false, refused = false;
  bool pending = false, sweep_seen = false, chain = false;
  std::size_t line_no = 0;
  std::string why;
  const auto str = [](std::string* out) { return [out](std::string_view v) { return unesc(v, out); }; };
  for (std::string_view line : split(text, '\n')) {
    ++line_no;
    if (line.empty() && line_no > 1) continue;  // the newline after the last line
    const auto fail = [&](const std::string& w) {
      reasons.syntax = "line " + std::to_string(line_no) + ": " + w;
      return std::nullopt;
    };
    if (!versioned) {
      if (line == std::string(kMagic) + " 1") r.version = 1;
      else if (line == std::string(kMagic) + " 2") r.version = 2;
      else if (line == std::string(kMagic) + " 3") r.version = 3;
      else
        return fail("not a version-1, version-2 or version-3 calibration artifact (its first line is '" + std::string(line.substr(0, 60)) +
                    "')");
      static_assert(int(Version::Count) == kCalibrationArtifactVersion);
      std::get<Version>(key) = Version(r.version - 1);
      versioned = true;
      continue;
    }
    if (line.front() == '#') {
      if (line.rfind("# note ", 0) == 0) r.notes.emplace_back(line.substr(7));
      continue;
    }
    const std::size_t sp = line.find(' ');
    const std::string_view kind = line.substr(0, sp);
    const bool is_chain = kind == "chain-verdict";
    const bool is_verdict = kind == "verdict" || is_chain;
    const bool negative = kind == "guard-refusal";
    const bool is_receipt = negative || kind == "guard-clear";
    const auto next = static_cast<std::size_t>(line.data() - text.data()) + line.size() + 1;
    if (kind == kMagic) return fail("concatenated calibration artifacts");
    if ((is_verdict || is_receipt || kind == "pending") && r.version < 3) return fail(std::string(kind) + " requires version 3");
    if (kind == "refused") {
      // Version 2's one line after the end: the guard voided the run after it measured.
      if (r.version < 2) return fail("a refused line in a version-1 artifact (refused is version 2's)");
      if (!ended) return fail("a refused line before the end line");
      if (refused) return fail("a second refused line");
    } else if (refused) {
      return fail("a line after the refused line");
    } else if (is_receipt) {
      if (!ended || !sweep_seen) return fail("guard receipt before the sweep verdict");
      if (next > text.size()) return fail("unterminated guard receipt");
    } else if (is_verdict) {
      if (!ended) return fail("a verdict before the end line");
      if (next > text.size()) return fail("an unterminated " + std::string(kind));
      if (is_chain && !sweep_seen) return fail("a chain-verdict before the sweep verdict");
      if (is_chain ? chain : sweep_seen) return fail("a second " + std::string(kind));
    } else if (ended) {
      return fail("a line after the end line");
    } else if (pending && kind != "end") {
      return fail("the pending record must be followed by the end line");
    }
    Fields f;
    if (!f.read(sp == std::string_view::npos ? std::string_view() : line.substr(sp + 1), &why)) return fail(why);
    if (kind == "pending") {
      if (r.specs.empty()) return fail("pending before any spec line");
      std::string run_id;
      f.get("run_id", str(&run_id));
      if (const std::string e = f.finish(); !e.empty()) return fail(e);
      if (run_id != r.run_id) return fail("pending run id mismatch");
      pending = true;
      continue;
    } else if (is_receipt) {
      const auto scope = f.take("scope").value_or("");
      const auto seal = f.take("digest").value_or("");
      const auto receipt = f.take("verdict").value_or("");
      const auto attempt = scope == "chain" ? f.take("attempt").value_or("") : std::string_view{};
      if (const std::string e = f.finish(); !e.empty()) return fail(e);
      if (seal != r.sweep_digest) return fail("guard receipt sweep digest mismatch");
      if (scope == "sweep") {
        if (r.sweep_cleared) return fail("sweep already guard-cleared");
        if (receipt != r.sweep_verdict_digest) return fail("guard receipt sweep verdict digest mismatch");
      } else if (scope == "chain") {
        if (!chain || (!r.sweep_cleared && !(negative && r.inline_chain)))
          return fail("chain receipt before chain verdict or sweep clearance");
        if (r.chain_cleared) return fail("chain already guard-cleared");
        if (attempt != r.chain_attempt) return fail("guard receipt chain attempt mismatch");
        if (receipt != r.chain_verdict_digest) return fail("guard receipt chain verdict digest mismatch");
      } else {
        return fail("unknown guard receipt scope");
      }
      if (negative) {
        const bool failed = scope == "chain" ? std::get<Chain>(key) == Chain::Fail : std::get<Sweep>(key) == Sweep::Fail;
        if (!failed) return fail("guard-refusal names a passing verdict");
        // Terminal for publication, but not a voided measurement: preserve the fit and the recorded reason.
        std::get<Guard>(key) = Guard::Refused;
        reasons.guard = scope == "chain" ? reasons.chain : reasons.sweep;
        refused = true;
      } else if (scope == "sweep") {
        std::get<SweepClear>(key) = SweepClear::Present;
        r.sweep_cleared = true;
      } else {
        std::get<ChainClear>(key) = ChainClear::Present;
        r.chain_cleared = true;
      }
      continue;
    } else if (is_verdict) {
      std::string run_id, fit, reason;
      f.get("run_id", str(&run_id));
      f.get("fit", str(&fit));
      const auto sweep = f.take("digest").value_or("");
      const auto row = f.take("row").value_or("");
      if (is_chain)
        f.get("attempt", [&](std::string_view v) {
          if (v.size() != 32 || v.find_first_not_of("0123456789abcdef") != std::string_view::npos) return false;
          r.chain_attempt = v;
          return true;
        });
      else
        f.get("covers", [&](std::string_view v) {
          if (v == "overcharge") std::get<Coverage>(key) = Coverage::Overcharge;
          else if (v == "overcharge,chain") std::get<Coverage>(key) = Coverage::Both;
          else return false;
          return true;
        });
      const auto status = f.take("status").value_or("");
      f.get("reason", str(&reason));
      if (const std::string e = f.finish(); !e.empty()) return fail(e);
      if (run_id != r.run_id) return fail("verdict run id mismatch");
      if (!sweep.starts_with("blake3:") || !row.starts_with("blake3:")) return fail("unknown digest algorithm");
      if (sweep != r.sweep_digest) std::get<Digests>(key) = Digests::SweepMismatch;
      if (row.size() != 71 || row.substr(7).find_first_not_of("0123456789abcdef") != std::string_view::npos)
        return fail("malformed row digest");
      const bool passed = status == "passed";
      if ((!passed && status != "refused") || passed != reason.empty()) return fail("invalid verdict status or reason");
      const auto receipt = digest(text.substr(next - line.size() - 1, line.size() + 1));
      if (is_chain) {
        chain = true;
        r.chain_verdict_digest = receipt;
        std::get<Coverage>(key) = Coverage::Both;
        std::get<Chain>(key) = fit != r.row_name ? Chain::Mismatch : passed ? Chain::Pass : Chain::Fail;
        if (row != r.row_digest) std::get<Digests>(key) = Digests::RowMismatch;
        if (!passed) reasons.chain = "chain: " + reason;
      } else {
        std::size_t matches = 0;
        for (const auto& spec : r.specs)
          if (spec.name == fit) ++matches;
        if (matches != 1 || fit != r.row_name) std::get<Fit>(key) = Fit::Other;
        sweep_seen = true;
        r.sweep_verdict_digest = receipt;
        r.inline_chain = std::get<Coverage>(key) == Coverage::Both;
        r.row_digest = row;
        std::get<Sweep>(key) = passed ? Sweep::Pass : Sweep::Fail;
        if (!passed) reasons.sweep = "sweep: " + reason;
      }
      continue;
    } else if (kind == "refused") {
      ArtifactRefusal x;
      f.get("when", [&](std::string_view v) { return (x.when = std::string(v)) == "after"; });
      f.get("rule", [&](std::string_view v) { return parse_rule(v) && (x.rule = std::string(v), true); });
      f.get("found", str(&x.found));
      if (const std::string e = f.finish(); !e.empty()) return fail(e);
      std::get<Guard>(key) = Guard::Refused;
      reasons.guard = x.rule + ": " + x.found;
      r.refused = std::move(x);
      refused = true;
      continue;
    } else if (kind == "run") {
      if (run) return fail("a second run line");
      f.get("run_id", str(&r.run_id));
      if (r.version == 3) f.get("publish", str(&r.row_name));
      f.get("device_class", [&](std::string_view v) { return parse_class(v, &r.device_class); });
      run = true;
    } else if (kind == "spec") {
      if (!run) return fail("a spec line before the run line");
      if (!r.points.empty()) return fail("a spec line after a point line");
      NamedSpec n;
      CalibrationSpec& s = n.spec;
      std::uint64_t hash = 0;
      f.get("name", str(&n.name));
      f.get("hash", [&](std::string_view v) {
        const auto [p, ec] = std::from_chars(v.data(), v.data() + v.size(), hash, 16);
        return v.size() == 16 && ec == std::errc() && p == v.data() + v.size();
      });
      f.get("terms", [&](std::string_view v) { return parse_strings(v, &s.terms); });
      f.get("dispatches", [&](std::string_view v) { return parse_uint(v, &s.dispatches); });
      f.get("headroom", [&](std::string_view v) { return parse_double(v, &s.headroom); });
      f.get("run_id", str(&s.run_id));
      f.get("device_class", [&](std::string_view v) { return parse_class(v, &s.device_class); });
      f.get("min_passes", [&](std::string_view v) { return parse_uint(v, &s.min_passes); });
      if (const std::string e = f.finish(); !e.empty()) return fail(e);
      if (hash != calibration_spec_hash(s)) return fail("the spec " + n.name + "'s hash is not its fields'");
      if (s.run_id != r.run_id || s.device_class != r.device_class)
        return fail("the spec " + n.name + " names another run or class than the run line");
      r.specs.push_back(std::move(n));
      continue;
    } else if (kind == "point") {
      if (r.specs.empty()) return fail("a point line before any spec line");
      SweepPoint p;
      std::size_t index = 0;
      std::string run_id;
      f.get("index", [&](std::string_view v) { return parse_uint(v, &index) && index == r.points.size(); });
      f.get("run_id", str(&run_id));
      f.get("shape", str(&p.shape));
      f.get("growing", [&](std::string_view v) { return parse_bool(v, &p.growing); });
      f.get("granularity", [&](std::string_view v) {
        p.granularity = v == "pass" ? RunGranularity::Pass : RunGranularity::Node;
        return v == "pass" || v == "node";
      });
      f.get("extent", [&](std::string_view v) { return parse_uint(v, &p.extent); });
      f.get("chunk_units", [&](std::string_view v) { return parse_uint(v, &p.chunk_units); });
      f.get("chunks", [&](std::string_view v) { return parse_uint(v, &p.chunks); });
      f.get("pass", [&](std::string_view v) { return parse_uint(v, &p.pass); });
      f.get("columns", [&](std::string_view v) {
        for (const std::string_view c : split(v, ',')) {
          const std::size_t colon = c.find(':');
          std::string name;
          std::uint64_t value = 0;
          if (colon == std::string_view::npos || !unesc(c.substr(0, colon), &name) || !parse_uint(c.substr(colon + 1), &value))
            return false;
          p.columns.emplace_back(std::move(name), value);
        }
        return true;
      });
      f.get("per_dispatch_columns", [&](std::string_view v) { return parse_strings(v, &p.per_dispatch_columns); });
      f.get("chunk_dispatches", [&](std::string_view v) { return parse_list(v, &p.chunk_dispatches); });
      f.get("declared_dispatches", [&](std::string_view v) { return parse_uint(v, &p.declared_dispatches); });
      f.get("chunk_columns", [&](std::string_view v) {
        for (const std::string_view c : split(v, ';')) {
          std::vector<std::uint64_t> cols;
          if (!parse_list(c, &cols)) return false;
          p.chunk_columns.push_back(std::move(cols));
        }
        return true;
      });
      f.get("brackets", [&](std::string_view v) { return parse_uint(v, &p.brackets); });
      f.get("estimate_ps", [&](std::string_view v) { return parse_uint(v, &p.estimate_ps); });
      f.get("calibrated", [&](std::string_view v) { return parse_bool(v, &p.calibrated); });
      f.get("samples_ns", [&](std::string_view v) { return parse_list(v, &p.samples_ns); });
      f.get("median_ps", [&](std::string_view v) { return parse_opt_u64(v, &p.median_ps); });
      f.get("empty_samples_ns", [&](std::string_view v) { return parse_list(v, &p.empty_samples_ns); });
      f.get("empty_median_ps", [&](std::string_view v) { return parse_opt_u64(v, &p.empty_median_ps); });
      f.get("eligible", [&](std::string_view v) { return parse_bool(v, &p.eligible); });
      f.get("device_class", [&](std::string_view v) { return parse_class(v, &p.device_class); });
      f.get("executor", str(&p.executor));
      f.get("validated", [&](std::string_view v) { return parse_bool(v, &p.validated); });
      f.get("timestamps", [&](std::string_view v) { return parse_bool(v, &p.timestamps); });
      f.get("device", str(&p.device));
      f.get("refusal", str(&p.refusal));
      if (const std::string e = f.finish(); !e.empty()) return fail(e);
      const std::string at = "point " + std::to_string(index) + " (" + p.shape + ")";
      if (run_id != r.run_id) return fail(at + " was measured in run '" + run_id + "', not the artifact's '" + r.run_id + "'");
      if (const std::string c = eligibility_contradiction(p); !c.empty()) return fail(at + " " + c);
      r.points.push_back(std::move(p));
      continue;
    } else if (kind == "end") {
      std::size_t n = 0;
      f.get("points", [&](std::string_view v) { return parse_uint(v, &n); });
      if (const std::string e = f.finish(); !e.empty()) return fail(e);
      if (n != r.points.size())
        return fail("the end line counts " + std::to_string(n) + " points, the artifact holds " + std::to_string(r.points.size()));
      if (r.version == 3) {
        if (!pending) return fail("no pending record before the end line");
        if (next > text.size()) return fail("unterminated end line");
        r.sweep_digest = digest(text.substr(0, next));
      }
      ended = true;
      continue;
    } else {
      return fail("an unknown line kind '" + std::string(kind) + "'");
    }
    if (const std::string e = f.finish(); !e.empty()) return fail(e);
  }
  const auto fail = [&](const std::string& w) {
    reasons.syntax = w;
    return std::nullopt;
  };
  if (!versioned) return fail("an empty artifact");
  if (!ended) reasons.syntax = "no end line after " + std::to_string(r.points.size()) + " points: the artifact is incomplete";
  if (!ended && r.version < 3) return std::nullopt;
  if (ended && r.specs.empty()) return fail("no spec line");
  if (r.version == 3 && !r.specs.empty() && r.row_name != r.specs.front().name)
    return fail("publishable fit must be the first spec");
  if (r.version < 3) legacy_notes(r, key, reasons);
  std::get<Seal>(key) = ended ? Seal::Sealed : Seal::Prefix;
  return r;
}

struct Reading {
  std::optional<CalibrationArtifact> artifact;
  CalibrationStatus status;
  std::string error;
  verdict::Key key{};

  std::optional<CalibrationArtifact> take(std::string* why) && {
    if (why && !artifact) *why = error;
    return std::move(artifact);
  }
};

Reading read_records(std::string_view text, std::string io_error = {}) {
  verdict::Key key{};
  verdict::Reasons reasons;
  reasons.syntax = std::move(io_error);
  auto a = reasons.syntax.empty() ? parse_records(text, key, reasons) : std::nullopt;
  auto status = verdict::decide(key, reasons);
  if (status.state == CalibrationState::Unreadable) return {std::nullopt, status, status.reason};
  if (std::get<verdict::Seal>(key) != verdict::Seal::Sealed) return {std::nullopt, status, reasons.syntax};
  a->status = status;
  return {std::move(a), status, {}, key};
}

Reading read_file(const std::string& path) {
  if (path.ends_with(".gz")) {
    gzFile file = gzopen(path.c_str(), "rb");
    if (!file) return read_records({}, "the compressed artifact does not open");
    std::string bytes;
    char buffer[16384];
    const bool compressed = !gzdirect(file);
    int n;
    while ((n = gzread(file, buffer, sizeof buffer)) > 0) bytes.append(buffer, n);
    if (gzclose(file) != Z_OK || !compressed || n < 0) return read_records({}, "invalid gzip artifact");
    return read_records(bytes);
  }
  std::ifstream in(path, std::ios::binary);
  if (!in) return read_records({}, "the artifact does not open");
  std::ostringstream text;
  text << in.rdbuf();
  return read_records(text.str());
}

}  // namespace

CalibrationStatus calibration_status(const std::string& path) { return read_file(path).status; }

bool clear_calibration_guard(const std::string& path, bool chain_only, std::string* error, bool refusal_only) {
  const auto refuse = [&](const std::string& reason) {
    if (error) *error = reason;
    return false;
  };
  if (path.ends_with(".gz")) return refuse("a committed artifact is read-only; use a decompressed copy");
  const auto reading = read_file(path);
  if (!reading.artifact)
    return refuse(reading.status.state == CalibrationState::Pending ? "artifact not sealed" : reading.error);
  const auto& a = *reading.artifact;
  if (std::get<verdict::Guard>(reading.key) == verdict::Guard::Refused) return refuse("artifact marked refused");
  if (a.version != 3) return refuse("legacy artifact has no guard-clear record");
  if (chain_only ? a.chain_cleared : a.sweep_cleared) return refuse("already guard-cleared");
  if (a.sweep_verdict_digest.empty()) return refuse("no sweep verdict");
  if (chain_only && (!a.sweep_cleared || a.inline_chain)) return refuse("expected a cleared sweep awaiting a separate chain");
  if ((chain_only || a.inline_chain) && a.chain_verdict_digest.empty()) return refuse("no chain verdict");
  // The receipt for a failed job names only a failed verdict. Never issue a transferable clearance
  // for the other half of a mixed pair, even when the caller didn't request refusal-only mode.
  const bool failed_sweep = !chain_only && std::get<verdict::Sweep>(reading.key) == verdict::Sweep::Fail;
  const bool failed_chain = (chain_only || a.inline_chain) && std::get<verdict::Chain>(reading.key) == verdict::Chain::Fail;
  const auto line = [&](bool chain, bool negative) {
    return std::string(negative ? "guard-refusal scope=" : "guard-clear scope=") +
           (chain ? "chain attempt=" + a.chain_attempt : "sweep") + " digest=" + a.sweep_digest +
           " verdict=" + (chain ? a.chain_verdict_digest : a.sweep_verdict_digest) + "\n";
  };
  std::string lines = "\n";  // even an unterminated diagnostic note cannot swallow the receipt
  if (failed_sweep || failed_chain) {
    lines += line(!failed_sweep, true);
  } else {
    if (refusal_only) return refuse("no negative verdict for this job");
    if (!chain_only) lines += line(false, false);
    if (chain_only || a.inline_chain) lines += line(true, false);
  }
  return append(path, lines) || refuse("cannot append guard-clear");
}

std::optional<CalibrationArtifact> read_calibration_artifact(const std::string& path, std::string* error) {
  return read_file(path).take(error);
}

std::optional<CalibrationArtifact> parse_calibration_artifact(std::string_view text, std::string* error) {
  return read_records(text).take(error);
}

namespace {

void replace_all(std::string& s, const std::string& from, const std::string& to) {
  for (std::size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
}

}  // namespace

void withhold_calibration(CostCalibration& row, const std::string& why) {
  if (row.refused) return;
  for (auto& line : row.lines) {
    replace_all(line, ": Calibrated:", ": Provisional:");
    replace_all(line, ": Calibrated inside", ": Provisional inside");
  }
  row.refusal += (row.refusal.empty() ? "" : "; ") + why;
  row.lines.push_back("calibrate " + row.run_id + ": not Calibrated from this sitting: " + why);
  row.provenance = row.envelope.provenance = Cost::Provenance::Provisional;
  row.varied.clear();
  for (auto& f : row.fit) f.calibrated = false;
}

CostCalibration as_comparison(CostCalibration c) {
  // Anything else (the comparison) shares the numerical fit and never yields a Cost: no envelope, never Calibrated,
  // and its lines name no Cost or provenance.
  const bool was = c.provenance == Cost::Provenance::Calibrated;
  c.envelope = Cost{};
  c.envelope.provenance = Cost::Provenance::Provisional;
  c.provenance = Cost::Provenance::Provisional;
  c.varied.clear();
  for (TermFit& f : c.fit) f.calibrated = false;
  if (c.refusal.empty()) c.refusal = "a comparison, not a Cost";
  for (std::string& l : c.lines) {
    replace_all(l, ": the Cost's comment: fitted", ": not a Cost: fitted");
    if (was) replace_all(l, ": Calibrated: not a Cost", ": comparison: not a Cost");
    replace_all(l, ": Calibrated inside the swept ranges", ": a comparison inside the swept ranges");
    replace_all(l, ": Provisional inside the swept ranges", ": a comparison inside the swept ranges");
  }
  return c;
}

CostCalibration refit_calibration(const CalibrationArtifact& a, const std::string& name, const CalibrationSpec& rebuilt) {
  std::string why;
  const NamedSpec* recorded = nullptr;
  std::size_t times = 0;
  for (const NamedSpec& n : a.specs)
    if (n.name == name) recorded = &n, ++times;
  if (a.refused && a.refused->rule == "preflight")
    why = "the preflight refused the sitting: " + a.refused->found;
  else if (a.refused)
    why = "the run was refused by the GPU-quiet guard " + a.refused->when + " it measured: " + a.refused->rule + ": " +
          a.refused->found;
  else if (!recorded) why = "no spec named " + name + " is recorded";
  else if (times > 1) why = "the fit " + name + " is recorded " + std::to_string(times) + " times";
  else if (const std::string m = calibration_spec_mismatch(recorded->spec, rebuilt); !m.empty())
    why = "the spec " + name + " rebuilt for run " + a.run_id + " is not the recorded one (" + m + ")";
  for (std::size_t i = 0; why.empty() && i < a.points.size(); ++i)
    if (const std::string c = eligibility_contradiction(a.points[i]); !c.empty())
      why = "point " + std::to_string(i) + " (" + a.points[i].shape + ") " + c;
  if (!why.empty()) return refused_refit(rebuilt.run_id, a.points.size(), why);
  auto fit = calibrate_cost(a.points, rebuilt);
  if (fit.refused) return fit;
  if (a.version == 3 && name != a.row_name) return as_comparison(std::move(fit));
  if (!a.status.allow_numerical_claim)
    withhold_calibration(fit, a.status.reason);
  else if (a.version == 3 && a.row_digest != calibration_row_digest(fit.envelope))
    withhold_calibration(fit, "refitted row digest differs from the checked row");
  return fit;
}

CostCalibration refit_calibration(const CalibrationArtifact& a, const CalibrationSpec& rebuilt) {
  if (a.specs.size() != 1)
    return refused_refit(rebuilt.run_id, a.points.size(),
                         "the artifact records " + std::to_string(a.specs.size()) + " specs; name the one to refit");
  return refit_calibration(a, a.specs.front().name, rebuilt);
}

}  // namespace palladion::graph::check
