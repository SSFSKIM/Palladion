/* C interface of rust/palladion_vector (owner C2): the parts of an SVG file, a picture as
 * shapes, and operations on filled shapes. The library that palladion_typeset.h describes holds it (src/vector.rs), since a
 * program links one Rust static library. It reads no file and no network, and text in an SVG is set
 * in fonts built into it.
 *
 * Each call gives an answer that owns every byte it points to; pld_vector_free releases it. No call
 * unwinds into C: a panic inside is the answer's status. Calls may run at once on several threads.
 */
#ifndef PALLADION_VECTOR_H
#define PALLADION_VECTOR_H

#include <stddef.h>
#include <stdint.h>

#include "palladion_typeset.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
  PLD_VEC_OK = 0,
  PLD_VEC_ERR_INVALID = 1,    /* the request says nothing that could be done */
  PLD_VEC_ERR_UNREADABLE = 2, /* SVG_UNREADABLE, PICTURE_UNREADABLE (cpp/ir/diagnostics/c2.toml) */
  PLD_VEC_ERR_FAILED = 3,     /* SHAPE_OP_FAILED */
  PLD_VEC_ERR_INTERNAL = 4    /* a caught panic */
};

typedef struct PldVecBytes {
  const uint8_t* ptr;
  size_t len;
} PldVecBytes;

typedef struct PldVecAnswer {
  int32_t status;
  PldTsStr message;         /* why it failed; empty on success */
  const PldVecBytes* parts; /* none on failure */
  size_t part_count;
} PldVecAnswer;

/* A file's picture, as high as `height` or as wide as `width` in the scene's units; both 0 for the
 * size Manim gives a file. Its parts: the picture as JSON (rust/palladion_vector/src/svg/parts.rs),
 * every outline's verbs, every outline's points (little-endian doubles, x and y in turn), then each
 * image's pixels. Returns the answer's status; *out is set unless `out` is null. */
int32_t pld_vector_import_svg(const uint8_t* file, size_t len, double width, double height, PldVecAnswer** out);

enum {
  PLD_VEC_UNION = 1,
  PLD_VEC_INTERSECTION = 2,
  PLD_VEC_DIFFERENCE = 3, /* the first path without the others */
  PLD_VEC_EXCLUSION = 4,  /* what an odd number of the paths hold */
  PLD_VEC_OUTSET = 5,     /* of one path */
  PLD_VEC_ROUND = 6       /* of one path */
};

enum { PLD_VEC_JOIN_ROUND = 0, PLD_VEC_JOIN_BEVEL = 1, PLD_VEC_JOIN_MITER = 2 };

/* A filled path: PathData's verbs, and points as x and y in turn. */
typedef struct PldVecPath {
  const uint8_t* verbs;
  size_t verb_count;
  const double* points;
  size_t point_count; /* half as many as doubles */
  uint32_t even_odd;  /* else filled by the non-zero rule */
} PldVecPath;

typedef struct PldVecShape {
  uint32_t op;
  uint32_t join; /* outset: of the corners that open to its side */
  const PldVecPath* paths;
  size_t path_count;
  double distance; /* outset: negative is inward */
  double miter_limit;
  const double* radii; /* round: one for all corners, or one for each */
  size_t radius_count;
} PldVecShape;

/* The parts of the answer: the shape's verbs and points, and for PLD_VEC_ROUND the radius that each
 * corner got and where each corner was, as doubles. */
int32_t pld_vector_shape(const PldVecShape* request, PldVecAnswer** out);

enum { PLD_VEC_LINES_BY_LOOK = 0, PLD_VEC_LINES_YES = 1, PLD_VEC_LINES_NO = 2 };

/* A part to group a picture's shapes in: what lies in `area` (x, y, width and height in pixels), or
 * what the picture of labels has `color` on (red, green, blue, and a byte unused). */
typedef struct PldVecTracePart {
  const uint8_t* name; /* UTF-8 */
  size_t name_len;
  uint32_t by_color;
  uint8_t color[4];
  double area[4];
} PldVecTracePart;

/* Colours are three bytes each. */
typedef struct PldVecTrace {
  const uint8_t* picture; /* a PNG, JPEG, WebP or GIF file */
  size_t picture_len;
  const uint8_t* labels; /* another of the same size, for the parts by colour; or none */
  size_t labels_len;
  uint32_t lines;       /* PLD_VEC_LINES_*: whether thin dark shapes become strokes */
  uint32_t most_colors; /* 0 for as many as can be told apart */
  const uint8_t* colors; /* these and no others, if any */
  size_t color_count;
  const uint8_t* ground; /* the colour of the paper, which goes; or null */
  const uint32_t* crop;  /* x, y, width and height of what to take; or null for all */
  double tolerance;      /* how far a curve may be from what is drawn, in pixels */
  const PldVecTracePart* parts; /* from the back to the front */
  size_t part_count;
} PldVecTrace;

/* A picture as shapes. The answer's one part is an SVG file (rust/palladion_vector/src/trace/mod.rs). */
int32_t pld_vector_trace(const PldVecTrace* request, PldVecAnswer** out);

/* `width` by `height` pixels of a PNG, JPEG, WebP or GIF file, `left` and `top` from its upper left corner, as an SVG's <image> has
 * them: rows from the top, red, green, blue and straight alpha, `room` bytes in all. PLD_VEC_ERR_UNREADABLE for one that can't
 * be read or doesn't have them; what `to` holds then is nothing. */
int32_t pld_vector_read_picture(const uint8_t* file, size_t len, uint32_t left, uint32_t top, uint32_t width, uint32_t height, uint8_t* to, size_t room);

void pld_vector_free(PldVecAnswer* answer);

#ifdef __cplusplus
}
#endif

#endif /* PALLADION_VECTOR_H */
