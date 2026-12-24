//! Which area each pixel belongs to: the picture's few colours, each pixel one of them, and what hangs together.
use std::collections::HashMap;

use super::field::{Grid, Lab, dist, dist2};

/// The ground: what is not painted.
pub const GROUND: u32 = 0;

/// The colours a picture is made of, the commonest first: as many as `wanted`, or as many as can be told apart.
pub fn palette(colors: &Grid<Lab>, solid: &Grid<bool>, wanted: Option<usize>) -> Vec<Lab> {
    // The colours of pixels that are like their neighbours; those between two areas are mixtures.
    const BIN: f32 = 0.02;
    let mut bins: HashMap<[i16; 3], (f64, [f64; 3])> = HashMap::new();
    for y in 1..colors.h.saturating_sub(1) {
        for x in 1..colors.w.saturating_sub(1) {
            let k = y * colors.w + x;
            let around = [k - 1, k + 1, k - colors.w, k + colors.w];
            if solid.at[k] && around.iter().all(|&a| solid.at[a] && dist2(colors.at[a], colors.at[k]) < 0.0009) {
                let c = colors.at[k];
                let bin = bins.entry(c.map(|v| (v / BIN).round() as i16)).or_insert((0.0, [0.0; 3]));
                bin.0 += 1.0;
                (0..3).for_each(|i| bin.1[i] += f64::from(c[i]));
            }
        }
    }
    let mut found: Vec<([i16; 3], f64, [f64; 3])> = bins.into_iter().map(|(k, (n, s))| (k, n, s.map(|v| v / n))).collect();
    found.sort_by(|a, b| b.1.total_cmp(&a.1).then(a.0.cmp(&b.0)));
    let all: f64 = found.iter().map(|f| f.1).sum();
    let near = |a: &[f64; 3], b: &[f64; 3]| a.iter().zip(b).map(|(a, b)| (a - b) * (a - b)).sum::<f64>().sqrt();
    let join = |a: &mut (f64, [f64; 3]), b: &(f64, [f64; 3])| {
        let n = a.0 + b.0;
        (0..3).for_each(|i| a.1[i] = (a.1[i] * a.0 + b.1[i] * b.0) / n);
        a.0 = n;
    };
    // What is common draws what is near it, then the nearest two become one until all are apart.
    let mut groups: Vec<(f64, [f64; 3])> = Vec::new();
    for &(_, n, c) in &found {
        match groups.iter().position(|g| near(&g.1, &c) < 0.03) {
            Some(g) => join(&mut groups[g], &(n, c)),
            None if groups.len() < 400 => groups.push((n, c)),
            None => {}
        }
    }
    let least = (all * 0.0002).max(12.0);
    loop {
        // Colours that few pixels have are the first to go to their like.
        let cost = |a: &(f64, [f64; 3]), b: &(f64, [f64; 3])| {
            let few = a.0.min(b.0);
            let d = near(&a.1, &b.1);
            match wanted {
                Some(_) => d * d * (few * a.0.max(b.0) / (a.0 + b.0)).sqrt(),
                None => d * if few < least { 0.35 } else { 1.0 },
            }
        };
        let mut best = (f64::MAX, 0, 0);
        for i in 0..groups.len() {
            for j in 0..i {
                let c = cost(&groups[i], &groups[j]);
                if c < best.0 {
                    best = (c, j, i);
                }
            }
        }
        let done = match wanted {
            Some(n) => groups.len() <= n.max(1),
            None => best.0 > 0.06,
        };
        if done || groups.len() < 2 {
            break;
        }
        let from = groups.remove(best.2);
        join(&mut groups[best.1], &from);
    }
    // Each the mean of what is nearest to it.
    for _ in 0..4 {
        let mut sums = vec![(0.0, [0.0; 3]); groups.len()];
        for (_, n, c) in &found {
            let to = (0..groups.len()).min_by(|&a, &b| near(&groups[a].1, c).total_cmp(&near(&groups[b].1, c)));
            if let Some(s) = to.map(|k| &mut sums[k]) {
                s.0 += n;
                (0..3).for_each(|i| s.1[i] += n * c[i]);
            }
        }
        for (g, (n, s)) in groups.iter_mut().zip(sums) {
            if n > 0.0 {
                *g = (n, s.map(|v| v / n));
            }
        }
    }
    groups.sort_by(|a, b| b.0.total_cmp(&a.0));
    groups.iter().map(|g| g.1.map(|v| v as f32)).collect()
}

