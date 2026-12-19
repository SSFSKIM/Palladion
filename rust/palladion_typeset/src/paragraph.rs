//! TeX's paragraph builder, for the boxes LaTeX sets paragraphs in (`\parbox`, `minipage`):
//! lines broken by Knuth and Plass's algorithm as TeX runs it (The TeXbook, ch. 14; tex.web
//! §813–§890), set flush, ragged or centred, and stacked by `\baselineskip` and `\lineskip`.
//!
//! The emitter converts a box's body into pieces (the runs of text and inline mathematics
//! between breakable spaces, each Typst markup) and the glue and breaks between them;
//! [`measure`] typesets the pieces to learn their boxes, and [`set`] places them. Lengths
//! are in TeX points; badness is computed in scaled points, as TeX computes it, so that a
//! line TeX finds just feasible is feasible here too.
//!
//! Not modelled: hyphenation (TeX hyphenates in its second pass; here that pass breaks
//! only where the first could), `\looseness`, `\parshape` and `\hangindent`.
use typst::layout::Abs;


/// A piece's box: its width, height above its baseline and depth below it, in pt.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub(crate) struct Metrics {
    pub w: f64,
    pub h: f64,
    pub d: f64,
}

/// Stretch or shrink of a glue: finite, or of the infinite orders `fil` and `fill`.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub(crate) struct Flex {
    pub finite: f64,
    pub fil: f64,
    pub fill: f64,
}

impl Flex {
    pub(crate) const fn finite(v: f64) -> Flex {
        Flex { finite: v, fil: 0.0, fill: 0.0 }
    }
    fn add(&mut self, o: Flex) {
        self.finite += o.finite;
        self.fil += o.fil;
        self.fill += o.fill;
    }
    fn sub(self, o: Flex) -> Flex {
        Flex { finite: self.finite - o.finite, fil: self.fil - o.fil, fill: self.fill - o.fill }
    }
}

/// One element of a paragraph's horizontal list.
#[derive(Debug, Clone, PartialEq)]
pub(crate) enum Item {
    /// A piece of the box's content, by its index: never broken inside.
    Piece(usize),
    /// Glue; a break may follow the box before it when `breakable`.
    Glue { w: f64, stretch: Flex, shrink: f64, breakable: bool },
    /// A break after an explicit hyphen or dash, at the paragraph's `\exhyphenpenalty`.
    ExHyphen,
    /// A forced break, then `skip` more vertical space: the end of a paragraph (`\par`, and
    /// `\\` where LaTeX's `\raggedright` and `\centering` make it one) when `par`, or a line
    /// break inside one (`\\`, `\newline`, `\linebreak`). The line it ends is set at its
    /// natural width unless `justify` (`\linebreak`).
    Break { skip: f64, justify: bool, par: bool },
}

/// How a paragraph's lines sit in the line width: LaTeX's `\raggedright`, `\centering`,
/// `\raggedleft`, or flush on both sides.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub(crate) enum Align {
    #[default]
    Justified,
    RaggedRight,
    Centering,
    RaggedLeft,
}

/// The parameters the builder reads. The defaults are LaTeX's inside `\parbox` and
/// `minipage` (`\@parboxrestore`, which ends in `\sloppy`), at the 10pt class: what the
/// pinned Manim's template has at the top level too.
#[derive(Debug, Clone, Copy, PartialEq)]
pub(crate) struct Params {
    pub align: Align,
    pub pretolerance: i32,
    pub tolerance: i32,
    pub emergency_stretch: f64,
    pub line_penalty: i32,
    pub adj_demerits: i32,
    pub baselineskip: f64,
    pub lineskip: f64,
    pub lineskiplimit: f64,
    pub ex_hyphen_penalty: i32,
    /// glue before a paragraph that follows another in the box (its natural width)
    pub parskip: f64,
    /// the indent that begins a paragraph
    pub parindent: f64,
}

impl Default for Params {
    fn default() -> Self {
        Params {
            align: Align::Justified,
            pretolerance: 100,
            tolerance: 9999,
            emergency_stretch: 30.0,
            line_penalty: 10,
            adj_demerits: 10000,
            baselineskip: 12.0,
            lineskip: 1.0,
            lineskiplimit: 0.0,
            ex_hyphen_penalty: 50,
            parskip: 0.0,
            parindent: 0.0,
        }
    }
}

/// A box's vertical reference (`\parbox[t]`, `[c]`, `[b]`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub(crate) enum Pos {
    Top,
    #[default]
    Center,
    Bottom,
}

/// The math axis of cmsy10 at 10pt: `\vcenter` centres a box on it.
const AXIS: f64 = 2.5;

