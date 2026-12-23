//! A picture as OKLab colours with its coverage apart, and what is done to whole pictures of numbers.

/// OKLab, its two numbers of hue twice as large as its lightness goes: a change of hue is another thing, a change of
/// lightness often only a shade of the same.
pub type Lab = [f32; 3];

const HUE: f32 = 2.0;

pub fn dist2(a: Lab, b: Lab) -> f32 {
    a.iter().zip(b).map(|(a, b)| (a - b) * (a - b)).sum()
}

pub fn dist(a: Lab, b: Lab) -> f32 {
    dist2(a, b).sqrt()
}

fn linear(v: u8) -> f32 {
    let v = f32::from(v) / 255.0;
    if v <= 0.04045 { v / 12.92 } else { ((v + 0.055) / 1.055).powf(2.4) }
}

fn coded(v: f32) -> u8 {
    let v = if v <= 0.003_130_8 { v * 12.92 } else { 1.055 * v.powf(1.0 / 2.4) - 0.055 };
    (v.clamp(0.0, 1.0) * 255.0).round() as u8
}

fn of_linear([r, g, b]: [f32; 3]) -> Lab {
    let l = (0.412_221_46 * r + 0.536_332_55 * g + 0.051_445_995 * b).cbrt();
    let m = (0.211_903_5 * r + 0.680_699_5 * g + 0.107_396_96 * b).cbrt();
    let s = (0.088_302_46 * r + 0.281_718_85 * g + 0.629_978_7 * b).cbrt();
    [
        0.210_454_26 * l + 0.793_617_8 * m - 0.004_072_047 * s,
        HUE * (1.977_998_5 * l - 2.428_592_2 * m + 0.450_593_7 * s),
        HUE * (0.025_904_037 * l + 0.782_771_77 * m - 0.808_675_77 * s),
    ]
}

pub fn lab(rgb: [u8; 3]) -> Lab {
    of_linear(rgb.map(linear))
}

pub fn rgb([l, a, b]: Lab) -> [u8; 3] {
    let cube = |v: f32| v * v * v;
    let (a, b) = (a / HUE, b / HUE);
    let r = cube(l + 0.396_337_78 * a + 0.215_803_76 * b);
    let g = cube(l - 0.105_561_346 * a - 0.063_854_17 * b);
    let s = cube(l - 0.089_484_18 * a - 1.291_485_5 * b);
    [
        coded(4.076_741_7 * r - 3.307_711_6 * g + 0.230_969_94 * s),
        coded(-1.268_438 * r + 2.609_757_4 * g - 0.341_319_4 * s),
        coded(-0.004_196_086_3 * r - 0.703_418_6 * g + 1.707_614_7 * s),
    ]
}

/// A number, or a colour, at each pixel; rows from the top.
#[derive(Clone)]
pub struct Grid<T> {
    pub w: usize,
    pub h: usize,
    pub at: Vec<T>,
}

impl<T: Copy + Send + Sync> Grid<T> {
    pub fn new(w: usize, h: usize, v: T) -> Self {
        Grid { w, h, at: vec![v; w * h] }
    }

    /// Each pixel from its place, the rows shared out over the machine's cores.
    pub fn from(w: usize, h: usize, of: impl Fn(usize, usize) -> T + Sync, v: T) -> Self {
        let mut out = Grid::new(w, h, v);
        let threads = std::thread::available_parallelism().map_or(1, |n| n.get().min(8));
        let rows = h.div_ceil(threads).max(1);
        std::thread::scope(|s| {
            for (k, part) in out.at.chunks_mut((rows * w).max(1)).enumerate() {
                let of = &of;
                s.spawn(move || {
                    for (i, v) in part.iter_mut().enumerate() {
                        *v = of(i % w, k * rows + i / w);
                    }
                });
            }
        });
        out
    }

    pub fn get(&self, x: isize, y: isize) -> Option<T> {
        let inside = x >= 0 && y >= 0 && (x as usize) < self.w && (y as usize) < self.h;
        inside.then(|| self.at[y as usize * self.w + x as usize])
    }

    /// The pixel, or the nearest there is.
    pub fn near(&self, x: isize, y: isize) -> T {
        let c = |v: isize, n: usize| v.clamp(0, n as isize - 1) as usize;
        self.at[c(y, self.h) * self.w + c(x, self.w)]
    }

    pub fn px(&self, x: usize, y: usize) -> T {
        self.at[y * self.w + x]
    }
}

