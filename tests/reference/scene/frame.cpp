#include "frame.h"

#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <limits>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>

namespace palladion::reference::scene {
namespace {

struct Sums {
  Vec display, light, scene, sent;  // as a point sees them
  double much = 0;  // the light's luminance
  bool air = false;
  void add(const Stage::Seen& s, double weight = 1) {
    display += s.display * weight, light += s.light * weight, scene += s.scene * weight, sent += s.sent * weight, much += s.much * weight, air |= s.air;
  }
  void add(const Sums& s) { display += s.display, light += s.light, scene += s.scene, sent += s.sent, much += s.much, air |= s.air; }
};

/// What of the shown colours at a place stands before its light, and the share of the picture that it takes (root I4's F and V,
/// as the light page states them): at each depth the mean over all the place's points of what is nearer, whether light comes
/// at that point or not; and of these the mean over the depths that light comes from, by its luminance.
struct Before {
  Vec shown, veil;
  Before& operator+=(const Before& b) { return shown += b.shown, veil += b.veil, *this; }
  Before operator+(const Before& b) const { return {shown + b.shown, veil + b.veil}; }
  Before operator*(double k) const { return {shown * k, veil * k}; }
};
/// How much of something lies nearer than a depth, where some of it lies at one depth and some evenly over a stretch.
class Nearer {
 public:
  void add(const Stage::Layer& l) {
    const Before b{l.shown, l.veil};
    if (l.to > l.from) places_.push_back({l.from, {}, b * (1 / (l.to - l.from))}), places_.push_back({l.to, {}, b * (-1 / (l.to - l.from))});
    else places_.push_back({l.from, b, {}});
    all += b;
  }
  void done() {
    std::sort(places_.begin(), places_.end(), [](const Place& a, const Place& b) { return a.at < b.at; });
    Before now, rate, sum;
    double at = 0;
    for (Place& p : places_) {
      const double on = p.at - at;
      sum += now * on + rate * (on * on / 2), now += rate * on;
      now += p.here, rate += p.rate, at = p.at;
      p.here = now, p.rate = rate, p.sum = sum;
    }
  }
  /// In the mean over a stretch, or at a depth.
  Before mean(double from, double to) const { return to > from ? (sum(to) + sum(from) * -1.0) * (1 / (to - from)) : at(from); }
  Before all;

 private:
  struct Place {
    double at;
    Before here, rate;  // what lies there; once done, all as far as there with it, and by how much that grows from there on
    Before sum{};       // and its integral as far as there
  };
  const Place* last(double z) const {
    const auto p = std::lower_bound(places_.begin(), places_.end(), z, [](const Place& a, double z) { return a.at < z; });
    return p == places_.begin() ? nullptr : &p[-1];
  }
  Before at(double z) const {
    const Place* p = last(z);
    return p ? p->here + p->rate * (z - p->at) : Before{};
  }
  Before sum(double z) const {
    const Place* p = last(z);
    if (!p) return {};
    const double on = z - p->at;
    return p->sum + p->here * on + p->rate * (on * on / 2);
  }
  std::vector<Place> places_;
};
Before before(const std::vector<Stage::Layer>& layers, double points) {
  Nearer things, glares;
  for (const Stage::Layer& l : layers)
    if (largest(l.shown) > 0 || largest(l.veil) > 0) (l.glare ? glares : things).add(l);
  things.done(), glares.done();
  Before out;
  double much = 0;
  for (const Stage::Layer& l : layers)
    if (l.light > 0) much += l.light, out += (things.mean(l.from, l.to) + (l.air ? glares.all : glares.mean(l.from, l.to))) * l.light;
  return much > 0 ? out * (1 / (much * points)) : Before{};
}

/// What the places of a pixel show, summed: each by its own mean light, and by half its points at a time.
struct Shows {
  Vec whole, halves;
  double weight = 0;
  void add(const Vec& all, const Vec& half, double w) { whole += all * w, halves += half * w, weight += w; }
  void add(const Shows& s) { whole += s.whole, halves += s.halves, weight += s.weight; }
};

/// What the brightest point of each place brings beyond the others there: a light that few points meet is at a few places by
/// luck, and may be at all of them, or at all of those that are as bright without it, where these are enough to tell. Told in
/// grey, by the largest channel.
struct Rare {
  static constexpr int kBins = 24;                         // doublings of the light
  std::array<double, kBins> places{}, rest{}, brought{};  // the places by their light without it, the sum of that, and of what it brings to their mean
  double squares = 0, shows = 0;                           // summed over all places: of what it brings the squares, and what it changes in what they show
  void add(double top, double all, double points, const Look& look, double weight = 1) {
    const double others = points > 1 ? (all - top) / (points - 1) : 0, more = (top - others) / points;
    const std::size_t bin = others > 0x1p-14 ? std::size_t(std::min(kBins - 1, std::ilogb(others) + 15)) : 0;
    places[bin] += weight, rest[bin] += weight * others;
    if (more > 0) brought[bin] += weight * more, squares += std::pow(weight * more, 2), shows += weight * (grey(others + more, look) - grey(others, look));
  }
  void add(const Rare& r) {
    for (std::size_t i = 0; i < std::size_t(kBins); ++i) places[i] += r.places[i], rest[i] += r.rest[i], brought[i] += r.brought[i];
    squares += r.squares, shows += r.shows;
  }
  bool any() const { return std::any_of(places.begin(), places.end(), [](double p) { return p > 0; }); }
  /// What the places show in the mean as it is found, and were it spread evenly.
  std::array<double, 2> found_and_spread(const Look& look) const {
    double n = 0, all = 0, found = shows, spread = 0;
    for (std::size_t i = 0; i < std::size_t(kBins); ++i) n += places[i], all += brought[i];
    // The places at which it is found, as many as would bring so much alike; of a bin that should hold several of them what is
    // found there is what it gets.
    const double met = squares > 0 ? all * all / squares : 0;
    for (std::size_t i = 0; i < std::size_t(kBins); ++i)
      if (places[i] > 0) {
        const double here = rest[i] / places[i];
        found += places[i] * grey(here, look), spread += places[i] * grey(here + (met * places[i] >= 8 * n ? brought[i] / places[i] : all / n), look);
      }
    if (n > 0) found /= n, spread /= n;
    return {std::max(0.0, found), spread};
  }