/// A set paragraph box: each piece's baseline origin from the box's top left corner (y
/// down), and the box's width, height above its reference line and depth below it.
#[derive(Debug, Clone, PartialEq)]
pub(crate) struct SetBox {
    pub at: Vec<(usize, f64, f64)>,
    /// the line each entry of `at` is on, as an index into `lines`
    pub line_of: Vec<usize>,
    /// each line's baseline from the box's top (y down), height and depth (the most of its
    /// pieces'), in order; an empty line has no height or depth
    pub lines: Vec<(f64, f64, f64)>,
    pub width: f64,
    pub height: f64,
    pub depth: f64,
}

/// A line: its items, as a range of the list.
#[derive(Debug, Clone, PartialEq)]
struct Line {
    start: usize,
    end: usize,
}

/// The passes TeX makes over a paragraph (§863): with `\pretolerance`, then with
/// `\tolerance`, then with `\emergencystretch` added to the background stretch; each a
/// threshold, whether it is the final pass, and the extra background stretch.
fn passes(p: &Params) -> Vec<(i32, bool, f64)> {
    let mut v = Vec::new();
    if p.pretolerance >= 0 {
        v.push((p.pretolerance, false, 0.0));
    }
    v.push((p.tolerance, p.emergency_stretch <= 0.0, 0.0));
    if p.emergency_stretch > 0.0 {
        v.push((p.tolerance, true, p.emergency_stretch));
    }
    v
}

/// TeX's integer units: 65536 scaled points to the point.
fn sp(pt: f64) -> i64 {
    (pt * 65536.0).round() as i64
}

const INF_BAD: i64 = 10000;
const AWFUL_BAD: i64 = 0o7777777777;
const EJECT: i32 = -10000;
const VERY_LOOSE: usize = 0;
const LOOSE: usize = 1;
const DECENT: usize = 2;
const TIGHT: usize = 3;

/// TeX's badness of stretching or shrinking by `t` against a total of `s` (tex.web §108).
fn badness(t: i64, s: i64) -> i64 {
    if t == 0 {
        return 0;
    }
    if s <= 0 {
        return INF_BAD;
    }
    let r = if t <= 7_230_584 {
        (t * 297) / s
    } else if s >= 1_663_497 {
        t / (s / 297)
    } else {
        t
    };
    if r > 1290 { INF_BAD } else { (r * r * r + 0o400000) / 0o1000000 }
}

/// The widths of one segment's items (pieces resolved), prefix-summed.
struct Segment<'a> {
    items: &'a [Item],
    /// natural width, stretch and shrink of items [0, i)
    w: Vec<f64>,
    st: Vec<Flex>,
    sh: Vec<f64>,
}

impl<'a> Segment<'a> {
    fn new(items: &'a [Item], m: &'a [Metrics]) -> Self {
        let (mut w, mut st, mut sh) = (vec![0.0], vec![Flex::default()], vec![0.0]);
        for it in items {
            let (mut a, mut b, mut c) = (*w.last().unwrap(), *st.last().unwrap(), *sh.last().unwrap());
            match it {
                Item::Piece(k) => a += m[*k].w,
                Item::Glue { w, stretch, shrink, .. } => {
                    a += w;
                    b.add(*stretch);
                    c += shrink;
                }
                _ => {}
            }
            w.push(a);
            st.push(b);
            sh.push(c);
        }
        Segment { items, w, st, sh }
    }

    /// The first item of a line that starts after a break at `b`: TeX discards the glue and
    /// penalties that follow a break.
    fn after(&self, b: usize) -> usize {
        let mut s = b + 1;
        while s < self.items.len() && matches!(self.items[s], Item::Glue { .. } | Item::ExHyphen) {
            s += 1;
        }
        s
    }

    fn line(&self, s: usize, e: usize) -> (f64, Flex, f64) {
        (self.w[e] - self.w[s], self.st[e].sub(self.st[s]), self.sh[e] - self.sh[s])
    }
}

struct Node {
    /// the break's item index (the segment's length for its end), `None` for its start
    at: Option<usize>,
    fitness: usize,
    total: i64,
    prev: Option<usize>,
}

