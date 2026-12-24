//! What a text's font string says of parts of the text (`include/palladion_typeset.h`, Fonts): characters set in a
//! style of their own, and lines drawn along some.
use std::ops::Range;
use std::sync::Arc;

use kurbo::{Affine, BezPath, Cap, Stroke, StrokeOpts};
use unicode_segmentation::UnicodeSegmentation;

use crate::faces::{Setting, list};
use crate::frame::{Ink, RawItem};
use crate::outline::Path;

/// Characters set in a style of their own.
#[derive(Clone)]
pub(crate) struct Run {
    /// Characters of the text (Unicode scalar values), the first and the one after the last.
    pub chars: Range<usize>,
    /// The text's own setting with what the run states in place of it.
    pub setting: Setting,
    pub weight: Option<u16>,
    pub italic: Option<bool>,
    /// Its em, in the text's.
    pub size: f64,
    /// How far its baseline is over the line's, in the text's em.
    pub rise: f64,
}

/// A line drawn along some characters.
#[derive(Clone)]
pub(crate) struct Mark {
    pub chars: Range<usize>,
    at: At,
    how: How,
}

#[derive(Clone, Copy)]
pub(crate) enum At {
    Under,
    Over,
    Through,
}

#[derive(Clone, Copy)]
enum How {
    Single,
    Double,
    Wavy,
}

fn number(value: &str, ok: impl Fn(f64) -> bool) -> Option<f64> {
    value.parse().ok().filter(|v: &f64| v.is_finite() && ok(*v))
}

/// The characters `4 9` names: from the fourth, counted from 0, to before the ninth.
fn chars(said: &str) -> Result<Range<usize>, String> {
    let parse = || {
        let (a, b) = said.split_once(' ')?;
        let (a, b) = (a.trim().parse().ok()?, b.trim().parse().ok()?);
        (a < b).then_some(a..b)
    };
    parse().ok_or_else(|| format!("{said:?}: characters are named by the first and the one after the last, 4 9"))
}

/// `"font-weight: 700; font-size: 1.2" 4 9, "" 12 13`, of a text whose own setting is `base`.
pub(crate) fn runs(value: &str, base: &Setting) -> Result<Vec<Run>, String> {
    let mut out: Vec<Run> = Vec::new();
    for (style, at) in list(value)? {
        let chars = chars(&at)?;
        if let Some(last) = out.last().filter(|r| r.chars.end > chars.start) {
            return Err(format!("{at:?} begins before the end of the one before it, at {}: they come in order, and none lies in another", last.chars.end));
        }
        let mut run = Run { chars, setting: base.clone(), weight: None, italic: None, size: 1.0, rise: 0.0 };
        let said = crate::css::declarations(&style)?;
        if said.iter().any(|(p, _)| p == "font-family") {
            // a face has axes and features of its own
            (run.setting.axes, run.setting.features) = (vec![], vec![]);
        }
        for (property, value) in &said {
            let bad = |why: &str| format!("{property}: {value}: {why}");
            match property.as_str() {
                "font-weight" => run.weight = Some(number(value, |v| (1.0..=1000.0).contains(&v)).ok_or_else(|| bad("a weight is from 1 to 1000"))? as u16),
                "font-style" => run.italic = Some(match value.as_str() {
                    "italic" => true,
                    "normal" => false,
                    _ => return Err(bad("normal or italic")),
                }),
                "font-size" => run.size = number(value, |v| v > 0.0).ok_or_else(|| bad("a number of em, above 0"))?,
                "baseline-shift" => run.rise = number(value, |_| true).ok_or_else(|| bad("a number of em"))?,
                _ if run.setting.take(property, value)? => {}
                _ => return Err(format!("a part of a text has no {property:?}")),
            }
        }
        // its own weight, where the text's is a place on the axis
        if let Some(w) = run.weight
            && !said.iter().any(|(p, v)| p == "font-variation-settings" && v.contains("wght"))
            && let Some(axis) = run.setting.axes.iter_mut().find(|(tag, _)| tag == "wght")
        {
            axis.1 = f64::from(w);
        }
        out.push(run);
    }
    Ok(out)
}

/// `"underline" 4 20, "line-through double" 7 9`.
pub(crate) fn marks(value: &str) -> Result<Vec<Mark>, String> {
    list(value)?
        .into_iter()
        .map(|(what, at)| {
            let (line, how) = what.split_once(' ').unwrap_or((&what, ""));
            let line = match line {
                "underline" => At::Under,
                "overline" => At::Over,
                "line-through" => At::Through,
                _ => return Err(format!("{what:?}: a line is an underline, an overline or a line-through")),
            };
            let how = match how.trim() {
                "" => How::Single,
                "double" => How::Double,
                "wavy" => How::Wavy,
                _ => return Err(format!("{what:?}: a line is single, double or wavy")),
            };
            Ok(Mark { chars: chars(&at)?, at: line, how })
        })
        .collect()
}