impl Grid<f32> {
    /// Between pixels; a pixel's value is at its middle, (x + .5, y + .5).
    pub fn between(&self, x: f64, y: f64) -> f64 {
        let (x, y) = (x - 0.5, y - 0.5);
        let (i, j) = (x.floor(), y.floor());
        let (u, v) = (x - i, y - j);
        let g = |a: isize, b: isize| f64::from(self.near(i as isize + a, j as isize + b));
        (g(0, 0) * (1.0 - u) + g(1, 0) * u) * (1.0 - v) + (g(0, 1) * (1.0 - u) + g(1, 1) * u) * v
    }
}

/// How far colours stray from their surroundings where nothing is drawn: the grain of paper, a file's losses. Half
/// of all pixels stray less than this.
pub fn grain(colors: &Grid<Lab>, solid: impl Fn(usize) -> bool) -> f32 {
    let mut all = Vec::new();
    for y in (1..colors.h.saturating_sub(1)).step_by(3) {
        for x in (1..colors.w.saturating_sub(1)).step_by(3) {
            let k = y * colors.w + x;
            if solid(k) {
                let around = [k - 1, k + 1, k - colors.w, k + colors.w].map(|k| colors.at[k]);
                let mean = [0, 1, 2].map(|c| around.iter().map(|p| p[c]).sum::<f32>() / 4.0);
                all.push(dist(colors.at[k], mean));
            }
        }
    }
    let mid = all.len() / 2;
    if all.is_empty() { 0.0 } else { *all.select_nth_unstable_by(mid, f32::total_cmp).1 }
}

/// Colours smoothed within what they lie in: a pixel takes the mean of those near it that are like it.
pub fn smoothed(colors: &Grid<Lab>, solid: &Grid<bool>, reach: isize, alike: f32) -> Grid<Lab> {
    let near = 0.5 / (reach as f32 * 0.6).powi(2);
    let falls = 0.5 / (alike * alike);
    let of = |x: usize, y: usize| {
        let c = colors.px(x, y);
        let (mut sum, mut all) = ([0.0; 3], 0.0);
        let [y0, y1] = [(y as isize - reach).max(0), (y as isize + reach).min(colors.h as isize - 1)];
        let [x0, x1] = [(x as isize - reach).max(0), (x as isize + reach).min(colors.w as isize - 1)];
        for j in y0..=y1 {
            for i in x0..=x1 {
                let k = j as usize * colors.w + i as usize;
                if !solid.at[k] {
                    continue;
                }
                let p = colors.at[k];
                let (dx, dy) = ((i - x as isize) as f32, (j - y as isize) as f32);
                let e = (dx * dx + dy * dy) * near + dist2(p, c) * falls;
                if e < 6.0 {
                    let v = (-e).exp();
                    all += v;
                    for (s, p) in sum.iter_mut().zip(p) {
                        *s += v * p;
                    }
                }
            }
        }
        if all > 0.0 { sum.map(|s| s / all) } else { c }
    };
    Grid::from(colors.w, colors.h, of, [0.0; 3])
}

/// Each pixel farther from the mean of its surroundings than it is: what is thinner than two pixels has only a part of
/// its own colour.
pub fn sharpened(colors: &Grid<Lab>, solid: &Grid<bool>) -> Grid<Lab> {
    let of = |x: usize, y: usize| {
        let c = colors.px(x, y);
        let (mut sum, mut all) = ([0.0; 3], 0.0);
        for (i, j, v) in [-2isize, -1, 0, 1, 2].iter().flat_map(|&j| [-2isize, -1, 0, 1, 2].map(|i| (i, j, (-0.35 * (i * i + j * j) as f32).exp()))) {
            let (x, y) = (x as isize + i, y as isize + j);
            if solid.get(x, y) == Some(true) {
                let p = colors.near(x, y);
                all += v;
                (0..3).for_each(|k| sum[k] += v * p[k]);
            }
        }
        if all > 0.0 { [0, 1, 2].map(|k| c[k] + (c[k] - sum[k] / all)) } else { c }
    };
    Grid::from(colors.w, colors.h, of, [0.0; 3])
}