/// The colour of each pixel, 1 for the palette's first; `GROUND` where nothing is.
///
/// A pixel between two areas has a mixture of their colours, which may be near a third: it goes to the nearer of the two.
pub fn labels(colors: &Grid<Lab>, solid: &Grid<bool>, palette: &[Lab]) -> Grid<u32> {
    let nearest = |c: Lab| {
        let all = palette.iter().enumerate().map(|(i, &p)| (dist2(p, c), i as u32 + 1));
        all.min_by(|a, b| a.0.total_cmp(&b.0)).unwrap_or((0.0, 1))
    };
    let (w, h) = (colors.w, colors.h);
    let first = Grid::from(w, h, |x, y| if solid.px(x, y) { nearest(colors.px(x, y)).1 } else { GROUND }, 0);
    // Sure of itself: all pixels around are of the same colour.
    let around = |x: usize, y: usize| {
        (-1..=1).flat_map(move |j: isize| (-1..=1).map(move |i: isize| (x as isize + i, y as isize + j)))
    };
    let sure = Grid::from(
        w,
        h,
        |x, y| {
            let v = first.px(x, y);
            let same = |(i, j)| first.get(i, j).is_none_or(|o| o == v || o == GROUND);
            if v != GROUND && around(x, y).all(same) { v } else { 0 }
        },
        0,
    );
    let of = |x: usize, y: usize| {
        let v = first.px(x, y);
        if v == GROUND || sure.px(x, y) != 0 {
            return v;
        }
        let mut near: Vec<(u32, u32)> = Vec::new();
        for j in -3..=3isize {
            for i in -3..=3isize {
                if let Some(s) = sure.get(x as isize + i, y as isize + j).filter(|&s| s != 0) {
                    let far = (i * i + j * j) as u32;
                    match near.iter_mut().find(|n| n.0 == s) {
                        Some(n) => n.1 = n.1.min(far),
                        None => near.push((s, far)),
                    }
                }
            }
        }
        if near.is_empty() || near.iter().any(|n| n.0 == v) && near.len() == 1 {
            return v;
        }
        let c = colors.px(x, y);
        let own = dist(palette[v as usize - 1], c);
        let mut best = (own * 0.7, v);
        for (i, &(a, _)) in near.iter().enumerate() {
            let pa = palette[a as usize - 1];
            for &(b, _) in &near[..i] {
                let pb = palette[b as usize - 1];
                let d = [0, 1, 2].map(|k| pb[k] - pa[k]);
                let long: f32 = d.iter().map(|v| v * v).sum();
                let t = ((0..3).map(|k| (c[k] - pa[k]) * d[k]).sum::<f32>() / long.max(1e-9)).clamp(0.0, 1.0);
                let off = dist([0, 1, 2].map(|k| pa[k] + t * d[k]), c);
                if off < best.0 + 0.02 && (best.1 == v || off < best.0) {
                    best = (off, if t < 0.5 { a } else { b });
                }
            }
        }
        best.1
    };
    Grid::from(w, h, of, 0)
}

