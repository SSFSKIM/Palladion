//! Computer Modern's own outlines: the glyphs LaTeX sets for what the library draws, as
//! dvisvgm traces them from TeX Live's Type 1 fonts, so that a glyph's contours (their
//! order, starts, directions and points) are the ones Manim reads from its SVG.
//!
//! `fonts/cm-outlines.bin` (written by `fonts/make_cm_outlines.py` from `fonts/cm-glyphs.tsv`)
//! holds the outlines in font units (1000 to the em, integers, y up), each glyph of the
//! library's faces that LaTeX sets as a Computer Modern character with the character's
//! outline and its offset in the glyph's em, and the pieces of TeX's extensible delimiters.
//! The faces' metrics and ink still place every glyph, except that script and limit
//! placement (TeX's rules 18 and 13a) reads each character's TFM box (`tex_box`).
use std::collections::HashMap;
use std::sync::{Mutex, OnceLock};

use crate::outline::{CLOSE, CUBIC, LINE, MOVE, Path};

static TABLE: &[u8] = include_bytes!("../fonts/cm-outlines.bin");
const MAGIC: &[u8; 8] = b"PLDCM\x00\x01\x00";
/// The faces of the table's glyph entries, by index.
const FACES: [&str; 5] =
    ["PalladionMath-Regular", "PalladionText-Regular", "PalladionText-Bold", "PalladionText-Italic", "PalladionText-BoldItalic"];

/// A character's outline in font units, and its TFM height and depth (em).
pub(crate) struct Outline {
    verbs: Vec<u8>,
    points: Vec<i16>,
    pub height: f64,
    pub depth: f64,
}

/// TeX's recipe for an extensible delimiter: its top, middle, bottom and repeated piece.
pub(crate) struct Recipe {
    pub top: Option<usize>,
    pub mid: Option<usize>,
    pub bot: Option<usize>,
    pub rep: usize,
}

struct Table {
    outlines: Vec<Outline>,
    /// (face, glyph id) -> the characters drawn for the glyph: (outline, dx, dy in em)
    glyphs: HashMap<(u8, u16), Vec<(usize, f32, f32)>>,
    recipes: HashMap<char, Recipe>,
}

struct Reader<'a>(&'a [u8]);

impl Reader<'_> {
    fn take(&mut self, n: usize) -> &[u8] {
        let (a, b) = self.0.split_at(n);
        self.0 = b;
        a
    }
    fn u8(&mut self) -> u8 {
        self.take(1)[0]
    }
    fn u16(&mut self) -> u16 {
        u16::from_le_bytes(self.take(2).try_into().unwrap())
    }
    fn u32(&mut self) -> u32 {
        u32::from_le_bytes(self.take(4).try_into().unwrap())
    }
    fn f32(&mut self) -> f32 {
        f32::from_le_bytes(self.take(4).try_into().unwrap())
    }
}

fn table() -> &'static Table {
    static T: OnceLock<Table> = OnceLock::new();
    T.get_or_init(|| {
        let mut r = Reader(TABLE);
        assert_eq!(r.take(8), MAGIC, "cm-outlines.bin: not a table of this version");
        for _ in 0..r.u32() {
            let n = r.u8() as usize;
            r.take(n);
        }
        let outlines = (0..r.u32())
            .map(|_| {
                let (_font, _code) = (r.u8(), r.u8());
                let (nv, np) = (r.u16() as usize, r.u16() as usize);
                let (_width, height, depth) = (r.f32(), r.f32(), r.f32());
                let verbs = r.take(nv).to_vec();
                let points = (0..2 * np).map(|_| r.u16() as i16).collect();
                Outline { verbs, points, height: f64::from(height), depth: f64::from(depth) }
            })
            .collect();
        let glyphs = (0..r.u32())
            .map(|_| {
                let (face, gid) = (r.u8(), r.u16());
                let pieces = (0..r.u8()).map(|_| (r.u32() as usize, r.f32(), r.f32())).collect();
                ((face, gid), pieces)
            })
            .collect();
        let none = |v: u32| (v != u32::MAX).then_some(v as usize);
        let recipes = (0..r.u32())
            .map(|_| {
                let ch = char::from_u32(r.u32()).expect("a character");
                let (top, mid, bot, rep) = (none(r.u32()), none(r.u32()), none(r.u32()), r.u32() as usize);
                (ch, Recipe { top, mid, bot, rep })
            })
            .collect();
        assert!(r.0.is_empty(), "cm-outlines.bin: trailing bytes");
        Table { outlines, glyphs, recipes }
    })
}

