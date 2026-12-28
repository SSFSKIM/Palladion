#include "palladion/daemon/cli/film.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <numeric>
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

constexpr const char* kFormat = "palladion.film/2";
constexpr std::int64_t kMostSeconds = std::int64_t(1) << 32;  // in Flicks still an int64
constexpr std::int64_t kMostFrames = kMostSeconds;  // two years at 60 a second

struct Wrong : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// One object of the file, by its place in it: every field is there, and no other but those that it `may` have.
class Fields {
 public:
  Fields(const Value& v, std::string where, std::initializer_list<const char*> names, std::initializer_list<const char*> may = {})
      : v_(v), where_(std::move(where)) {
    if (v.type != Value::Type::Object) throw Wrong(where_ + " is not an object");
    std::set<std::string> known;
    for (const char* n : names) known.insert(n);
    for (const auto& [name, x] : v.fields)
      if (!known.contains(name) && std::ranges::none_of(may, [&](const char* n) { return name == n; })) throw Wrong(where_ + " has a field this engine does not know: \"" + name + "\"");
    for (const std::string& n : known)
      if (!v.get(n)) throw Wrong(where_ + " has no \"" + n + "\"");
  }
  const std::string& where() const { return where_; }
  bool has(const char* name) const { return v_.get(name) != nullptr; }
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
  // "#RRGGBB".
  std::uint32_t color(const char* name) const {
    const std::string s = text(name);
    if (s.size() != 7 || s[0] != '#' || s.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos)
      throw Wrong(where_ + ": \"" + name + "\" is not a colour as #RRGGBB");
    return std::uint32_t(std::stoul(s.substr(1), nullptr, 16));
  }
  // Two whole numbers from 0 on.
  std::pair<std::int64_t, std::int64_t> pair(const char* name) const {
    const std::vector<Value>& x = list(name);
    if (x.size() != 2) throw Wrong(where_ + ": \"" + name + "\" is not a pair of whole numbers");
    return {whole(x[0], name, 0, kMostFrames), whole(x[1], name, 0, kMostFrames)};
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
    const bool below = v.type == Value::Type::Number && v.text.starts_with('-');
    std::optional<std::int64_t> n = v.type == Value::Type::Number ? args::whole(std::string_view(v.text).substr(below)) : std::nullopt;
    if (n && below) n = -*n;
    if (!n || *n < least || *n > most)
      throw Wrong(where_ + ": \"" + name + "\" is not a whole number from " + std::to_string(least) + " to " + std::to_string(most));
    return *n;
  }
  const Value& v_;
  std::string where_;
};

std::string hex(std::uint32_t color) {
  char b[8];
  std::snprintf(b, sizeof b, "#%06x", color & 0xFFFFFFu);
  return b;
}

// A passage of the list, which its shots' frames have room for. `film` has its shots, and the passages before it.
Film::Passage passage_of(const Value& x, const Film& film) {
  const std::string where = "passage " + std::to_string(film.passages.size() + 1);
  const Value* kind = x.type == Value::Type::Object ? x.get("kind") : nullptr;
  if (!kind || kind->type != Value::Type::String || (kind->text != "dissolve" && kind->text != "through"))
    throw Wrong(where + ": its \"kind\" is not \"dissolve\" or \"through\"");
  Film::Passage p;
  p.dissolve = kind->text == "dissolve";
  const Fields f = p.dissolve ? Fields(x, where, {"after", "kind", "frames"}) : Fields(x, where, {"after", "kind", "color", "frames"});
  const std::int64_t last = std::int64_t(film.shots.size()) - 1;
  p.after = f.whole("after", -1);
  if (p.after > last || (p.dissolve && (p.after < 0 || p.after == last)))
    throw Wrong(f.where() + (p.dissolve ? ": a dissolve is between two shots" : ": the film has no shot before it") + ", and \"after\" is " +
                std::to_string(p.after) + " of " + std::to_string(film.shots.size()) + " shots, from 0");
  if (!film.passages.empty() && p.after <= film.passages.back().after)
    throw Wrong(f.where() + ": the one before it stands at the same place, or later");
  if (p.dissolve) {
    p.before = p.behind = f.whole("frames", 1);
  } else {
    p.color = f.color("color");
    std::tie(p.before, p.behind) = f.pair("frames");
    if ((p.before > 0) != (p.after >= 0) || (p.behind > 0) != (p.after < last))
      throw Wrong(f.where() + ": \"frames\" are of the shot before it and of the one after it: at least one of each, and 0 where there is none");
  }
  return p;
}

}  // namespace

std::string Film::called(const Passage& p) const {
  const auto shot = [&](std::int64_t i) { return i >= 0 && i < std::int64_t(shots.size()) ? "\"" + shots[std::size_t(i)].name + "\"" : std::string(); };
  const std::string one = shot(p.after), two = shot(p.after + 1);
  return (p.dissolve ? "the dissolve" : "the fade through " + hex(p.color)) +
         (one.empty() ? " before " + two : two.empty() ? " after " + one : " from " + one + " to " + two);
}

