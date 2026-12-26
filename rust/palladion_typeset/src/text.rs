//! Plain text: set in a linked family or an author's own faces, optionally wrapped to a width;
//! provenance is each glyph's byte range in the request's text.
use kurbo::Affine;
use typst::layout::{Abs, Em, Frame, FrameItem, Point};
use typst::text::TextItem;
use unicode_normalization::char::decompose_canonical;

use crate::faces::{Align, Family, Setting};
use crate::frame::{self, Output, RawItem};
use crate::math::{MAX_SOURCE_BYTES, compile, page_setup};
use crate::runs::{self, Run};
use crate::world::{self, EM_PT, MINUS, SANS, TEXT_FAMILY};
use crate::{ErrorKind, NONE, TextRequest, TsError, Typeset};

/// The form of a character Unicode decomposes as `<super>`, `<sub>` or `<fraction>`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) enum Script {
    Super,
    Sub,
    Fraction,
}

/// A character `\text{}` sets from its decomposition (`script_char_in` for its face,
/// Palladion Text).
pub(crate) fn script_char(c: char) -> Option<(Script, &'static str)> {
    script_char_in(c, &Setting::linked(TEXT_FAMILY))
}

/// A character a text sets from its decomposition: its form and its base
/// (for a fraction, numerator, U+2044 and denominator). The vulgar fractions ¼ ½ ¾ keep
/// the face's own glyphs, and so does a letter or symbol in its own right (category Lo or
/// So: ª º ™ ℠) that a face the text draws from covers. Decomposing
/// is the LaTeX faces' rule: another family draws every character it or a face it falls back
/// to has, as Pango does, and decomposes only what none has. An author's face decomposes what
/// it lacks and has the base of: its own figure raised is of its design, a borrowed one isn't.
fn script_char_in(c: char, setting: &Setting) -> Option<(Script, &'static str)> {
    let t = crate::script_chars_table::SCRIPT_CHARS;
    let (_, kind, base, keep) = t[t.binary_search_by_key(&c, |e| e.0).ok()?];
    let first = setting.first();
    if matches!(first, Family::Own(..)) && !first.has(c) && base.chars().all(|b| b == '\u{2044}' || first.has(b)) {
        return Some((kind, base));
    }
    if matches!(c, '¼' | '½' | '¾') || (keep || !setting.is_latex()) && setting.covers(c) {
        return None;
    }
    Some((kind, base))
}

/// The pieces that set a script character: `(markup before, base characters, markup
/// after)` for each raised or lowered run, and the bare characters between them (a
/// fraction's slash). `base` is written by the caller in its own escaping, each base
/// character attributed to the source character.
pub(crate) fn script_pieces(kind: Script, base: &'static str) -> Vec<(Option<Script>, &'static str)> {
    match kind {
        Script::Super | Script::Sub => vec![(Some(kind), base)],
        Script::Fraction => {
            let (num, den) = base.split_once('\u{2044}').unwrap_or((base, ""));
            let mut v = vec![(Some(Script::Super), num), (None, &base[num.len()..num.len() + 3])];
            if !den.is_empty() {
                v.push((Some(Script::Sub), den));
            }
            v
        }
    }
}

/// How far over the line's baseline the run of a script character is set, in the em about it.
fn raised(kind: Script) -> f64 {
    let s = world::script_shift();
    if kind == Script::Super { s.up } else { -s.down }
}

/// The call that raises or lowers what follows it in markup, up to `]`.
pub(crate) fn shift_open(kind: Script) -> String {
    let s = world::script_shift();
    let baseline = -raised(kind);
    let f = if kind == Script::Super { "super" } else { "sub" };
    format!("#std.{f}(typographic: false, size: {}em, baseline: {}em)[", s.size, baseline)
}

