//! TeX's font metrics for the text of a `Tex` paragraph: Computer Modern's TFM files (the
//! fonts LaTeX's OT1 encoding loads, `fonts/cm-tfm.bin`, byte for byte as TeX Live ships
//! them), read and scaled as TeX reads and scales them (tex.web §539–§576), and TeX's main
//! loop over their ligature and kern programs (§1034–§1040). Each glyph is drawn with its
//! character's Type 1 outline (`fonts/cm-text-outlines.bin`), the path dvisvgm writes.
//!
//! Lengths are TeX's scaled points (65536 to the point), as TeX computes them, so that a
//! line's width is the sum TeX forms.
use std::collections::HashMap;
use std::sync::{Arc, OnceLock};

use crate::outline::{CLOSE, CUBIC, LINE, MOVE, Path};

static TFM: &[u8] = include_bytes!("../fonts/cm-tfm.bin");
static OUTLINES: &[u8] = include_bytes!("../fonts/cm-text-outlines.bin");

/// TeX's scaled points to the point.
pub(crate) const UNITY: i64 = 65536;

/// One TFM file, as TeX holds it after `read_font_info`, before scaling.
pub(crate) struct Font {
    pub name: &'static str,
    /// the PostScript name of its Type 1 font (`CMR10`), the name an outline reports
    pub ps_name: Arc<str>,
    design: i64,
    bc: usize,
    ec: usize,
    info: Vec<[u8; 4]>,
    width: Vec<[u8; 4]>,
    height: Vec<[u8; 4]>,
    depth: Vec<[u8; 4]>,
    italic: Vec<[u8; 4]>,
    lig_kern: Vec<[u8; 4]>,
    kern: Vec<[u8; 4]>,
    params: Vec<[u8; 4]>,
    /// the right boundary character (`bchar`), if the font names one
    bchar: Option<u8>,
}

struct Reader<'a>(&'a [u8]);

impl<'a> Reader<'a> {
    fn take(&mut self, n: usize) -> &'a [u8] {
        let (a, b) = self.0.split_at(n);
        self.0 = b;
        a
    }
    fn u8(&mut self) -> u8 {
        self.take(1)[0]
    }
    fn u32(&mut self) -> u32 {
        u32::from_le_bytes(self.take(4).try_into().unwrap())
    }
}

fn words(data: &[u8], at: usize, n: usize) -> Vec<[u8; 4]> {
    (0..n).map(|i| data[4 * (at + i)..4 * (at + i) + 4].try_into().unwrap()).collect()
}

impl Font {
    fn parse(name: &'static str, data: &[u8]) -> Font {
        let h = |i: usize| usize::from(u16::from_be_bytes([data[2 * i], data[2 * i + 1]]));
        let (lh, bc, ec, nw, nh, nd, ni, nl, nk, ne) = (h(1), h(2), h(3), h(4), h(5), h(6), h(7), h(8), h(9), h(10));
        let np = h(11);
        let header = 6;
        let design = i64::from(u32::from_be_bytes(data[4 * (header + 1)..4 * (header + 2)].try_into().unwrap())) >> 4;
        let info_at = header + lh;
        let width_at = info_at + (ec + 1 - bc);
        let height_at = width_at + nw;
        let depth_at = height_at + nh;
        let italic_at = depth_at + nd;
        let lig_at = italic_at + ni;
        let kern_at = lig_at + nl;
        let exten_at = kern_at + nk;
        let param_at = exten_at + ne;
        let lig_kern = words(data, lig_at, nl);
        // §573: a first instruction whose skip byte is 255 names the right boundary character
        let bchar = lig_kern.first().filter(|w| w[0] == 255).map(|w| w[1]);
        Font {
            name,
            ps_name: Arc::from(name.to_ascii_uppercase()),
            design,
            bc,
            ec,
            info: words(data, info_at, ec + 1 - bc),
            width: words(data, width_at, nw),
            height: words(data, height_at, nh),
            depth: words(data, depth_at, nd),
            italic: words(data, italic_at, ni),
            lig_kern,
            kern: words(data, kern_at, nk),
            params: words(data, param_at, np),
            bchar,
        }
    }