/// Takes away the rims that soft edges leave: strips a pixel or two wide, of a colour of their own, with another on each
/// side. A thin thing on one ground has the same on both sides, and an ink line is darker than either: those stay, and so
/// does the narrow place of a wider area, which is short.
pub fn without_rims(labels: &Grid<u32>, palette: &[Lab]) -> Grid<u32> {
    let (w, h) = (labels.w as isize, labels.h as isize);
    // Within some three by three of its own colour.
    let whole = |x: usize, y: usize| {
        let (x, y) = (x as isize, y as isize);
        let v = labels.near(x, y);
        v == GROUND
            || (0..9).any(|k| {
                let (i, j) = (x - 2 + k % 3, y - 2 + k / 3);
                (0..9).all(|m| labels.get(i + m % 3, j + m / 3) == Some(v))
            })
    };
    let firm = Grid::from(labels.w, labels.h, whole, false);
    let mut narrow = Grid::new(labels.w, labels.h, false);
    let mut seen = firm.clone();
    let mut strip = Vec::new();
    for start in 0..labels.at.len() {
        if seen.at[start] {
            continue;
        }
        strip.clear();
        strip.push(start);
        seen.at[start] = true;
        let (mut k, mut wider) = (0, false);
        while let Some(&at) = strip.get(k) {
            k += 1;
            let (x, y) = ((at % labels.w) as isize, (at / labels.w) as isize);
            for (i, j) in [(-1, -1), (0, -1), (1, -1), (-1, 0), (1, 0), (-1, 1), (0, 1), (1, 1)] {
                if labels.get(x + i, y + j) == Some(labels.at[at]) {
                    let to = (y + j) as usize * labels.w + (x + i) as usize;
                    wider |= firm.at[to];
                    if !std::mem::replace(&mut seen.at[to], true) {
                        strip.push(to);
                    }
                }
            }
        }
        if !wider || strip.len() >= 60 {
            strip.iter().for_each(|&k| narrow.at[k] = true);
        }
    }
    let of = |x: usize, y: usize| {
        let v = labels.px(x, y);
        if !narrow.px(x, y) {
            return v;
        }
        // Along a row, a column or a diagonal the first firm thing on each side.
        let mut best: Option<(isize, u32)> = None;
        for (i, j) in [(1, 0), (0, 1), (1, 1), (1, -1)] {
            let find = |way: isize| {
                (1..=3).find_map(|k| {
                    let (x, y) = (x as isize + way * k * i, y as isize + way * k * j);
                    if x < 0 || y < 0 || x >= w || y >= h {
                        return None;
                    }
                    firm.near(x, y).then(|| (k, labels.near(x, y)))
                })
            };
            let (Some(a), Some(b)) = (find(-1), find(1)) else { continue };
            if a.1 == b.1 || a.1 == v || b.1 == v {
                return v;
            }
            let light = |l: u32| if l == GROUND { 1.0 } else { palette[l as usize - 1][0] };
            if light(v) < light(a.1).min(light(b.1)) - 0.02 {
                return v;
            }
            let near = if a.0 <= b.0 { a } else { b };
            if best.is_none_or(|b| near.0 < b.0) {
                best = Some(near);
            }
        }
        best.map_or(v, |b| b.1)
    };
    Grid::from(labels.w, labels.h, of, 0)
}

/// Labels as a painter would have filled them: where grain makes a pixel undecided it goes with those around it.
pub fn settled(labels: &Grid<u32>, colors: &Grid<Lab>, palette: &[Lab], grain: f32) -> Grid<u32> {
    let mut now = labels.clone();
    let falls = 0.5 / (4.0 * grain).powi(2);
    for _ in 0..4 {
        let of = |x: usize, y: usize| {
            let v = now.px(x, y);
            let mut near: Vec<(u32, f32)> = vec![(v, 0.0)];
            for j in -2..=2isize {
                for i in -2..=2isize {
                    if let Some(l) = now.get(x as isize + i, y as isize + j).filter(|&l| l != GROUND && (i, j) != (0, 0)) {
                        let n = 1.0 / ((i * i + j * j) as f32).sqrt();
                        match near.iter_mut().find(|n| n.0 == l) {
                            Some(m) => m.1 += n,
                            None => near.push((l, n)),
                        }
                    }
                }
            }
            if v == GROUND || near.len() == 1 {
                return v;
            }
            let c = colors.px(x, y);
            let cost = |&(l, n): &(u32, f32)| dist2(palette[l as usize - 1], c) * falls - 0.6 * n;
            near.iter().min_by(|a, b| cost(a).total_cmp(&cost(b))).expect("its own").0
        };
        now = Grid::from(labels.w, labels.h, of, 0);
    }
    now
}

