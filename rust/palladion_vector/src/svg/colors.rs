//! What a filter does to colours: a matrix or a function of each, put into the paints that have them.
//!
//! A filter's colour is a pixel's after its layers are mixed, and here each layer gets its own. That is the same where
//! nothing lies over anything, where all is opaque or clear, and where layers mix (a share of each, by alpha) and the
//! matrix does nothing but add up; elsewhere it is near, and said to be, or refused.
use std::collections::HashMap;
use std::sync::Arc;

use kurbo::{Rect, Shape as _};

use super::document::*;
use super::lower::*;
use super::noise;
use super::pixels::decode;
use crate::shape::FillRule;

/// Pictures of files with their pixels changed.
pub(super) struct Baked {
    /// Pixels that may still be changed.
    pub left: u64,
    /// By the file, and what was done to it. The file is held, so that its address stays its own.
    pub made: HashMap<(usize, String), (Arc<Vec<u8>>, Arc<Vec<u8>>)>,
}

/// What a primitive changes the pixels of pictures with.
pub(super) struct Brush<'a> {
    pub baked: &'a mut Baked,
    pub noises: &'a HashMap<Vec<u8>, Noise>,
    /// The primitive, in words of its own: what is done to a picture twice is done once.
    pub by: String,
}

impl Brush<'_> {
    /// The picture with each pixel, red, green, blue and straight alpha, put through `f`. `None` where the file can't be
    /// read, or was one too many.
    fn paint(&mut self, p: &Pixels, how: &str, mut f: impl FnMut([u8; 4]) -> [u8; 4]) -> Option<Pixels> {
        let name = (Arc::as_ptr(&p.data) as usize, format!("{} {how}", self.by));
        let data = match self.baked.made.get(&name) {
            Some((_, made)) => Arc::clone(made),
            None => {
                // One of the file's own noises may still be to draw.
                let drawn = self.noises.get(&*p.data).map(|n| n.plan.draw());
                let mut picture = decode(p.media_type, drawn.as_ref().unwrap_or(&p.data), self.baked.left)?;
                self.baked.left -= u64::from(picture.width) * u64::from(picture.height);
                let mut known: HashMap<[u8; 4], [u8; 4]> = HashMap::new();
                let mut last = ([0; 4], f([0; 4]));
                for pixel in picture.pixels.as_chunks_mut::<4>().0 {
                    if *pixel != last.0 {
                        last = (*pixel, *known.entry(*pixel).or_insert_with(|| f(*pixel)));
                    }
                    *pixel = last.1;
                }
                let made = Arc::new(noise::file(&picture.pixels, picture.width, picture.height));
                self.baked.made.insert(name, (Arc::clone(&p.data), Arc::clone(&made)));
                made
            }
        };
        Some(Pixels { data, media_type: "image/png", tint: None, ..p.clone() })
    }
}

/// A colour matrix in light of one kind.
struct Matrix {
    m: [f32; 20],
    linear: bool,
}

impl Matrix {
    fn new(matrix: &filter::ColorMatrix, linear: bool) -> Self {
        use filter::ColorMatrix as M;
        let turn = |keep: [f32; 9], cos: [f32; 9], sin: [f32; 9], degrees: f32| {
            let (s, c) = degrees.to_radians().sin_cos();
            let mut m = M::IDENTITY;
            (0..9).for_each(|i| m[i / 3 * 5 + i % 3] = keep[i] + c * cos[i] + s * sin[i]);
            m
        };
        const LUMA: [f32; 9] = [0.213, 0.715, 0.072, 0.213, 0.715, 0.072, 0.213, 0.715, 0.072];
        const REST: [f32; 9] = [0.787, -0.715, -0.072, -0.213, 0.285, -0.072, -0.213, -0.715, 0.928];
        const TURN: [f32; 9] = [-0.213, -0.715, 0.928, 0.143, 0.140, -0.283, -0.787, 0.715, 0.072];
        let m = match matrix {
            M::Matrix(m) => *m,
            M::Saturate(1.0) | M::HueRotate(0.0) => M::IDENTITY,
            M::Saturate(s) => turn(LUMA, REST.map(|v| v * s), [0.0; 9], 0.0),
            M::HueRotate(by) => turn(LUMA, REST, TURN, *by),
            M::LuminanceToAlpha => {
                let mut m = [0.0; 20];
                m[15..18].copy_from_slice(&[0.2125, 0.7154, 0.0721]);
                m
            }
        };
        Matrix { m, linear }
    }