 private:
  static double grey(double light, const Look& look) { return look(Vec{light, light, light}).y; }
};

/// What the places of a pixel show by one look.
struct Looked {
  Shows places, open_places;
  Rare rare, open_rare;
  void add(const Looked& l) { places.add(l.places), open_places.add(l.open_places), rare.add(l.rare), open_rare.add(l.open_rare); }
};

/// What a pixel's points sum to: as they are, and weighted by what the overlay leaves open at each.
struct Tally {
  Sums all, open;
  double openness = 0, open_squares = 0;  // of what the overlay leaves open; its squares by place
  Vec radiance;  // before the exposure
  std::vector<Looked> looks;
  void add(const Stage::Seen& s) { all.add(s), radiance += s.radiance; }
  void add(const Stage::Seen& s, double b) { add(s), open.add(s, 1 - b), openness += 1 - b; }
  void add(const Tally& t) {
    all.add(t.all), open.add(t.open), openness += t.openness, open_squares += t.open_squares, radiance += t.radiance;
    if (looks.size() < t.looks.size()) looks.resize(t.looks.size());
    for (std::size_t k = 0; k < t.looks.size(); ++k) looks[k].add(t.looks[k]);
  }
};

/// The look of `light`, which comes at the cover `cover` of so many points, by channel, times that cover.
Vec at_cover(const Vec& light, const Vec& cover, const Look& look) {
  const auto part = [](double a, double b) { return b > 0 ? a / b : 0; };
  return look({part(light.x, cover.x), part(light.y, cover.y), part(light.z, cover.z)}) * cover;
}

/// The picture at a place of the pixel, of the sums over its points in time and on the lens (root I4, "The picture at a
/// place of the pixel").
Vec shown(const Sums& s, double points, const Look& look, const Before& before = {}) {
  const Vec o = s.display / points, w = s.scene / points, light = s.light / points;
  if (!(largest(s.light) > 0) && !(largest(w) > 0)) return o;
  const Vec as_cover = at_cover(light, w, look);
  // The cover at which the light was sent.
  const double y = s.much;
  const auto held = [&](double sent, double cover) { return y > 0 ? std::clamp(sent / y, 0.0, 1.0) : cover; };
  const Vec sent{held(s.sent.x, w.x), held(s.sent.y, w.y), held(s.sent.z, w.z)};
  if (largest(sent - w) <= 1e-9 * largest(w)) return o + as_cover;
  const Vec as_light = at_cover(light, sent, look);
  const auto of = [&](int k) {
    // The colour that shows beside the light and behind it.
    const double room = 1 - w[k] - before.veil[k], beside = room > 1e-9 ? std::clamp((o[k] - before.shown[k]) / room, 0.0, 1.0) : 0;
    return o[k] + (1 - beside) * as_light[k] + beside * as_cover[k];
  };
  return {of(0), of(1), of(2)};
}

/// O + W TM(S / W) of the means; where there is light in the air, which covers nothing, as `shown` has it.
Vec backdrop(const Sums& s, double points, const Look& look) {
  if (s.air) return shown(s, points, look);
  const Vec o = s.display / points;
  return largest(s.scene) > 0 ? o + at_cover(s.light / points, s.scene / points, look) : o;
}

/// Whether nothing of what is behind it shows. Light laid on by `plus` past white is held at the brighter of white and
/// the backdrop, which is then asked for.
bool covers(const Paint& p) { return p.alpha == 1 && (p.past_white || largest(p.color) <= 1); }

/// A class's light under its overlay: laid in encoded values over the light that it leaves open (root I4). `behind` gives
/// that, of all or of what is open.
template <class F>
Vec laid(const Paint& paint, bool open, F&& behind) {
  const auto decoded = [&](double o, double b) {
    const double behind = encode(b), sum = o + (1 - paint.alpha) * behind;
    return decode(!paint.past_white && o > paint.alpha ? std::min(sum, std::max(1.0, behind)) : sum);
  };
  if (paint.alpha == 0 && paint.color == Vec{}) return behind(false);
  if (covers(paint)) return decode(paint.color);
  const Vec b = behind(open);
  return {decoded(paint.color.x, b.x), decoded(paint.color.y, b.y), decoded(paint.color.z, b.z)};
}

/// The classes of a pixel's instants.
struct Classes {
  std::vector<std::uint32_t> of;     // by instant; empty: all in one
  std::vector<double> share{1};      // of the shutter
  std::vector<Paint> paint{{}};
};

/// What the places of a pixel give to the finish: what the bloom takes, what it spreads, what the halation and what the glare does.
struct Given {
  static constexpr int kNumbers = 10;
  using Numbers = std::array<double, kNumbers>;
  double places = 0;
  Numbers all{}, off{};        // their sum; and of what the look of few points may have left in it
  std::vector<Numbers> parts;  // of the pixel, by its cells
  Places seen;
  void add(const Numbers& whole, const Numbers& halves, std::size_t part) {
    ++places;
    for (std::size_t k = 0; k < kNumbers; ++k) {
      const double more = (whole[k] - halves[k]) * 0.5;
      all[k] += whole[k] + more, off[k] += more, parts[part][k] += whole[k] + more;
    }
  }
};

/// A round of a pixel's points: for each batch and class, their sums and how many they are.
struct Round {
  Round(std::size_t classes, std::size_t looks) : tally(classes * std::size_t(kBatches)), points(tally.size()) {
    for (Tally& t : tally) t.looks.resize(looks);
  }
  std::vector<Tally> tally;
  std::vector<double> points;
  std::vector<Given> given;  // by batch, where a finish asks for it
  void ask_given(int cells) { given.assign(std::size_t(kBatches), {}); for (Given& g : given) g.parts.resize(std::size_t(cells) * std::size_t(cells)); }
};

struct Value {
  Vec code, error;
};
/// Leaves each batch out in turn: `of` gives a value of all but one, or of all.
template <class F>
Value jackknife(F&& of) {
  Vec without[kBatches], mean, squares;
  for (int k = 0; k < kBatches; ++k) without[k] = of(k), mean += without[k] / kBatches;
  for (const Vec& w : without) squares += (w - mean) * (w - mean);
  squares = squares * (double(kBatches - 1) / kBatches);
  return {of(-1), {std::sqrt(squares.x), std::sqrt(squares.y), std::sqrt(squares.z)}};
}

/// Light in codes: as an ordinary screen shows it, or, before a finish whose exposure is `finish`, as far above white and below 0 as it lies.
Vec coded(const Vec& light, double finish) {
  if (!(finish > 0)) return code(light);
  return Vec{encode(light.x * finish), encode(light.y * finish), encode(light.z * finish)} * 255;
}

/// So many places that an overlay leaves open tell what is behind it there.
constexpr double kMet = 16;
/// Where fewer than `enough` places met what an overlay leaves open of a pixel, what is behind it there may be anything: so many
/// codes. In the picture it is then the pixel's mean. Before a finish the look ends at one part of its exposure, not at 1.
double unmet(const Round& round, const Classes& classes, double enough, double finish, double peak) {
  const double white = finish > 0 ? std::max(1.0, peak / finish) : 1;
  Vec least, most;
  const std::size_t many = classes.share.size();
  for (std::size_t c = 0; c < many; ++c) {
    const Paint& paint = classes.paint[c];
    if (covers(paint) || paint.alpha == 0) continue;
    double open = 0, squares = 0;
    for (std::size_t k = c; k < round.tally.size(); k += many) open += round.tally[k].openness, squares += round.tally[k].open_squares;
    if (squares > 0 && open * open >= enough * squares) continue;
    least += laid(paint, false, [](bool) { return Vec{}; }) * classes.share[c], most += laid(paint, false, [&](bool) { return Vec{white, white, white}; }) * classes.share[c];
  }
  return largest(coded(most, finish) - coded(least, finish));
}

struct Judged : Value {
  Vec bias, bias_error;  // what the look of noisy means may leave, in codes, and that number's own standard error
  double noise = 0;      // the rest of the error
  Vec light, light_error;  // the value as light, with the exposure of a finish, and its error
  double rare = 0;       // and what it would change were each light that few points met there for all
};
/// By LookAt::Place: the look of a mean over few points is off by about as much as twice that mean's points take it off
/// again, or by less, the points being more even than chance. So half of what the halves differ by is taken off, and as much
/// may be left.
/// `at`: which of the round's looks `look` is.
/// `finish`: the exposure of the finish that comes after it, or 0: as `coded` has it.
Judged judged_by_place(const Round& round, const Classes& classes, const Look& look, std::size_t at, double finish) {
  const std::size_t many = classes.share.size();
  const auto of = [&](bool halves) {
    return [&, halves](int skip) {
      Vec light;
      for (std::size_t c = 0; c < many; ++c) {
        Shows all, open;
        for (int k = 0; k < kBatches; ++k)
          if (k != skip) all.add(round.tally[std::size_t(k) * many + c].looks[at].places), open.add(round.tally[std::size_t(k) * many + c].looks[at].open_places);
        const auto behind = [&](bool of_open) {
          const Shows& s = of_open ? open : all;
          return (halves ? s.halves : s.whole) / s.weight;
        };
        if (all.weight > 0 || covers(classes.paint[c])) light += laid(classes.paint[c], open.weight > 0, behind) * classes.share[c];
      }
      return coded(light, finish);
    };
  };
  const auto whole = of(false), halves = of(true);
  const Value off = jackknife([&](int skip) { return (whole(skip) - halves(skip)) * 0.5; });
  Judged v{jackknife([&](int skip) { const Vec w = whole(skip); return w + (w - halves(skip)) * 0.5; }), {std::fabs(off.code.x), std::fabs(off.code.y), std::fabs(off.code.z)}, off.error};
  if (!(finish > 0)) v.code = {std::clamp(v.code.x, 0.0, 255.0), std::clamp(v.code.y, 0.0, 255.0), std::clamp(v.code.z, 0.0, 255.0)};
  Vec found, spread;
  for (std::size_t c = 0; c < many; ++c) {
    Rare rare, open;
    for (std::size_t k = c; k < round.tally.size(); k += many) rare.add(round.tally[k].looks[at].rare), open.add(round.tally[k].looks[at].open_rare);
    if (open.any()) rare = open;  // what the overlay leaves open is what shows
    const auto shows = rare.found_and_spread(look);
    const auto under = [&](double s) { return laid(classes.paint[c], false, [&](bool) { return Vec{s, s, s}; }) * classes.share[c]; };
    found += under(shows[0]), spread += under(shows[1]);
  }
  const Vec luck = coded(spread, finish) - coded(found, finish);
  v.rare = std::max({std::fabs(luck.x), std::fabs(luck.y), std::fabs(luck.z)});
  v.noise = largest(v.error);
  const auto with = [&](double error, double bias) { return std::hypot(error, bias, v.rare); };
  v.error = {with(v.error.x, v.bias.x), with(v.error.y, v.bias.y), with(v.error.z, v.bias.z)};
  v.light = decode(v.code / 255), v.light_error = (decode((v.code + v.error) / 255) - decode((v.code - v.error) / 255)) * 0.5;
  return v;
}

/// By LookAt::Pixel: the code of all batches, and its standard error.
Value judged_by_pixel(const Round& round, const Classes& classes, const Look& look) {
  const std::size_t many = classes.share.size();
  // `skip`: the batch that is left out, or none.
  const auto of = [&](int skip) {
    Vec light;
    for (std::size_t c = 0; c < many; ++c) {
      Tally sum;  // summed, not subtracted: equal batches give equal bits
      double points = 0;
      for (int k = 0; k < kBatches; ++k)
        if (k != skip) sum.add(round.tally[std::size_t(k) * many + c]), points += round.points[std::size_t(k) * many + c];
      if (points > 0) light += laid(classes.paint[c], sum.openness > 0, [&](bool open) { return open ? backdrop(sum.open, sum.openness, look) : backdrop(sum.all, points, look); }) * classes.share[c];
    }
    return code(light);
  };
  Vec mean;
  for (int k = 0; k < kBatches; ++k) mean += of(k) / kBatches;
  Value v = jackknife(of);
  if (many > 1) {
    // Each class is tone-mapped by itself, on few points, and the look of a mean that is off is not the mean of the looks:
    // an error alike in all batches. To its first order the jackknife finds and removes it; what it removes is stated too.
    const Vec bias = (mean - v.code) * double(kBatches - 1);
    v.code = v.code - bias;
    v.code = {std::clamp(v.code.x, 0.0, 255.0), std::clamp(v.code.y, 0.0, 255.0), std::clamp(v.code.z, 0.0, 255.0)};
    v.error = {std::hypot(v.error.x, bias.x), std::hypot(v.error.y, bias.y), std::hypot(v.error.z, bias.z)};
  }
  return v;
}

template <class F>
void rows(int height, int threads, std::atomic<std::uint64_t>& rays, F&& row) {
  std::atomic<int> next = 0;
  std::vector<std::jthread> pool;
  for (int i = 0; i < std::max(1, threads); ++i)
    pool.emplace_back([&] {
      const std::uint64_t before = Stage::rays();
      for (int y; (y = next++) < height;) row(y);
      rays += Stage::rays() - before;
    });
}

}  // namespace

std::vector<Pair> sample_places(int n) {
  const auto sixteenths = [](std::initializer_list<Pair> at) {
    std::vector<Pair> out;
    for (const Pair& p : at) out.push_back({p.a / 16, p.b / 16});
    return out;
  };
  if (n == 4) return sixteenths({{6, 2}, {14, 6}, {2, 10}, {10, 14}});
  if (n == 8) return sixteenths({{9, 5}, {7, 11}, {13, 9}, {5, 3}, {3, 13}, {1, 7}, {11, 15}, {15, 1}});
  if (n == 16)
    return sixteenths({{9, 9}, {7, 5}, {5, 10}, {12, 7}, {3, 6}, {10, 13}, {13, 11}, {11, 3}, {6, 14}, {8, 1}, {4, 2}, {2, 12}, {0, 8}, {15, 4}, {14, 15}, {1, 0}});
  if (n != 64) throw std::invalid_argument("sample places are 4, 8, 16 or 64");
  std::vector<Pair> out;
  for (std::uint32_t i = 0; i < 64; ++i) out.push_back({(i + 0.5) / 64, double(reversed(i)) * 0x1p-32 + 0.5 / 64});
  return out;
}

namespace {
/// `moments`: each place is seen at one moment alone, which a finish asks for.
Picture draw_all(std::span<const Stage* const> instants, const Look& first_look, const Ask& asked, bool moments = false) {
  Ask ask = asked;
  if (sparing) {
    const std::uint32_t few = std::max(sparing, std::uint32_t(ask.places.size()));
    ask.least = std::min(ask.least, few), ask.least_open = std::min(ask.least_open, few), ask.most = std::min(ask.most, few), ask.times = 1;
  }
  std::vector<const Look*> looks{&first_look};
  looks.insert(looks.end(), ask.also.begin(), ask.also.end());
  if (!ask.places.empty() && (ask.least % ask.places.size() || ask.most % ask.places.size())) throw std::invalid_argument("a batch holds each of a pixel's places as often");
  const auto start = std::chrono::steady_clock::now();
  const int w = ask.width, h = ask.height;
  const Stage& stage = *instants[0];
  const auto instant = [&](const Point& p) {
    return instants.size() == 1 ? 0 : std::min(instants.size() - 1, std::size_t(p.pair(1).a * double(instants.size())));
  };
  const Glows* glows = ask.glows && ask.glows->finish.spreads() && (moments || instants.size() == 1) ? ask.glows.get() : nullptr;
  const double exposed = ask.glows ? ask.glows->finish.exposure : 0, peak = ask.glows ? ask.glows->peak : 1;
  const int cells = cells_for(h);
  if (ask.glows && (ask.look_at != LookAt::Place || !ask.also.empty())) throw std::invalid_argument("a finish is of one look, of each place");
  const auto over = [&](std::size_t k) { return ask.over.empty() ? nullptr : ask.over[ask.over.size() == 1 ? 0 : k]; };
  // Two instants' overlays may have one mean in a pixel and leave open different parts of it.
  const auto alike = [&](std::size_t a, std::size_t b, int x, int y) {
    const Over &p = *over(a), &q = *over(b);
    if (&p == &q) return true;
    if (!p.same(q, x, y)) return false;
    const Paint mean = p.mean(x, y);
    if (mean.alpha == 0 || covers(mean)) return true;
    for (std::uint32_t i = 0; i < 64; ++i) {
      const Pair at = Point(0x5A3E, i).pair(0);
      if (p.alpha(x + at.a, y + at.b) != q.alpha(x + at.a, y + at.b)) return false;
    }
    return true;
  };
  const auto classes_of = [&](int x, int y) {
    Classes c;
    if (ask.over.empty()) return c;
    c.paint = {over(0)->mean(x, y)};
    if (ask.over.size() == 1) return c;
    c.of.assign(instants.size(), 0), c.share = {0};
    for (std::size_t k = 0; k < instants.size(); ++k) {
      if (k && !alike(k, k - 1, x, y)) c.paint.push_back(over(k)->mean(x, y)), c.share.push_back(0);
      c.of[k] = std::uint32_t(c.share.size() - 1), c.share.back() += 1 / double(instants.size());
    }
    if (c.share.size() == 1) c.of.clear(), c.share = {1};
    return c;
  };
  const auto at = [&](int x, int y) { return std::size_t(y) * std::size_t(w) + std::size_t(x); };
  const double aspect = double(w) / h;
  const auto wanted = [&](int x, int y) { return ask.only.empty() || ask.only[at(x, y)]; };
  const auto near_wanted = [&](int x, int y, int reach) {
    for (int j = std::max(0, y - reach); j <= std::min(h - 1, y + reach); ++j)
      for (int i = std::max(0, x - reach); i <= std::min(w - 1, x + reach); ++i)
        if (wanted(i, j)) return true;
    return false;
  };
  // By LookAt::Place `each` consecutive points of a batch, which are as even among themselves as so many can be, are of one
  // place, and their light is seen through the look by itself, and by halves of them.
  const bool by_place = ask.look_at == LookAt::Place;
  const bool layered = std::any_of(instants.begin(), instants.end(), [](const Stage* s) { return s->layered(); });
  const auto add_places = [&](std::uint32_t b, Round& to_round, const Classes& classes, int round, int x, int y, std::uint32_t from, std::uint32_t to, std::uint32_t each, const Stage::Search& search) {
    const std::uint64_t pixel = mix(mix(ask.seed * 4 + std::uint64_t(round)) ^ at(x, y)), places = mix(pixel + b + 0x9A5E);
    const std::uint32_t many = std::uint32_t(ask.places.size());
    const std::size_t all = classes.share.size();
    struct Part {
      Sums half[2];
      std::uint32_t points[2] = {0, 0};
      double top = 0, bright = 0, open = 1;
      std::vector<Stage::Layer> layers[2];
    };
    thread_local std::vector<Part> parts;
    for (std::uint32_t first = from; first < to; first += each) {
      parts.assign(all, {});
      const std::uint32_t place = first / each;
      const Pair p = many ? ask.places[place % many] : Point(places, place).pair(0);
      const std::size_t moment = moments ? instant(Point(places, place)) : 0;
      for (std::uint32_t j = 0; j < each; ++j) {
        const Point point(mix(pixel + b) + (many ? place % many : 0), many ? place / many * each + j : first + j);
        const std::size_t k = moments ? moment : instant(point), c = classes.of.empty() ? 0 : classes.of[k], in = b * all + c;
        ++to_round.points[in];
        if (!ask.covered && covers(classes.paint[c])) continue;  // whatever is behind it
        Part& part = parts[c];
        const std::size_t half = j < each / 2 ? 0 : 1;
        // Each half of a batch's points has light of its own that lamps threw, so that what that leaves to chance is stated as all else.
        Stage::Search its = search;
        its.store = 2 * b + std::uint32_t(half);
        const Stage::Seen seen = instants[k]->see((x + p.a) / w, (y + p.b) / h, aspect, point, its, layered ? &part.layers[half] : nullptr);
        if (const Over* o = over(k)) {
          if (!(part.points[0] + part.points[1])) part.open = 1 - o->alpha(x + p.a, y + p.b);
          to_round.tally[in].add(seen, 1 - part.open);
        } else {
          to_round.tally[in].add(seen);
        }
        const double bright = largest(seen.light);
        part.half[half].add(seen), ++part.points[half], part.bright += bright, part.top = std::max(part.top, bright);
      }
      const std::size_t cell = std::min(std::size_t(p.b * cells), std::size_t(cells) - 1) * std::size_t(cells) + std::min(std::size_t(p.a * cells), std::size_t(cells) - 1);
      const auto gives = [&](const Sums& s, double points, const Before& before, Places::Shows& shows) {
        const Paint paint = over(moment) ? over(moment)->at(x + p.a, y + p.b) : Paint{};
        const double e = glows->finish.exposure;
        const auto seen = [&](const Look& look) { return laid(paint, true, [&](bool) { return shown(s, points, look, before); }) * e; };
        // The lit light over Rec. 2020's primaries, in which the page takes its largest channel.
        const double from = glows->finish.bloom_from, drawn = drawn_part(paint.alpha, largest(s.display / points), largest(glows->light == Primaries::Rec2020 ? s.light : to_rec2020(s.light)) / points);
        shows = {seen(glows->own), seen(glows->bright), drawn};
        const Vec wide = shows.y, takes = gives_bloom(shows.x, from, drawn), bloom = gives_bloom(wide, from, drawn);
        const Vec glare = glows->finish.glare > 0 && largest(wide) > 1 ? gives_glare(seen(glows->bare), wide) : Vec{};
        return Given::Numbers{takes.x, takes.y, takes.z, bloom.x, bloom.y, bloom.z, gives_halation(wide, from), glare.x, glare.y, glare.z};
      };
      const bool given_here = !to_round.given.empty();
      for (std::size_t c = 0; c < all; ++c) {
        Part& part = parts[c];
        const double n = part.points[0] + part.points[1];
        if (given_here && !(n > 0) && c == (classes.of.empty() ? 0 : classes.of[moment])) {  // what covers it gives as well
          Places::Shows shows;
          const Given::Numbers of = gives({}, 1, {}, shows);
          to_round.given[b].add(of, of, cell), to_round.given[b].seen.add(shows);
        }
        if (!(n > 0)) continue;
        Sums sum = part.half[0];
        sum.add(part.half[1]);
        const bool two = part.points[0] && part.points[1];
        std::array<Before, 2> before_halves;
        if (two)
          for (const std::size_t h : {0u, 1u}) before_halves[h] = before(part.layers[h], part.points[h]);
        part.layers[0].insert(part.layers[0].end(), part.layers[1].begin(), part.layers[1].end());
        const Before before_all = before(part.layers[0], n);
        if (given_here) {
          Places::Shows shows;
          std::array<Places::Shows, 2> by_halves;
          const Given::Numbers of = gives(sum, n, before_all, shows);
          Given::Numbers halves = of;
          if (two) {
            const Given::Numbers one = gives(part.half[0], part.points[0], before_halves[0], by_halves[0]), other = gives(part.half[1], part.points[1], before_halves[1], by_halves[1]);
            for (std::size_t k = 0; k < halves.size(); ++k) halves[k] = (one[k] + other[k]) / 2;
          }
          to_round.given[b].add(of, halves, cell), to_round.given[b].seen.add(shows, two ? &by_halves : nullptr);
        }
        Tally& t = to_round.tally[b * all + c];
        for (std::size_t l = 0; l < looks.size(); ++l) {
          const Look& look = *looks[l];
          const Vec whole = shown(sum, n, look, before_all);
          const Vec halves = two ? (shown(part.half[0], part.points[0], look, before_halves[0]) + shown(part.half[1], part.points[1], look, before_halves[1])) * 0.5 : whole;
          Looked& to = t.looks[l];
          to.places.add(whole, halves, 1), to.open_places.add(whole, halves, over(0) ? part.open : 0);
          to.rare.add(part.top, part.bright, n, look);
          if (over(0) && part.open > 0) to.open_rare.add(part.top, part.bright, n, look, part.open);
        }
        if (over(0)) t.open_squares += std::pow(n * part.open, 2);
      }
    }
  };
  const auto add_batch = [&](std::uint32_t b, Round& to_round, const Classes& classes, int round, int x, int y, std::uint32_t from, std::uint32_t to, std::uint32_t each, const Stage::Search& search) {
    if (by_place) return add_places(b, to_round, classes, round, x, y, from, to, each, search);
    const std::uint64_t pixel = mix(mix(ask.seed * 4 + std::uint64_t(round)) ^ at(x, y));
    for (std::uint32_t i = from; i < to; ++i) {
      // Of places, each has its own points for the light that arrives there.
      const std::uint32_t many = std::uint32_t(ask.places.size()), place = many ? i % many : 0;
      const Point point(mix(pixel + b) + place, many ? i / many : i);
      const Pair p = many ? ask.places[place] : point.pair(0);
      const std::size_t k = instant(point), c = b * classes.share.size() + (classes.of.empty() ? 0 : classes.of[k]);
      if (!ask.covered && covers(classes.paint[c % classes.share.size()])) {
        ++to_round.points[c];  // whatever is behind it
        continue;
      }
      Stage::Search its = search;
      its.store = 2 * b + i % 2;
      const Stage::Seen seen = instants[k]->see((x + p.a) / w, (y + p.b) / h, aspect, point, its);
      ++to_round.points[c];
      if (const Over* o = over(k)) {
        const double covered = o->alpha(x + p.a, y + p.b);
        to_round.tally[c].add(seen, covered), to_round.tally[c].open_squares += (1 - covered) * (1 - covered);
      }
      else to_round.tally[c].add(seen);
    }
  };
  const auto add = [&](Round& to_round, const Classes& classes, int round, int x, int y, std::uint32_t from, std::uint32_t to, std::uint32_t each, const Stage::Search& search) {
    for (std::uint32_t b = 0; b < std::uint32_t(kBatches); ++b) add_batch(b, to_round, classes, round, x, y, from, to, each, search);
  };

  // How many points of a batch, and how many of them at a place: a few at first, and all that a place gets where these are given.
  struct Many {
    std::uint32_t points = 0, each = 1;
    bool operator==(const Many&) const = default;
  };
  const std::uint32_t given = std::uint32_t(ask.places.size());
  const bool open_lens = std::any_of(instants.begin(), instants.end(), [](const Stage* s) { return s->world().camera.aperture > 0; });
  const std::uint32_t least = open_lens ? std::max(ask.least, std::min(ask.least_open, ask.most)) : ask.least;
  const auto at_first = [&](std::uint32_t points, const Classes& classes) -> Many {
    if (!by_place) return {points, 1};
    // Half of a place's points still have every instant where the overlay changes within the shutter: 2^m points have one in
    // each of 2^m equal parts of it, and an instant that is no such part holds one whole where they are half as long.
    const std::uint32_t all = std::uint32_t(std::bit_ceil(instants.size())), whole = all == instants.size() ? 2 * all : 4 * all;
    const std::uint32_t each = classes.of.empty() ? given ? 2 : 4 : whole;
    if (given) return {points = std::max(points, each * given), points / given};
    return {std::max(points, 4 * each), each};
  };
  /// What to ask for next after `n` gave `round`, or the same where it is enough, with the error aimed at.
  const auto next_by = [&](const Many& n, const Round& round, const Classes& classes, bool met, std::size_t l) -> Many {
    const Look& look = *looks[l];
    const double aim = 0.7 * ask.tolerance;
    if (!by_place) return met && largest(judged_by_pixel(round, classes, look).error) <= aim ? n : Many{n.points * 2, 1};
    const Judged v = judged_by_place(round, classes, look, l, exposed);
    if (given) return largest(v.error) <= aim ? n : Many{n.points * 2, n.each * 2};
    // More at each place where the look of their mean is off by too much, or may be, and by more than chance makes: before that
    // more places tell better how much it is, and serve either way.
    double off = v.rare;
    for (int k = 0; k < 3; ++k)
      if (v.bias[k] > 2 * v.bias_error[k]) off = std::max(off, v.bias[k]);
    double each = n.each;
    if (off > aim / 2 && off > v.noise) each = n.each * std::min(4.0, off / (aim / 2));
    // What the halves of the points at each place differ by may be the most of that chance, however many the places.
    if (largest(v.bias) > aim / 2 && largest(v.bias_error) > v.noise / 2) each = std::max(each, n.each * 4.0);
    const std::uint32_t most = ask.most / 4, to = each >= most ? std::max(most, n.each) : std::max(std::bit_ceil(std::uint32_t(std::ceil(each))), n.each);
    if (to > n.each) return {std::max(n.points, 2 * to), to};
    return met && largest(v.error) <= aim ? n : Many{n.points * 2, n.each};
  };
  /// The most that one of the looks asks for.
  const auto next_of = [&](const Many& n, const Round& round, const Classes& classes) -> Many {
    if (n.points >= ask.most) return n;
    const bool met = given || ask.over.empty() || unmet(round, classes, kMet, exposed, peak) <= 0.7 * ask.tolerance;
    Many most = n;
    for (std::size_t l = 0; l < looks.size(); ++l) {
      const Many next = next_by(n, round, classes, met, l);
      most = {std::max(most.points, next.points), std::max(most.each, next.each)};
    }
    return most;
  };

  Picture out{.width = w, .height = h};
  const std::size_t pixels = std::size_t(w) * std::size_t(h);
  out.value.assign(pixels * 3, std::numeric_limits<float>::quiet_NaN());
  out.error.assign(pixels * 3, std::numeric_limits<float>::quiet_NaN());
  out.samples.assign(pixels, 0);
  out.radiance = out.radiance_error = out.value;
  std::atomic<std::uint64_t> rays = 0;

  // Before the points that are kept, two rounds that are thrown away. The first finds where the light from all round
  // comes from, which in a room is a window's worth of directions. The second finds how many points each pixel needs: a
  // number chosen by the points that are kept would favour those that happen to agree. It aims lower than asked, since
  // the kept points' error differs a little.
  const auto around = [&](int x, int y, auto&& f, int reach = 1) {
    for (int j = std::max(0, y - reach); j <= std::min(h - 1, y + reach); ++j)
      for (int i = std::max(0, x - reach); i <= std::min(w - 1, x + reach); ++i) f(at(i, j));
  };
  const bool all_light = stage.world().all_light, neighbours = stage.world().steps > 0 || all_light;
  const std::uint32_t first = neighbours ? 4 * ask.least : ask.least;
  std::vector<Bend> found(pixels), found_mirrored(neighbours ? pixels : 0);
  rows(h, ask.threads, rays, [&](int y) {
    for (int x = 0; x < w; ++x) {
      if (!near_wanted(x, y, 2)) continue;  // each pixel takes from those around it, and a wanted one from those around these
      const Classes one;
      Round round(1, looks.size());
      const Stage::Search learn{.learnt = &found[at(x, y)], .learnt_mirrored = neighbours ? &found_mirrored[at(x, y)] : nullptr};
      if (ask.over.empty()) add(round, one, 0, x, y, 0, first, 1, learn);
      else {
        const Classes classes = classes_of(x, y);
        Round many(classes.share.size(), looks.size());
        add(many, classes, 0, x, y, 0, first, 1, learn);
      }
    }
  });
  // What the second round finds, the kept points go by too, and by what the first found farther about: a patch of one in ten
  // thousand directions may bring a fifth of the light.
  std::vector<std::uint32_t> of_search(pixels, ~0u);
  std::uint32_t searched = 0;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      if (near_wanted(x, y, 1)) of_search[at(x, y)] = searched++;
  std::vector<Bend> again(searched), again_mirrored(neighbours ? searched : 0);
  const auto bend_of = [&](const std::vector<Bend>& learnt, const std::vector<Bend>& more, bool kept, int x, int y) {
    Bend b;
    if (learnt.empty()) return b;
    around(x, y, [&](std::size_t k) { b.add(learnt[k]); }, kept && neighbours ? 2 : 1);
    if (kept) around(x, y, [&](std::size_t k) { b.add(more[of_search[k]]); });
    b.make();
    return b;
  };
  // How many directions to look in from each point: as many more as they, and not the place in the pixel or the lamps,
  // are what makes the points differ, against what each costs in rays.
  const double rays_else = 1 + 1.5 * double(stage.world().lamps.size()), rays_way = 2;
  struct Ways {
    std::uint32_t even = 1, mirrored = 0;
  };
  const auto ways_of = [&](int x, int y, const Bend& bend, const Bend& mirrored) -> Ways {
    Stage::Search::Parts parts;
    const std::uint64_t rays_before = Stage::rays();
    double parted = 0, all = 0, mean = 0;
    std::uint32_t n = 0;
    const std::uint64_t pixel = mix(mix(ask.seed * 4 + 1) ^ at(x, y));
    for (std::uint32_t i = 0; i < ask.least * 4; ++i, ++n) {
      const Point point(pixel, i);
      const Pair p = point.pair(0);
      const double l = luminance(instants[instant(point)]->see((x + p.a) / w, (y + p.b) / h, aspect, point, {.ways = 2, .bend = &bend, .parted = &parted, .bend_mirrored = neighbours ? &mirrored : nullptr, .parts = &parts}).light);
      all += l * l, mean += l;
    }
    // `parted`: the variance of the two ways' mean.
    parted /= n, mean /= n, all = std::max(0.0, all / n - mean * mean), parts.even /= n, parts.mirrored /= n;
    if (neighbours) {
      // The two numbers under which the rays times the variance come out least. A mirrored direction's rays are what the
      // others leave of those counted. What the place in the pixel and the lamps make differ evens out far sooner than by
      // chance, the points being even in them, and counts for a hundredth.
      const double rest = 0.01 * std::max(all - parts.even - parts.mirrored, 0.02 * all);
      const double rays_two = double(Stage::rays() - rays_before) / n - rays_else;
      const double rays_mirrored = 1 + std::max(1.0, all_light ? rays_two / 4 : (rays_two - 2) / 2), rays_even = all_light ? rays_mirrored : rays_way;
      Ways best;
      double least = std::numeric_limits<double>::infinity();
      for (std::uint32_t even = 1; even <= 16; even *= 2)
        for (std::uint32_t mirrored = 1; mirrored <= 16; mirrored *= 2) {
          const double cost = (rays_else + rays_even * even + rays_mirrored * mirrored) * (rest + 2 * parts.even / even + 2 * parts.mirrored / mirrored);
          if (cost < least) least = cost, best = {even, mirrored};
        }
      return best;
    }
    const double rest = std::max(all - parted, 0.02 * all);
    if (!(parted > 0)) return {};
    const double best = std::sqrt(2 * parted / rest * rays_else / rays_way);
    return {best < 1.5 ? 1u : best < 3 ? 2u : best < 6 ? 4u : best < 12 ? 8u : 16u};
  };
  std::vector<Many> need(pixels);
  std::vector<Ways> ways(pixels);
  // What a pixel's points need beside their number.
  struct How {
    Classes classes;
    Bend bend, mirrored;
    Ways many;
    bool neighbours;
    Stage::Search search() const { return search(many); }
    Stage::Search search(const Ways& w) const { return {.ways = w.even, .bend = &bend, .mirrored = w.mirrored, .bend_mirrored = neighbours ? &mirrored : nullptr}; }
  };
  const auto how = [&](int x, int y, bool kept) {
    Ways many = ways[at(x, y)];
    if (kept && neighbours) around(x, y, [&](std::size_t k) { many = {std::max(many.even, ways[k].even), std::max(many.mirrored, ways[k].mirrored)}; });
    return How{classes_of(x, y), bend_of(found, again, kept, x, y), bend_of(found_mirrored, again_mirrored, kept, x, y), many, neighbours};
  };
  // A pixel that needs many points is not one thread's: its batches are drawn side by side, after the others.
  constexpr std::uint32_t kMany = 1024;
  struct Hard {
    int x, y;
    Many n;
    std::size_t classes;
    std::uint32_t drawn = 0;     // of `n.points`, in `round`
    std::optional<Round> round = {};  // or none, and nothing is drawn
    std::size_t looks = 1, given = 0;  // bytes of a batch's Given
    std::size_t room() const { return classes * kBatches * (sizeof(Tally) + looks * sizeof(Looked) + sizeof(double)) + kBatches * given; }
  };
  std::mutex mutex;
  std::vector<Hard> hard;
  // They are taken so many at a time that their sums have room, and those of the search's first points are kept as long as
  // they have, and else drawn once more.
  std::size_t kept = 0;
  const auto by_room = [&](auto&& take) {
    while (!hard.empty()) {
      std::vector<Hard> these;
      for (std::size_t used = 0; !hard.empty() && (these.empty() || used + hard.back().room() <= ask.room); hard.pop_back()) {
        used += hard.back().room(), these.push_back(std::move(hard.back()));
        if (Hard& p = these.back(); !p.round) p.round.emplace(p.classes, looks.size());
      }
      take(these);
    }
  };
  // Adds to each of `these` its batches' points as far as its `n`, of a round of points.
  const auto side_by_side = [&](std::span<Hard> these, int round) {
    rows(int(these.size()) * kBatches, ask.threads, rays, [&](int k) {
      Hard& p = these[std::size_t(k / kBatches)];
      const How h = how(p.x, p.y, round == 3);
      add_batch(std::uint32_t(k % kBatches), *p.round, h.classes, round, p.x, p.y, p.drawn, p.n.points, p.n.each, h.search());
    });
    for (Hard& p : these) p.drawn = p.n.points;
  };
  // The first few to look good enough do so partly by luck, and more of the same cost little where they are few.
  const auto needs = [&](int x, int y, const Many& n) {
    const std::uint32_t points = n.points <= 16 * ask.least ? std::max(n.points, std::min(2 * n.points, ask.most)) : n.points;
    need[at(x, y)] = {points, given && by_place ? points / given : n.each};
  };
  rows(h, ask.threads, rays, [&](int y) {
    for (int x = 0; x < w; ++x) {
      if (!near_wanted(x, y, 1)) continue;
      How p = how(x, y, false);
      const std::uint32_t own = of_search[at(x, y)];
      const auto learning = [&](Stage::Search s) {
        s.learnt = &again[own], s.learnt_mirrored = neighbours ? &again_mirrored[own] : nullptr;
        return s;
      };
      const bool hidden = !ask.covered && std::all_of(p.classes.paint.begin(), p.classes.paint.end(), covers);
      if (neighbours && !hidden && p.classes.of.empty()) {
        Round few(p.classes.share.size(), looks.size());
        const Many n = at_first(least, p.classes);
        add(few, p.classes, 2, x, y, 0, n.points, n.each, learning(p.search({})));
        if (next_of(n, few, p.classes) == n) {
          needs(x, y, n);
          continue;
        }
      }
      if (!hidden) ways[at(x, y)] = p.many = ways_of(x, y, p.bend, p.mirrored);
      Round round(p.classes.share.size(), looks.size());
      // Where the overlay changes, every class has points in every batch.
      Many n = at_first(p.classes.of.empty() ? least : std::max(least, std::uint32_t(std::bit_ceil(2 * instants.size()))), p.classes);
      bool enough = false;
      for (std::uint32_t drawn = 0;;) {
        add(round, p.classes, 2, x, y, drawn, n.points, n.each, learning(p.search()));
        const Many next = next_of(n, round, p.classes);
        enough = next == n;
        if (enough || n.points >= kMany) break;
        // The points of a place are other ones where they are more.
        if (next.each != n.each) drawn = 0, round = Round(p.classes.share.size(), looks.size());
        else drawn = n.points;
        n = next;
      }
      if (enough) needs(x, y, n);
      else {
        const std::scoped_lock lock(mutex);
        Hard q{.x = x, .y = y, .n = n, .classes = p.classes.share.size(), .looks = looks.size()};
        if (kept + q.room() <= ask.room) kept += q.room(), q.drawn = n.points, q.round = std::move(round);
        hard.push_back(std::move(q));
      }
    }
  });
  by_room([&](std::vector<Hard>& hard) {
    while (!hard.empty()) {
      side_by_side(hard, 2);
      std::vector<std::uint8_t> done(hard.size());
      rows(int(hard.size()), ask.threads, rays, [&](int k) {
        Hard& p = hard[std::size_t(k)];
        const Many next = next_of(p.n, *p.round, classes_of(p.x, p.y));
        if (next == p.n) {
          needs(p.x, p.y, p.n), done[std::size_t(k)] = 1;
          return;
        }
        if (next.each != p.n.each) p.round.emplace(p.classes, looks.size()), p.drawn = 0;
        p.n = next;
      });
      std::vector<Hard> left;
      for (std::size_t k = 0; k < hard.size(); ++k)
        if (!done[k]) left.push_back(std::move(hard[k]));
      hard = std::move(left);
    }
  });

  if (ask.glows) {
    out.unfinished = std::make_shared<Unfinished>(Unfinished{.width = w, .height = h, .cells = cells});
    out.unfinished->value = out.unfinished->value_error = out.value;
  }
  if (glows) {
    Unfinished& u = *out.unfinished;
    const std::size_t parts = std::size_t(cells) * std::size_t(cells);
    const float none = std::numeric_limits<float>::quiet_NaN();
    u.seen_count.assign(pixels, 0), u.seen_from.assign(pixels, 0);
    if (glows->finish.bloom > 0) u.taken.assign(pixels * 3, none), u.taken_error = u.taken, u.bloom.assign(pixels * parts * 3, none), u.bloom_error = u.bloom_off = u.taken;
    if (glows->finish.halation > 0) u.halation.assign(pixels * parts, none), u.halation_error.assign(pixels, none), u.halation_off = u.halation_error;
    if (glows->finish.glare > 0) u.glare.assign(pixels * parts * 3, none), u.glare_error.assign(pixels * 3, none), u.glare_off = u.glare_error;
  }
  std::vector<std::vector<float>> seen_at(glows ? pixels : 0);
  std::vector<std::vector<float>> bias(looks.size(), std::vector<float>(by_place ? pixels : 0));
  if (by_place) out.by_pixel = out.by_pixel_error = out.value;
  out.others.assign(ask.also.size(), {.width = w, .height = h, .value = out.value, .error = out.error, .by_pixel = out.by_pixel, .by_pixel_error = out.by_pixel_error});
  const auto finish = [&](int x, int y, std::uint32_t n, const Round& round, const Classes& classes) {
    Vec light, spread;
    double over_error = 0;
    for (const Over* o : ask.over) over_error = std::max(over_error, o->error(x, y));
    const double over_alone = over_error;
    if (!ask.over.empty() && !given) over_error += unmet(round, classes, kMet / 4, 0, 1);
    const auto batch_light = [&](int k) {
      Vec sum;
      for (std::size_t c = 0; c < classes.share.size(); ++c) sum += round.tally[std::size_t(k) * classes.share.size() + c].radiance;
      return sum / double(n);
    };
    for (int k = 0; k < kBatches; ++k) light += batch_light(k) / kBatches;
    for (int k = 0; k < kBatches; ++k) {
      const Vec off = batch_light(k) - light;
      spread += off * off / (kBatches * (kBatches - 1));
    }
    for (int k = 0; k < 3; ++k) {
      out.radiance[at(x, y) * 3 + std::size_t(k)] = float(light[k]);
      out.radiance_error[at(x, y) * 3 + std::size_t(k)] = float(std::sqrt(spread[k]));
    }
    for (std::size_t l = 0; l < looks.size(); ++l) {
      Picture& to = l ? out.others[l - 1] : out;
      const Value by_pixel = judged_by_pixel(round, classes, *looks[l]);
      Value v = by_pixel;
      if (by_place) {
        const Judged j = judged_by_place(round, classes, *looks[l], l, 0);
        double left = std::hypot(largest(j.bias), j.rare);
        if (ask.glows) {
          const Judged of = judged_by_place(round, classes, *looks[l], l, exposed);
          const double behind = ask.over.empty() ? 0 : unmet(round, classes, kMet / 4, exposed, peak);
          for (int k = 0; k < 3; ++k) {
            // What covers the view states its own error in codes, and before the exposure.
            const double most = of.light[k] + of.light_error[k], before = most / exposed;
            out.unfinished->value[at(x, y) * 3 + std::size_t(k)] = float(of.light[k]);
            out.unfinished->value_error[at(x, y) * 3 + std::size_t(k)] =
                float(of.light_error[k] + (decode(encode(before) + over_alone / 255) - before) * exposed + decode(encode(most) + behind / 255) - most);
          }
          left = std::hypot(largest(of.bias), of.rare);
        }
        v = j, bias[l][at(x, y)] = float(left);
      }
      for (int k = 0; k < 3; ++k) {
        const std::size_t i = at(x, y) * 3 + std::size_t(k);
        to.value[i] = float(v.code[k] / 255), to.error[i] = float(v.error[k] + over_error);
        if (by_place) to.by_pixel[i] = float(by_pixel.code[k] / 255), to.by_pixel_error[i] = float(by_pixel.error[k] + over_error);
      }
    }
    if (!round.given.empty()) {
      Unfinished& u = *out.unfinished;
      double places = 0;
      for (const Given& g : round.given) places += g.places;
      const auto put = [&](std::vector<float>& to, std::vector<float>& error, std::vector<float>* offs, std::vector<float>* parts, std::size_t from, std::size_t many) {
        for (std::size_t k = 0; !error.empty() && k < many; ++k) {
          double mean = 0, squares = 0, off = 0;
          for (const Given& g : round.given) mean += g.all[from + k] / places, off += g.off[from + k] / places;
          for (const Given& g : round.given) squares += std::pow(g.all[from + k] / g.places - mean, 2) / (kBatches * (kBatches - 1));
          if (!parts) to[at(x, y) * many + k] = float(mean);
          if (offs) (*offs)[at(x, y) * many + k] = float(off);
          error[at(x, y) * many + k] = float(offs ? std::sqrt(squares) : std::hypot(std::sqrt(squares), off));
          const std::size_t all = std::size_t(cells) * std::size_t(cells);
          for (std::size_t c = 0; parts && c < all; ++c) {
            double sum = 0;
            for (const Given& g : round.given) sum += g.parts[c][from + k];
            (*parts)[(at(x, y) * all + c) * many + k] = float(sum / places);
          }
        }
      };
      Places seen;
      for (const Given& g : round.given) seen.add(g.seen);
      seen.write(seen_at[at(x, y)]), u.seen_from[at(x, y)] = float(seen.many()), u.seen_count[at(x, y)] = float(seen_at[at(x, y)].size() / Places::kNumbers);
      put(u.taken, u.taken_error, nullptr, nullptr, 0, 3), put(u.bloom, u.bloom_error, &u.bloom_off, &u.bloom, 3, 3), put(u.halation, u.halation_error, &u.halation_off, &u.halation, 6, 1), put(u.glare, u.glare_error, &u.glare_off, &u.glare, 7, 3);
    }
    out.samples[at(x, y)] = n * kBatches;
  };
  rows(h, ask.threads, rays, [&](int y) {
    for (int x = 0; x < w; ++x) {
      if (!wanted(x, y)) continue;
      // As many as were found, and not under a quarter of a neighbour's: what one pixel's points missed, a thin wire or a
      // glint, another's may have met.
      Many n = need[at(x, y)];
      around(x, y, [&](std::size_t k) { n = {std::max(n.points, need[k].points / 4), std::max(n.each, need[k].each / 4)}; });
      if (by_place) n.each *= std::bit_floor(std::uint32_t(std::sqrt(ask.times)));
      n.points = std::max(n.points * ask.times, by_place ? 2 * n.each : 1);
      if (by_place && given) n.each = n.points / given;
      const Classes classes = classes_of(x, y);
      Round round(classes.share.size(), looks.size());
      if (glows) round.ask_given(cells);
      if (n.points > kMany) {
        const std::scoped_lock lock(mutex);
        hard.push_back({.x = x, .y = y, .n = n, .classes = classes.share.size(), .looks = looks.size(), .given = glows ? Places::bytes() + sizeof(Given) + std::size_t(cells) * std::size_t(cells) * sizeof(Given::Numbers) : 0});
        continue;
      }
      const How p = how(x, y, true);
      add(round, classes, 3, x, y, 0, n.points, n.each, p.search());
      finish(x, y, n.points, round, classes);
    }
  });
  by_room([&](std::vector<Hard>& these) {
    if (glows)
      for (Hard& p : these) p.round->ask_given(cells);
    side_by_side(these, 3);
    rows(int(these.size()), ask.threads, rays, [&](int k) {
      const Hard& p = these[std::size_t(k)];
      finish(p.x, p.y, p.n.points, *p.round, classes_of(p.x, p.y));
    });
  });
  for (std::size_t l = 0; l < looks.size(); ++l) {
    Picture& to = l ? out.others[l - 1] : out;
    std::size_t drawn = 0;
    for (std::size_t k = 0; k < bias[l].size(); ++k)
      if (out.samples[k]) ++drawn, to.look_bias += double(bias[l][k]), to.look_bias_most = std::max(to.look_bias_most, double(bias[l][k]));
    if (drawn) to.look_bias /= double(drawn);
  }
  if (glows) {
    std::size_t numbers = 0;
    for (const std::vector<float>& s : seen_at) numbers += s.size();
    out.unfinished->seen.reserve(numbers);
  }
  for (std::vector<float>& s : seen_at) out.unfinished->seen.insert(out.unfinished->seen.end(), s.begin(), s.end()), std::vector<float>().swap(s);
  out.rays = rays;
  out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  return out;
}
}  // namespace

Picture draw(std::span<const std::unique_ptr<const Stage>> instants, const Look& look, const Ask& ask) {
  std::vector<const Stage*> all;
  for (const auto& s : instants) all.push_back(s.get());
  Picture out = draw_all(all, look, ask);
  if (!ask.glows || !ask.glows->finish.spreads() || instants.size() == 1) return out;
  // What light a place gives it gives at each moment by itself: of other points, each of whose places is seen at one alone.
  Ask other = ask;
  other.seed = mix(ask.seed ^ 0x610E), other.tolerance = 2 * ask.tolerance;
  Picture glow = draw_all(all, look, other, true);
  glow.unfinished->value = std::move(out.unfinished->value), glow.unfinished->value_error = std::move(out.unfinished->value_error);
  out.unfinished = glow.unfinished, out.rays += glow.rays, out.seconds += glow.seconds;
  return out;
}
Picture draw(const Stage& stage, const Look& look, const Ask& ask) {
  const Stage* one = &stage;
  return draw_all(std::span(&one, 1), look, ask);
}

}  // namespace palladion::reference::scene
