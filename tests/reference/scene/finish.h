// The finish: what camera, lens and film do to the whole frame. By C4's page docs/doperpowers/specs/2026-12-26-c4-finish.md
// alone, as it stood at caa249a55c (`finish-1`), without grain and dither. A pixel gets the mean over its area of what is spread, as
// it has the mean of the picture; it may lie below 0 before that comes. Colours are linear
// light over sRGB's primaries, 1 is white; a width is a share of the picture's height.
//
// It knows nothing of solids or drawings: whoever draws a frame gives the means that `Unfinished` names. Then `finished` is the
// picture, of a flat frame as of one with solids.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "vec.h"

namespace palladion::reference::scene {

/// The numbers of a frame's finish as they stand in the page's formulas, whose letters are beside them.
struct Finish {
  double exposure = 1;                         // E
  double bloom = 0, bloom_from = 1;            // b, f
  double halation = 0;                         // k
  double glare = 0;                            // v
  double corners = 0;                          // d
  double contrast = 1, contrast_around = 0.18; // c, z
  double saturation = 1;                       // s
  Vec darks, lights;                           // the tints
  double grain = 0;                            // n: stated, and never drawn
  bool operator==(const Finish&) const = default;
  /// Whether light of one place comes to others.
  bool spreads() const { return bloom > 0 || halation > 0 || glare > 0; }
};

/// What a place and moment gives, where `h` is seen there: g and r of the page.
Vec gives_bloom(const Vec& h, double from);
double gives_halation(const Vec& h, double from);
/// And to the glare: of the light `n` before the look, where a screen of 100 times white shows `h`.
Vec gives_glare(const Vec& n, const Vec& h);

/// What the places of a pixel show, x on the output's own screen and y on one of 100 times white. Where they fall into few cells of a
/// 48th of sRGB's curve in each number, each cell's mean stands for it. Where they are more, the cells are twice as wide and so on, and
/// beside each one's mean stand two of its places, drawn by chance: they tell how a function of a place departs over the cell from an
/// even slope, so that its mean is right on average, and by how much the two differ, how far it may be off.
class Places {
 public:
  /// Of each row: its share of the pixel, x and y. The share is below 0 where the row is of halves of the places' points, and 2 more in
  /// size where it is the mean of a cell whose two places are the next two rows.
  static constexpr std::size_t kNumbers = 7;
  static constexpr std::size_t kCells = 128;  // of either kind at the most, while they are gathered
  /// A place whose light was told by its points; `halves`: by either half of them, where it was.
  void add(const Vec& x, const Vec& y, const std::array<std::pair<Vec, Vec>, 2>* halves = nullptr);
  void add(const Places& more);
  double many() const { return many_; }
  void write(std::vector<float>& to) const;
  static constexpr std::size_t bytes() { return 2 * kCells * (sizeof(Key) + sizeof(Cell) + 48); }

