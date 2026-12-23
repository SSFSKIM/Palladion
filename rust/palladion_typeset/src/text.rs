//! Plain text: set in a linked family or an author's own faces, optionally wrapped to a width;
//! provenance is each glyph's byte range in the request's text.
use kurbo::Affine;
use typst::layout::{Frame, FrameItem, Point};
use unicode_normalization::char::decompose_canonical;

use crate::faces::{Family, Setting};
use crate::frame::{self, Output};
use crate::math::{MAX_SOURCE_BYTES, compile, page_setup};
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

/// The call that raises or lowers what follows it in markup, up to `]`.
pub(crate) fn shift_open(kind: Script) -> String {
    let s = world::script_shift();
    let baseline = if kind == Script::Super { -s.up } else { s.down };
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
/// script character whose every glyph carries that character's range `src`.
struct Piece {
    doc: std::ops::Range<usize>,
    src: (u32, u32),
    plain: bool,
}

/// The body that sets `text`: one string literal when no character is rewritten (the
/// body text has always had), else literals between the calls that raise or lower the
/// script characters' bases, with the pieces that map the document back to the source, as a
/// text that runs from right to left has them too: its runs are not in the source's order.
fn body(text: &str, setting: &Setting, leftward: bool) -> (String, Option<Vec<Piece>>) {
    if !leftward && !text.chars().any(|c| script_char_in(c, setting).is_some()) {
        return (format!("#{}", literal(text)), None);
    }
    let mut out = String::new();
    let mut pieces = Vec::new();
    let lit = |out: &mut String, pieces: &mut Vec<Piece>, s: &str, src: (u32, u32), plain: bool| {
        out.push('#');
        let at = out.len();
        out.push_str(&literal(s));
        pieces.push(Piece { doc: at..out.len(), src, plain });
    };
    let mut run = 0;
    for (i, c) in text.char_indices() {
        let Some((kind, base)) = script_char_in(c, setting) else { continue };
        if run < i {
            lit(&mut out, &mut pieces, &text[run..i], (run as u32, i as u32), true);
        }
        let src = (i as u32, (i + c.len_utf8()) as u32);
        for (shift, chars) in script_pieces(kind, base) {
            if let Some(k) = shift {
                out.push_str(&shift_open(k));
            }
            lit(&mut out, &mut pieces, chars, src, false);
            if shift.is_some() {
                out.push_str("];");
            }
        }
        run = i + c.len_utf8();
    }
    if run < text.len() {
        lit(&mut out, &mut pieces, &text[run..], (run as u32, text.len() as u32), true);
    }
    (out, Some(pieces))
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

fn document(t: &TextRequest, setting: &Setting, wrap: Option<f64>) -> Result<(String, Option<Vec<Piece>>), TsError> {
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
    let leftward = t.text.chars().any(is_leftward);
    let (body, mut pieces) = body(t.text, setting, leftward);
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
    if !setting.features.is_empty() {
        let on: Vec<String> = setting.features.iter().map(|(tag, v)| format!("\"{tag}\": {v}")).collect();
        more.push_str(&format!("#set text(features: ({}))\n", on.join(", ")));
    }
    if !setting.axes.is_empty() {
        let at: Vec<String> = setting.axes.iter().map(|(tag, v)| format!("\"{tag}\": {v:?}")).collect();
        more.push_str(&format!("#set text(variations: ({}))\n", at.join(", ")));
    }
    // its direction is that of its first letter, as Pango takes it and Unicode advises (UAX 9, P2)
    if leftward && t.text.chars().find(|c| c.is_alphabetic()).is_some_and(is_leftward) {
        more.push_str("#set text(dir: rtl)\n");
    }
    let head = format!(
        "{}#set smartquote(enabled: false)\n#set text(font: {}, weight: {weight}, style: \"{style}\")\n{more}",
        page_setup(),
        fonts(setting, weight, t.italic, t.text)
    );
    let at = head.len() + placed.find(&body).expect("the body is placed");
    for p in pieces.iter_mut().flatten() {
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

/// First baseline (page y, pt) and the right end of the longest line.
fn metrics(f: &Frame, at: Point, first: &mut Option<f64>, right: &mut f64) {
    for (p, it) in f.items() {
        let pos = at + *p;
        match it {
            FrameItem::Group(g) => metrics(&g.frame, pos, first, right),
            FrameItem::Text(t) => {
                let y = pos.y.to_pt();
                *first = Some(first.map_or(y, |b: f64| b.min(y)));
                *right = right.max((pos.x + t.width()).to_pt());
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
    let (doc, pieces) = document(t, &setting, wrap)?;
    let leftward = t.text.chars().any(is_leftward);
    let w = world::shared().text_world(&setting, doc);
    let doc = compile(&w)?;
    let page = &doc.pages()[0].frame;
    let mut first = None;
    let mut right = 0.0f64;
    metrics(page, Point::zero(), &mut first, &mut right);
    // The highest run is not on the first line's baseline where it is a raised script, or a mark
    // that its face stands over a letter or over another mark: the box or block that holds the text
    // states that line's.
    let held = page.items().find_map(|(p, it)| if let FrameItem::Group(g) = it { Some((p, g)) } else { None });
    if let Some((p, g)) = held.filter(|(_, g)| g.frame.has_baseline()) {
        let line = (p.y + g.frame.baseline()).to_pt();
        if pieces.is_some() || first.is_none_or(|y| (y - line).abs() > 1e-6) {
            first = Some(line);
        }
    }
    let base = first.unwrap_or(0.0);
    let origin = Point::new(typst::layout::Abs::zero(), typst::layout::Abs::pt(base));
    let mut raw = Vec::new();
    frame::collect(page, Affine::IDENTITY, &Output { origin, em: EM_PT, tex: false }, &mut raw).map_err(|e| match setting.files() {
        // a face of the author's is named, since another file may have the character
        Some(files) => TsError { message: e.message.replacen("no linked font", &format!("neither {files} nor a linked font"), 1), ..e },
        None => e,
    })?;
    let height = page.height().to_pt();
    let mut ts = Typeset::new(right / EM_PT, base / EM_PT, (height - base) / EM_PT);
    if let Some(pieces) = pieces {
        // a glyph's span names the literal it was set from, and its place in that text
        let spans = crate::math::span_table(&w);
        let by_doc: std::collections::HashMap<_, _> = pieces.iter().map(|p| (p.doc.clone(), p)).collect();
        let mut placed: Vec<_> = raw.into_iter().map(|item| {
            let source = spans.get(&item.span).and_then(|r| by_doc.get(r)).map(|p| {
                if p.plain {
                    let s = p.src.0 + u32::from(item.span_off);
                    (s, (s + item.text_range.len() as u32).min(p.src.1))
                } else {
                    p.src
                }
            });
            (item, source)
        }).collect();
        if leftward {
            // in the order it is read, not the one its runs stand in from left to right
            placed.sort_by_key(|(_, source)| source.map_or(u32::MAX, |s| s.0));
        }
        for (item, source) in placed {
            ts.push(item, NONE, source);
        }
        return Ok(ts);
    }
    // Each text run is a contiguous slice of the source, in reading order.
    let mut cursor = 0usize;
    let mut run_start: Option<(u32, usize)> = None; // (run, its offset in the source)
    let src = t.text;
    for item in raw {
        let text = item.run_text.clone();
        let key = item.run_id;
        let base = match run_start {
            Some((k, b)) if k == key => Some(b),
            _ => {
                let found = src.get(cursor..).and_then(|rest| rest.find(&*text)).map(|p| cursor + p);
                if let Some(b) = found {
                    cursor = b + text.len();
                }
                run_start = found.map(|b| (key, b));
                found
            }
        };
        let source = base.map(|b| ((b + item.text_range.start) as u32, (b + item.text_range.end) as u32));
        ts.push(item, NONE, source);
    }
    Ok(ts)
}

