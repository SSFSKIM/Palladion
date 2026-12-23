/* C interface of rust/palladion_vector (owner C2): the parts of an SVG file, and operations on
 * filled shapes. The library that palladion_typeset.h describes holds it (src/vector.rs), since a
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
  PLD_VEC_ERR_UNREADABLE = 2, /* SVG_UNREADABLE (cpp/ir/diagnostics/c2.toml) */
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

void pld_vector_free(PldVecAnswer* answer);

#ifdef __cplusplus
}
#endif

#endif /* PALLADION_VECTOR_H */