    fn row(&self, row: usize, c: Color, alpha: f64) -> f32 {
        let m = &self.m[5 * row..];
        let [r, g, b] = [c.r, c.g, c.b].map(|v| light(v, self.linear));
        m[0] * r + m[1] * g + m[2] * b + m[3] * alpha as f32 + m[4]
    }

    /// What it makes of a colour of that alpha.
    fn of(&self, c: Color, alpha: f64) -> (Color, f64) {
        let [r, g, b] = [0, 1, 2].map(|i| self.row(i, c, alpha));
        (rgb(filter::Color { r, g, b, a: 1.0 }, self.linear), f64::from(self.row(3, c, alpha)).clamp(0.0, 1.0))
    }
}

/// A colour matrix put into the items' paints, and whether the result is only near.
///
/// Where its alpha is a share of the alpha, one applied to a stack of layers is one applied to each, since a layer's
/// share of a pixel is a matter of alpha, as long as the layers mix in the matrix's own light and no colour is cut off
/// at full strength. Any other needs the items to lie apart, or to be opaque or clear. `None` for the rest: what
/// it makes of a pixel is then no matter of the layers' own colours.
pub(super) fn tinted(
    node: NodeId,
    region: Rect,
    items: Vec<Item>,
    matrix: &filter::ColorMatrix,
    linear: bool,
    brush: &mut Brush,
) -> Option<(Vec<Item>, bool)> {
    let matrix = Matrix::new(matrix, linear);
    let m = &matrix.m;
    if *m == filter::ColorMatrix::IDENTITY {
        return Some((items, false));
    }
    let share = (m[15..18] == [0.0; 3] && m[19] == 0.0).then_some(m[18]);
    if let Some(k) = share.filter(|k| constant(m) && (*k <= 1.0 || *k >= 100.0)) {
        let color = rgb(filter::Color { r: m[4], g: m[9], b: m[14], a: 1.0 }, linear);
        // The second is what drawing programs write to get a shape without its soft edges and its opacity.
        return Some(if k <= 1.0 {
            (faded(node, recolored(&items, color, false), k.into()), false)
        } else {
            (recolored(&items, color, true), false)
        });
    }
    if let Some(k) = share.filter(|k| [m[3], m[8], m[13]] == [0.0; 3] && *k <= 1.0) {
        let of = |v: [f32; 3], row: usize| (0..3).map(|i| m[5 * row + i] * v[i]).sum::<f32>() + m[5 * row + 4];
        let (items, near) = repainted(items, &|c| [0, 1, 2].map(|row| of(c, row)), linear, true, brush)?;
        return Some((faded(node, items, k.into()), near));
    }
    // What is clear stays clear.
    if m[19] <= 0.0 {
        if let Some(items) = each(&items, 1.0, &matrix, brush) {
            return Some((items, false));
        }
    }
    if hard(&items) { opaque(node, region, items, &matrix, brush).map(|items| (items, false)) } else { None }
}

