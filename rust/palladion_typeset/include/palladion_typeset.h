/* C interface of rust/palladion_typeset (owner K3; contract Y6 of the C1 composite).
 *
 * One call typesets a batch: LaTeX equations, text, `Tex` paragraphs, and layout trees
 * whose leaves are equations or text. It returns one result arena that owns every byte it points to;
 * pld_typeset_free releases all of it. The library reads no file and no network (its
 * fonts are built in, or given by pld_typeset_add_font), runs the batch's requests in parallel, and never unwinds into C:
 * a failure it detects (bad input, a limit, a caught panic) is a per-request status with a
 * message. Input limits bound what it can foresee; a stack overflow or a hang inside the
 * layout engine on input past them is not caught here, and is the daemon watchdog's to
 * contain (K3 M2).
 *
 * Units and axes. Every length is in em of the base size (10 pt): an equation set at
 * 10 pt has a 1-em quad. A layout tree has that one em; a leaf with PLD_TS_NODE_SCALE is
 * set at a multiple of it, and its content is still reported in the tree's em. Content
 * coordinates are y up with the origin at the left end of the first baseline. Layout
 * boxes are y down from the root's top-left corner.
 *
 * Drawing. A content's items are outlines of the batch's outline table placed by an
 * affine transform. An item's outline is free of position: a glyph's is in the glyph's
 * own em, free of size as well; a shape's and a glyph assembly's are at their own size,
 * in em of the request (a math or text request; within a layout tree, a leaf set with
 * PLD_TS_NODE_SCALE keeps its own em's outlines and carries the scale in its items'
 * transforms): size is part of the outline, and two shapes share an entry only where
 * their rounded outlines are equal. The item's transform places the outline, and equal
 * outlines are one entry of the table wherever in the batch they stand (an assembly
 * placed thousands of em out may round to an outline of its own). The origin of a
 * shape's outline, the point its transform's translation (e, f) places, is the origin
 * of the frame the layout drew the shape in: for a rule (a fraction bar, a radical's
 * vinculum, an over- or underline) the end the layout drew it from, on its centre line,
 * halfway between its ink box's top and bottom (its left end, for a rule of positive
 * length); for the stroke of \not or \cancel the start of the stroked line; for a frame
 * or a background (\boxed, \colorbox) the nominal top-left corner of its rectangle,
 * with a frame's stroke centred on it. An assembly's origin is its first part's glyph
 * origin. An outline is a path of verbs over points (em, y up):
 *   MOVE 0 (1 point), LINE 1 (1 point), QUAD 2 (2 points), CUBIC 3 (3 points),
 *   CLOSE 4 (no point).
 * Every path is filled with the non-zero rule; strokes arrive already converted to fills.
 * A glyph assembly (a delimiter, radical, arrow, brace or bar the layout stretches by
 * building it from the face's parts) is one item: one outline holding its parts' contours,
 * each part's contours in the order the layout draws the parts, the overlaps of adjacent
 * parts kept; every part winds the same way, so the fill is the union of the parts. Its
 * outline has no glyph id, and its PLD_TS_ITEM_RULE flag is clear, which tells it apart
 * from a rule.
 *
 * Fonts. Seven families are linked: "Palladion Math" (equations), "Palladion Text"
 * (Latin Modern Roman 10 with the kerns of Computer Modern's cmr10, cmbx10, cmti10 and
 * cmbxti10, renamed: regular, bold, italic, bold italic), which is the default text
 * family and the face of text inside equations (\text, \textrm, \textbf, \textit and
 * kin); "Noto Serif" (Noto Serif 2.004, unmodified: regular, bold, italic, bold italic),
 * the face of Manim's Pango text; "Noto Sans" (the same four) and "Noto Sans Mono"
 * (regular, bold); and "Noto Sans Symbols 2" and "Noto Sans Math", one face each. A text
 * request names one of them, or "serif", "sans-serif" (or "sans") or "monospace" for the
 * first three of the Noto families; another name fails it with PLD_TS_ERR_INVALID. Equations,
 * \text{} and text in a LaTeX family are set against the two LaTeX faces alone, so they
 * never draw from the others: a character the chosen face lacks is taken from the other
 * when that has it (Greek small letters in \text{} come from Palladion Math). Text in any
 * other family takes a character it lacks from the first of these that has it: Noto Sans,
 * Noto Sans Mono (a bold text's mathematical operators alone), Noto Sans Symbols 2, Noto
 * Sans Math, Palladion Math. A character no face
 * the request can draw from has fails the request with PLD_TS_ERR_GLYPH instead of
 * drawing an empty box. The LaTeX faces cover Latin scripts and Greek; the Noto text faces cover
 * Latin, Greek and Cyrillic; no linked face covers CJK.
 *
 * An author's own faces, and what else a text is set with. In place of a family's name a text
 * request's font may hold CSS declarations (what holds a colon is read so):
 *   font-family: "fonts/Recoleta-Bold.otf" sha256:<64 hex digits> 0, "Noto Serif"
 *     The families in the order a character is looked for in, before those above. A name followed
 *     by the SHA-256 of a font file and the number of a face in it is that face, whose file the
 *     caller has given (pld_typeset_add_font); the name is said in messages. A name alone is a
 *     linked family. The caller chooses the face that fits the weight and slant it wants;
 *     `weight` and the italic flag choose among the linked families' faces.
 *   font-variation-settings: "wght" 650, "opsz" 48
 *     Places on a variable font's axes, each held to the axis's range. An axis not named here
 *     takes its place from `weight` (wght), from the italic flag (ital, slnt), 100 (wdth) or
 *     10 (opsz), else the font's default.
 *   font-feature-settings: "ss01", "liga" 0
 *     OpenType features by tag, on where no number follows.
 *   letter-spacing: 0.05
 *     What is added between two letters, in em of the size they are set in; above -1, and 0 as the face has them.
 *     Kerning stays. Letters set apart are not joined to one glyph (liga, clig, dlig and calt are off, unless
 *     font-feature-settings names them), and those of a joined script, Arabic for one, are not set apart. A
 *     cluster is one letter. Nothing follows the letter a line ends with, in the text's width as in its breaks.
 *   line-height: 1.2
 *     From one line's baseline to the next, in em; 0.975 where it is not said.
 *   text-align: center
 *     How the lines stand to one another, left, center or right: along the longest of them, which
 *     begins at 0 however wide the room is that a wrap width gives. Centred or at the right, a line is
 *     what is between its first letter and its last, without the spaces around them. Where it is not said a line
 *     begins at the left, or at the right in a script written from there.
 *   text-runs: "font-weight: 700; font-family: 'Noto Sans'" 4 8, "font-size: 0.7; baseline-shift: 0.35" 9 10
 *     Characters in a style of their own, each run by its first character and the one after its
 *     last, in order and none within another. A run states what differs from the text: font-family,
 *     font-feature-settings and font-variation-settings as above, in quotes of the other kind (a
 *     family has features and axes of its own), font-weight, font-style (normal, italic), font-size
 *     and baseline-shift (up) in the text's em. A raised or lowered run moves no line; a larger one
 *     stands on the same baseline and takes the height it needs. No ligature crosses a run's end,
 *     so a run with no style, "", parts one.
 *   text-decoration: "underline" 4 20, "line-through double" 22 25
 *     Lines along characters: underline, overline or line-through, single, double or wavy, where
 *     the face puts them and as thick. Each is one item flagged PLD_TS_ITEM_RULE after the text's
 *     letters, in this order, with the source range of its characters, and one outline of a piece
 *     for each line of the text they stand on, so a text has the same items on whatever lines it
 *     is set. Along a part of one run it follows the run's size and height, else the text's. It is
 *     under a space at its end too, where a letter follows on the line.
 * Characters are counted from 0 as Unicode scalar values of the request's text: not its bytes, and
 * not the glyphs drawn (a line end counts as the space it stands for). What begins or ends inside a
 * grapheme cluster, a letter and the mark over it, or past the text's end, is refused by name.
 * Only font-family is required. A glyph with a picture and no outline, as emoji have, fails the
 * request with PLD_TS_ERR_GLYPH.
 *
 * Right to left. Letters of a script written so are shaped and joined as it asks. The first letter
 * of a text says which way its lines run, and at which side they start; its items are in the order
 * it is read.
 *
 * In text in a LaTeX face (a PLD_TS_TEXT request in Palladion Text or Palladion Math,
 * and \text{} and its kin), a character Unicode
 * decomposes as <super> or <sub> (the digits of x², H₂O) is set as its base raised or
 * lowered, at the math face's script size and shifts (0.7 of the text, 0.413 em up,
 * 0.150 em down, read from Palladion Math's MATH table); a <fraction> character other
 * than ¼ ½ ¾ is set as its numerator raised, U+2044 and its denominator lowered; ¼ ½ ¾
 * are the face's own glyphs. A <super> or <sub> character that is a letter or symbol in
 * its own right (general category Lo or So: ª º ™ ℠, CJK's U+3196-U+319F and the raised
 * MC MD MR signs U+1F16A-U+1F16C) keeps a linked face's glyph, and is decomposed only
 * where no linked face has one; the others (categories No, Sm, Ps, Pe, Lm) are always
 * decomposed. The middle dot U+00B7 is
 * 0.278 em wide with its ink centred, in every style.
 *
 * Provenance (math). An item names the node of the request's LaTeX syntax tree it came
 * from, and carries that node's byte range in the request's source. Synthesized marks
 * (fraction bars, radicals, stretched delimiters) name the command or environment that
 * made them; a \left, \middle or \right delimiter names the delimiter token after the
 * command; a glyph assembly carries the range and node its parts share, never a wider
 * one. The stroke of \not and the frame of \boxed name their own command, however
 * many uses the equation holds. Other pieces a command's definition adds with no token
 * of its own (the parentheses and "mod" of \pmod) follow the rule for unknown items
 * below: their command's range and node when it occurs once.
 *
 * An item set from a text run carries the byte range of the source characters it sets:
 * one character, or the cluster a ligature covers (a ligature's item names the innermost
 * node holding its characters, their word; a selection that cuts a cluster decides for
 * itself whether it takes the ligature; characters a macro set out of source order have
 * no such range, and the item carries its node's, unknown). A character set from its decomposition (Fonts) is one source character
 * however many glyphs it makes: each of them carries that character's range, so the
 * source is unchanged and a selection by substring matches the author's text. A text run
 * sets the author's characters as written: the only rewritings are TeX's ligatures and
 * quotes (`` ` ' '' -- --- in \text{}, and the face's own ligatures such as ffi) and
 * the decompositions above; no character is read as markup. This holds in \text{} and
 * in text requests alike. Items of a text request name no node (it has no syntax tree);
 * items of a text run in an equation name the node of their source: a character of a
 * word its Char node, a ligature the node holding its characters, other punctuation and
 * quotes their own token (TokenComma, TokenLParen, TokenApostrophe).
 *
 * Unknown items. A piece a command's definition makes with no token of its own is held
 * by that command's node when the command occurs once in the equation, and by the
 * innermost node holding every use when it occurs more than once, and carries that
 * node's range (unknown for a node a macro built from reordered pieces, as above). When
 * the holder would be the root, the item stays unknown (node PLD_TS_NONE, range
 * PLD_TS_NONE), so the gap stays visible: two \pmod at the top level leave their pieces
 * unknown. An item also stays unknown when the layout engine gives it no position in the
 * source at all: the letters \mathscr builds, and malformed input such as \mathbf( .
 *
 * Scripts. A script (^, _ or a prime) attaches to the item immediately before it and to
 * nothing else: an atom, a group (braces, a \left…\right pair, an environment), a command
 * with its arguments, or the attach node an earlier script made on that same item. A
 * script with nothing before it in its list (at the start of the equation, of a braced
 * group, of a \left…\right body or of an environment's cell, or after & or \\) has no
 * base: its attach node holds only the script. A prime with nothing before it is not
 * attached: it is a node of its list, set as a prime on the baseline; {}' gives TeX's
 * raised prime, since {}'x attaches a raised script-size prime to {}. An empty group {}
 * is a node of the tree and typesets nothing, so {}^2 attaches to it. The subtree
 * reported for a nucleus with its scripts has the same shape, up to the text wrappers
 * (ItemText, TokenWord) that follow how the run is split, and covers the same source
 * text, up to the whitespace between a nucleus and its scripts, wherever the nucleus
 * stands in the run; only node indices and source offsets shift.
 *
 * Macros the source defines (\newcommand and its kin, \newenvironment) make three cases:
 *   - a token substituted for a macro argument has the argument's own range, wherever
 *     the expansion puts it;
 *   - a literal token of a macro's body has the range of that text in the definition, the
 *     same for every use of the macro (not the range of the use);
 *   - a token generated by a built-in macro has an empty range (start == end), meaning
 *     unknown, placed after the last token with a known place.
 * A composite node (a command, a group, a run) has the range from its first token's start
 * to its last token's end only when its tokens appear in the source in that order. A node
 * that a macro built from reordered pieces has no single honest range: its range is
 * (PLD_TS_NONE, PLD_TS_NONE), unknown, and so is the source range of every item attributed
 * to it (its pieces keep their own ranges). The root always spans the whole source.
 */
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bumped on any change to this file's types or semantics. The value is taken at landing:
 * whichever branch lands second re-takes the next unused number here and in ffi.rs's
 * ABI_VERSION (a test holds them equal); nothing else names it.
 *   8: a text request's font may hold declarations (Fonts), and pld_typeset_add_font and
 *      pld_typeset_has_font give the library an author's own faces. Text takes what its face lacks
 *      from the Noto faces, in one order; a weight is 1 to 1000. The types are version 7's.
 *   7, since K3 2b: the entry point is pld_typeset_checked, which is
 *      given the caller's PLD_TS_ABI_VERSION and sizeof(PldTsRequest) and returns
 *      PLD_TS_ERR_VERSION before reading any request when either differs from the
 *      library's (pld_typeset is removed, so a stale caller fails to link);
 *      PldTsRequest gained environment, markers and marker_count, read only for the new
 *      kind PLD_TS_TEX; PldTsItem gained line (PLD_TS_NONE outside a PLD_TS_TEX
 *      request); text glyphs of a PLD_TS_TEX request are Computer Modern's own characters
 *      (an outline's font is the TFM font's PostScript name, its glyph the character
 *      code). Requests of kinds 1-3 give the same results as before.
 *   6, since K3.h: PldTsItem gained ink, the item's exact ink box (PldTsContent.ink is
 *      the union of the items' boxes). A shape's outline is in its own frame with its
 *      position in the item's transform (version 5 drew it in the content's frame with
 *      an identity transform), and equal shapes and assemblies share one outline entry,
 *      as equal glyphs did (Drawing). A shape's points are now rounded to float in its
 *      own frame, then placed: over the public corpus a rule's ink box, recomputed from
 *      its outline and float transform, moved by at most about 3.22e-6 em (a leaf's
 *      scale magnifies such a difference).
 *      Every other type is version 5's.
 *   5, since K3.f: the types are unchanged, and the library reports differently for some
 *      requests that set before (the typeset cache keys on the engine build, so no older
 *      result is read):
 *      - syntax trees: a nucleus with two scripts or a prime after a run (a+x_i^2,
 *        a+f'_0) is the run's atoms, then the nested attach nodes on the nucleus; a script
 *        after & or \\ has no base and is set in the new cell or row; node indices shift;
 *      - text runs in equations: each item carries its own characters' range and node
 *        (it carried the run's);
 *      - the pieces a command's definition draws with no token of its own (\pmod's and
 *        \pod's parentheses and mod, the braces of \set and \Set, \colorbox's
 *        background), \not's stroke, \boxed's frame and a symbol passed alone as an
 *        argument (\overset{A}{\le}) carry their command's range and node (they were
 *        unknown);
 *      - text: script characters and fractions set from their decompositions; the middle
 *        dot 0.278 em wide; a text argument opening a line with -, +, one or more =, or a
 *        number and a full stop is set as written (it was set as a list or a heading),
 *        and so are < (read as a label), ... (an ellipsis), -? (a soft hyphen) and a -
 *        before a digit (\text{-1}, \text{a:-1}: a minus sign where Typst's markup began
 *        a token there, a hyphen in \text{x-1}; now always the hyphen, as in TeX);
 *      - a glyph assembly (Drawing) is one item with no glyph id and the rule flag clear
 *        (it was one item per part, glyph ids set), and is built with no more extenders
 *        than its length needs, so its fill region is the same.
 *   5: PldTsLayoutNode gained flags, scale and baseline: PLD_TS_NODE_SCALE sets a leaf at
 *      its own size, and PLD_TS_NODE_BASELINE lets a sized box state its first baseline.
 *      A node whose flags are 0 means what a version-4 node meant, and a request that
 *      sets no flag returns what version 4 returned, byte for byte, with one exception:
 *      a container's PldTsLayoutBox.baseline is now the first baseline the layout
 *      computes for it (CSS's rule, stated at PldTsLayoutBox), where version 4 took
 *      that of its first child with one. The two differ when CSS's rule picks another
 *      item (a first item with no baseline, an absolutely positioned first child, the
 *      startmost line of a wrap-reverse row) or finds none. Every other version-4 type
 *      is unchanged.
 *   4: the text family is "Palladion Text", Latin Modern Roman 10 renamed with Computer
 *      Modern's kerns; "Latin Modern Roman" no longer names a family. Every version-3
 *      type is unchanged.
 *   3: added PLD_TS_ERR_GLYPH; the default text family is Latin Modern Roman (10 pt
 *      design, with its bold and italic) and text inside equations (\text and its kin)
 *      is set in it; PldTsContent.ink is exact (version 2 bounded control points, so its
 *      box could be larger than the ink). Every version-2 type is unchanged. */
#define PLD_TS_ABI_VERSION 8u

/* "No index": a root's parent, an unattributed item's node and source range. */
#define PLD_TS_NONE 0xFFFFFFFFu

/* Request kinds. */
#define PLD_TS_MATH 1u   /* source: a LaTeX math body, set in display style as Manim's MathTex */
#define PLD_TS_TEXT 2u   /* source: UTF-8 text */
#define PLD_TS_LAYOUT 3u /* nodes: a layout tree */
#define PLD_TS_TEX 4u    /* source, environment, markers: a Tex, set as a LaTeX paragraph
                            (below, PLD_TS_TEX) */

/* PldTsRequest.flags for PLD_TS_TEXT. */
#define PLD_TS_TEXT_ITALIC 1u

/* PldTsLayoutNode.flags. */
#define PLD_TS_NODE_SCALE 1u    /* a leaf set at its own size, `scale` */
#define PLD_TS_NODE_BASELINE 2u /* a sized box that states its first baseline, `baseline` */

/* PldTsItem.flags. */
#define PLD_TS_ITEM_RULE 1u /* a shape the layout draws itself, from no face: fraction
                               bars, radical vincula, over- and underlines, the strokes
                               of \not and \cancel, frames, backgrounds (\colorbox);
                               clear on a glyph and on a glyph assembly */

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
#define PLD_TS_ERR_GLYPH 6    /* a character no linked font has a glyph for (the text face
                                 covers Latin scripts only); the message names each one */