    fn info(&self, c: u8) -> Option<[u8; 4]> {
        let c = usize::from(c);
        if c < self.bc || c > self.ec {
            return None;
        }
        let i = self.info[c - self.bc];
        (i[0] != 0).then_some(i)
    }

    /// The lig/kern instruction for the pair (left, right), if its program has one (§545).
    fn instruction(&self, left: u8, right: u8) -> Option<[u8; 4]> {
        let info = self.info(left)?;
        if info[2] & 3 != 1 {
            return None; // no lig_tag
        }
        let lk = &self.lig_kern;
        let mut k = usize::from(info[3]);
        let first = lk[k];
        if first[0] > 128 {
            k = 256 * usize::from(first[2]) + usize::from(first[3]);
        }
        loop {
            let w = lk[k];
            if w[1] == right && w[0] <= 128 {
                return Some(w);
            }
            if w[0] >= 128 {
                return None;
            }
            k += usize::from(w[0]) + 1;
        }
    }

    /// TeX's rule 14 between two characters of this font in a math list, the left one an
    /// ordinary character without scripts (tex.web §752–§755): whether the left one loses
    /// its italic correction (the font is a text font, its interword space not zero), and
    /// the kern the lig/kern program puts between them, in the design size's em (zero
    /// where it has none, or where it forms a ligature, which the math layout does not).
    pub(crate) fn math_pair(&self, left: u8, right: u8) -> (bool, f64) {
        let text = self.params.get(1).is_some_and(|w| *w != [0; 4]);
        let kern = match self.instruction(left, right) {
            Some(w) if w[2] >= 128 => {
                let k = self.kern[256 * usize::from(w[2] - 128) + usize::from(w[3])];
                f64::from(i32::from_be_bytes(k)) / f64::from(1 << 20)
            }
            _ => 0.0,
        };
        (text, kern)
    }

    /// Whether the font has character `c`.
    pub(crate) fn exists(&self, c: u8) -> bool {
        self.info(c).is_some()
    }

    /// The font's design size, in sp.
    pub(crate) fn design(&self) -> i64 {
        self.design
    }
}

fn fonts() -> &'static HashMap<&'static str, Font> {
    static F: OnceLock<HashMap<&'static str, Font>> = OnceLock::new();
    F.get_or_init(|| {
        let mut r = Reader(TFM);
        assert_eq!(r.take(8), b"PLDTFM\x00\x01", "cm-tfm.bin: not a bundle of this version");
        let n = r.u32();
        let mut out = HashMap::new();
        for _ in 0..n {
            let len = usize::from(r.u8());
            let name: &'static str = std::str::from_utf8(r.take(len)).expect("a font name");
            let len = r.u32() as usize;
            out.insert(name, Font::parse(name, r.take(len)));
        }
        assert!(r.0.is_empty(), "cm-tfm.bin: trailing bytes");
        out
    })
}

/// The TFM file `name` (`cmr10`), if the library holds it.
pub(crate) fn font(name: &str) -> Option<&'static Font> {
    fonts().get(name)
}

/// A font loaded at a size, as TeX's `\font\x=name at size`: every dimension scaled by
/// TeX's `store_scaled` (§571–§572).
#[derive(Clone, Copy)]
pub(crate) struct Sized {
    pub font: &'static Font,
    /// the size, in sp
    pub size: i64,
    alpha: i64,
    beta: i64,
    z: i64,
}

impl std::fmt::Debug for Sized {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "{} at {}sp", self.font.name, self.size)
    }
}

impl PartialEq for Sized {
    fn eq(&self, o: &Self) -> bool {
        std::ptr::eq(self.font, o.font) && self.size == o.size
    }
}

/// What the lig/kern program puts in the list for a run of characters.
#[derive(Debug, Clone, PartialEq)]
pub(crate) enum Shaped {
    /// A character, with the source range of the characters it sets (several for a
    /// ligature).
    Char { code: u8, source: (u32, u32), ligature: bool },
    /// A kern between two characters, in sp.
    Kern(i64),
}