/// Each pixel's area: pixels of one colour that touch by their sides, numbered from 1, and for each its colour and
/// how many pixels. Areas of fewer than `least` go to the neighbour that is most like them.
pub fn areas(labels: &mut Grid<u32>, color: impl Fn(u32) -> Lab, least: usize) -> (Grid<u32>, Vec<(u32, usize)>) {
    for round in 0..4 {
        let (ids, all) = connected(labels);
        if round == 3 || all.iter().skip(1).all(|a| a.1 >= least) {
            return (ids, all);
        }
        // How long each small area's border with each neighbour is.
        let mut borders: HashMap<(u32, u32), u32> = HashMap::new();
        let mut touch = |a: u32, b: u32| {
            if a != b {
                for (a, b) in [(a, b), (b, a)] {
                    if a != GROUND && all[a as usize].1 < least {
                        *borders.entry((a, b)).or_default() += 1;
                    }
                }
            }
        };
        let (w, h) = (ids.w, ids.h);
        for y in 0..h {
            for x in 0..w {
                let a = ids.px(x, y);
                if x + 1 < w {
                    touch(a, ids.px(x + 1, y));
                }
                if y + 1 < h {
                    touch(a, ids.px(x, y + 1));
                }
            }
        }
        let mut to: Vec<Option<(f32, u32)>> = vec![None; all.len()];
        let mut borders: Vec<_> = borders.into_iter().collect();
        borders.sort_unstable();
        for ((a, b), n) in borders {
            let d = if b == GROUND { 0.4 } else { dist(color(all[a as usize].0), color(all[b as usize].0)) };
            // Small areas side by side go to a large one first.
            let small = b != GROUND && all[b as usize].1 < all[a as usize].1;
            let cost = (d + 0.03) / (n as f32).sqrt() * if small { 4.0 } else { 1.0 };
            let best = &mut to[a as usize];
            if best.is_none_or(|b| cost < b.0) {
                *best = Some((cost, if b == GROUND { GROUND } else { all[b as usize].0 }));
            }
        }
        for (l, id) in labels.at.iter_mut().zip(&ids.at) {
            if let Some((_, v)) = to[*id as usize] {
                *l = v;
            }
        }
    }
    unreachable!("the last round returns")
}

/// Gives each area the colour that is nearest to all of it, where the pixels had each their own.
pub fn named(labels: &mut Grid<u32>, ids: &Grid<u32>, count: usize, colors: &Grid<Lab>, palette: &[Lab]) {
    let mut sums = vec![([0f64; 3], 0f64); count];
    for (id, c) in ids.at.iter().zip(&colors.at) {
        let s = &mut sums[*id as usize];
        (0..3).for_each(|k| s.0[k] += f64::from(c[k]));
        s.1 += 1.0;
    }
    let best: Vec<u32> = sums.iter().map(|(s, n)| {
        let c = s.map(|v| (v / n.max(1.0)) as f32);
        let near = (0..palette.len()).min_by(|&a, &b| dist2(palette[a], c).total_cmp(&dist2(palette[b], c)));
        near.map_or(GROUND, |i| i as u32 + 1)
    }).collect();
    for (l, id) in labels.at.iter_mut().zip(&ids.at) {
        *l = if *id == GROUND { GROUND } else { best[*id as usize] };
    }
}