/// Every item by itself, where none lies over another: its colour and its alpha are the pixel's.
fn each(items: &[Item], opacity: f64, matrix: &Matrix, brush: &mut Brush) -> Option<Vec<Item>> {
    const MANY: usize = 256;
    let boxes: Vec<Rect> = shows(items).filter_map(|i| extent(std::slice::from_ref(i))).collect();
    let apart = |(i, a): (usize, &Rect)| boxes[..i].iter().all(|b| common(*a, *b).is_none());
    if boxes.len() > MANY || !boxes.iter().enumerate().all(apart) {
        return None;
    }
    let mut out = Vec::new();
    for item in items {
        match item {
            Item::Group(g) if g.blend == Blend::Normal && g.mask.is_none() => {
                let items = each(&g.items, opacity * g.opacity, matrix, brush)?;
                out.extend((!items.is_empty()).then(|| Item::Group(Group { items, opacity: 1.0, ..g.clone() })));
            }
            Item::Draw(d) if d.blend == Blend::Normal => {
                let mut d = d.clone();
                let whole = opacity * std::mem::replace(&mut d.opacity, 1.0);
                if whole == 0.0 {
                    continue;
                }
                match &mut d.paint {
                    Ground::Color(c) => (*c, d.opacity) = matrix.of(*c, whole),
                    Ground::Gradient(g) => {
                        let through = |s: Stop| {
                            let (color, opacity) = matrix.of(s.color, s.opacity * whole);
                            Stop { color, opacity, ..s }
                        };
                        g.stops = ramp(&g.stops, g.spread, &through);
                        if g.stops.iter().all(|s| s.opacity == 0.0) {
                            d.opacity = 0.0;
                        }
                    }
                    Ground::Pixels(p) => {
                        let tint = p.tint;
                        let of = |[r, g, b, a]: [u8; 4]| {
                            if a == 0 {
                                return [0; 4];
                            }
                            let (c, a) = matrix.of(tint.unwrap_or(Color { r, g, b }), f64::from(a) / 255.0 * whole);
                            [c.r, c.g, c.b, (a * 255.0).round() as u8]
                        };
                        *p = brush.paint(p, &format!("{tint:?} {whole}"), of)?;
                    }
                    // Its alpha is known when it is drawn: a share of it is all that can be said.
                    Ground::Soft(Soft { tint: Some(c), .. }) => {
                        let share = matrix.m[18];
                        let says = [3, 8, 13].iter().any(|i| matrix.m[*i] != 0.0);
                        if says || !(0.0..=1.0).contains(&share) || matrix.row(3, *c, 0.0).abs() > 1e-6 {
                            return None;
                        }
                        (*c, d.opacity) = (matrix.of(*c, 1.0).0, whole * f64::from(share));
                    }
                    Ground::Soft(_) => return None,
                }
                out.extend((d.opacity > 0.0).then_some(Item::Draw(d)));
            }
            _ => return None,
        }
    }
    Some(out)
}

/// Items that are opaque or clear at every point: what lies on top is all a pixel has.
fn opaque(node: NodeId, region: Rect, items: Vec<Item>, matrix: &Matrix, brush: &mut Brush) -> Option<Vec<Item>> {
    let m = &matrix.m;
    // The brush's words don't tell the picture of the colours from that of the alphas.
    let by = brush.by.clone();
    let mut through = |f: &dyn Fn(Color) -> Color, what: &str| {
        let mut items = items.clone();
        brush.by = format!("{by} {what}");
        mapped(&mut items, &|c| f(c), brush).then_some(items)
    };
    let mut inside = match m[15..18] == [0.0; 3] {
        true => faded(node, through(&|c| matrix.of(c, 1.0).0, "colours")?, matrix.of(BLACK, 1.0).1),
        false => {
            let grey = |c: Color| {
                let v = (matrix.of(c, 1.0).1 * 255.0).round() as u8;
                Color { r: v, g: v, b: v }
            };
            let alphas = through(&grey, "alphas")?;
            let one = (0..3).all(|row| m[5 * row..5 * row + 3] == [0.0; 3]);
            let all = extent(&items).and_then(|all| common(all, region));
            let colours = match all {
                // One colour needs no edges of its own beside the mask's.
                Some(all) if one => colored(node, all, matrix.of(BLACK, 1.0).0),
                _ => through(&|c| matrix.of(c, 1.0).0, "colours")?,
            };
            let mask = Some(Cover { items: alphas, alpha: false, linear_light: false });
            if colours.is_empty() { colours } else { vec![Item::Group(Group { mask, ..group(node, colours) })] }
        }
    };
    if m[19] > 0.0 {
        // And what it makes of nothing, round them. Under opaque items it may as well be whole, which leaves no seam.
        let (color, by) = matrix.of(BLACK, 0.0);
        let covers = m[15..18] == [0.0; 3] && m[18] + m[19] >= 1.0;
        let under = complement(node, region, if covers { Vec::new() } else { items }, color, by);
        inside = [under, inside].concat();
    }
    Some(inside)
}