/// A Typst string literal holding `s` verbatim.
fn literal(s: &str) -> String {
    let mut out = String::with_capacity(s.len() + 2);
    out.push('"');
    for c in s.chars() {
        match c {
            '\\' => out.push_str("\\\\"),
            '"' => out.push_str("\\\""),
            '\n' => out.push_str("\\n"),
            '\t' => out.push_str("\\t"),
            '\r' => out.push_str("\\r"),
            c if c.is_control() => out.push_str(&format!("\\u{{{:x}}}", c as u32)),
            c => out.push(c),
        }
    }
    out.push('"');
    out
}

/// A stretch of the document's body and the source it sets: a string literal holding
/// source text verbatim from `src.0` (`plain`), or one base character of a rewritten
/// script character whose every glyph carries that character's range `src`, set `raised` em over the
/// baseline of what is about it.
struct Piece {
    doc: std::ops::Range<usize>,
    src: (u32, u32),
    plain: bool,
    raised: f64,
}

/// A glyph as the layout stands it, the source it draws, and the baselines of its run and of its line.
struct Placed {
    item: RawItem,
    source: Option<(u32, u32)>,
    on_run: f64,
    on_line: f64,
    /// The space that sets it apart from the letter after it.
    after: f64,
}

/// Leaves each glyph's advance without the space after it. The layout put that after the last glyph of every letter but the
/// one a line ends with.
fn own_widths(placed: &mut [Placed]) {
    if placed.iter().all(|p| p.after == 0.0) {
        return;
    }
    let mut ends: Vec<(f64, f64, usize)> = Vec::new(); // of each line its baseline, and where its last glyph stands
    let last: Vec<bool> = (0..placed.len()).map(|i| placed.get(i + 1).is_none_or(|n| n.source.map(|s| s.0) != placed[i].source.map(|s| s.0))).collect();
    for (i, p) in placed.iter().enumerate().filter(|(i, _)| last[*i]) {
        let (y, x) = (p.on_line, p.item.transform[4]);
        match ends.iter_mut().find(|l| (l.0 - y).abs() < 1e-3) {
            Some(l) if x >= l.1 => (l.1, l.2) = (x, i),
            Some(_) => {}
            None => ends.push((y, x, i)),
        }
    }
    for (i, p) in placed.iter_mut().enumerate() {
        if last[i] && !ends.iter().any(|l| l.2 == i) {
            p.item.advance -= p.after;
        }
    }
}

impl Placed {
    /// The glyph, and the baseline of what a line along it follows: the run the line is within, or the text's line.
    fn on(&self, run: Option<&Run>) -> (&RawItem, f64) {
        (&self.item, if run.is_some() { self.on_run } else { self.on_line })
    }
}

/// A stretch of a text in one style: its bytes, and the run it is, or `None` where it has the text's own.
type Stretch<'a> = (std::ops::Range<usize>, Option<&'a Run>);

/// `text` cut where the style changes.
fn stretches<'a>(text: &str, setting: &'a Setting) -> Result<Vec<Stretch<'a>>, TsError> {
    let mut out = Vec::new();
    let mut at = 0;
    for run in &setting.runs {
        let bytes = runs::bytes(text, &run.chars).map_err(|e| TsError::new(ErrorKind::Invalid, format!("text-runs: {e}")))?;
        if at < bytes.start {
            out.push((at..bytes.start, None));
        }
        at = bytes.end;
        out.push((bytes, Some(run)));
    }
    if at < text.len() {
        out.push((at..text.len(), None));
    }
    Ok(out)
}