#define PLD_TS_ERR_VERSION 7  /* pld_typeset_checked only: the caller's ABI version or
                                 sizeof(PldTsRequest) is not the library's; nothing was read.
                                 The caller names both versions: its PLD_TS_ABI_VERSION and
                                 pld_typeset_abi_version() */

/* A UTF-8 string, not NUL-terminated. {NULL, 0} is the empty string. */
typedef struct PldTsStr {
  const char* ptr;
  size_t len;
} PldTsStr;

typedef struct PldTsLayoutNode PldTsLayoutNode;

typedef struct PldTsRequest {
  uint32_t kind;       /* PLD_TS_MATH, PLD_TS_TEXT, PLD_TS_LAYOUT or PLD_TS_TEX */
  uint32_t flags;      /* PLD_TS_TEXT_ITALIC (text) */
  PldTsStr source;     /* math, text, or a Tex's string */
  PldTsStr font;       /* text: a linked family, or declarations (Fonts); empty is the library's
                          default text family */
  uint32_t weight;     /* text: CSS weight 1-1000; 0 is 400 */
  float wrap_width;    /* text: wrap width in em; 0 sets the text on one line; negative or
                          non-finite is PLD_TS_ERR_INVALID. A line fits a wrap width it
                          exceeds by at most 1e-4 of the text's em, or 2e-7 of the width
                          where that is more, so a text set again at a width it reported
                          keeps its lines. */
  const PldTsLayoutNode* nodes; /* layout: the tree, node 0 first */
  size_t node_count;
  PldTsStr environment;    /* tex: the environment as Manim writes it (PLD_TS_TEX) */
  const uint32_t* markers; /* tex: sorted byte offsets in source of Manim's group markers */
  size_t marker_count;     /* NULL markers with a zero count is no marker */
} PldTsRequest;

