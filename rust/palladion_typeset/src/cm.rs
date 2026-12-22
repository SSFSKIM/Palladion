//! Computer Modern's own outlines: the glyphs LaTeX sets for what the library draws, as
//! dvisvgm traces them from TeX Live's Type 1 fonts, so that a glyph's contours (their
//! order, starts, directions and points) are the ones Manim reads from its SVG.
//!
//! `fonts/cm-outlines.bin` (written by `fonts/make_cm_outlines.py` from `fonts/cm-glyphs.tsv`)
//! holds the outlines in font units (1000 to the em, integers, y up), each glyph of the
//! library's faces that LaTeX sets as a Computer Modern character with the character's
//! outline and its offset in the glyph's em, and the pieces of TeX's extensible delimiters.
//! The faces' metrics and ink still place every glyph, except that script and limit
//! placement (TeX's rules 18 and 13a) reads each character's TFM box (`tex_box`), and
//! adjacent characters of one font join by its TFM's rule 14 (`tex_pair`), and overlines,
//! underlines, radicals and accents (rules 9 to 12) read the character itself (`tex_char`).
use std::collections::HashMap;
use std::sync::{Mutex, OnceLock};

use crate::outline::{CLOSE, CUBIC, LINE, MOVE, Path};

static TABLE: &[u8] = include_bytes!("../fonts/cm-outlines.bin");
const MAGIC: &[u8; 8] = b"PLDCM\x00\x01\x00";
/// The faces of the table's glyph entries, by index.
const FACES: [&str; 5] =
    ["PalladionMath-Regular", "PalladionText-Regular", "PalladionText-Bold", "PalladionText-Italic", "PalladionText-BoldItalic"];

/// A character's outline in font units, and its TFM width, height and depth (em).
pub(crate) struct Outline {
    verbs: Vec<u8>,
    points: Vec<i16>,
    pub width: f64,
    pub height: f64,
    pub depth: f64,
    /// The character: its font (an index of the table's font names) and position.
    character: (u8, u8),
}

/// TeX's recipe for an extensible delimiter: its top, middle, bottom and repeated piece.
pub(crate) struct Recipe {
    pub top: Option<usize>,
    pub mid: Option<usize>,
    pub bot: Option<usize>,
    pub rep: usize,
}