/// One input character of a run: its code in the font and its source range.
#[derive(Debug, Clone, Copy, PartialEq)]
pub(crate) struct Input {
    pub code: u8,
    pub source: (u32, u32),
}

impl Sized {
    pub(crate) fn new(font: &'static Font, size: i64) -> Sized {
        // §572
        let mut z = size;
        let mut alpha = 16;
        while z >= 0o40000000 {
            z /= 2;
            alpha += alpha;
        }
        let beta = 256 / alpha;
        alpha *= z;
        Sized { font, size, alpha, beta, z }
    }

    fn scaled(&self, w: [u8; 4]) -> i64 {
        let [a, b, c, d] = w.map(i64::from);
        let z = self.z;
        let sw = (((((d * z) / 256) + (c * z)) / 256) + (b * z)) / self.beta;
        match a {
            0 => sw,
            255 => sw - self.alpha,
            _ => panic!("{}: a fix_word out of range", self.font.name),
        }
    }

    pub(crate) fn exists(&self, c: u8) -> bool {
        self.font.exists(c)
    }

    pub(crate) fn width(&self, c: u8) -> i64 {
        self.font.info(c).map_or(0, |i| self.scaled(self.font.width[usize::from(i[0])]))
    }

    pub(crate) fn height(&self, c: u8) -> i64 {
        self.font.info(c).map_or(0, |i| self.scaled(self.font.height[usize::from(i[1] >> 4)]))
    }

    pub(crate) fn depth(&self, c: u8) -> i64 {
        self.font.info(c).map_or(0, |i| self.scaled(self.font.depth[usize::from(i[1] & 15)]))
    }

    pub(crate) fn italic(&self, c: u8) -> i64 {
        self.font.info(c).map_or(0, |i| self.scaled(self.font.italic[usize::from(i[2] >> 2)]))
    }

    /// `\fontdimen k`: the slant (k = 1) unscaled, as a fix_word's value; every other in sp.
    pub(crate) fn param(&self, k: usize) -> i64 {
        let Some(&w) = self.font.params.get(k - 1) else { return 0 };
        if k == 1 {
            // §575: the slant is a fix_word read as a fraction of 2^20 (sp per sp)
            let v = i64::from(i32::from_be_bytes(w));
            return v >> 4;
        }
        self.scaled(w)
    }

    /// The slant (`\fontdimen1`) as a number.
    pub(crate) fn slant(&self) -> f64 {
        self.param(1) as f64 / UNITY as f64
    }

    /// The lig/kern instruction for the pair (left, right), if its program has one (§545).
    fn instruction(&self, left: u8, right: u8) -> Option<[u8; 4]> {
        self.font.instruction(left, right)
    }

    /// The kern the lig/kern program of `left` puts before `right`, in sp, if its
    /// instruction for that pair is a kern (an accent's skew, tex.web §741).
    pub(crate) fn kern(&self, left: u8, right: u8) -> Option<i64> {
        let w = self.instruction(left, right)?;
        (w[2] >= 128).then(|| self.kern_of(w))
    }

    /// A kern instruction's amount, in sp.
    fn kern_of(&self, w: [u8; 4]) -> i64 {
        self.scaled(self.font.kern[256 * usize::from(w[2] - 128) + usize::from(w[3])])
    }

