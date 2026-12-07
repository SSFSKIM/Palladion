/* C interface of rust/palladion_typeset (owner K3; contract Y6 of the C1 composite).
 *
 * One call typesets a batch: LaTeX equations, text, and layout trees whose leaves are
 * equations or text. It returns one result arena that owns every byte it points to;
 * pld_typeset_free releases all of it. The library reads no file and no network (its
 * fonts are built in), runs the batch's requests in parallel, and never unwinds into C:
 * a failure it detects (bad input, a limit, a caught panic) is a per-request status with a
 * message. Input limits bound what it can foresee; a stack overflow or a hang inside the
 * layout engine on input past them is not caught here, and is the daemon watchdog's to
 * contain (K3 M2).
 *
 * Units and axes. Every length is in em of the base size (10 pt): an equation set at
 * 10 pt has a 1-em quad. Content coordinates are y up with the origin at the left end
 * of the first baseline. Layout boxes are y down from the root's top-left corner.
 *
 * Drawing. A content's items are outlines of the batch's outline table placed by an
 * affine transform; the same glyph used anywhere in the batch is one outline. An outline
 * is a path of verbs over points (em, y up):
 *   MOVE 0 (1 point), LINE 1 (1 point), QUAD 2 (2 points), CUBIC 3 (3 points),
 *   CLOSE 4 (no point).
 * Every path is filled with the non-zero rule; strokes arrive already converted to fills.
 *
 * Provenance (math). An item names the node of the request's LaTeX syntax tree it came
 * from, and that node's byte range in the request's source. Synthesized marks (fraction
 * bars, radicals, stretched delimiters) name the command that made them. A node is
 * PLD_TS_NONE when the library cannot attribute an item. Text items name no node; their
 * source range is the bytes of the request's text the glyph was shaped from.
 */
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bumped on any change to this file's types or semantics. */
#define PLD_TS_ABI_VERSION 2u

/* "No index": a root's parent, an unattributed item's node and source range. */
#define PLD_TS_NONE 0xFFFFFFFFu

/* Request kinds. */
#define PLD_TS_MATH 1u   /* source: a LaTeX math body, set in display style as Manim's MathTex */
#define PLD_TS_TEXT 2u   /* source: UTF-8 text */
#define PLD_TS_LAYOUT 3u /* nodes: a layout tree */

/* PldTsRequest.flags for PLD_TS_TEXT. */
#define PLD_TS_TEXT_ITALIC 1u

/* PldTsItem.flags. */
#define PLD_TS_ITEM_RULE 1u /* a shape the layout synthesized, not a glyph */

/* Outline verbs. */
#define PLD_TS_MOVE 0u
#define PLD_TS_LINE 1u
#define PLD_TS_QUAD 2u
#define PLD_TS_CUBIC 3u
#define PLD_TS_CLOSE 4u

/* Statuses: pld_typeset's return value and each PldTsResult.status. */
#define PLD_TS_OK 0
#define PLD_TS_ERR_INVALID 1  /* malformed request (bad UTF-8, unknown kind, bad tree or style) */
#define PLD_TS_ERR_CONVERT 2  /* LaTeX the converter does not understand */
#define PLD_TS_ERR_COMPILE 3  /* the layout engine rejected the converted equation */
#define PLD_TS_ERR_LIMIT 4    /* over a limit: 64 KiB of source, nesting depth, macro budget */
#define PLD_TS_ERR_INTERNAL 5 /* a bug in the library, caught; the library stays usable */

/* A UTF-8 string, not NUL-terminated. {NULL, 0} is the empty string. */
typedef struct PldTsStr {
  const char* ptr;
  size_t len;
} PldTsStr;

typedef struct PldTsLayoutNode PldTsLayoutNode;

typedef struct PldTsRequest {
  uint32_t kind;       /* PLD_TS_MATH, PLD_TS_TEXT or PLD_TS_LAYOUT */
  uint32_t flags;      /* PLD_TS_TEXT_ITALIC (text) */
  PldTsStr source;     /* math or text */
  PldTsStr font;       /* text: a bundled family; empty is the library's default text family */
  uint32_t weight;     /* text: CSS weight 100-900; 0 is 400 */
  float wrap_width;    /* text: wrap width in em; 0 sets the text on one line; negative or
                          non-finite is PLD_TS_ERR_INVALID */
  const PldTsLayoutNode* nodes; /* layout: the tree, node 0 first */
  size_t node_count;
} PldTsRequest;

/* A layout node. Node 0 is the root (parent PLD_TS_NONE); every other node names an
 * earlier node as its parent; siblings are ordered as they appear. A leaf has no
 * children and points to a PLD_TS_MATH or PLD_TS_TEXT request; a text leaf wraps at
 * its solved width (its own wrap_width is not read).
 *
 * style holds CSS declarations, `display: grid; gap: 1.6em 0.8em`. Lengths are in em
 * (or %, auto, fr where CSS allows them); px and pt are refused. Properties:
 * display (flex, grid, block, none), position, inset, top, right, bottom, left, width,
 * height, min-width, min-height, max-width, max-height, aspect-ratio, margin, padding,
 * gap, row-gap, column-gap, flex-direction, flex-wrap, flex-grow, flex-shrink,
 * flex-basis, align-items, align-self, align-content, justify-content, justify-items,
 * justify-self, grid-template-columns, grid-template-rows, grid-template-areas,
 * grid-auto-flow, grid-auto-rows, grid-auto-columns, grid-row, grid-column, grid-area.
 * An unknown property or a malformed value makes the request PLD_TS_ERR_INVALID. */