fn colored(node: NodeId, region: Rect, color: Color) -> Vec<Item> {
    let (outline, ink) = (region.to_path(0.1), Ink::Fill(FillRule::NonZero));
    let (place, paint, blend) = (kurbo::Affine::IDENTITY, Ground::Color(color), Blend::Normal);
    vec![Item::Draw(Draw { node, place, outline, ink, paint, opacity: 1.0, blend })]
}

/// The colour of a matrix that turns the alpha round and gives everything one colour, and its strength.
pub(super) fn turned(matrix: &filter::ColorMatrix, linear: bool) -> Option<(Color, f64)> {
    let filter::ColorMatrix::Matrix(m) = matrix else { return None };
    let round = m[15..18] == [0.0; 3] && m[18] == -m[19] && m[19] > 0.0 && m[19] <= 1.0;
    let color = rgb(filter::Color { r: m[4], g: m[9], b: m[14], a: 1.0 }, linear);
    (round && constant(m)).then_some((color, m[19].into()))
}

/// The items with every colour put through `f`, in linear light or encoded values, and whether that is only near, as it
/// is where colours mix and `f` is no line.
pub(super) fn repainted(
    mut items: Vec<Item>,
    f: &impl Fn([f32; 3]) -> [f32; 3],
    linear: bool,
    line: bool,
    brush: &mut Brush,
) -> Option<(Vec<Item>, bool)> {
    let cut_off = std::cell::Cell::new(!line);
    let through = |c: Color| {
        let [r, g, b] = f([c.r, c.g, c.b].map(|v| light(v, linear)));
        let over = [r, g, b].iter().any(|v| !(-0.01..=1.01).contains(v));
        cut_off.set(cut_off.get() || over);
        rgb(filter::Color { r, g, b, a: 1.0 }, linear)
    };
    if !mapped(&mut items, &through, brush) {
        return None;
    }
    // Layers mix in encoded values, a blurred picture in its own light.
    let near = !hard(&items) && mixes(&items, &|light| cut_off.get() || light != linear);
    Some((items, near))
}

pub(super) fn straight(f: &filter::TransferFunction) -> bool {
    use filter::TransferFunction as T;
    match f {
        T::Table(t) => t.len() <= 2,
        T::Discrete(t) => t.len() <= 1,
        T::Gamma { exponent, .. } => *exponent == 1.0,
        T::Identity | T::Linear { .. } => true,
    }
}

/// A function of `feComponentTransfer`.
pub(super) fn transferred(f: &filter::TransferFunction, v: f32) -> f32 {
    use filter::TransferFunction as T;
    match f {
        T::Identity => v,
        T::Table(t) | T::Discrete(t) if t.is_empty() => v,
        T::Table(t) => {
            let last = t.len() - 1;
            let at = v * last as f32;
            let from = (at as usize).min(last);
            t[from] + (at - from as f32) * (t[(from + 1).min(last)] - t[from])
        }
        T::Discrete(t) => t[((v * t.len() as f32) as usize).min(t.len() - 1)],
        T::Linear { slope, intercept } => slope * v + intercept,
        T::Gamma { amplitude, exponent, offset } => amplitude * v.powf(*exponent) + offset,
    }
}

/// Whether colours mix in the items in a light that `wrong` names (true: linear).
fn mixes(items: &[Item], wrong: &impl Fn(bool) -> bool) -> bool {
    let soft = |item: &Item| match item {
        Item::Draw(d) => match &d.paint {
            Ground::Soft(s) if s.tint.is_none() => wrong(s.linear_light) || mixes(&s.content, wrong),
            _ => false,
        },
        Item::Group(g) => mixes(&g.items, wrong),
    };
    (shows(items).nth(1).is_some() && wrong(false)) || shows(items).any(soft)
}

/// The number of an sRGB code, or that of its light.
fn light(code: u8, linear: bool) -> f32 {
    let v = f32::from(code) / 255.0;
    match linear {
        false => v,
        true if v <= 0.04045 => v / 12.92,
        true => ((v + 0.055) / 1.055).powf(2.4),
    }
}