/// The body that sets `text`: one string literal when no character is rewritten and no part has
/// a style of its own (the body text has always had), else literals between the calls that raise or lower the
/// script characters' bases and those that style the runs; with the pieces that map the document back to the source.
fn body(text: &str, stretches: &[Stretch], t: &TextRequest, weight: u16, setting: &Setting) -> (String, Vec<Piece>) {
    let mut out = String::new();
    let mut pieces = Vec::new();
    let lit = |out: &mut String, pieces: &mut Vec<Piece>, s: &str, src: (u32, u32), plain: bool, raised: f64| {
        out.push('#');
        let at = out.len();
        out.push_str(&literal(s));
        pieces.push(Piece { doc: at..out.len(), src, plain, raised });
    };
    for (bytes, run) in stretches {
        if let Some(r) = run {
            out.push_str(&run_open(r, setting, &text[bytes.clone()], t, weight));
        }
        let setting = run.map_or(setting, |r| &r.setting);
        let mut at = bytes.start;
        for (i, c) in text[bytes.clone()].char_indices().map(|(i, c)| (bytes.start + i, c)) {
            let Some((kind, base)) = script_char_in(c, setting) else { continue };
            if at < i {
                lit(&mut out, &mut pieces, &text[at..i], (at as u32, i as u32), true, 0.0);
            }
            let src = (i as u32, (i + c.len_utf8()) as u32);
            for (shift, chars) in script_pieces(kind, base) {
                if let Some(k) = shift {
                    out.push_str(&shift_open(k));
                }
                lit(&mut out, &mut pieces, chars, src, false, shift.map_or(0.0, raised) * run.map_or(1.0, |r| r.size));
                if shift.is_some() {
                    out.push_str("];");
                }
            }
            at = i + c.len_utf8();
        }
        if at < bytes.end {
            lit(&mut out, &mut pieces, &text[at..bytes.end], (at as u32, bytes.end as u32), true, 0.0);
        }
        if run.is_some() {
            out.push_str("];");
        }
    }
    (out, pieces)
}

/// The call that sets what follows it, up to `]`, in the style of run `r`, which holds `words`. It is
/// shaped apart from what stands beside it whatever its style: a ligature does not cross its ends.
fn run_open(r: &Run, around: &Setting, words: &str, t: &TextRequest, weight: u16) -> String {
    let (weight, italic) = (r.weight.unwrap_or(weight), r.italic.unwrap_or(t.italic));
    let style = if italic { "italic" } else { "normal" };
    let mut out = format!(
        "#text(font: {}, weight: {weight}, style: \"{style}\", size: {}em, baseline: {}em",
        fonts(&r.setting, weight, italic, words),
        r.size,
        -r.rise / r.size
    );
    for (what, said) in faced(&r.setting, Some(around)) {
        out.push_str(&format!(", {what}: {said}"));
    }
    out.push_str(")[");
    out
}

/// The features by which a face draws letters as one, or by what stands beside them, and whether they are on as it comes.
const JOINING: [(&str, u32); 4] = [("liga", 1), ("clig", 1), ("calt", 1), ("dlig", 0)];

/// A setting's features, its places on its face's axes and the space between its letters, as Typst's `text` takes them;
/// `around` is the text's own, for a run in it, which has what the run says nothing of. Letters that are set apart are not
/// drawn as one, unless the text asks for the feature that does it.
fn faced(setting: &Setting, around: Option<&Setting>) -> Vec<(&'static str, String)> {
    let mut out = Vec::new();
    let spaced = setting.letter_spacing != 0.0;
    let changes = spaced || around.is_some_and(|a| a.letter_spacing != 0.0);
    let named = |tag: &str| setting.features.iter().chain(around.iter().flat_map(|a| &a.features)).any(|(said, _)| said == tag);
    let joining = JOINING.iter().filter(|(tag, _)| changes && !named(tag)).map(|(tag, on)| (*tag, if spaced { 0 } else { *on }));
    let on: Vec<String> = joining.chain(setting.features.iter().map(|(tag, v)| (&**tag, *v))).map(|(tag, v)| format!("\"{tag}\": {v}")).collect();
    if !on.is_empty() {
        out.push(("features", format!("({})", on.join(", "))));
    }
    if changes {
        out.push(("tracking", format!("{}em", setting.letter_spacing)));
    }
    if !setting.axes.is_empty() {
        let at: Vec<String> = setting.axes.iter().map(|(tag, v)| format!("\"{tag}\": {v:?}")).collect();
        out.push(("variations", format!("({})", at.join(", "))));
    }
    out
}