struct PldTsLayoutNode {
  uint32_t parent;
  PldTsStr style;
  const PldTsRequest* leaf; /* NULL for a container */
};

typedef struct PldTsItem {
  uint32_t outline;       /* index into PldTsResults.outlines */
  uint32_t flags;         /* PLD_TS_ITEM_RULE */
  float transform[6];     /* a b c d e f: x' = a x + c y + e, y' = b x + d y + f;
                             outline (em, y up) -> content (em, y up) */
  uint32_t rgba;          /* sRGB-encoded RGBA8, 0xRRGGBBAA */
  uint32_t node;          /* math: index into PldTsContent.syntax, or PLD_TS_NONE */
  uint32_t source_start;  /* byte range in the request's source, or PLD_TS_NONE */
  uint32_t source_end;
} PldTsItem;

/* A node of a math request's LaTeX syntax tree, in pre-order (parents first). kind is
 * the parser's name for it: "Char", "ItemCmd", "ItemAttachComponent", "ItemLR", ... */
typedef struct PldTsSyntaxNode {
  uint32_t parent; /* PLD_TS_NONE for the root */
  uint32_t source_start;
  uint32_t source_end;
  PldTsStr kind;
} PldTsSyntaxNode;

/* Typeset content: its box (width, height above and depth below the first baseline),
 * the bounds of its ink (x0, y0, x1, y1; zeros when nothing is drawn), its items in
 * drawing order, and (math) its syntax tree. */
typedef struct PldTsContent {
  float width;
  float height;
  float depth;
  float ink[4];
  const PldTsItem* items;
  size_t item_count;
  const PldTsSyntaxNode* syntax;
  size_t syntax_count;
} PldTsContent;

/* A solved layout node, in the request's node order. A leaf's content origin sits at
 * (content_left, top + baseline). baseline is the first baseline below top, NaN when
 * the node holds no text; a container's is its first child's that has one. */
typedef struct PldTsLayoutBox {
  float left;
  float top;
  float width;
  float height;
  float content_left;
  float baseline;
  const PldTsContent* content; /* a leaf's content, set at its solved width; else NULL */
} PldTsLayoutBox;

/* One request's result. A failed request has its status and message and nothing else. */
typedef struct PldTsResult {
  int32_t status;
  uint32_t kind;          /* the request's kind */
  PldTsStr message;       /* why it failed; empty on success */
  PldTsContent content;   /* math and text */
  const PldTsLayoutBox* boxes; /* layout: one box per node */
  size_t box_count;
} PldTsResult;

typedef struct PldTsOutline {
  uint32_t first_verb;  /* into PldTsResults.verbs */
  uint32_t verb_count;
  uint32_t first_point; /* into PldTsResults.points, in points (x, y pairs) */
  uint32_t point_count;
  float bounds[4];      /* x0, y0, x1, y1 */
  uint32_t glyph;       /* glyph id, or PLD_TS_NONE for a shape */
  PldTsStr font;        /* the glyph's font (PostScript name); empty for a shape */
} PldTsOutline;

typedef struct PldTsResults {
  uint32_t abi_version;
  const PldTsResult* results; /* one per request, in request order */
  size_t result_count;
  const PldTsOutline* outlines;
  size_t outline_count;
  const uint8_t* verbs;
  size_t verb_count;
  const float* points; /* x, y pairs */
  size_t point_count;  /* in pairs */
} PldTsResults;

/* Typesets `count` requests. On PLD_TS_OK, *out holds the arena (free it with
 * pld_typeset_free); each request's own status is in its result. Returns
 * PLD_TS_ERR_INVALID when out is NULL or requests is NULL with a non-zero count, and
 * PLD_TS_ERR_INTERNAL if the batch itself failed; whenever out is non-NULL and the call
 * fails, *out is set to NULL. Thread-safe.
 *
 * The caller's obligations: every pointer is properly aligned for its type; the
 * requests, the strings and node arrays they point to are readable and unchanged for the
 * whole call (another thread must not write them); none of that memory overlaps `out`;
 * and the arena is freed exactly once, after every reader of it has finished. The arena
 * is read-only: writing through its pointers is undefined. */
int32_t pld_typeset(const PldTsRequest* requests, size_t count, PldTsResults** out);

/* Releases an arena from pld_typeset. NULL is allowed. */
void pld_typeset_free(PldTsResults* results);

/* PLD_TS_ABI_VERSION of the linked library. */
uint32_t pld_typeset_abi_version(void);

#ifdef __cplusplus
}
#endif
