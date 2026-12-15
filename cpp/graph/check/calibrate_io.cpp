// A calibration sitting's artifact (palladion/graph/check/calibrate_io.h).
#include "palladion/graph/check/calibrate_io.h"

#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

#include "palladion/gpu/device_class.h"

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
  s += "run run_id=" + esc(run_id) + " device_class=" + class_of(dc) + "\n";
  for (const NamedSpec& n : specs) {
    char h[24];
    std::snprintf(h, sizeof h, "%016llx", (unsigned long long)calibration_spec_hash(n.spec));
    s += "spec name=" + esc(n.name) + " hash=" + h + " " + calibration_spec_text(n.spec) + "\n";
  }
  return s;
}

std::string end_line(std::size_t points) { return "end points=" + std::to_string(points) + "\n"; }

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
  f_ = std::fopen(path.c_str(), "w");
  if (!f_) return fail("the artifact does not open for writing");
  run_id_ = specs.front().spec.run_id;
  points_ = 0;
  const std::string h = head_of(specs);
  if (std::fputs(h.c_str(), f_) < 0 || std::fflush(f_) != 0) return fail("the artifact's head does not write");
  return true;
}

bool CalibrationArtifactWriter::add(const SweepPoint& p, std::string* error) {
  if (!f_ || std::fputs(point_line(p, points_, run_id_).c_str(), f_) < 0 || std::fflush(f_) != 0) {
    if (error) *error = "point " + std::to_string(points_) + " does not write";
    return false;
  }
  ++points_;
  return true;
}

bool CalibrationArtifactWriter::close(std::string* error) {
  if (!f_) {
    if (error) *error = "the writer is not open";
    return false;
  }
  const bool ok = std::fputs(end_line(points_).c_str(), f_) >= 0;
  const bool closed = std::fclose(f_) == 0;
  f_ = nullptr;
  if (!(ok && closed) && error) *error = "the artifact's end does not write";
  return ok && closed;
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

std::string format_calibration_artifact(std::span<const NamedSpec> specs, std::span<const SweepPoint> points) {
  std::string s = head_of(specs);
  const std::string run_id = specs.empty() ? "" : specs.front().spec.run_id;
  for (std::size_t i = 0; i < points.size(); ++i) s += point_line(points[i], i, run_id);
  return s + end_line(points.size());
}

std::optional<CalibrationArtifact> parse_calibration_artifact(std::string_view, std::string* error) {
  if (error) *error = "not read yet";
  return std::nullopt;
}

std::optional<CalibrationArtifact> read_calibration_artifact(const std::string& path, std::string* error) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    if (error) *error = "the artifact does not open";
    return std::nullopt;
  }
  std::ostringstream text;
  text << in.rdbuf();
  return parse_calibration_artifact(text.str(), error);
}

CostCalibration refit_calibration(const CalibrationArtifact& a, const std::string& name, const CalibrationSpec& rebuilt) {
  std::string why;
  const NamedSpec* recorded = nullptr;
  for (const NamedSpec& n : a.specs)
    if (n.name == name) recorded = &n;
  if (!recorded) why = "no spec named " + name + " is recorded";
  else if (const std::string m = calibration_spec_mismatch(recorded->spec, rebuilt); !m.empty())
    why = "the spec " + name + " rebuilt for run " + a.run_id + " is not the recorded one (" + m + ")";
  if (why.empty()) return calibrate_cost(a.points, rebuilt);
  CostCalibration c;
  c.run_id = rebuilt.run_id;
  c.points = a.points.size();
  c.refused = true;
  c.provenance = Cost::Provenance::Provisional;
  c.refusal = "refit refused: " + why;
  c.lines.push_back("calibrate " + rebuilt.run_id + ": " + c.refusal);
  return c;
}

CostCalibration refit_calibration(const CalibrationArtifact& a, const CalibrationSpec& rebuilt) {
  if (a.specs.size() != 1) {
    CostCalibration c;
    c.run_id = rebuilt.run_id;
    c.points = a.points.size();
    c.refused = true;
    c.refusal = "refit refused: the artifact records " + std::to_string(a.specs.size()) + " specs; name the one to refit";
    c.lines.push_back("calibrate " + rebuilt.run_id + ": " + c.refusal);
    return c;
  }
  return refit_calibration(a, a.specs.front().name, rebuilt);
}

}  // namespace palladion::graph::check