fn setting(t: &TextRequest) -> Result<Setting, TsError> {
    Setting::parse(t.family.unwrap_or("")).map_err(|e| TsError::new(ErrorKind::Invalid, e))
}

/// A letter of a script written from right to left.
fn is_leftward(c: char) -> bool {
    matches!(c, '\u{590}'..='\u{8ff}' | '\u{fb1d}'..='\u{fdff}' | '\u{fe70}'..='\u{feff}' | '\u{10800}'..='\u{10fff}' | '\u{1e800}'..='\u{1efff}')
        && c.is_alphabetic()
}

/// Typst's `font` argument for `text`: a LaTeX family by its name (Typst's own fallback, among
/// its world's two faces), another setting as the list of families it takes its characters
/// from, and nothing past them.
///
/// Bold text takes operators and relations from Noto Sans Mono's bold before the maths face,
/// which has one weight. Its arrows it doesn't, since they are small to fit a cell.
fn fonts(setting: &Setting, weight: u16, italic: bool, text: &str) -> String {
    let first = setting.first().name();
    if setting.is_latex() {
        return format!("\"{first}\"");
    }
    let lends = |name: &'static str| (!setting.families.iter().any(|f| f.name() == name)).then_some(Family::Linked(name));
    let entry = |f: &Family| entry(f, setting, italic, text);
    let mut list: Vec<String> = setting.families.iter().map(entry).collect();
    list.extend(lends(SANS).as_ref().map(entry));
    // 550 is where Typst goes from a family's 400 to its 700
    let mono = |c: &char| {
        (weight > 550 && ('\u{2200}'..='\u{22ff}').contains(c) || *c == MINUS)
            && world::own_glyph(*c, world::MONO_FAMILY)
            && !Family::Linked(SANS).draws(*c, italic)
    };
    if let Some(class) = class(text.chars().filter(mono)) {
        list.push(format!("(name: \"{}\", covers: regex(\"[{class}]\"))", world::MONO_FAMILY));
    }
    list.extend(world::FALLBACK.into_iter().filter(|f| *f != SANS).filter_map(lends).map(|f| entry(&f)));
    // Typst draws the empty box, which is how a character no face has is found out, only in a
    // family without `covers`
    list.push(format!("\"{first}\""));
    format!("({}), fallback: false", list.join(", "))
}

/// A family in a font list. Shaping draws a character the family lacks from the characters
/// it decomposes to where the family has those: ≠ as an equals sign with a loose stroke over
/// it. Where another family of the list has the character whole, it is left to that one. Only
/// characters `text` has are named, since Typst compiles the pattern with each document
/// (about 0.3 ms).
fn entry(family: &Family, setting: &Setting, italic: bool, text: &str) -> String {
    let left_out = |c: char| {
        let mut parts = 0;
        decompose_canonical(c, |_| parts += 1);
        !family.draws(c, italic) && (family.has(c) || parts > 1 && setting.covers(c))
    };
    let name = family.name();
    match class(text.chars().filter(|&c| !c.is_ascii() && left_out(c))) {
        Some(left) => format!("(name: \"{name}\", covers: regex(\"[^{left}]\"))"),
        None => format!("\"{name}\""),
    }
}

/// Characters as a pattern's class holds them, each once; `None` where there are none.
fn class(chars: impl Iterator<Item = char>) -> Option<String> {
    let chars: std::collections::BTreeSet<char> = chars.collect();
    let class: String = chars.iter().map(|c| format!("\\u{{{:x}}}", u32::from(*c))).collect();
    (!class.is_empty()).then_some(class)
}