/* PLD_TS_TEX: a Tex (Manim's Tex, Title, BulletedList), set as LaTeX sets the file Manim
 * writes: the source a paragraph of TeX's text mode in its environment, under the pinned
 * template (standalone's preview, article at 10pt).
 *
 * environment, and how the paragraph is set (parameters measured against LaTeX: \hsize
 * 345pt; \tolerance 9999, \pretolerance 100, \emergencystretch 30pt, \baselineskip 12pt,
 * \lineskip 1pt, \parindent 0pt, as in standalone's preview box):
 *   "center"          \leftskip and \rightskip 0pt plus 1fil, \parfillskip 0pt
 *   ""                Manim's tex_environment=None: justified, \parfillskip 0pt plus 1fil,
 *                     and the last line set again at its natural width (standalone's
 *                     preview takes it back out of the paragraph the document ends in)
 *   "flushleft"       \rightskip and \parfillskip 0pt plus 1fil
 *   "flushright"      \leftskip 0pt plus 1fil, \parfillskip 0pt
 *   "minipage}{w"     a minipage w wide ("minipage}[t]{w", [c], [b] for its position)
 * Any other environment is PLD_TS_ERR_INVALID, naming it.
 *
 * Inside the paragraph: each $...$ is its own math list in text style (a lone relation
 * takes no space); \\ breaks as the environment makes it (a new paragraph in center,
 * flushleft and flushright, a line break otherwise), and so does a blank line (\par).
 * Lines break by TeX's algorithm; hyphenation is not done.
 *
 * Text is set from the TFM files of the Computer Modern fonts LaTeX's OT1 encoding loads
 * (cmr, cmbx, cmti, cmbxti, cmsl, cmbxsl, cmcsc, cmtt at the class's sizes): each
 * character where the DVI places it, ligatures and kerns from the font's program, spaces
 * from the font's parameters and TeX's space factor. Each such glyph is drawn with its
 * character's own Type 1 outline, the path dvisvgm writes: its outline's font is the
 * font's PostScript name ("CMR10", "CMBX12"), its glyph the character's code, and its
 * transform scales the outline (in the font's design size) to the size the font is set
 * at. Mathematics keeps the math layout of PLD_TS_MATH in text style.
 *
 * markers: Manim's group markers (a \special at each part's and each isolated
 * substring's boundary). A marker ends a control word (`\quad` then a marker then
 * `cofactors` is \quad and the word), and no ligature or kern crosses one (`fi` set as
 * f, marker, i is two glyphs). A marker that is not a character boundary of source, or
 * markers out of order, is PLD_TS_ERR_INVALID.
 *
 * The result's content:
 *   - items in display order: line by line from the top, each line left to right, a
 *     formula's items in the math layout's order; each item's line is its line's index;
 *   - the syntax tree: node 0 is the paragraph ("TexParagraph", the whole source); below
 *     it each run of text between formulas ("TextRun") and each formula ("Formula", its
 *     $...$), whose one child is the root of the math tree PLD_TS_MATH reports for its
 *     body, with its nodes' ranges in this source; below a run, its words ("Word", the
 *     glyphs between two spaces, glue or breaks) and the text commands and environments
 *     ("ItemCmd", "ItemEnv") that nest among them (one that would cross a run or a word
 *     is left out of the tree). A text glyph's node is the innermost node holding its
 *     source range: one character, the characters a ligature covers, or the command that
 *     set it (\%, an accent's mark);
 *   - the box. A natural paragraph (every environment but minipage) is the union of its
 *     lines' material, set where the lines' glue puts it: each line from its first box or
 *     kern to its last (TFM boxes; an italic correction at a line's end is in, an accent
 *     over the next letter adds nothing), the union from the leftmost line's start to the
 *     rightmost line's end, the first line's height above the first
 *     baseline and the depth down to the last line's depth (the environment's \leftskip,
 *     \rightskip and \parfillskip and the shortfall they take are outside it, glue between
 *     boxes inside it). Its origin is the union's left end on the first baseline: every
 *     item and ink box is moved by the same amount. A minipage is TeX's box: w wide, its
 *     origin its left end on its reference line (a [c] box is centred on the math axis).
 */