/// The line ends Knuth and Plass's algorithm chooses for one segment (a paragraph, or the
/// part of one up to a forced break) in one pass, as item indices, the last the segment's
/// end; `None` when the pass finds no feasible breaks (never in the final pass).
fn break_segment(seg: &Segment, hsize: f64, p: &Params, last_fil: bool, pass: (i32, bool, f64)) -> Option<Vec<usize>> {
    let n = seg.items.len();
    let hsize = sp(hsize);
    // the skips at every line's ends: \leftskip and \rightskip (fil when ragged or centred)
    let skips_fil = !matches!(p.align, Align::Justified);
    let mut candidates: Vec<(usize, i32)> = Vec::new();
    for (i, it) in seg.items.iter().enumerate() {
        match it {
            Item::Glue { breakable: true, .. } if i > 0 && matches!(seg.items[i - 1], Item::Piece(_)) => candidates.push((i, 0)),
            // a penalty at or below -10000 forces the break
            Item::ExHyphen if p.ex_hyphen_penalty < 10000 => candidates.push((i, p.ex_hyphen_penalty.max(EJECT))),
            _ => {}
        }
    }
    candidates.push((n, EJECT));

    let (threshold, final_pass, background) = pass;
    {
        let threshold = i64::from(threshold).min(INF_BAD);
        let mut nodes = vec![Node { at: None, fitness: DECENT, total: 0, prev: None }];
        let mut active: Vec<usize> = vec![0];
        for &(b, pi) in &candidates {
            let mut minimal = [AWFUL_BAD; 4];
            let mut best = [0usize; 4];
            let mut minimum = AWFUL_BAD;
            let mut keep = Vec::with_capacity(active.len());
            let count = active.len();
            for (k, &r) in active.iter().enumerate() {
                let s = nodes[r].at.map_or(0, |a| seg.after(a));
                let (w, st, sh) = seg.line(s, b.max(s));
                let fil = skips_fil || (b == n && last_fil) || st.fil > 0.0 || st.fill > 0.0;
                let shortfall = hsize - sp(w);
                let (bad, fit) = if shortfall > 0 {
                    if fil {
                        (0, DECENT)
                    } else {
                        let bad = badness(shortfall, sp(st.finite + background));
                        (bad, if bad > 12 { if bad > 99 { VERY_LOOSE } else { LOOSE } } else { DECENT })
                    }
                } else if -shortfall > sp(sh) {
                    (INF_BAD + 1, TIGHT)
                } else {
                    let bad = badness(-shortfall, sp(sh));
                    (bad, if bad > 12 { TIGHT } else { DECENT })
                };
                let mut artificial = false;
                let stays;
                if bad > INF_BAD || pi == EJECT {
                    // §854: the last node standing in the final pass makes the line anyway
                    if final_pass && minimum == AWFUL_BAD && k + 1 == count && keep.is_empty() {
                        artificial = true;
                    } else if bad > threshold {
                        continue; // deactivated
                    }
                    stays = false;
                } else {
                    if bad > threshold {
                        keep.push(r);
                        continue;
                    }
                    stays = true;
                }
                // §859
                let d = if artificial {
                    0
                } else {
                    let mut d = i64::from(p.line_penalty) + bad;
                    d = if d.abs() >= 10000 { 100_000_000 } else { d * d };
                    let pi = i64::from(pi);
                    if pi > 0 {
                        d += pi * pi;
                    } else if pi > i64::from(EJECT) {
                        d -= pi * pi;
                    }
                    if fit.abs_diff(nodes[r].fitness) > 1 {
                        d += i64::from(p.adj_demerits);
                    }
                    d
                } + nodes[r].total;
                if d <= minimal[fit] {
                    minimal[fit] = d;
                    best[fit] = r;
                    minimum = minimum.min(d);
                }
                if stays {
                    keep.push(r);
                }
            }
            if minimum < AWFUL_BAD {
                // §836: new active nodes for the classes within adjdemerits of the best
                let limit = if i64::from(p.adj_demerits).abs() >= AWFUL_BAD - minimum {
                    AWFUL_BAD - 1
                } else {
                    minimum + i64::from(p.adj_demerits).abs()
                };
                for fit in VERY_LOOSE..=TIGHT {
                    if minimal[fit] <= limit {
                        nodes.push(Node { at: Some(b), fitness: fit, total: minimal[fit], prev: Some(best[fit]) });
                        keep.push(nodes.len() - 1);
                    }
                }
            }
            active = keep;
            if active.is_empty() {
                break;
            }
        }
        // §874: the end node with fewest demerits, the first of equals
        let ends: Vec<usize> = active.iter().copied().filter(|&r| nodes[r].at == Some(n)).collect();
        if let Some(&best) = ends.iter().min_by_key(|&&r| (nodes[r].total, r)) {
            let mut out = Vec::new();
            let mut r = Some(best);
            while let Some(k) = r {
                if let Some(at) = nodes[k].at {
                    out.push(at);
                }
                r = nodes[k].prev;
            }
            out.reverse();
            return Some(out);
        }
    }
    assert!(!final_pass, "the final pass always ends the paragraph");
    None
}