/// The bytes of `text` that hold its characters `chars`. A part of a cluster, what is drawn and read as
/// one (a letter with the marks over it, the pictures joined to one emoji), is no place to begin or end.
pub(crate) fn bytes(text: &str, chars: &Range<usize>) -> Result<Range<usize>, String> {
    let at = |n: usize| {
        let byte = text.char_indices().map(|(i, _)| i).chain([text.len()]).nth(n);
        byte.ok_or_else(|| format!("characters {} to {} of a text of {}", chars.start, chars.end, text.chars().count()))
    };
    let out = at(chars.start)?..at(chars.end)?;
    for (n, byte, says) in [(chars.start, out.start, "begin"), (chars.end, out.end, "end")] {
        if let Some((i, cluster)) = text.grapheme_indices(true).find(|(i, c)| *i < byte && byte < i + c.len()) {
            let first = text[..i].chars().count();
            return Err(format!(
                "characters {} to {} {says} at {n}, inside \"{cluster}\", which is drawn as one: it is characters {first} to {}",
                chars.start, chars.end, first + cluster.chars().count()
            ));
        }
    }
    Ok(out)
}

impl Mark {
    /// The item that draws the line along `letters`, the glyphs of its characters: one outline, with a
    /// piece for each line of the text they stand on, so that a text has as many items on whatever lines
    /// it is set. `None` where no letter is drawn. The line goes on to the letter `next`, where that is on the
    /// same line. `scale` is the em of what it follows, `face` its font.
    pub(crate) fn item(&self, letters: &[&RawItem], rises: &[f64], next: Option<&RawItem>, face: &Setting, scale: f64) -> Option<RawItem> {
        let mut lines: Vec<[f64; 3]> = Vec::new(); // baseline, left, right
        for (g, rise) in letters.iter().zip(rises) {
            if g.advance <= 0.0 {
                continue; // a mark over a letter
            }
            let (y, x0, x1) = (g.base - rise, g.transform[4], g.transform[4] + g.advance);
            match lines.iter_mut().find(|l| (l[0] - y).abs() < 1e-3) {
                Some(l) => *l = [l[0], l[1].min(x0), l[2].max(x1)],
                None => lines.push([y, x0, x1]),
            }
        }
        if let (Some(n), Some(l)) = (next, lines.last_mut())
            && (l[0] - n.base).abs() < 1e-3
        {
            l[2] = l[2].max(n.transform[4]);
        }
        let [y0, x0, _] = *lines.first()?;
        let (place, thick) = face.line_along(self.at);
        let (place, thick) = (place * scale, thick * scale);
        let mut path = BezPath::new();
        for [y, a, b] in &lines {
            let (y, a, b) = (y - y0 + place, a - x0, b - x0);
            match self.how {
                How::Single => rule(&mut path, a, b, y, thick),
                How::Double => {
                    // the second one is further from the letters
                    let further = if matches!(self.at, At::Under) { -2.0 } else { 2.0 };
                    rule(&mut path, a, b, y, thick);
                    rule(&mut path, a, b, y + further * thick, thick);
                }
                How::Wavy => wave(&mut path, a, b, y, thick),
            }
        }
        let first = letters.first()?;
        Some(RawItem {
            ink: Ink::Shape(Arc::new(Path::from_kurbo(&path, &Affine::IDENTITY))),
            transform: [1.0, 0.0, 0.0, 1.0, x0, y0],
            span_off: 0,
            text_range: 0..0,
            run_text: Arc::from(""),
            advance: 0.0,
            ..(*first).clone()
        })
    }
}

/// A rule from `a` to `b` about `y`, begun where the layout's own are (`frame::rule_outline`).
fn rule(path: &mut BezPath, a: f64, b: f64, y: f64, thick: f64) {
    let (y0, y1) = (y - thick / 2.0, y + thick / 2.0);
    path.move_to((b, y0));
    path.line_to((a, y0));
    path.line_to((a, y1));
    path.line_to((b, y1));
    path.close_path();
}

/// A wave of whole swings from `a` to `b` about `y`.
fn wave(path: &mut BezPath, a: f64, b: f64, y: f64, thick: f64) {
    let swings = ((b - a) / (3.0 * thick)).round().max(2.0) as usize;
    let half = (b - a) / swings as f64;
    let mut line = BezPath::new();
    line.move_to((a, y));
    for i in 0..swings {
        let (x, up) = (a + half * i as f64, if i % 2 == 0 { 2.0 } else { -2.0 } * thick);
        line.curve_to((x + half * 0.3642, y + up), (x + half * 0.6358, y + up), (x + half, y));
    }
    let pen = Stroke::new(thick).with_caps(Cap::Butt);
    path.extend(kurbo::stroke(line.elements().iter().copied(), &pen, &StrokeOpts::default(), thick * 0.02).elements().iter().copied());
}