/* A layout node. Node 0 is the root (parent PLD_TS_NONE); every other node names an
 * earlier node as its parent; siblings are ordered as they appear. A leaf has no
 * children and points to a PLD_TS_MATH or PLD_TS_TEXT request; a text leaf wraps at
 * its solved width (its own wrap_width is not read). A line fits a wrap width it exceeds
 * by at most 1e-4 of the text's em, or 2e-7 of the width where that is more, so a text set
 * again at a width it reported keeps its lines.
 *
 * style holds CSS declarations, `display: grid; gap: 1.6em 0.8em`. Lengths are in em
 * (or %, auto, fr where CSS allows them); px and pt are refused. Properties:
 * display (flex, grid, block, none), position, inset, top, right, bottom, left, width,
 * height, min-width, min-height, max-width, max-height, aspect-ratio, margin, padding,
 * gap, row-gap, column-gap, flex-direction, flex-wrap, flex-grow, flex-shrink,
 * flex-basis, align-items, align-self, align-content, justify-content, justify-items,
 * justify-self, grid-template-columns, grid-template-rows, grid-template-areas,
 * grid-auto-flow, grid-auto-rows, grid-auto-columns, grid-row, grid-column, grid-area.
 * An unknown property or a malformed value makes the request PLD_TS_ERR_INVALID.
 * The tree is laid out by taffy 0.16.1, vendored with two fixes (vendor/taffy/PATCHES.md),
 * through the library's copy of taffy's tree dispatch (src/boxtree.rs), which moves with
 * that pin. A childless node that is neither a leaf nor a sized box stating its baseline
 * is laid out by its display's own algorithm, as CSS says, where taffy's dispatch
 * measured it as a leaf.
 *
 * flags is 0 for a version-4 node; scale and baseline are read only under their flag,
 * and a bit not defined here makes the request PLD_TS_ERR_INVALID.
 *
 * PLD_TS_NODE_SCALE, on a leaf: the leaf is set with an em of `scale` tree em.
 *   - Everything set in em or font units scales with it: the glyphs, rule thicknesses,
 *     math constants, kerns and leading. It is the base setting magnified, as Manim
 *     scales a MathTex, not LaTeX's other design sizes.
 *   - Its content (width, height, depth, ink, item transforms) and its box's baseline
 *     are in tree em. They are exactly the content the same request returns set alone,
 *     at the wrap width the leaf was given, with every length multiplied by scale in
 *     float (one rounding each).
 *   - A text leaf wraps at its solved content-box width divided by scale, which is that
 *     width in its own em. The equality with a standalone request holds when that width
 *     is positive and finite. At the two ends: a solved width of 0, or a positive one
 *     that rounds to 0 in the leaf's em, wraps as a version-4 leaf at width 0 does (at
 *     every break opportunity); one that overflows to infinity in the leaf's em sets the
 *     leaf unwrapped.
 *   - The node's style (padding, margin, width and the rest) stays in tree em.
 *   - Scale changes no identity at the same effective wrap width: items keep their
 *     outlines, order, source ranges and syntax nodes. A text leaf whose effective width
 *     changes may break differently, as the same request alone would at that width.
 *   - A scale outside 1/65536 to 65536 (2^-16 to 2^16; zero, negative and not finite
 *     included), or the flag on a node without a leaf, is PLD_TS_ERR_INVALID. The range
 *     bounds the factor a scale applies to a size, not the sums of sizes that are
 *     already large.
 *
 * PLD_TS_NODE_BASELINE, on a sized box (no leaf and no children): its first baseline is
 *   `baseline` tree em below the top of its border box, the reference
 *   PldTsLayoutBox.baseline uses.
 *   - Any finite value is accepted: a negative one lies above the box, one past its
 *     height below it.
 *   - Flex and grid baseline alignment (align-items, align-self: baseline) use it as
 *     they use a leaf's; its box reports it; a container reports it when CSS's rule
 *     (PldTsLayoutBox) picks this box.
 *   - A non-finite value, or the flag on a leaf or on a node with children, is
 *     PLD_TS_ERR_INVALID.
 *   - Without the flag a sized box has no baseline and its box's is NaN, as in version
 *     4. Baseline alignment then places it by the bottom edge of its border box, as CSS
 *     synthesizes one; this too is version 4's behaviour. */