/// Breaks, sets and stacks a paragraph list in a box `hsize` wide, as TeX's `\vbox`
/// (`\parbox[pos]`, `minipage`) would hold it. `params` gives each segment the parameters
/// of its paragraph (those in force at the paragraph's end, as TeX reads them at `\par`).
pub(crate) fn set(items: &[Item], m: &[Metrics], hsize: f64, params: &[Params], pos: Pos) -> SetBox {
    // segments end at forced breaks, paragraphs at the breaks that end them
    struct Seg {
        start: usize,
        end: usize,
        skip: f64,
        justify: bool,
        par: bool,
    }
    let mut segs = Vec::new();
    let mut start = 0;
    for (i, it) in items.iter().enumerate() {
        if let Item::Break { skip, justify, par } = *it {
            segs.push(Seg { start, end: i, skip, justify, par });
            start = i + 1;
        }
    }
    segs.push(Seg { start, end: items.len(), skip: 0.0, justify: false, par: true });
    for n in 0..segs.len() {
        // TeX discards the glue after a line break (a paragraph's own is set: `\hspace` at
        // its start indents it), and removes a last glue before a break (`\unskip`)
        if n > 0 && !segs[n - 1].par {
            let s = &mut segs[n];
            while s.start < s.end && matches!(items[s.start], Item::Glue { .. } | Item::ExHyphen) {
                s.start += 1;
            }
        }
        let s = &mut segs[n];
        while s.end > s.start && matches!(items[s.end - 1], Item::Glue { .. } | Item::ExHyphen) {
            s.end -= 1;
        }
    }
    let mut lines: Vec<(Line, Params, bool, f64)> = Vec::new(); // line, its paragraph's parameters, natural-width end, skip after
    let mut k = 0;
    while k < segs.len() {
        let mut j = k;
        while !segs[j].par {
            j += 1;
        }
        let para = &segs[k..=j];
        let params_of = |n: usize| params.get(k + n).or(params.last()).copied().unwrap_or_default();
        let p = &params_of(0);
        // \parskip before a paragraph that follows another's lines
        if let Some(l) = lines.last_mut() {
            if para.iter().any(|s| s.end > s.start) {
                l.3 += p.parskip;
            }
        }
        let built: Vec<Segment> = para.iter().map(|s| Segment::new(&items[s.start..s.end], m)).collect();
        // TeX breaks a paragraph in its passes as a whole: every segment in the same pass
        let mut breaks: Vec<Vec<usize>> = Vec::new();
        for pass in passes(p) {
            breaks.clear();
            for (n, (s, seg)) in para.iter().zip(&built).enumerate() {
                if s.end == s.start {
                    breaks.push(vec![]);
                    continue;
                }
                let pp = params_of(n);
                match break_segment(seg, hsize, &pp, !s.justify, pass) {
                    Some(b) => breaks.push(b),
                    None => break,
                }
            }
            if breaks.len() == para.len() {
                break;
            }
        }
        for (n, ((s, seg), b)) in para.iter().zip(&built).zip(breaks).enumerate() {
            if s.end == s.start {
                // nothing to set: an empty line after a line break inside the paragraph
                // (`text\\` ends with one), no line at its start
                if n > 0 {
                    lines.push((Line { start: s.start, end: s.start }, params_of(n), true, 0.0));
                }
            }
            let mut from = 0;
            let count = b.len();
            for (i, e) in b.into_iter().enumerate() {
                let last = i + 1 == count;
                lines.push((Line { start: s.start + from, end: s.start + e }, params_of(n), last && !s.justify, 0.0));
                from = if e < seg.items.len() { seg.after(e) } else { e };
            }
            if let Some(l) = lines.last_mut() {
                l.3 += s.skip;
            }
        }
        k = j + 1;
    }

    let mut at = Vec::new();
    let mut line_of = Vec::new();
    let mut line_boxes = Vec::new();
    let mut y = 0.0f64;
    let mut prev_depth: Option<f64> = None;
    let mut extra = 0.0;
    let mut last_depth = 0.0;
    let mut first_height = 0.0;
    for (line, p, natural_end, skip) in &lines {
        let align = &p.align;
        let li = &items[line.start..line.end];
        let (mut w, mut st, mut sh) = (0.0, Flex::default(), 0.0);
        let (mut h, mut d) = (0.0f64, 0.0f64);
        for it in li {
            match it {
                Item::Piece(k) => {
                    w += m[*k].w;
                    h = h.max(m[*k].h);
                    d = d.max(m[*k].d);
                }
                Item::Glue { w: gw, stretch, shrink, .. } => {
                    w += gw;
                    st.add(*stretch);
                    sh += shrink;
                }
                _ => {}
            }
        }
        // the line's glue set (TeX's hpack): the highest order of stretch present takes a
        // shortfall, the skips at the ends among it; finite shrink takes an excess, at most
        // all of it
        let shortfall = hsize - w;
        let (left_fil, right_fil) = match align {
            Align::Justified => (0.0, if *natural_end { 1.0 } else { 0.0 }),
            Align::RaggedRight => (0.0, 1.0 + if *natural_end { 1.0 } else { 0.0 }),
            Align::Centering => (1.0, 1.0),
            Align::RaggedLeft => (1.0, 0.0),
        };
        let (mut offset, mut ratio, mut order) = (0.0, 0.0, 0u8);
        if shortfall > 0.0 {
            if st.fill > 0.0 {
                (ratio, order) = (shortfall / st.fill, 2);
            } else if st.fil + left_fil + right_fil > 0.0 {
                let r = shortfall / (st.fil + left_fil + right_fil);
                (offset, ratio, order) = (r * left_fil, r, 1);
            } else if st.finite > 0.0 {
                ratio = shortfall / st.finite;
            }
        } else if shortfall < 0.0 && sh > 0.0 {
            ratio = -(-shortfall / sh).min(1.0);
        }
        let mut x = offset;
        let first = at.len();
        for it in li {
            match it {
                Item::Piece(k) => {
                    at.push((*k, x, 0.0));
                    x += m[*k].w;
                }
                Item::Glue { w: gw, stretch, shrink, .. } => {
                    x += gw;
                    if ratio > 0.0 {
                        x += ratio * match order {
                            0 => stretch.finite,
                            1 => stretch.fil,
                            _ => stretch.fill,
                        };
                    } else if ratio < 0.0 {
                        x += ratio * shrink;
                    }
                }
                _ => {}
            }
        }
        // the baseline: \baselineskip from the last, or \lineskip between their boxes
        y += match prev_depth {
            None => {
                first_height = h;
                h
            }
            Some(pd) => {
                let gap = p.baselineskip - pd - h;
                extra + pd + h + if gap < p.lineskiplimit { p.lineskip } else { gap }
            }
        };
        for a in &mut at[first..] {
            a.2 = y;
        }
        line_of.resize(at.len(), line_boxes.len());
        line_boxes.push((y, h, d));
        prev_depth = Some(d);
        extra = *skip;
        last_depth = d;
    }
    // a skip after the last line ends the box below it
    if extra != 0.0 && prev_depth.is_some() {
        y += last_depth + extra;
        last_depth = 0.0;
    }
    let total = y + last_depth;
    let (height, depth) = match pos {
        Pos::Top => (first_height, total - first_height),
        Pos::Bottom => (y, last_depth),
        Pos::Center => (total / 2.0 + AXIS, total / 2.0 - AXIS),
    };
    SetBox { at, line_of, lines: line_boxes, width: hsize, height, depth }
}