/// Areas that no edge parts from a larger neighbour, only the slow change of a wash that crosses from one of the
/// palette's colours into the next, go to it; those of more than `most` pixels stay. Whether there were any.
pub fn washed(labels: &mut Grid<u32>, ids: &Grid<u32>, all: &[(u32, usize)], color: impl Fn(u32) -> Lab, colors: &Grid<Lab>, most: usize) -> bool {
    // How the colour changes from a little before the border to a little behind it.
    let mut steps: HashMap<(u32, u32), ([f32; 3], f32)> = HashMap::new();
    let (w, h) = (ids.w as isize, ids.h as isize);
    for y in 0..h {
        for x in 0..w {
            for (i, j) in [(1, 0), (0, 1)] {
                let (a, b) = (ids.near(x, y), ids.near(x + i, y + j));
                if a == b || a == GROUND || b == GROUND {
                    continue;
                }
                let (p, q) = ((x - 2 * i, y - 2 * j), (x + 3 * i, y + 3 * j));
                if ids.get(p.0, p.1) == Some(a) && ids.get(q.0, q.1) == Some(b) {
                    let (p, q) = (colors.near(p.0, p.1), colors.near(q.0, q.1));
                    let (key, p, q) = if a < b { ((a, b), p, q) } else { ((b, a), q, p) };
                    let s = steps.entry(key).or_default();
                    (0..3).for_each(|k| s.0[k] += q[k] - p[k]);
                    s.1 += 1.0;
                }
            }
        }
    }
    let mut steps: Vec<_> = steps.into_iter().filter(|s| s.1.1 >= 4.0).collect();
    steps.sort_by_key(|s| s.0);
    let mut to: Vec<Option<(f32, u32)>> = vec![None; all.len()];
    for ((a, b), (sum, n)) in steps {
        let (few, many) = if (all[a as usize].1, a) < (all[b as usize].1, b) { (a, b) } else { (b, a) };
        let (cf, cm) = (color(all[few as usize].0), color(all[many as usize].0));
        let step = dist2(sum.map(|v| v / n), [0.0; 3]).sqrt() / dist(cf, cm).max(1e-6);
        if all[few as usize].1 <= most && step < 0.6 && to[few as usize].is_none_or(|t| step < t.0) {
            to[few as usize] = Some((step, many));
        }
    }
    // One goes to another that goes to a third.
    let end = |mut a: u32| {
        while let Some((_, b)) = to[a as usize] {
            a = b;
        }
        all[a as usize].0
    };
    for (l, id) in labels.at.iter_mut().zip(&ids.at) {
        if *id != GROUND {
            *l = end(*id);
        }
    }
    to.iter().any(Option::is_some)
}

fn connected(labels: &Grid<u32>) -> (Grid<u32>, Vec<(u32, usize)>) {
    let (w, h) = (labels.w, labels.h);
    let mut ids = Grid::new(w, h, u32::MAX);
    let mut all = vec![(GROUND, 0)];
    let mut open = Vec::new();
    for start in 0..w * h {
        if ids.at[start] != u32::MAX {
            continue;
        }
        let v = labels.at[start];
        if v == GROUND {
            ids.at[start] = GROUND;
            all[0].1 += 1;
            continue;
        }
        let id = all.len() as u32;
        let mut n = 0;
        ids.at[start] = id;
        open.push(start);
        while let Some(k) = open.pop() {
            n += 1;
            let (x, y) = (k % w, k / w);
            let sides = [(x > 0).then(|| k - 1), (x + 1 < w).then(|| k + 1), (y > 0).then(|| k - w), (y + 1 < h).then(|| k + w)];
            for k in sides.into_iter().flatten() {
                if labels.at[k] == v && ids.at[k] == u32::MAX {
                    ids.at[k] = id;
                    open.push(k);
                }
            }
        }
        all.push((v, n));
    }
    (ids, all)
}