fn document(t: &TextRequest, setting: &Setting, stretches: &[Stretch], wrap: Option<f64>) -> Result<(String, Vec<Piece>), TsError> {
    if t.text.len() > MAX_SOURCE_BYTES {
        return Err(TsError::new(
            ErrorKind::Limit,
            format!("text is {} bytes; the limit is {MAX_SOURCE_BYTES}", t.text.len()),
        ));
    }
    let weight = if t.weight == 0 { 400 } else { t.weight };
    if !(1..=1000).contains(&weight) {
        return Err(TsError::new(ErrorKind::Invalid, format!("weight {weight} is outside 1-1000")));
    }
    let style = if t.italic { "italic" } else { "normal" };
    let (body, mut pieces) = body(t.text, stretches, t, weight, setting);
    let wrap = match wrap {
        // zero is a layout's min-content measure: every break taken
        Some(w) if w.is_finite() && w >= 0.0 => Some(w),
        Some(w) if !w.is_finite() || w < 0.0 => {
            return Err(TsError::new(ErrorKind::Invalid, format!("wrap width {w} em")));
        }
        _ => None,
    };
    let placed = match wrap {
        // A positive width wraps; the smallest width Typst accepts stands for zero.
        // The width gets `wrap_slack`: Typst keeps a line whole only within about 1e-6 pt
        // of the block's width, and a width read back from a setting's f32 width rounds
        // either way by a few 1e-6 pt, which would break that setting's own longest line.
        Some(w) => format!("#block(width: {}pt)[{body}]", ((w + f64::from(wrap_slack(w as f32))) * EM_PT).max(0.01)),
        None => format!("#box[{body}]"),
    };
    // Pango's text (Manim's `Text`) puts its lines' baselines MANIM_LINE_GAP apart in every
    // face; Typst puts them a line's top edge plus the leading apart. A face other than the
    // LaTeX ones states its top edge as its own cap height, so a line drawn wholly from a
    // face it borrows from is as tall, and the leading that makes the gap. The LaTeX faces
    // keep the document's.
    let mut more = String::new();
    if setting.line_height.is_some() || !setting.is_latex() {
        let cap = setting.cap_height();
        let height = setting.line_height.unwrap_or(MANIM_LINE_GAP);
        more = format!("#set text(top-edge: {cap}em)\n#set par(leading: {}em)\n", height - cap);
    }
    for (what, said) in faced(setting, None) {
        more.push_str(&format!("#set text({what}: {said})\n"));
    }
    // its direction is that of its first letter, as Pango takes it and Unicode advises (UAX 9, P2)
    if t.text.chars().find(|c| c.is_alphabetic()).is_some_and(is_leftward) {
        more.push_str("#set text(dir: rtl)\n");
    }
    if let Some(align) = setting.align {
        let side = match align {
            Align::Left => "left",
            Align::Center => "center",
            Align::Right => "right",
        };
        more.push_str(&format!("#set align({side})\n"));
    }
    let head = format!(
        "{}#set smartquote(enabled: false)\n#set text(font: {}, weight: {weight}, style: \"{style}\")\n{more}",
        page_setup(),
        fonts(setting, weight, t.italic, t.text)
    );
    let at = head.len() + placed.find(&body).expect("the body is placed");
    for p in &mut pieces {
        p.doc = p.doc.start + at..p.doc.end + at;
    }
    Ok((format!("{head}{placed}\n"), pieces))
}

/// The distance between the baselines of a text's lines, in em, in Manim CE 0.20.1's `Text`
/// at its default `line_spacing`: lines placed (1 + 0.3) * font_size / 4.8 apart, where an em is
/// font_size / 4.8 pt at 96 dpi, font_size / 3.6 (`DEFAULT_LINE_SPACING_SCALE` 0.3,
/// `TEXT2SVG_ADJUSTMENT_FACTOR` 4.8; ManimPango's `text2svg` moves to each line's start).
pub(crate) const MANIM_LINE_GAP: f64 = 1.3 * 3.6 / 4.8;

/// How far, in em, a line may exceed a wrap width `w` and still fit it: 1e-4 em, or
/// 2e-7 of the width where that is more. Above an f32 width's rounding (at most 6e-8 of
/// it) at every size, far below any piece of text.
pub(crate) fn wrap_slack(w: f32) -> f32 {
    (w.abs() * 2e-7).max(1e-4)
}