/// The boxes of `pieces` (Typst markup of a run of text, as inside `\text{…}`), each set
/// as `pldnpiece` sets it in the box, read from one document of a page per piece.
pub(crate) fn measure(pieces: &[String]) -> Result<Vec<Metrics>, crate::TsError> {
    let mut doc = format!("{}#import \"/prelude.typ\": *\n", crate::math::page_setup());
    for (i, p) in pieces.iter().enumerate() {
        if i > 0 {
            doc.push_str("#pagebreak()\n");
        }
        doc.push_str("#pldnpiece[");
        doc.push_str(p);
        doc.push_str("]\n");
    }
    let w = crate::world::shared().world(doc);
    let out = crate::math::compile(&w)?;
    let pt = |a: Abs| a.to_pt();
    let pages = out.pages();
    if pages.len() != pieces.len() {
        return Err(crate::TsError::new(crate::ErrorKind::Internal, format!("{} pieces measured on {} pages", pieces.len(), pages.len())));
    }
    Ok(pages
        .iter()
        .map(|page| {
            let (f, _) = crate::math::find_eq_frame(&page.frame);
            Metrics { w: pt(f.width()), h: pt(f.baseline()), d: pt(f.height() - f.baseline()) }
        })
        .collect())
}


#[cfg(test)]
mod tests {
    use super::*;

    fn word(w: f64) -> Metrics {
        Metrics { w, h: 6.94, d: 0.0 }
    }

