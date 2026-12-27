// Lines and points in space: so thin that they have a width and a colour and no other shape. By the light page's section of that
// name (docs/doperpowers/specs/2026-12-24-3d-light-definition.md): a line is a strip about its picture, never thinner than a pixel.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "vec.h"

namespace palladion::reference::scene {

struct Camera;

/// One curve of straight pieces, or one point; at one instant, in the world.
struct Line {
  enum class Cap : std::uint8_t { Butt, Round, Square } cap = Cap::Round;
  struct Point {
    Vec at;
    double width = 0;  // metres across, or with `in_picture` a share of the picture's height
    Vec color{1, 1, 1};
    double opacity = 1;
    double much = 1;  // times the colour once it is light; it goes evenly by itself
  };
  std::string name;
  std::uint32_t node = 0, row = 0;  // of the package, and which of the node's lines: by these it lies among others at one depth
  std::vector<Point> points;
  bool dot = false;         // of its one point: a disc
  bool closed = false;      // its last point is joined to its first
  bool in_picture = false;
  bool covers = true;       // else it adds what it gives
  bool display_referred = false;  // what it gives is shown as it is; else it is light
  bool encoded = false;     // between two points its colour goes as it is encoded, and is light after that; else it goes with its opacity
  Vec times{1, 1, 1};       // of the colour, once it is light; over sRGB's primaries
  std::uint64_t order() const { return std::uint64_t(node) << 32 | row; }
};

/// The place a share `t` of the way from one point of a line to another, so that the line is the same with it between them.
Line::Point between(const Line& line, const Line::Point& a, const Line::Point& b, double t);

/// What a place of the picture has of the lines.
struct Strip {
  double at = 0;           // how deep
  std::uint32_t line = 0;  // which
  std::uint32_t piece = 0; // of the line's
  Vec color;               // over sRGB's primaries
  double opacity = 1;
  double thin = 1;         // what is left of its light and its cover, spread over a pixel
  double x = 0, y = 0;     // of the place of the true line that this one stands for, in the picture's heights
};

/// The lines of an instant, ready to be asked. A place of the picture is given in its heights, from the camera's axis, up is +y; and
/// with it the place on the lens, in metres.
class Lines {
 public:
  Lines() = default;
  Lines(const std::vector<Line>& lines, const Camera& camera);
  /// What a place has of them, those farthest away first. Of two that touch in space the earlier.
  void at(double x, double y, double lens_x, double lens_y, std::vector<Strip>& out) const;
  bool empty() const { return pieces_.empty(); }

 private:
  struct Corner {
    Vec at;  // in the camera's space, `z` its depth
    double width;
    Vec color;
    double opacity, much;
  };
  struct Piece {
    std::uint32_t line, number, a, b;  // of corners_
    bool first, last;                  // no other is joined to it there
  };
  struct Box {
    Vec low, high;
    std::uint32_t from = 0, many = 0, right = 0;  // of pieces_; or, with none, the box after it and `right`
  };
  /// How far off the place is from a piece, as a share of half the drawn width: least of all, and at its two ends.
  struct Off {
    double least, along, at_a, at_b;
  };
  struct Placed {
    double ax, ay, bx, by, qa, qb;  // the two ends in the picture, and one over their depths; or 1
    double from, to;                // the part of the piece that the camera's clips leave
  };
  bool placed(const Piece& piece, double lens_x, double lens_y, Placed& out) const;
  bool off(const Piece& piece, const Placed& p, double x, double y, Off& out) const;
  bool nearest(const Piece& piece, const Placed& p, double x, double y, Off& out) const;
  /// Beyond an end of a line that isn't round.
  struct Beyond {
    std::uint32_t pieces = 0;    // so many from that end on end before the place
    bool square = false;         // but it is in the square laid on there,
    std::uint32_t piece = 0;     // by this piece
    double beside = 0;           // and so far across, as a share of half the width
  };
  Beyond beyond(std::uint32_t line, bool last, double x, double y, double lens_x, double lens_y) const;
  Piece piece(std::uint32_t line, std::uint32_t number) const;
  double width(const Piece& piece, const Placed& p, double s) const;
  std::uint32_t box(std::uint32_t from, std::uint32_t to);
  bool touch(const Strip& a, const Strip& b) const;
  std::vector<Line> lines_;
  std::vector<Corner> corners_;
  std::vector<std::uint32_t> firsts_;  // of each line its first corner
  std::vector<Piece> pieces_;
  std::vector<Box> boxes_;
  bool perspective_ = true;
  double height_ = 1, pixel_ = 0, near_ = 0, far_ = 0, focus_ = 1;
};

}  // namespace palladion::reference::scene