/// For each pixel the nearest one that `from` names, and how far it is; `None` where there is none at all.
pub fn nearest(w: usize, h: usize, from: impl Fn(usize) -> bool) -> Option<(Vec<u32>, Vec<f32>)> {
    // Down and up each column, then along each row the lower envelope of the parabolas (Felzenszwalb and Huttenlocher).
    const NONE: u32 = u32::MAX;
    let mut rows = vec![NONE; w * h];
    for x in 0..w {
        let mut last = NONE;
        for y in 0..h {
            last = if from(y * w + x) { y as u32 } else { last };
            rows[y * w + x] = last;
        }
        let mut last = NONE;
        for y in (0..h).rev() {
            last = if from(y * w + x) { y as u32 } else { last };
            let up = rows[y * w + x];
            if last != NONE && (up == NONE || last as usize - y < y - up as usize) {
                rows[y * w + x] = last;
            }
        }
    }
    let (mut who, mut far) = (vec![0u32; w * h], vec![0f32; w * h]);
    let (mut at, mut until) = (vec![0usize; w], vec![0f64; w + 1]);
    for y in 0..h {
        let row = &rows[y * w..(y + 1) * w];
        let f = |x: usize| (f64::from(row[x]) - y as f64).powi(2);
        let mut n = 0;
        for x in (0..w).filter(|&x| row[x] != NONE) {
            let mut from = f64::NEG_INFINITY;
            while n > 0 {
                let p = at[n - 1];
                from = (f(x) + (x * x) as f64 - f(p) - (p * p) as f64) / (2 * (x - p)) as f64;
                if from > until[n - 1] {
                    break;
                }
                n -= 1;
                from = f64::NEG_INFINITY;
            }
            at[n] = x;
            until[n] = from;
            n += 1;
        }
        if n == 0 {
            return None;
        }
        let mut k = 0;
        for x in 0..w {
            while k + 1 < n && until[k + 1] < x as f64 {
                k += 1;
            }
            let p = at[k];
            who[y * w + x] = row[p] * w as u32 + p as u32;
            far[y * w + x] = (f(p) + (x as f64 - p as f64).powi(2)).sqrt() as f32;
        }
    }
    Some((who, far))
}

/// The largest value within an eight-sided window of that radius.
pub fn largest(of: &Grid<f32>, radius: usize) -> Grid<f32> {
    // A regular octagon is a square and a diamond, one after the other: along rows and columns, then both diagonals.
    // A step along a diagonal is one across and one down; both diagonals together make the diamond.
    // It has every other pixel, which the square fills if it is more than one.
    let steps = ((radius as f64 * 0.293).round() as usize).min(radius.saturating_sub(1) / 2);
    let straight = radius - 2 * steps;
    let (w, h) = (of.w, of.h);
    let mut out = of.clone();
    for y in 0..h {
        slide(&mut out.at, y * w, 1, w, straight);
    }
    for x in 0..w {
        slide(&mut out.at, x, w, h, straight);
    }
    if steps > 0 {
        for x in 0..w {
            slide(&mut out.at, x, w + 1, h.min(w - x), steps);
            slide(&mut out.at, x, w - 1, h.min(x + 1), steps);
        }
        for y in 1..h {
            slide(&mut out.at, y * w, w + 1, w.min(h - y), steps);
            slide(&mut out.at, y * w + w - 1, w - 1, w.min(h - y), steps);
        }
    }
    out
}

/// Each of `n` values from `start`, `step` apart, becomes the largest within `r` of it.
fn slide(at: &mut [f32], start: usize, step: usize, n: usize, r: usize) {
    if r == 0 || n == 0 {
        return;
    }
    let line: Vec<f32> = (0..n).map(|i| at[start + i * step]).collect();
    let mut open = std::collections::VecDeque::new();
    for i in 0..n + r {
        if i < n {
            while open.back().is_some_and(|&k: &usize| line[k] <= line[i]) {
                open.pop_back();
            }
            open.push_back(i);
        }
        if i >= r {
            let to = i - r;
            while open.front().is_some_and(|&k| k + r < to) {
                open.pop_front();
            }
            at[start + to * step] = line[open[0]];
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn colours_come_back() {
        for c in [[0, 0, 0], [255, 255, 255], [200, 30, 90], [12, 200, 7]] {
            assert_eq!(rgb(lab(c)), c);
        }
    }

    #[test]
    fn the_nearest_is_the_nearest() {
        let (w, h) = (13, 9);
        let on = |k: usize| k * 7919 % 17 == 3;
        let (who, far) = nearest(w, h, on).unwrap();
        for k in 0..w * h {
            let d = |a: usize| {
                let (x, y) = ((a % w).abs_diff(k % w), (a / w).abs_diff(k / w));
                ((x * x + y * y) as f32).sqrt()
            };
            let best = (0..w * h).filter(|&a| on(a)).map(d).fold(f32::MAX, f32::min);
            assert!(on(who[k] as usize) && (d(who[k] as usize) - best).abs() < 1e-5 && (far[k] - best).abs() < 1e-5);
        }
        assert!(nearest(3, 3, |_| false).is_none());
    }

    #[test]
    fn the_largest_near() {
        let mut g = Grid::new(21, 21, 0f32);
        g.at[10 * 21 + 10] = 1.0;
        let l = largest(&g, 6);
        assert_eq!([l.px(16, 10), l.px(17, 10), l.px(10, 4), l.px(14, 14), l.px(15, 15)], [1.0, 0.0, 1.0, 1.0, 0.0]);
    }
}