    fn space() -> Item {
        Item::Glue { w: 3.33334, stretch: Flex::finite(1.66667), shrink: 1.11111, breakable: true }
    }

    fn list(widths: &[f64]) -> (Vec<Item>, Vec<Metrics>) {
        let mut items = Vec::new();
        for k in 0..widths.len() {
            if k > 0 {
                items.push(space());
            }
            items.push(Item::Piece(k));
        }
        (items, widths.iter().map(|&w| word(w)).collect())
    }

    /// The pieces on each line.
    fn lines(b: &SetBox) -> Vec<Vec<usize>> {
        let mut out: Vec<Vec<usize>> = Vec::new();
        let mut last = f64::NAN;
        for &(k, _, y) in &b.at {
            if y != last {
                out.push(Vec::new());
                last = y;
            }
            out.last_mut().unwrap().push(k);
        }
        out
    }

    #[test]
    fn badness_is_texs() {
        // r^3 / 2^18 with r = 297 t / s in integers: stretching by the whole stretch is 100,
        // by half of it 12 (r = 148), not 12.5 rounded
        assert_eq!(badness(sp(10.0), sp(10.0)), 100);
        assert_eq!(badness(sp(5.0), sp(10.0)), 12);
        assert_eq!(badness(0, 0), 0);
        assert_eq!(badness(sp(1.0), 0), INF_BAD);
        assert_eq!(badness(sp(50.0), sp(10.0)), INF_BAD);
    }

    #[test]
    fn ragged_right_fills_lines_first_fit() {
        // all lines at badness 0: TeX's ties go to the latest active node, which is the
        // greedy (first-fit) breaking
        let (items, m) = list(&[30.0, 30.0, 30.0, 30.0, 30.0]);
        let p = Params { align: Align::RaggedRight, ..Params::default() };
        let b = set(&items, &m, 100.0, &[Params { align: Align::RaggedRight, ..p }], Pos::Top);
        assert_eq!(lines(&b), [vec![0, 1, 2], vec![3, 4]]);
        // lines start at the left edge, words at their natural spacing
        assert_eq!(b.at[1].1, 30.0 + 3.33334);
        // baselines \baselineskip apart, the first at its line's height
        assert_eq!((b.at[0].2, b.at[3].2), (6.94, 6.94 + 12.0));
    }

    #[test]
    fn ragged_right_shrinks_a_line_only_to_save_one() {
        // the three words overflow 100pt by 0.5pt at natural spacing; shrinking the two
        // spaces by 0.25pt each (badness 1) saves a line, which TeX takes
        let (items, m) = list(&[31.0, 31.0, 31.83332]);
        let p = Params { align: Align::RaggedRight, ..Params::default() };
        let b = set(&items, &m, 100.0, &[Params { align: Align::RaggedRight, ..p }], Pos::Top);
        assert_eq!(lines(&b), [vec![0, 1, 2]]);
        // overflowing by more than the shrink allows a badness-0 alternative to win
        let (items, m) = list(&[31.0, 31.0, 34.0, 10.0]);
        let b = set(&items, &m, 100.0, &[Params { align: Align::RaggedRight, ..p }], Pos::Top);
        assert_eq!(lines(&b), [vec![0, 1], vec![2, 3]]);
    }

    #[test]
    fn justified_lines_fill_the_width_and_the_last_is_natural() {
        let (items, m) = list(&[30.0, 30.0, 30.0, 30.0, 30.0]);
        let b = set(&items, &m, 100.0, &[Params { align: Align::Justified, ..Params::default() }], Pos::Top);
        assert_eq!(lines(&b), [vec![0, 1, 2], vec![3, 4]]);
        // the first line's two spaces stretch to fill 100pt; the last keeps its spaces
        assert!((b.at[2].1 + 30.0 - 100.0).abs() < 1e-9, "{:?}", b.at);
        assert!((b.at[4].1 - (30.0 + 3.33334)).abs() < 1e-9);
    }

    #[test]
    fn centred_lines_split_their_shortfall() {
        let (items, m) = list(&[30.0, 30.0]);
        let p = Params { align: Align::Centering, ..Params::default() };
        let b = set(&items, &m, 100.0, &[Params { align: Align::Centering, ..p }], Pos::Top);
        assert!((b.at[0].1 - (100.0 - 63.33334) / 2.0).abs() < 1e-9);
    }