#[cfg(test)]
impl Outline {
    /// Its number of contours.
    pub(crate) fn contours(&self) -> usize {
        self.verbs.iter().filter(|&&v| v == MOVE).count()
    }

    /// Its first point, in em.
    pub(crate) fn first_point(&self) -> (f64, f64) {
        (f64::from(self.points[0]) / 1000.0, f64::from(self.points[1]) / 1000.0)
    }
}

pub(crate) fn outline(i: usize) -> &'static Outline {
    &table().outlines[i]
}

/// TeX's recipe for the extensible delimiter `ch`, if it has one.
pub(crate) fn recipe(ch: char) -> Option<&'static Recipe> {
    table().recipes.get(&ch)
}

/// Append outline `o` to `out`: its em scaled by `scale`, then moved by (dx, dy).
pub(crate) fn append(out: &mut Path, o: &Outline, scale: f64, dx: f64, dy: f64) {
    out.verbs.extend_from_slice(&o.verbs);
    for p in o.points.chunks_exact(2) {
        out.points.push((f64::from(p[0]) / 1000.0 * scale + dx) as f32);
        out.points.push((f64::from(p[1]) / 1000.0 * scale + dy) as f32);
    }
    debug_assert!(o.verbs.iter().all(|v| [MOVE, LINE, CUBIC, CLOSE].contains(v)));
}

/// The Computer Modern outline the glyph `gid` of `face` is drawn with, in the glyph's em;
/// None for a glyph LaTeX sets no Computer Modern character for.
pub(crate) fn glyph(face: &str, gid: u16) -> Option<Path> {
    let f = FACES.iter().position(|n| *n == face)? as u8;
    let pieces = table().glyphs.get(&(f, gid))?;
    let mut out = Path::default();
    for &(i, dx, dy) in pieces {
        append(&mut out, outline(i), 1.0, f64::from(dx), f64::from(dy));
    }
    Some(out.finish())
}

/// TeX's box for the glyph `gid` of `font`, its TFM (height, depth) in the glyph's em:
/// over the Computer Modern characters it is drawn with, at their offsets. None for a
/// glyph LaTeX sets no Computer Modern character for. Rule 18's script placement reads it
/// (`typst_layout::TEX_GLYPH_BOX`), as TeX reads boxes where the faces hold ink.
pub(crate) fn tex_box(font: &typst::text::Font, gid: u16) -> Option<(f64, f64)> {
    static FACE: OnceLock<Mutex<HashMap<(usize, u32), Option<u8>>>> = OnceLock::new();
    let key = (font.data().as_ptr() as usize, font.index());
    let mut faces = FACE.get_or_init(Default::default).lock().unwrap_or_else(|e| e.into_inner());
    let face = *faces.entry(key).or_insert_with(|| {
        let name = font.post_script_name().unwrap_or_else(|| font.info().family.clone());
        FACES.iter().position(|n| *n == name).map(|f| f as u8)
    });
    drop(faces);
    let face = face?;
    let Some(pieces) = table().glyphs.get(&(face, gid)) else { return large_operator_box(font, face, gid) };
    pieces.iter().fold(None, |acc, &(i, _, dy)| {
        let o = outline(i);
        let (h, d) = (o.height + f64::from(dy), o.depth - f64::from(dy));
        Some(acc.map_or((h, d), |(h0, d0): (f64, f64)| (h0.max(h), d0.max(d))))
    })
}

/// cmex10's large operators that the faces draw with their own outline (the table pairs
/// none of them), by the face glyph's name: \sum, \prod, \coprod, \bigcup, \bigcap,
/// \bigoplus, \bigotimes, \bigodot, \bigvee, \bigwedge, \bigsqcup, \biguplus,
/// \oint. Each one's TFM height plus depth, text size and display size (the `.v1`
/// variant), from `tftopl cmex10`.
const LARGE_OPERATORS: [&str; 13] = [
    "summation", "product", "uni2210", "uni22C3", "uni22C2", "uni2A01", "uni2A02", "uni2A00", "uni22C1",
    "uni22C0", "uni2A06", "uni2A04", "contourintegral",
];