std::vector<Film::Part> Film::parts() const {
  std::vector<Part> out;
  auto next = passages.begin();
  const auto passage = [&](std::int64_t after) {
    if (next == passages.end() || next->after != after) return;
    out.push_back({std::size_t(next - passages.begin()), true, next->at, next->frames()});
    ++next;
  };
  passage(-1);
  for (std::size_t i = 0; i < shots.size(); ++i) {
    const Shot& s = shots[i];
    out.push_back({i, false, s.at + s.in, s.frames() - s.in - s.out});
    passage(std::int64_t(i));
  }
  return out;
}

std::vector<Film::Mixed> Film::mixed(const Passage& p) const {
  std::vector<Mixed> out;
  const auto add = [&](std::int64_t shot, std::int64_t frame, std::int64_t weight, std::int64_t of) -> Mixed& {
    const std::int64_t common = std::gcd(weight, of);
    return out.emplace_back(Mixed{std::size_t(shot), frame, {}, 0, weight / common, of / common});
  };
  const std::int64_t one = p.after, two = p.after + 1;
  for (std::int64_t k = 0; k < p.before; ++k) {
    const std::int64_t frame = shots[std::size_t(one)].end - p.before + k;
    if (!p.dissolve) {
      add(one, frame, k + 1, p.before);
      continue;
    }
    Mixed& m = add(one, frame, k + 1, p.before + 1);  // none of them is one shot alone
    m.over = std::size_t(two), m.over_frame = shots[std::size_t(two)].first + k;
  }
  // One frame of a fade is the colour alone: the last over the one shot, or the first where there is only the other.
  for (std::int64_t k = 0; !p.dissolve && k < p.behind; ++k)
    add(two, shots[std::size_t(two)].first + k, p.behind - k, p.behind + (p.before > 0));
  return out;
}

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
  const Fields top(*v, "the film", {"format", "rate", "shots", "passages", "music"});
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
    film.shots.push_back(std::move(s));
  }
  if (film.shots.empty()) throw Wrong("the film has no shot");
  for (const Value& x : top.list("passages")) {
    const Film::Passage p = passage_of(x, film);
    if (p.before) film.shots[std::size_t(p.after)].out = p.before;
    if (p.behind) film.shots[std::size_t(p.after + 1)].in = p.behind;
    film.passages.push_back(p);
  }
  auto passage = film.passages.begin();
  std::int64_t at = 0;  // where the shots before it end
  for (std::size_t i = 0; i < film.shots.size(); ++i) {
    Film::Shot& s = film.shots[i];
    if (s.in + s.out >= s.frames())
      throw Wrong("shot " + std::to_string(i + 1) + " \"" + s.name + "\" shows " + std::to_string(s.frames()) + " frames, and its passages take " +
                  std::to_string(s.in + s.out) + ": one at least is its own");
    if (passage != film.passages.end() && passage->after == std::int64_t(i) - 1) {
      passage->at = at - passage->before;
      if (passage->dissolve) at = passage->at;
      ++passage;
    }
    s.at = at;
    if ((at += s.frames()) > kMostFrames) throw Wrong("the film is too long");
  }
  if (passage != film.passages.end()) passage->at = at - passage->before;
  names.clear();
  for (const Value& x : top.list("music")) {
    Fields f(x, "music " + std::to_string(film.music.size() + 1),
             {"name", "blob", "start", "end", "offset", "gain_db", "fade_in", "fade_out"}, {"loop", "gain", "under_speech"});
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
    if (m.gain_db > Film::kMostGainDb) throw Wrong(f.where() + ": its \"gain_db\" is over 40");
    m.fade_in = f.whole("fade_in"), m.fade_out = f.whole("fade_out");
    if (m.fade_in + m.fade_out > m.end - m.start) throw Wrong(f.where() + ": its fades are longer than it plays");
    if (f.has("loop")) {
      const auto [num, den] = f.fraction("loop", 0);
      const double overlap = double(num) / double(den);
      if (overlap > double(kMostSeconds)) throw Wrong(f.where() + ": its \"loop\" is longer than any file");
      m.loops = true, m.overlap = std::llround(overlap * 705'600'000);
    }
    if (f.has("under_speech")) {
      m.under_speech = f.number("under_speech");
      if (!(m.under_speech >= 0 && m.under_speech <= 60)) throw Wrong(f.where() + ": its \"under_speech\" is not from 0 to 60 LU");
    }
    if (f.has("gain"))
      for (const Value& p : f.list("gain")) {
        const auto place = p.type == Value::Type::Array && p.items.size() == 2 ? args::whole(p.items[0].text) : std::nullopt;
        if (!place || p.items[0].type != Value::Type::Number || p.items[1].type != Value::Type::Number || !std::isfinite(p.items[1].number) ||
            *place > film.frames() || (!m.gain.empty() && *place <= m.gain.back().first))
          throw Wrong(f.where() + ": its \"gain\" is not a list of a frame of the film and decibels, each later than the one before");
        if (p.items[1].number > Film::kMostGainDb) throw Wrong(f.where() + ": its \"gain\" goes over 40 decibels");
        m.gain.emplace_back(*place, std::max(p.items[1].number, Film::kSilenceDb));
      }
    film.music.push_back(std::move(m));
  }
  return film;
} catch (const Wrong& e) {
  error = e.what();
  return std::nullopt;
}

}  // namespace palladion::daemon::cli