    #[test]
    fn a_forced_break_ends_a_line_and_adds_its_skip() {
        let (mut items, m) = list(&[30.0, 30.0]);
        items.insert(1, Item::Break { skip: 2.0, justify: false, par: false });
        let p = Params { align: Align::RaggedRight, ..Params::default() };
        let b = set(&items, &m, 100.0, &[Params { align: Align::RaggedRight, ..p }; 2], Pos::Top);
        assert_eq!(lines(&b), [vec![0], vec![1]]);
        // the glue after the break is discarded: the second line starts at the left edge
        assert_eq!(b.at[1].1, 0.0);
        assert_eq!(b.at[1].2 - b.at[0].2, 14.0);
        // a line break at the end leaves an empty line, a paragraph's end none
        let (mut items, m) = list(&[30.0]);
        items.push(Item::Break { skip: 0.0, justify: false, par: false });
        let b = set(&items, &m, 100.0, &[Params { align: Align::RaggedRight, ..p }; 2], Pos::Bottom);
        assert_eq!((b.height, b.depth), (6.94 + 12.0, 0.0));
        items.pop();
        items.push(Item::Break { skip: 0.0, justify: false, par: true });
        let b = set(&items, &m, 100.0, &[Params { align: Align::RaggedRight, ..p }; 2], Pos::Bottom);
        assert_eq!((b.height, b.depth), (6.94, 0.0));
    }

    #[test]
    fn tall_lines_are_lineskip_apart() {
        let (items, mut m) = list(&[60.0, 60.0]);
        m[0].d = 3.0;
        m[1].h = 13.0;
        let p = Params { align: Align::RaggedRight, ..Params::default() };
        let b = set(&items, &m, 100.0, &[Params { align: Align::RaggedRight, ..p }], Pos::Top);
        assert_eq!(b.at[1].2 - b.at[0].2, 3.0 + 13.0 + 1.0);
    }

    #[test]
    fn a_word_wider_than_the_box_overflows_its_line() {
        let (items, m) = list(&[150.0, 10.0]);
        let b = set(&items, &m, 100.0, &[Params { align: Align::Justified, ..Params::default() }], Pos::Top);
        assert_eq!(lines(&b), [vec![0], vec![1]]);
    }

    #[test]
    fn the_reference_line_follows_the_position() {
        let (items, m) = list(&[30.0]);
        let top = set(&items, &m, 100.0, &[Params { align: Align::Justified, ..Params::default() }], Pos::Top);
        assert_eq!((top.height, top.depth), (6.94, 0.0));
        let c = set(&items, &m, 100.0, &[Params { align: Align::Justified, ..Params::default() }], Pos::Center);
        assert!((c.height - (3.47 + 2.5)).abs() < 1e-9 && (c.depth - (3.47 - 2.5)).abs() < 1e-9);
    }

    /// The letters and digits of a source slice, command names dropped: what the line's
    /// characters spell, compared with the letters and digits of LaTeX's line.
    fn spelled(src: &str) -> String {
        let mut out = String::new();
        let mut it = src.chars().peekable();
        while let Some(c) = it.next() {
            if c == '\\' {
                if it.peek().is_some_and(|c| c.is_ascii_alphabetic()) {
                    while it.peek().is_some_and(|c| c.is_ascii_alphabetic()) {
                        it.next();
                    }
                } else {
                    it.next();
                }
            } else if c.is_ascii_alphanumeric() {
                out.push(c);
            }
        }
        out
    }

    /// The owner's paragraph boxes whose lines differ from LaTeX's, and why.
    const KNOWN_BREAKS: &[(&str, &str)] = &[
        // LaTeX shrinks a line to fit one more word at badness 0; this font's widths, in
        // thousandths of an em, are a few hundredths of a point wider than cmr10's over
        // the line, which makes that line's badness 1 and the other choice cheaper
        ("p002", "badness 0 against 1 at the font's width rounding"),
        ("p049", "badness 0 against 1 at the font's width rounding"),
        // a justified paragraph: LaTeX hyphenates "prop-erty" in its second pass
        ("p015", "hyphenation is not modelled"),
    ];