struct PldTsLayoutNode {
  uint32_t parent;
  PldTsStr style;
  const PldTsRequest* leaf; /* NULL for a container */
  uint32_t flags;           /* PLD_TS_NODE_SCALE, PLD_TS_NODE_BASELINE */
  float scale;              /* PLD_TS_NODE_SCALE: the leaf's em, in tree em */
  float baseline;           /* PLD_TS_NODE_BASELINE: tree em below the border box's top */
};

typedef struct PldTsItem {
  uint32_t outline;       /* index into PldTsResults.outlines */
  uint32_t flags;         /* PLD_TS_ITEM_RULE */
  float transform[6];     /* a b c d e f: x' = a x + c y + e, y' = b x + d y + f;
                             outline (em, y up) -> content (em, y up) */
  uint32_t rgba;          /* sRGB-encoded RGBA8, 0xRRGGBBAA */
  uint32_t node;          /* math: index into PldTsContent.syntax, or PLD_TS_NONE */
  uint32_t source_start;  /* byte range in the request's source; PLD_TS_NONE (both) when
                             no range is available (text items carry a range with no node) */
  uint32_t source_end;
  float ink[4];           /* x0, y0, x1, y1 of this item's ink in the content's frame (em,
                             y up from the first baseline), exact: the extrema of its
                             outline under the unrounded placement, rounded once (the
                             float transform above may place the outline slightly
                             differently), the values PldTsContent.ink is the union of;
                             in a leaf set with PLD_TS_NODE_SCALE, the leaf's box times
                             the scale, in float; NaN, all four, for an item that draws
                             nothing */
  uint32_t line;          /* PLD_TS_TEX: the item's line, from 0 at the top; PLD_TS_NONE in
                             every other request */
} PldTsItem;