/// How wide a run is up to its last letter: the spaces a line ends with hang over. A run of spaces
/// alone reaches its beginning, where the letters before it end.
fn lettered(t: &TextItem) -> Abs {
    let spaces = t.glyphs.iter().rev().take_while(|g| t.text[g.range()].chars().all(char::is_whitespace));
    let over: Em = spaces.map(|g| g.x_advance).sum();
    if over == Em::zero() { t.width() } else { t.width() - over.at(t.size) }
}

/// First baseline (page y, pt), the left and right ends of what the letters of the lines reach, and
/// the right end with the spaces after them.
fn metrics(f: &Frame, at: Point, first: &mut Option<f64>, left: &mut f64, right: &mut [f64; 2]) {
    for (p, it) in f.items() {
        let pos = at + *p;
        match it {
            FrameItem::Group(g) => metrics(&g.frame, pos, first, left, right),
            FrameItem::Text(t) => {
                let y = pos.y.to_pt();
                *first = Some(first.map_or(y, |b: f64| b.min(y)));
                *left = left.min(pos.x.to_pt());
                *right = [right[0].max((pos.x + lettered(t)).to_pt()), right[1].max((pos.x + t.width()).to_pt())];
            }
            _ => {}
        }
    }
}

pub(crate) fn typeset(t: &TextRequest) -> Result<Typeset, TsError> {
    typeset_at(t, t.wrap.map(f64::from))
}