    /// The owner's paragraph boxes (`corpus/paragraph_lines.jsonl`: each `\parbox` and
    /// `minipage` the reference set compiled, as the author wrote it, with the box LaTeX
    /// made of it under the pinned Manim's template, read from `\showbox`): every line
    /// holds the words LaTeX's does (but `KNOWN_BREAKS`), the box is as wide, and the
    /// baselines are as far apart. Heights differ by what a glyph's ink overshoots the
    /// height cmr's metrics give it (the apex of an A, 0.22pt; the hook of an f; Typst's
    /// superscripts and accents, up to 0.3pt), at the top and the bottom, and a
    /// line holding a fraction may be up to a lineskip further from its neighbours: the
    /// digits' overshoot can take two such lines past `\baselineskip` where LaTeX's are not.
    #[test]
    fn line_breaks_land_where_latexs_do() {
        let fixture = include_str!("../corpus/paragraph_lines.jsonl");
        let mut failures = Vec::new();
        let mut n = 0;
        for row in fixture.lines() {
            let row: serde_json::Value = serde_json::from_str(row).unwrap();
            let id = row["id"].as_str().unwrap();
            let tex = row["tex"].as_str().unwrap();
            let input = format!("\\text{{{tex}}}");
            let c = match crate::emitter::convert(&input) {
                Ok(c) => c,
                Err(e) => {
                    failures.push(format!("{id}: {}", match e {
                        crate::emitter::ConvertFailure::Convert(m) | crate::emitter::ConvertFailure::Compile(m) => m,
                        crate::emitter::ConvertFailure::Limit(_) => "limit".into(),
                    }));
                    continue;
                }
            };
            n += 1;
            let p = &c.paragraphs[0];
            let mut ys: Vec<f64> = p.pieces.iter().map(|q| q.y).collect();
            ys.sort_by(f64::total_cmp);
            ys.dedup();
            // each line: its baseline, what it spells, its pieces' width, whether it holds
            // a fraction
            let ours: Vec<(f64, String, f64, bool)> = ys
                .iter()
                .map(|&y| {
                    let mut on: Vec<_> = p.pieces.iter().filter(|q| q.y == y).collect();
                    on.sort_by(|a, b| a.x.total_cmp(&b.x));
                    let src = |q: &&crate::emitter::SetPiece| &input[c.offsets.start(q.source.0) as usize..c.offsets.end(q.source.1) as usize];
                    let text = on.iter().map(|q| spelled(src(q))).collect();
                    (y, text, on.iter().map(|q| q.w).sum(), on.iter().any(|q| src(q).contains("frac")))
                })
                .collect();
            let lines = row["lines"].as_array().unwrap();
            let theirs: Vec<(f64, String, f64)> = lines
                .iter()
                .map(|l| (l["baseline"].as_f64().unwrap(), l["text"].as_str().unwrap().to_string(), l["pieces"].as_f64().unwrap()))
                .collect();
            let same = ours.iter().map(|l| &l.1).eq(theirs.iter().map(|l| &l.1));
            let known = KNOWN_BREAKS.iter().any(|k| k.0 == id);
            if same == known {
                failures.push(if known {
                    format!("{id}: now breaks as LaTeX does; drop it from KNOWN_BREAKS")
                } else {
                    format!(
                        "{id}: lines differ\n  ours   {:?}\n  LaTeX  {:?}\n  widths {:?}\n  LaTeX  {:?}",
                        ours.iter().map(|l| &l.1).collect::<Vec<_>>(),
                        theirs.iter().map(|l| &l.1).collect::<Vec<_>>(),
                        ours.iter().map(|l| l.2).collect::<Vec<_>>(),
                        theirs.iter().map(|l| l.2).collect::<Vec<_>>()
                    )
                });
                continue;
            }
            let b = &row["box"];
            if (p.width - b["width"].as_f64().unwrap()).abs() > 0.01 {
                failures.push(format!("{id}: {}pt wide, LaTeX's {}", p.width, b["width"]));
            }
            if known {
                continue;
            }
            // the first baseline, then each gap between baselines
            let mut off = vec![(ours[0].0 - theirs[0].0).abs() > 0.35];
            for k in 1..ours.len() {
                let tol = if ours[k - 1].3 || ours[k].3 { 1.2 } else { 0.3 };
                off.push(((ours[k].0 - ours[k - 1].0) - (theirs[k].0 - theirs[k - 1].0)).abs() > tol);
            }
            let fractions = ours.iter().filter(|l| l.3).count() as f64;
            let total = |h: f64, d: f64| h + d;
            let (h, d) = (b["height"].as_f64().unwrap(), b["depth"].as_f64().unwrap());
            if off.iter().any(|&o| o) || (total(p.height, p.depth) - total(h, d)).abs() > 0.6 + 1.2 * fractions {
                failures.push(format!(
                    "{id}: box {:.3}+{:.3} against LaTeX's {h}+{d}; baselines {:?} against {:?}",
                    p.height,
                    p.depth,
                    ours.iter().map(|l| l.0).collect::<Vec<_>>(),
                    theirs.iter().map(|l| l.0).collect::<Vec<_>>()
                ));
            }
        }
        assert_eq!(n, fixture.lines().count(), "every box converts");
        assert!(failures.is_empty(), "{} of {n}:\n{}", failures.len(), failures.join("\n"));
    }
}