 private:
  using Key = std::array<std::int32_t, 6>;
  using Shows = std::array<float, 6>;
  struct Cell {
    double places = 0;
    std::array<double, 6> sum{};
    std::array<Shows, 2> some{};
  };
  struct Gathered {
    double step = 1.0 / 48;
    std::map<Key, Cell> cells;
    std::uint64_t chance = 0;
    void add(const Cell& c);
    void add(const Vec& x, const Vec& y, double places);
    void add(const Gathered& more);
    void widen();
    void write(std::vector<float>& to, double many, double sign, std::size_t most) const;
  };
  double many_ = 0;
  bool told_apart_ = false;  // whether halves show anything else
  Gathered whole_, halves_;
};

/// A frame before its finish. Each is a mean over a pixel's area and the shutter; an error is the standard error of that mean.
struct Unfinished {
  int width = 0, height = 0;
  /// The light that spreads is told by so many by so many parts of a pixel, in each of which it is taken to lie evenly: cells_for.
  int cells = 1;
  double half_tan = 0.2;  // c: of half the camera's angle across the picture's height
  std::vector<float> value, value_error;  // RGB: X, the picture with the exposure in it, held to nothing
  std::vector<float> taken, taken_error;  // RGB: the mean of gives_bloom of what an output of the own peak shows. With a bloom
  // Of a frame with solids and whatever spreads: how many `Places` a pixel has, their numbers one pixel after the other, and how
  // many places they were gathered from. What a pixel shows then comes of them, and nothing of `taken`.
  std::vector<float> seen_count, seen, seen_from;
  // With whatever spreads, cells * cells a pixel, row by row: each part's own share of the pixel's mean, so that they sum to it.
  std::vector<float> bloom, halation, glare;                    // of 3, 1 and 3 numbers
  std::vector<float> bloom_error, halation_error, glare_error;  // of the pixel's mean: what is another at each pixel by chance
  /// And, signed, what is off alike at pixels that are alike, as the look of light known by few points is: it adds up over them.
  std::vector<float> bloom_off, halation_off, glare_off;
};

/// So many parts of a pixel's side that light which lies anywhere in one is as good as spread evenly over it: a fifth of the
/// narrowest width. It is then off by under 0.0034 of the narrowest glow's height, where all of a part's light is one point's.
int cells_for(int height);

/// The screen that a finished picture is for: the brightest that it shows, and whether its channels are over Rec. 2020's primaries.
struct Output {
  double peak = 1;
  bool rec2020 = false;
  bool bends = true;  // what is above white; else it is cut off at the peak
  static Output pq(bool bends) { return {1000.0 / 203, true, bends}; }
  bool operator==(const Output&) const = default;
};
struct Finished {
  std::vector<float> value;  // RGB in the output's own primaries by sRGB's curve, which goes on above white, 0 to the peak's
  std::vector<float> error;  // RGB, the standard error in codes: of the pixel itself, and of the light that came to it
};
/// What the scene's look shows of a grey light on the output's own screen, `own`, against one of 100 times white, `bright`.
class Shoulder {
 public:
  Shoulder(const std::function<double(double)>& own, const std::function<double(double)>& bright, double peak);
  double up(double shown) const;    // from the first to the second
  double down(double shown) const;  // and back

 private:
  std::vector<double> own_, bright_;
  double same_ = 0;  // as far as here both show the same
};
/// Of a frame with solids.
struct Screens {
  Shoulder shoulder;
  std::function<Vec(const Vec&)> bright;  // what a screen of 100 times white shows of light over sRGB's primaries, by the scene's look
};
/// The picture on an output, up to what is fixed to the frame. `solids`: of a frame that has any.
Finished finished(const Unfinished& frame, const Finish& finish, int threads, const Screens* solids = nullptr, const Output& output = {});

/// What is fixed to the frame at an instant, by its mean over a pixel: sRGB-encoded, premultiplied.
struct Fixed {
  Vec color;
  double alpha = 0;
};
/// Lays that over a pixel of the finished picture, over sRGB's primaries on every output, at each instant by itself, and takes their mean
/// as light. `error`: its own, in codes.
void lay_fixed(Finished& to, std::size_t pixel, std::span<const Fixed> instants, double error, const Output& output = {});

// Its parts, for tests.
/// What bloom, halation and glare bring to each pixel, and how far that may be off. `glare_look`: Screens::bright.
struct Added {
  std::vector<Vec> light, error;
};
Added added(const Unfinished& frame, const Finish& finish, int threads, const std::function<Vec(const Vec&)>& glare_look = {});
/// A field spread by the round Gaussian of deviation `sigma` pixels: `each` numbers a part, as Unfinished has them; a pixel's
/// value is the mean over the pixel. And the part of the Gaussian that lies in the frame.
struct Spread {
  std::vector<double> light, inside, squares;  // `squares`: with `variance`, one of each number a pixel, how the errors spread
};
Spread spread(const std::vector<float>& of, int each, int width, int height, int cells, double sigma, int threads, const std::vector<float>* error = nullptr);
/// What a place comes to that shows `x`, and `y` on a screen of 100 times white, where `comes` is spread over it: F of the page.
Vec placed(const Shoulder& shoulder, const Finish& finish, const Vec& x, const Vec& y, const Vec& comes);
/// What is left of the light at i, j, -1 to 1 across and down the frame.
double corner(double i, double j, double corners);
/// Contrast, saturation and the tints, on an output whose brightest is `peak`.
Vec graded(const Finish& finish, const Vec& light, double peak = 1);
/// The bend above white, in the output's own primaries.
Vec bent(const Vec& light, double peak = 1);

/// As lines "name number ...", and back; throws on what is no such text.
std::string written_out(const Finish& finish);
Finish read_finish(const std::string& text);

}  // namespace palladion::reference::scene