/// Typeset text at a wrap width in em (`None`: unwrapped).
pub(crate) fn typeset_at(t: &TextRequest, wrap: Option<f64>) -> Result<Typeset, TsError> {
    let setting = setting(t)?;
    let stretches = stretches(t.text, &setting)?;
    let (doc, pieces) = document(t, &setting, &stretches, wrap)?;
    let leftward = t.text.chars().any(is_leftward);
    let w = world::shared().text_world(&setting, doc);
    let doc = compile(&w)?;
    let page = &doc.pages()[0].frame;
    let mut first = None;
    let (mut left, mut right) = (f64::INFINITY, [0.0; 2]);
    metrics(page, Point::zero(), &mut first, &mut left, &mut right);
    // spaces alone are as wide as they are
    let right = if t.text.trim().is_empty() { right[1] } else { right[0] };
    // lines that stand to one another are as wide together as the longest, however wide the room is
    let left = if setting.align.is_some() && left.is_finite() { left } else { 0.0 };
    // The highest run is not on the first line's baseline where it is a raised script, or a mark
    // that its face stands over a letter or over another mark: the box or block that holds the text
    // states that line's.
    let held = page.items().find_map(|(p, it)| if let FrameItem::Group(g) = it { Some((p, g)) } else { None });
    if let Some((p, g)) = held.filter(|(_, g)| g.frame.has_baseline()) {
        let line = (p.y + g.frame.baseline()).to_pt();
        if pieces.iter().any(|p| !p.plain) || first.is_none_or(|y| (y - line).abs() > 1e-6) {
            first = Some(line);
        }
    }
    let base = first.unwrap_or(0.0);
    let origin = Point::new(typst::layout::Abs::pt(left), typst::layout::Abs::pt(base));
    let mut raw = Vec::new();
    frame::collect(page, Affine::IDENTITY, &Output { origin, em: EM_PT, tex: false }, &mut raw).map_err(|e| match setting.files() {
        // a face of the author's is named, since another file may have the character
        Some(files) => TsError { message: e.message.replacen("no linked font", &format!("neither {files} nor a linked font"), 1), ..e },
        None => e,
    })?;
    let height = page.height().to_pt();
    // a glyph's span names the literal it was set from, and its place in that text
    let spans = crate::math::span_table(&w);
    let by_doc: std::collections::HashMap<_, _> = pieces.iter().map(|p| (p.doc.clone(), p)).collect();
    let mut placed: Vec<_> = raw.into_iter().map(|item| {
        let piece = spans.get(&item.span).and_then(|r| by_doc.get(r));
        let source = piece.map(|p| {
            if p.plain {
                let s = p.src.0 + u32::from(item.span_off);
                (s, (s + item.text_range.len() as u32).min(p.src.1))
            } else {
                p.src
            }
        });
        let at = source.map_or(0, |s| s.0 as usize);
        let run = stretches.iter().find(|(b, _)| b.contains(&at)).and_then(|(_, r)| *r);
        let on_run = item.base - piece.map_or(0.0, |p| p.raised);
        let joined = source.is_some_and(|s| t.text[s.0 as usize..].chars().next().is_some_and(typst_layout::is_joined));
        let em = if piece.is_some_and(|p| p.raised != 0.0) { world::script_shift().size } else { 1.0 } * run.map_or(1.0, |r| r.size);
        let after = if joined { 0.0 } else { run.map_or(setting.letter_spacing, |r| r.setting.letter_spacing) * em };
        Placed { item, source, on_run, on_line: on_run - run.map_or(0.0, |r| r.rise), after }
    }).collect();
    own_widths(&mut placed);
    if leftward {
        // in the order it is read, not the one its runs stand in from left to right
        placed.sort_by_key(|p| p.source.map_or(u32::MAX, |s| s.0));
    }
    let mut width = (right - left) / EM_PT;
    if let Some(align @ (Align::Center | Align::Right)) = setting.align {
        // from letter to letter: the spaces a line begins or ends with hang over
        let mut lines: Vec<[f64; 3]> = Vec::new();
        let on = |l: &[f64; 3], y: f64| (l[0] - y).abs() < 1e-3;
        for p in placed.iter().filter(|p| p.item.advance > 0.0) {
            let (y, a, b) = (p.on_line, p.item.transform[4], p.item.transform[4] + p.item.advance);
            match lines.iter_mut().find(|l| on(l, y)) {
                Some(l) => *l = [l[0], l[1].min(a), l[2].max(b)],
                None => lines.push([y, a, b]),
            }
        }
        width = lines.iter().map(|l| l[2] - l[1]).fold(0.0, f64::max);
        for p in &mut placed {
            if let Some(l) = lines.iter().find(|l| on(l, p.on_line)) {
                let over = width - (l[2] - l[1]);
                p.item.transform[4] += if matches!(align, Align::Right) { over } else { over / 2.0 } - l[1];
            }
        }
    }
    let mut ts = Typeset::new(width, base / EM_PT, (height - base) / EM_PT);
    let marks = setting.marks.iter().map(|m| {
        let bytes = runs::bytes(t.text, &m.chars).map_err(|e| TsError::new(ErrorKind::Invalid, format!("text-decoration: {e}")))?;
        let within = |r: &std::ops::Range<usize>| r.start <= bytes.start && bytes.end <= r.end;
        // it follows the run it is within, or the line
        let of = stretches.iter().find(|(b, _)| within(b)).and_then(|(_, r)| *r);
        let letters: Vec<_> = placed.iter().filter(|p| p.source.is_some_and(|s| bytes.contains(&(s.0 as usize)))).map(|p| p.on(of)).collect();
        // a space at its end has a line under it as one within it has, up to the letter that follows
        let on = t.text[bytes.clone()].ends_with(char::is_whitespace);
        let next = placed.iter().find(|p| on && p.source.is_some_and(|s| s.0 as usize >= bytes.end)).map(|p| p.on(of));
        let (face, scale) = of.map_or((&setting, 1.0), |r| (&r.setting, r.size));
        Ok((m.item(&letters, next, face, scale), (bytes.start as u32, bytes.end as u32)))
    }).collect::<Result<Vec<_>, TsError>>()?;
    for p in placed {
        ts.push(p.item, NONE, p.source);
    }
    // after every letter, so that a letter has the same number with them and without
    for (item, source) in marks {
        if let Some(item) = item {
            ts.push(item, NONE, Some(source));
        }
    }
    Ok(ts)
}