    /// TeX's main loop over one run of characters in this font (§1034–§1040): the
    /// characters, ligatures and kerns their lig/kern programs make. The run ends where the
    /// characters stop being consecutive in TeX's list (a space, a group boundary, a
    /// marker's `\special`): nothing joins across it. A ligature carries the union of the
    /// source ranges of the characters it consumed.
    pub(crate) fn shape(&self, run: &[Input]) -> Vec<Shaped> {
        #[derive(Clone, Copy)]
        struct Cur {
            code: u8,
            source: (u32, u32),
            ligature: bool,
        }
        let join = |a: (u32, u32), b: (u32, u32)| (a.0.min(b.0), a.1.max(b.1));
        let mut out = Vec::new();
        let mut rest: std::collections::VecDeque<Cur> =
            run.iter().map(|i| Cur { code: i.code, source: i.source, ligature: false }).collect();
        let Some(mut left) = rest.pop_front() else { return out };
        let emit = |out: &mut Vec<Shaped>, c: Cur| out.push(Shaped::Char { code: c.code, source: c.source, ligature: c.ligature });
        // a bound on the steps: a font's program can loop (TeX reports an infinite ligature loop)
        let mut budget = 64 * (run.len() + 1);
        loop {
            budget -= 1;
            let right = rest.front().copied();
            let rcode = match right {
                Some(r) => Some(r.code),
                None => self.font.bchar,
            };
            let Some(rc) = rcode else {
                emit(&mut out, left);
                break;
            };
            let w = if budget == 0 { None } else { self.instruction(left.code, rc) };
            let Some(w) = w else {
                emit(&mut out, left);
                match rest.pop_front() {
                    Some(r) => {
                        left = r;
                        continue;
                    }
                    None => break,
                }
            };
            if w[2] >= 128 {
                emit(&mut out, left);
                if right.is_none() {
                    // a kern against the right boundary: TeX appends it after the last character
                    out.push(Shaped::Kern(self.kern_of(w)));
                    break;
                }
                out.push(Shaped::Kern(self.kern_of(w)));
                left = rest.pop_front().unwrap();
                continue;
            }
            // a ligature: op = 4a + 2b + c; b keeps the left character, c the right, and a
            // characters are passed over before the program continues
            let g = w[3];
            let op = w[2];
            let (keep_l, keep_r, pass) = (op & 2 != 0, op & 1 != 0, op >> 2);
            let rsrc = right.map_or((left.source.1, left.source.1), |r| r.source);
            let src = match (keep_l, keep_r) {
                (false, false) => join(left.source, rsrc),
                (false, true) => left.source,
                (true, false) => rsrc,
                (true, true) => (left.source.1, left.source.1),
            };
            let lig = Cur { code: g, source: src, ligature: true };
            if !keep_r && right.is_some() {
                rest.pop_front();
            }
            match (keep_l, pass) {
                (false, 0) => left = lig,
                (false, _) => {
                    // =:|> : the ligature is passed over; the right character continues
                    emit(&mut out, lig);
                    match rest.pop_front() {
                        Some(r) => left = r,
                        None => break,
                    }
                }
                (true, 0) => rest.push_front(lig),
                (true, 1) => {
                    emit(&mut out, left);
                    left = lig;
                }
                (true, _) => {
                    emit(&mut out, left);
                    emit(&mut out, lig);
                    match rest.pop_front() {
                        Some(r) => left = r,
                        None => break,
                    }
                }
            }
            if right.is_none() && !keep_r {
                // the boundary was consumed
                emit(&mut out, left);
                break;
            }
        }
        out
    }
}

/// TeX's conversion of a decimal number of points to sp (§452, `round_decimals`): the
/// size LaTeX loads a font at (`14.4` is 943718sp).
pub(crate) fn pt_to_sp(decimal: &str) -> i64 {
    let (int, frac) = decimal.split_once('.').unwrap_or((decimal, ""));
    let int: i64 = int.parse().unwrap_or(0);
    let digits: Vec<i64> = frac.bytes().take(17).map(|b| i64::from(b - b'0')).collect();
    let mut a = 0i64;
    for &d in digits.iter().rev() {
        a = (a + d * 0o400000) / 10;
    }
    int * UNITY + (a + 1) / 2
}