/// Puts every colour of the items through `f`. False where something in them blends, and the colours don't add.
fn mapped(items: &mut [Item], f: &impl Fn(Color) -> Color, brush: &mut Brush) -> bool {
    items.iter_mut().all(|item| match item {
        Item::Group(g) => g.blend == Blend::Normal && mapped(&mut g.items, f, brush),
        Item::Draw(d) => {
            match &mut d.paint {
                Ground::Color(c) => *c = f(*c),
                Ground::Pixels(Pixels { tint: Some(c), .. }) => *c = f(*c),
                Ground::Pixels(p) => {
                    let of = |[r, g, b, a]: [u8; 4]| {
                        let c = f(Color { r, g, b });
                        [c.r, c.g, c.b, a]
                    };
                    let Some(made) = brush.paint(p, "", of) else { return false };
                    *p = made;
                }
                Ground::Soft(Soft { tint: Some(c), .. }) => *c = f(*c),
                Ground::Soft(s) => return d.blend == Blend::Normal && mapped(&mut s.content, f, brush),
                Ground::Gradient(g) => g.stops = ramp(&g.stops, g.spread, &|s| Stop { color: f(s.color), ..s }),
            }
            d.blend == Blend::Normal
        }
    })
}

/// A ramp with every stop put through `f`, which leaves clear what is clear, and stops between them where `f` is no line.
///
/// Where the ramp runs out to a clear end, `f` says what its colour comes to there, which may be anything but clear; the
/// end itself has no colour. So such a place gets a stop for each side: the last that is seen, and a clear one for what
/// stays clear beyond it.
fn ramp(stops: &[Stop], spread: Spread, f: &impl Fn(Stop) -> Stop) -> Ramp {
    /// Times a part between two stops is halved.
    const DEEPEST: u32 = 8;
    fn mix(a: Stop, b: Stop, t: f64) -> Stop {
        let mix = |p: f64, q: f64| p + (q - p) * t;
        let code = |p: u8, q: u8| mix(p.into(), q.into()).round() as u8;
        let color = Color { r: code(a.color.r, b.color.r), g: code(a.color.g, b.color.g), b: code(a.color.b, b.color.b) };
        Stop { offset: mix(a.offset, b.offset), color, opacity: mix(a.opacity, b.opacity) }
    }
    fn between(a: Stop, b: Stop, f: &impl Fn(Stop) -> Stop, depth: u32, out: &mut Ramp) {
        let (first, last) = (f(a), f(b));
        let line = |t: f64| {
            let (is, would) = (f(mix(a, b, t)), mix(first, last, t));
            let near = |p: u8, q: u8| p.abs_diff(q) <= 1;
            let colors = near(is.color.r, would.color.r) && near(is.color.g, would.color.g) && near(is.color.b, would.color.b);
            colors && (is.opacity - would.opacity).abs() <= 1.0 / 255.0
        };
        if depth == DEEPEST || a.offset >= b.offset || depth > 1 && [0.25, 0.5, 0.75].into_iter().all(line) {
            out.push(first);
        } else {
            let half = mix(a, b, 0.5);
            between(a, half, f, depth + 1, out);
            between(half, b, f, depth + 1, out);
        }
    }
    let still = |s: Stop| if s.opacity == 0.0 { Stop { opacity: 0.0, ..f(s) } } else { f(s) };
    let (first, last) = match stops {
        [first, .., last] => (*first, *last),
        _ => return stops.iter().map(|s| still(*s)).collect(),
    };
    let pads = spread == Spread::Pad;
    let mut out = Ramp::new();
    if pads || first.offset > 0.0 {
        out.push(still(first));
    }
    for w in stops.windows(2).filter(|w| w[0].offset < w[1].offset) {
        let alike = w[0].color == w[1].color && w[0].opacity == w[1].opacity;
        if alike || w[0].opacity == 0.0 && w[1].opacity == 0.0 {
            out.extend([still(w[0]), still(w[1])]);
        } else {
            between(w[0], w[1], f, 0, &mut out);
            out.push(f(w[1]));
        }
    }
    if pads || last.offset < 1.0 {
        out.push(still(last));
    }
    out.dedup();
    out
}