/// TeX's box for a large operator of `LARGE_OPERATORS`: TeX centres the box on the axis
/// where the layout centres the glyph's ink, so the box is the TFM height plus depth about
/// the ink's centre.
fn large_operator_box(font: &typst::text::Font, face: u8, gid: u16) -> Option<(f64, f64)> {
    if face != 0 {
        return None;
    }
    let ttf = ttf_parser::Face::parse(font.data(), font.index()).ok()?;
    let id = ttf_parser::GlyphId(gid);
    let name = ttf.glyph_name(id)?;
    // `.v1` is the display size (cmex10's larger character); `.st` and `.sts` the script
    // sizes, drawn at 7 and 5 pt, whose cmex7 characters have the text size's proportions
    let (base, display) = match name.strip_suffix(".v1") {
        Some(b) => (b, true),
        None => (name.strip_suffix(".sts").or_else(|| name.strip_suffix(".st")).unwrap_or(name), false),
    };
    let i = LARGE_OPERATORS.iter().position(|n| *n == base)?;
    let total = match (i == LARGE_OPERATORS.len() - 1, display) {
        (false, false) => 1.000013,
        (false, true) => 1.600013,
        (true, false) => 1.111122,
        (true, true) => 2.222246,
    };
    let bbox = ttf.glyph_bounding_box(id)?;
    let upem = f64::from(ttf.units_per_em());
    let centre = (f64::from(bbox.y_max) + f64::from(bbox.y_min)) / 2.0 / upem;
    Some((centre + total / 2.0, total / 2.0 - centre))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_table_reads_whole() {
        let t = table();
        assert!(t.outlines.len() > 2000 && t.glyphs.len() > 2000, "{} {}", t.outlines.len(), t.glyphs.len());
        for c in ['(', ')', '[', ']', '{', '}', '|', '‖'] {
            assert!(recipe(c).is_some(), "{c}");
        }
    }

    /// Every radical sign the table draws fills its glyph's size and meets the rule, which
    /// the layout starts at the glyph's advance: the face glyph's top and bottom, and ink
    /// reaching the advance. The face's 1.4 em variant, a size TeX does not have, keeps the
    /// face's outline.
    #[test]
    fn a_radical_sign_fills_its_size_and_meets_its_rule() {
        let face = ttf_parser::Face::parse(crate::world::FACES[0].bytes, 0).unwrap();
        let upem = f64::from(face.units_per_em());
        let mut drawn = Vec::new();
        for id in 0..face.number_of_glyphs() {
            let g = ttf_parser::GlyphId(id);
            let Some(name) = face.glyph_name(g) else { continue };
            if name != "radical" && !name.starts_with("radical.v") && !name.starts_with("radical.s") {
                continue;
            }
            let Some(p) = glyph("PalladionMath-Regular", id) else {
                assert_eq!(name, "radical.v2", "only the 1.4 em sign keeps the face's outline");
                continue;
            };
            let b = face.glyph_bounding_box(g).unwrap();
            let advance = f64::from(face.glyph_hor_advance(g).unwrap()) / upem;
            let [_, y0, x1, y1] = p.bounds_through([1.0, 0.0, 0.0, 1.0, 0.0, 0.0]).unwrap();
            assert!((y1 - f64::from(b.y_max) / upem).abs() < 5e-3, "{name}: top {y1}");
            assert!((y0 - f64::from(b.y_min) / upem).abs() < 0.02, "{name}: bottom {y0}");
            assert!(x1 >= advance - 5e-3, "{name}: ends at {x1}, the rule starts at {advance}");
            drawn.push(name);
        }
        drawn.sort_unstable();
        assert_eq!(drawn, ["radical", "radical.st", "radical.sts", "radical.v1", "radical.v3", "radical.v4", "radical.v5"]);
    }

    /// The math face's 9 is cmr10's: FreeType's (and dvisvgm 3.6's) decomposition of
    /// cmr10.pfb's '071 has two contours, 20 segments, and starts at (367, 318) units.
    #[test]
    fn a_digit_is_cmr10s_own() {
        let face = ttf_parser::Face::parse(crate::world::FACES[0].bytes, 0).unwrap();
        let gid = face.glyph_index('9').expect("a 9").0;
        let p = glyph("PalladionMath-Regular", gid).expect("cmr10's 9");
        let count = |v| p.verbs.iter().filter(|&&x| x == v).count();
        assert_eq!((count(MOVE), count(CLOSE), count(LINE) + count(CUBIC)), (2, 2, 20));
        assert_eq!((p.points[0], p.points[1]), (0.367, 0.318));
    }
}