/* A node of a math request's LaTeX syntax tree, in pre-order (parents first). kind is
 * the parser's name for it: "Char", "ItemCmd", "ItemAttachComponent", "ItemLR", ... */
typedef struct PldTsSyntaxNode {
  uint32_t parent; /* PLD_TS_NONE for the root */
  uint32_t source_start; /* PLD_TS_NONE (both) when the range is unknown, see Provenance */
  uint32_t source_end;
  PldTsStr kind;
} PldTsSyntaxNode;

/* Typeset content: its box (width, height above and depth below the first baseline),
 * the exact bounds of its ink (x0, y0, x1, y1: the extrema of the drawn outlines, not
 * their control points; zeros when nothing is drawn), its items in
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
 * (content_left, top + baseline).
 *
 * baseline is the node's first baseline, below top. A leaf's is its content's first
 * baseline; a sized box's is the one it states (PLD_TS_NODE_BASELINE). A container's is
 * the first baseline taffy computes for the container's final layout, by CSS's rule:
 *   - a flex container reads its startmost line (the last under wrap-reverse); a row
 *     takes that line's first item aligned on baselines, else its first item; a column
 *     takes its first item (its last under column-reverse);
 *   - a grid reads its first row that holds an in-flow item, and takes that row's first
 *     item if it is aligned on baselines, else the row's first item that is, else its
 *     first item;
 *   - an item that a flex or grid container takes but that has no baseline gives the
 *     bottom of its border box;
 *   - a block takes the first baseline of its first in-flow child that has one, and
 *     synthesizes none;
 *   - absolutely positioned and hidden children take no part.
 * baseline is NaN for a hidden node, for a leaf-less childless node that states none,
 * and for a container whose layout computes none (a flex or grid container with no
 * in-flow child, or a block none of whose in-flow children has a baseline).
 * A flex or grid parent aligns an item by the item's first baseline in a preliminary
 * layout of it: flex at the item's final main size and its hypothetical cross size,
 * before a stretched cross size is applied; grid at min-content size, with no size
 * given. That can differ from the final baseline reported here when the item's first
 * baseline depends on its final width or height: an inner row that wraps (under grid),
 * or a container stretched, or sized by percentage, whose content is justified toward
 * its end. */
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
  uint32_t glyph;       /* glyph id, or PLD_TS_NONE for a shape or a glyph assembly */
  PldTsStr font;        /* the glyph's font (PostScript name); empty for a shape or a
                           glyph assembly */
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

