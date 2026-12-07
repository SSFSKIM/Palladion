//! Plain text: set in a bundled family, optionally wrapped to a width; provenance is
//! each glyph's byte range in the request's text.
use kurbo::Affine;
use typst::layout::{Frame, FrameItem, Point};

use crate::frame::{self, Output};
use crate::math::{MAX_SOURCE_BYTES, compile, page_setup};
use crate::world::{self, EM_PT, TEXT_FAMILY};
use crate::{ErrorKind, NONE, TextRequest, TsError, Typeset};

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

pub(crate) fn document(t: &TextRequest, wrap: Option<f64>) -> Result<String, TsError> {
    if t.text.len() > MAX_SOURCE_BYTES {
        return Err(TsError::new(
            ErrorKind::Limit,
            format!("text is {} bytes; the limit is {MAX_SOURCE_BYTES}", t.text.len()),
        ));
    }
    let family = t.family.filter(|f| !f.is_empty()).unwrap_or(TEXT_FAMILY);
    if !world::shared().has_family(family) || family.contains(['"', '\\']) {
        return Err(TsError::new(ErrorKind::Invalid, format!("no bundled font family {family:?}")));
    }
    let weight = if t.weight == 0 { 400 } else { t.weight };
    if !(100..=900).contains(&weight) {
        return Err(TsError::new(ErrorKind::Invalid, format!("weight {weight} is outside 100-900")));
    }
    let style = if t.italic { "italic" } else { "normal" };
    let body = literal(t.text);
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
        Some(w) => format!("#block(width: {}pt)[#{body}]", (w * EM_PT).max(0.01)),
        None => format!("#box[#{body}]"),
    };
    Ok(format!(
        "{}#set smartquote(enabled: false)\n#set text(font: \"{family}\", weight: {weight}, style: \"{style}\")\n{placed}\n",
        page_setup()
    ))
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
    let doc = document(t, wrap)?;
    let w = world::shared().world(doc);
    let doc = compile(&w)?;
    let page = &doc.pages()[0].frame;
    let mut first = None;
    let mut right = 0.0f64;
    metrics(page, Point::zero(), &mut first, &mut right);
    let base = first.unwrap_or(0.0);
    let origin = Point::new(typst::layout::Abs::zero(), typst::layout::Abs::pt(base));
    let mut raw = Vec::new();
    frame::collect(page, Affine::IDENTITY, &Output { origin, em: EM_PT }, &mut raw)?;
    let height = page.height().to_pt();
    let mut ts = Typeset::new(right / EM_PT, base / EM_PT, (height - base) / EM_PT);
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