/// The outlines of the text fonts: (font, code) -> path in the font's em.
struct OutlineTable {
    paths: HashMap<(&'static str, u8), Arc<Path>>,
}

fn outline_table() -> &'static OutlineTable {
    static T: OnceLock<OutlineTable> = OnceLock::new();
    T.get_or_init(|| {
        let mut r = Reader(OUTLINES);
        assert_eq!(r.take(8), b"PLDCMT\x00\x01", "cm-text-outlines.bin: not a table of this version");
        let names: Vec<&'static str> = (0..r.u32())
            .map(|_| {
                let n = usize::from(r.u8());
                std::str::from_utf8(r.take(n)).expect("a font name")
            })
            .collect();
        let mut paths = HashMap::new();
        for _ in 0..r.u32() {
            let (font, code) = (r.u8(), r.u8());
            let nv = usize::from(u16::from_le_bytes(r.take(2).try_into().unwrap()));
            let np = usize::from(u16::from_le_bytes(r.take(2).try_into().unwrap()));
            let verbs = r.take(nv).to_vec();
            debug_assert!(verbs.iter().all(|v| [MOVE, LINE, CUBIC, CLOSE].contains(v)));
            let points = r
                .take(4 * np)
                .chunks_exact(2)
                .map(|b| f32::from(i16::from_le_bytes([b[0], b[1]])) / 1000.0)
                .collect();
            let path = Path { verbs, points, bounds: [0.0; 4] }.finish();
            paths.insert((names[usize::from(font)], code), Arc::new(path));
        }
        assert!(r.0.is_empty(), "cm-text-outlines.bin: trailing bytes");
        OutlineTable { paths }
    })
}

/// The outline of character `code` of font `name`, in the font's em (its design size at
/// 1), as dvisvgm draws it.
pub(crate) fn outline(name: &str, code: u8) -> Option<Arc<Path>> {
    let (k, _) = fonts().get_key_value(name)?;
    outline_table().paths.get(&(*k, code)).cloned()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn cmr10() -> Sized {
        Sized::new(font("cmr10").unwrap(), 10 * UNITY)
    }

    fn input(s: &str) -> Vec<Input> {
        s.bytes().enumerate().map(|(i, b)| Input { code: b, source: (i as u32, i as u32 + 1) }).collect()
    }

    #[test]
    fn the_bundle_holds_every_text_font() {
        for n in ["cmr5", "cmr10", "cmr12", "cmr17", "cmbx10", "cmbx12", "cmti10", "cmbxti10", "cmsl10", "cmtt10", "cmcsc10"] {
            let f = font(n).unwrap_or_else(|| panic!("{n}"));
            assert!(outline(n, b'A').is_some(), "{n}");
            assert!(f.exists(b'A'));
        }
        assert_eq!(font("cmr17").unwrap().design(), pt_to_sp("17.28"));
    }

    /// Values from tftopl and TeX's \showbox (`\setbox0\hbox{A}\showbox0`: 7.50002pt wide,
    /// 6.83331pt high).
    #[test]
    fn widths_scale_as_tex_scales_them() {
        let f = cmr10();
        assert_eq!(f.width(b'A'), 491521); // 7.50002pt
        assert_eq!(f.height(b'A'), 447828); // 6.83331pt
        assert_eq!(f.param(2), 218453); // space 3.33333pt
        assert_eq!(pt_to_sp("14.4"), 943718);
        assert_eq!(pt_to_sp("17.28"), 1132462);
    }

    #[test]
    fn ligatures_and_kerns_follow_the_program() {
        let f = cmr10();
        let got = f.shape(&input("office"));
        let codes: Vec<_> = got.iter().filter_map(|s| if let Shaped::Char { code, .. } = s { Some(*code) } else { None }).collect();
        assert_eq!(codes, vec![b'o', 0o16, b'c', b'e']);
        assert!(matches!(got[1], Shaped::Char { source: (1, 4), ligature: true, .. }));
        // `AV` kerns
        assert!(matches!(f.shape(&input("AV"))[1], Shaped::Kern(k) if k < 0));
        // `---` is an em dash through the en dash
        assert!(matches!(f.shape(&input("---"))[..], [Shaped::Char { code: 0o174, source: (0, 3), .. }]));
        // `` is a left double quote
        assert!(matches!(f.shape(&input("``"))[..], [Shaped::Char { code: 0o134, .. }]));
    }
}