struct Table {
    fonts: Vec<String>,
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
        let fonts = (0..r.u32())
            .map(|_| {
                let n = r.u8() as usize;
                String::from_utf8(r.take(n).to_vec()).expect("a font name")
            })
            .collect();
        let outlines = (0..r.u32())
            .map(|_| {
                let character = (r.u8(), r.u8());
                let (nv, np) = (r.u16() as usize, r.u16() as usize);
                let (width, height, depth) = (r.f32(), r.f32(), r.f32());
                let verbs = r.take(nv).to_vec();
                let points = (0..2 * np).map(|_| r.u16() as i16).collect();
                Outline { verbs, points, width: f64::from(width), height: f64::from(height), depth: f64::from(depth), character }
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
        Table { fonts, outlines, glyphs, recipes }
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
    let face = face_of(font)?;
    let Some(pieces) = table().glyphs.get(&(face, gid)) else { return large_operator_box(font, face, gid) };
    pieces.iter().fold(None, |acc, &(i, _, dy)| {
        let o = outline(i);
        let (h, d) = (o.height + f64::from(dy), o.depth - f64::from(dy));
        Some(acc.map_or((h, d), |(h0, d0): (f64, f64)| (h0.max(h), d0.max(d))))
    })
}

/// The index in `FACES` of a font, None for a font the table does not cover.
fn face_of(font: &typst::text::Font) -> Option<u8> {
    static FACE: OnceLock<Mutex<HashMap<(usize, u32), Option<u8>>>> = OnceLock::new();
    let key = (font.data().as_ptr() as usize, font.index());
    let mut faces = FACE.get_or_init(Default::default).lock().unwrap_or_else(|e| e.into_inner());
    *faces.entry(key).or_insert_with(|| {
        let name = font.post_script_name().unwrap_or_else(|| font.info().family.clone());
        FACES.iter().position(|n| *n == name).map(|f| f as u8)
    })
}

/// The Computer Modern character the glyph `gid` of `font` is drawn as, as TeX sets it
/// (`typst_layout::TEX_GLYPH_CHAR`): its TFM width, italic correction, height and depth,
/// its reference point in the glyph, its skew, its kern with the skew character LaTeX
/// gives its font (`'177` for cmmi and cmmib, `'060` for cmsy and cmbsy; tex.web §741),
/// and its font's x-height (`\fontdimen5`, None for a font whose TFM the library lacks),
/// in the glyph's em. None for a glyph drawn with the face's outline or with several
/// characters. Rules 9 to 12 (overlines, underlines, radicals, accents) read it.
pub(crate) fn tex_char(font: &typst::text::Font, gid: u16) -> Option<typst_layout::TexChar> {
    let face = face_of(font)?;
    let [(i, dx, dy)] = table().glyphs.get(&(face, gid))?.as_slice() else { return None };
    let o = outline(*i);
    let (f, code) = o.character;
    let name = table().fonts[usize::from(f)].as_str();
    let tfm = crate::tfm::font(name).map(|t| crate::tfm::Sized::new(t, t.design()));
    let em = |sp: i64| sp as f64 / tfm.map_or(1.0, |t| t.size as f64);
    let skew_char = if name.starts_with("cmmi") {
        Some(0o177)
    } else if name.starts_with("cmsy") || name.starts_with("cmbsy") {
        Some(0o060)
    } else {
        None
    };
    let skew = tfm.zip(skew_char).and_then(|(t, s)| t.kern(code, s)).map_or(0.0, em);
    Some(typst_layout::TexChar {
        width: tfm.map_or(o.width, |t| em(t.width(code))),
        italic: tfm.map_or(0.0, |t| em(t.italic(code))),
        height: tfm.map_or(o.height, |t| em(t.height(code))),
        depth: tfm.map_or(o.depth, |t| em(t.depth(code))),
        dx: f64::from(*dx),
        dy: f64::from(*dy),
        skew,
        x_height: tfm.map(|t| em(t.param(5))),
    })
}

/// The Computer Modern character (TFM font name, position) a glyph is drawn as, when it is
/// drawn as one character at its own origin.
fn character(font: &typst::text::Font, gid: u16) -> Option<(&'static str, u8)> {
    let t = table();
    match t.glyphs.get(&(face_of(font)?, gid))?.as_slice() {
        &[(i, dx, _)] if dx == 0.0 => {
            let (f, code) = t.outlines[i].character;
            Some((t.fonts[usize::from(f)].as_str(), code))
        }
        _ => None,
    }
}

/// TeX's rule 14 between the glyph `lg` of `lf` and the glyph `rg` of `rf` in a math list
/// (`typst_layout::TEX_LIG_KERN`): when both are drawn as characters of one TFM font that
/// `tfm` holds, whether the left one loses its italic correction and the kern between
/// them (`tfm::Font::math_pair`). The math alphabets' fonts and the roman font are held
/// (cmr, cmbx, cmti, cmtt, cmss and cmmib at their math sizes); the math italic and the
/// symbol fonts are not, so their characters keep the face's advances.
pub(crate) fn tex_pair(
    lf: &typst::text::Font,
    lg: u16,
    rf: &typst::text::Font,
    rg: u16,
) -> Option<typst_layout::TexPair> {
    let (lname, lcode) = character(lf, lg)?;
    let (rname, rcode) = character(rf, rg)?;
    if lname != rname {
        return None;
    }
    // cmmi, cmsy, cmbsy, cmex and msbm are bundled for rule 12 (`tex_char`), not for this
    if ["cmsy", "cmbsy", "cmex", "msbm"].iter().any(|f| lname.starts_with(f))
        || lname.starts_with("cmmi") && !lname.starts_with("cmmib")
    {
        return None;
    }
    let font = crate::tfm::font(lname)?;
    let (drop_italic, kern) = font.math_pair(lcode, rcode);
    Some(typst_layout::TexPair { drop_italic, kern })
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

    /// The Computer Modern characters (TFM font, position) the glyphs of a math body are
    /// drawn with, in item order.
    fn characters(tex: &str) -> Vec<(String, u8)> {
        let b = crate::typeset_batch(&[crate::Request::Math(tex)]);
        let Ok(crate::Output::Content(c)) = &b.results[0] else { panic!("{tex}: {:?}", b.results[0]) };
        let t = table();
        let mut out = Vec::new();
        for item in &c.items {
            let o = &b.outlines[item.outline as usize];
            let (Some(face), Some(gid)) = (o.font.as_deref(), o.glyph) else { continue };
            let f = FACES.iter().position(|n| *n == face).unwrap() as u8;
            for &(i, _, _) in t.glyphs.get(&(f, gid)).into_iter().flatten() {
                let (font, code) = t.outlines[i].character;
                out.push((t.fonts[font as usize].clone(), code));
            }
        }
        out
    }

    /// Each command LaTeX sets as a character of its own draws that character, where the
    /// library once drew another command's glyph for it and so the other's design (#467): a
    /// negation without its slash, \varnothing as \emptyset, \biggl/ as \Biggl/. The
    /// characters are LaTeX's for the command, as `dvitype` lists them under Manim's preamble.
    #[test]
    fn each_command_draws_its_own_character() {
        let cases: &[(&str, &str, u8)] = &[
            (r"\leqq", "msam10", 0o065),
            (r"\nleqq", "msbm10", 0o024),
            (r"\geqq", "msam10", 0o075),
            (r"\ngeqq", "msbm10", 0o025),
            (r"\leqslant", "msam10", 0o066),
            (r"\nleqslant", "msbm10", 0o012),
            (r"\ngeq", "msbm10", 0o003),
            (r"\ngeqslant", "msbm10", 0o013),
            (r"\subseteqq", "msam10", 0o152),
            (r"\nsubseteqq", "msbm10", 0o042),
            (r"\supseteqq", "msam10", 0o153),
            (r"\nsupseteqq", "msbm10", 0o043),
            (r"\hat{a}", "cmr10", 0o136),
            (r"\hat{}", "cmr10", 0o136),
            (r"\widehat{}", "cmex10", 0o142),
            (r"\widehat{a}", "cmex10", 0o142),
            (r"\widehat{ab}", "cmex10", 0o142),
            // two digits are 1.000004 em, just over '143's 1.000003
            (r"\widehat{12}", "cmex10", 0o143),
            (r"\widehat{abc}", "cmex10", 0o143),
            (r"\widehat{abcd}", "cmex10", 0o144),
            (r"\widehat{x+y}", "msbm10", 0o133),
            (r"\widehat{abcde}", "msbm10", 0o134),
            (r"\tilde{a}", "cmr10", 0o176),
            (r"\widetilde{a}", "cmex10", 0o145),
            (r"\widetilde{ab}", "cmex10", 0o145),
            (r"\widetilde{12}", "cmex10", 0o146),
            (r"\widetilde{abc}", "cmex10", 0o146),
            (r"\widetilde{abcd}", "cmex10", 0o147),
            (r"\widetilde{x+y}", "msbm10", 0o135),
            (r"\widetilde{abcde}", "msbm10", 0o136),
            (r"\preceq", "cmsy10", 0o026),
            (r"\preccurlyeq", "msam10", 0o064),
            (r"\succeq", "cmsy10", 0o027),
            (r"\succcurlyeq", "msam10", 0o074),
            (r"\diamondsuit", "cmsy10", 0o175),
            (r"\Diamond", "msam10", 0o006),
            (r"\lozenge", "msam10", 0o006),
            (r"\Box", "msam10", 0o003),
            (r"\smile", "cmmi10", 0o136),
            (r"\smallsmile", "msam10", 0o140),
            (r"\emptyset", "cmsy10", 0o073),
            (r"\varnothing", "msbm10", 0o077),
            (r"\propto", "cmsy10", 0o057),
            (r"\varpropto", "msam10", 0o137),
            (r"\sim", "cmsy10", 0o030),
            (r"\thicksim", "msbm10", 0o163),
            (r"\approx", "cmsy10", 0o031),
            (r"\thickapprox", "msbm10", 0o164),
            (r"\hbar", "msbm10", 0o176),
            (r"\hslash", "msbm10", 0o175),
            (r"\subsetneq", "msbm10", 0o050),
            (r"\varsubsetneq", "msbm10", 0o040),
            (r"\supsetneq", "msbm10", 0o051),
            (r"\varsupsetneq", "msbm10", 0o041),
            (r"\subsetneqq", "msbm10", 0o044),
            (r"\varsubsetneqq", "msbm10", 0o046),
            (r"\supsetneqq", "msbm10", 0o045),
            (r"\varsupsetneqq", "msbm10", 0o047),
            (r"\bigl/", "cmex10", 0o016),
            (r"\Bigl/", "cmex10", 0o056),
            (r"\biggl/", "cmex10", 0o036),
            (r"\Biggl/", "cmex10", 0o054),
            (r"\bigl\backslash", "cmex10", 0o017),
            (r"\Bigl\backslash", "cmex10", 0o057),
            (r"\biggl\backslash", "cmex10", 0o037),
            (r"\Biggl\backslash", "cmex10", 0o055),
        ];
        // the accented base's letters (cmmi10), digits and plus sign (cmr10)
        let base = |f: &str, c: u8| {
            (f == "cmmi10" && c.is_ascii_lowercase()) || (f == "cmr10" && (c.is_ascii_digit() || c == b'+'))
        };
        let mut bad = Vec::new();
        for &(tex, font, code) in cases {
            let got: Vec<_> = characters(tex).into_iter().filter(|(f, c)| !base(f, *c)).collect();
            if got != [(font.to_string(), code)] {
                bad.push(format!("{tex}: {got:?}, LaTeX {font} '{code:03o}"));
            }
        }
        assert!(bad.is_empty(), "{}", bad.join("\n"));
    }

    /// The six AMS symbols of Palladion Math's change 12 draw their font's character at
    /// each size, msam10 or msbm10 in display, the 7 pt design in a script and the 5 pt one
    /// in a second-level script: \therefore and \because once kept the face's outline,
    /// msam10's being too wide for their 0.516 em advance. The characters are the DVI's
    /// under Manim's preamble.
    #[test]
    fn the_change_12_symbols_draw_their_fonts_character_at_each_size() {
        let mut bad = Vec::new();
        for (cmd, font, code) in [
            (r"\angle", "msam", 0o134),
            (r"\rightleftharpoons", "msam", 0o012),
            (r"\therefore", "msam", 0o051),
            (r"\because", "msam", 0o052),
            (r"\nmid", "msbm", 0o055),
            (r"\hbar", "msbm", 0o176),
        ] {
            for (tex, size) in [(cmd.to_string(), 10), (format!("{{}}_{{{cmd}}}"), 7), (format!("{{}}_{{{{}}_{{{cmd}}}}}"), 5)] {
                let got = characters(&tex);
                if got != [(format!("{font}{size}"), code)] {
                    bad.push(format!("{tex}: {got:?}, LaTeX {font}{size} '{code:03o}"));
                }
            }
        }
        assert!(bad.is_empty(), "{}", bad.join("\n"));
    }

    /// A negation draws LaTeX's characters in LaTeX's order (#467): `\not` is cmsy's
    /// negation slash at each size, set before what follows; `\neq` and `\ne` are `\not=`;
    /// `\notin` is cmmi's slash, then cmsy's \in. The characters and their order are the
    /// DVI's under Manim's preamble.
    #[test]
    fn a_negation_draws_latexs_characters_in_latexs_order() {
        let neq: &[(&str, u8)] = &[("cmsy10", 0o066), ("cmr10", 0o075)];
        let cases: &[(&str, &[(&str, u8)])] = &[
            (r"\not", &[("cmsy10", 0o066)]),
            (r"{}_{\not}", &[("cmsy7", 0o066)]),
            (r"{}_{{}_{\not}}", &[("cmsy5", 0o066)]),
            (r"\neq", neq),
            (r"\ne", neq),
            (r"\not=", neq),
            (r"{}_{\neq}", &[("cmsy7", 0o066), ("cmr7", 0o075)]),
            (r"{}_{{}_{\neq}}", &[("cmsy5", 0o066), ("cmr5", 0o075)]),
            (r"\notin", &[("cmmi10", 0o075), ("cmsy10", 0o062)]),
            (r"{}_{\notin}", &[("cmmi7", 0o075), ("cmsy7", 0o062)]),
            (r"{}_{{}_{\notin}}", &[("cmmi5", 0o075), ("cmsy5", 0o062)]),
            (r"\not\in", &[("cmsy10", 0o066), ("cmsy10", 0o062)]),
            (r"\not\equiv", &[("cmsy10", 0o066), ("cmsy10", 0o021)]),
            (r"\not\exists", &[("cmsy10", 0o066), ("cmsy10", 0o071)]),
            // the AMS negations keep their own slash
            (r"\nleq", &[("msbm10", 0o002)]),
            (r"\nleqq", &[("msbm10", 0o024)]),
        ];
        let mut bad = Vec::new();
        for &(tex, want) in cases {
            let got = characters(tex);
            if got.iter().map(|(f, c)| (f.as_str(), *c)).collect::<Vec<_>>() != want {
                bad.push(format!("{tex}: {got:?}, LaTeX {want:?}"));
            }
        }
        assert!(bad.is_empty(), "{}", bad.join("\n"));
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
