#include "palladion/daemon/cli/film.h"

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "args.h"
#include "json.h"

namespace palladion::daemon::cli {

namespace fs = std::filesystem;
using json::Value;

namespace {

constexpr const char* kFormat = "palladion.film/1";
constexpr std::int64_t kMostSeconds = std::int64_t(1) << 32;  // in Flicks still an int64
constexpr std::int64_t kMostFrames = kMostSeconds;  // two years at 60 a second

struct Wrong : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// One object of the file, by its place in it: every field is there, and no other.
class Fields {
 public:
  Fields(const Value& v, std::string where, std::initializer_list<const char*> names) : v_(v), where_(std::move(where)) {
    if (v.type != Value::Type::Object) throw Wrong(where_ + " is not an object");
    std::set<std::string> known;
    for (const char* n : names) known.insert(n);
    for (const auto& [name, x] : v.fields)
      if (!known.contains(name)) throw Wrong(where_ + " has a field this engine does not know: \"" + name + "\"");
    for (const std::string& n : known)
      if (!v.get(n)) throw Wrong(where_ + " has no \"" + n + "\"");
  }
  const std::string& where() const { return where_; }
  void call(const std::string& name) { where_ += " \"" + name + "\""; }

  std::string text(const char* name) const {
    const Value& v = of(name, Value::Type::String, "a string");
    if (v.text.empty()) throw Wrong(where_ + ": \"" + name + "\" is empty");
    return v.text;
  }
  std::string hash(const char* name) const {
    const std::string s = text(name);
    if (s.size() != 64 || s.find_first_not_of("0123456789abcdef") != std::string::npos)
      throw Wrong(where_ + ": \"" + name + "\" is not 64 hex digits");
    return s;
  }
  // A whole number from `least` on.
  std::int64_t whole(const char* name, std::int64_t least = 0) const { return whole(*v_.get(name), name, least, kMostFrames); }
  std::pair<std::int64_t, std::int64_t> fraction(const char* name, std::int64_t least) const {
    const std::vector<Value>& x = list(name);
    if (x.size() != 2) throw Wrong(where_ + ": \"" + name + "\" is not a pair of whole numbers");
    return {whole(x[0], name, least, INT64_MAX), whole(x[1], name, 1, INT64_MAX)};
  }
  double number(const char* name) const {
    const double d = of(name, Value::Type::Number, "a number").number;
    if (!std::isfinite(d)) throw Wrong(where_ + ": \"" + name + "\" is not a finite number");
    return d;
  }
  const std::vector<Value>& list(const char* name) const { return of(name, Value::Type::Array, "a list").items; }

 private:
  const Value& of(const char* name, Value::Type type, const char* what) const {
    const Value& v = *v_.get(name);
    if (v.type != type) throw Wrong(where_ + ": \"" + name + "\" is not " + what);
    return v;
  }
  std::int64_t whole(const Value& v, const char* name, std::int64_t least, std::int64_t most) const {
    const std::optional<std::int64_t> n = v.type == Value::Type::Number ? args::whole(v.text) : std::nullopt;
    if (!n || *n < least || *n > most)
      throw Wrong(where_ + ": \"" + name + "\" is not a whole number from " + std::to_string(least) + " to " + std::to_string(most));
    return *n;
  }
  const Value& v_;
  std::string where_;
};

}  // namespace

bool looks_like_film(std::string_view file) {
  const auto at = file.find_first_not_of(" \t\r\n");
  return at != std::string_view::npos && file[at] == '{';
}

std::optional<Film> parse_film(std::string_view text, const fs::path& directory, std::string& error) try {
  const std::optional<Value> v = json::parse(text, error);
  if (!v) return std::nullopt;
  // The format first: a later one's fields are not this reader's to name.
  const Value* format = v->get("format");
  if (!format || format->type != Value::Type::String || format->text != kFormat)
    throw Wrong("the film's format is " + (format ? "\"" + format->text + "\"" : std::string("not named")) + ", and this engine reads \"" + kFormat + "\"");
  const Fields top(*v, "the film", {"format", "rate", "shots", "music"});
  Film film;
  const auto [num, den] = top.fraction("rate", 1);
  if (num > 0xFFFFFFFFll || den > 0xFFFFFFFFll) throw Wrong("the film's rate is not one a video can carry");
  film.rate_num = std::uint32_t(num), film.rate_den = std::uint32_t(den);
  std::set<std::string> names;
  for (const Value& x : top.list("shots")) {
    Fields f(x, "shot " + std::to_string(film.shots.size() + 1), {"name", "package", "package_hash", "first", "end"});
    Film::Shot s;
    f.call(s.name = f.text("name"));
    if (!names.insert(s.name).second) throw Wrong(f.where() + ": another shot has this name");
    s.package = (directory / f.text("package")).lexically_normal();
    s.package_hash = f.hash("package_hash");
    s.first = f.whole("first"), s.end = f.whole("end");
    if (s.first >= s.end)
      throw Wrong(f.where() + " shows no frame: from " + std::to_string(s.first) + " up to " + std::to_string(s.end));
    s.at = film.frames();
    if (s.at + s.frames() > kMostFrames) throw Wrong("the film is too long");
    film.shots.push_back(std::move(s));
  }
  if (film.shots.empty()) throw Wrong("the film has no shot");
  names.clear();
  for (const Value& x : top.list("music")) {
    Fields f(x, "music " + std::to_string(film.music.size() + 1),
             {"name", "blob", "start", "end", "offset", "gain_db", "fade_in", "fade_out"});
    Film::Music m;
    f.call(m.name = f.text("name"));
    m.blob = f.hash("blob");
    m.start = f.whole("start"), m.end = f.whole("end");
    if (m.start >= m.end || m.end > film.frames())
      throw Wrong(f.where() + " plays from frame " + std::to_string(m.start) + " up to " + std::to_string(m.end) +
                  ", which is not a part of the film's " + std::to_string(film.frames()));
    std::tie(m.offset_num, m.offset_den) = f.fraction("offset", 0);
    if (double(m.offset_num) / double(m.offset_den) > double(kMostSeconds))
      throw Wrong(f.where() + ": its \"offset\" is past the end of any file");
    m.gain_db = f.number("gain_db");
    m.fade_in = f.whole("fade_in"), m.fade_out = f.whole("fade_out");
    if (m.fade_in + m.fade_out > m.end - m.start) throw Wrong(f.where() + ": its fades are longer than it plays");
    film.music.push_back(std::move(m));
  }
  return film;
} catch (const Wrong& e) {
  error = e.what();
  return std::nullopt;
}

}  // namespace palladion::daemon::cli