/* Gives the library a TrueType or OpenType file by its SHA-256, 32 bytes, for the requests after it
 * to name its faces by (Fonts). The library copies the bytes and keeps them while the process lives;
 * a file it has is taken again for nothing. The caller has checked that the bytes have that digest.
 * PLD_TS_ERR_INVALID for bytes that are no font, with the reason in *why unless `why` is null; the
 * reason stays readable. Thread-safe. */
int32_t pld_typeset_add_font(const uint8_t* sha256, const uint8_t* bytes, size_t len, PldTsStr* why);

/* 1 when the library has been given the file with that SHA-256, else 0. Thread-safe. */
int32_t pld_typeset_has_font(const uint8_t* sha256);

/* Typesets `count` requests. `abi` and `request_size` are the caller's PLD_TS_ABI_VERSION
 * and sizeof(PldTsRequest) (pld_typeset_batch below passes them): when either is not the
 * library's, the call returns PLD_TS_ERR_VERSION before it reads any request. On
 * PLD_TS_OK, *out holds the arena (free it with pld_typeset_free); each request's own
 * status is in its result. Returns PLD_TS_ERR_INVALID when out is NULL or requests is NULL
 * with a non-zero count, and PLD_TS_ERR_INTERNAL if the batch itself failed; whenever out
 * is non-NULL and the call fails, *out is set to NULL. Thread-safe.
 *
 * The caller's obligations: every pointer is properly aligned for its type; the
 * requests, the strings and node arrays they point to are readable and unchanged for the
 * whole call (another thread must not write them); none of that memory overlaps `out`;
 * and the arena is freed exactly once, after every reader of it has finished. The arena
 * is read-only: writing through its pointers is undefined. */
int32_t pld_typeset_checked(uint32_t abi, size_t request_size, const PldTsRequest* requests, size_t count,
                            PldTsResults** out);

/* Which requests of a pld_typeset_checked call that has not returned a thread is setting now, the
 * longest running first: what a call that does not end is stuck on. `requests` is the pointer that
 * call was given. Writes up to `cap` indices and returns how many there are. Any thread may ask. */
size_t pld_typeset_running(const PldTsRequest* requests, uint32_t* indices, size_t cap);

/* Releases an arena from pld_typeset_checked. NULL is allowed. */
void pld_typeset_free(PldTsResults* results);

/* PLD_TS_ABI_VERSION of the linked library. A program that links the library checks it
 * against its header's at start, and refuses to run on a mismatch. */
uint32_t pld_typeset_abi_version(void);

/* pld_typeset_checked with this header's ABI version and request size. */
static inline int32_t pld_typeset_batch(const PldTsRequest* requests, size_t count, PldTsResults** out) {
  return pld_typeset_checked(PLD_TS_ABI_VERSION, sizeof(PldTsRequest), requests, count, out);
}

#ifdef __cplusplus
}
#endif
