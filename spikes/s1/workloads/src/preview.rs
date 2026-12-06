//! Preview renderer for PDL files on tiny-skia. Implements PDL-FORMAT.md semantics closely enough
//! to eyeball a workload (sRGB-encoded blending, layers, blur / drop shadow per the spec's
//! Gaussian, clips, group opacity on draws and layers). Not a reference renderer: tiny-skia's
//! coverage and gradient interpolation differ in detail from the spec.
use crate::pdl::{self, Affine, DisplayList, Node, PathData};
use tiny_skia as ts;

fn tsx(m: &Affine) -> ts::Transform {
    let [a, b, c, d, e, f] = m.0.map(|v| v as f32);
    ts::Transform::from_row(a, b, c, d, e, f)
}

fn ts_path(p: &PathData) -> Option<ts::Path> {
    let mut b = ts::PathBuilder::new();
    let mut i = 0;
    for &v in &p.verbs {
        let q = &p.points;
        match v {
            pdl::MOVE => b.move_to(q[i][0], q[i][1]),
            pdl::LINE => b.line_to(q[i][0], q[i][1]),
            pdl::QUAD => b.quad_to(q[i][0], q[i][1], q[i + 1][0], q[i + 1][1]),
            pdl::CUBIC => b.cubic_to(q[i][0], q[i][1], q[i + 1][0], q[i + 1][1], q[i + 2][0], q[i + 2][1]),
            _ => b.close(),
        }
        i += pdl::npts(v);
    }
    b.finish()
}

fn color(c: [u8; 4], op: f32) -> ts::Color {
    ts::Color::from_rgba8(c[0], c[1], c[2], ((c[3] as f32) * op).round().clamp(0.0, 255.0) as u8)
}

fn shader(p: &pdl::Paint, op: f32) -> Option<ts::Shader<'static>> {
    let stops = || p.stops.iter().map(|(o, c)| ts::GradientStop::new(*o, color(*c, op))).collect::<Vec<_>>();
    let mode = match p.spread {
        1 => ts::SpreadMode::Reflect,
        2 => ts::SpreadMode::Repeat,
        _ => ts::SpreadMode::Pad,
    };
    let xf = tsx(&Affine::from_f32(p.xform));
    let g = p.geom;
    match p.kind {
        0 => Some(ts::Shader::SolidColor(color(p.rgba, op))),
        1 => ts::LinearGradient::new(ts::Point::from_xy(g[0], g[1]), ts::Point::from_xy(g[2], g[3]), stops(), mode, xf)
            .or_else(|| p.stops.last().map(|s| ts::Shader::SolidColor(color(s.1, op)))),
        _ => ts::RadialGradient::new(ts::Point::from_xy(g[3], g[4]), g[5], ts::Point::from_xy(g[0], g[1]), g[2], stops(), mode, xf)
            .or_else(|| p.stops.last().map(|s| ts::Shader::SolidColor(color(s.1, op)))),
    }
}

/// Separable Gaussian per PDL-FORMAT.md on a premultiplied RGBA f32 image, in place.
fn gaussian(img: &mut [f32], w: usize, h: usize, sigma: f32) {
    if sigma <= 0.0 {
        return;
    }
    let r = (3.0 * sigma).ceil() as isize;
    let mut k: Vec<f32> = (-r..=r).map(|x| (-(x * x) as f32 / (2.0 * sigma * sigma)).exp()).collect();
    let s: f32 = k.iter().sum();
    k.iter_mut().for_each(|v| *v /= s);
    // bounding box of non-zero content, grown by r
    let (mut x0, mut y0, mut x1, mut y1) = (w, h, 0usize, 0usize);
    for y in 0..h {
        for x in 0..w {
            if img[(y * w + x) * 4 + 3] > 0.0 {
                x0 = x0.min(x);
                y0 = y0.min(y);
                x1 = x1.max(x);
                y1 = y1.max(y);
            }
        }
    }
    if x0 > x1 {
        return;
    }
    let gx0 = (x0 as isize - r).max(0) as usize;
    let gx1 = ((x1 as isize + r) as usize).min(w - 1);
    let gy0 = (y0 as isize - r).max(0) as usize;
    let gy1 = ((y1 as isize + r) as usize).min(h - 1);
    let mut tmp = vec![0f32; w * h * 4];
    for y in y0..=y1 {
        for x in gx0..=gx1 {
            let mut acc = [0f32; 4];
            for (i, kv) in k.iter().enumerate() {
                let sx = x as isize + i as isize - r;
                if sx < 0 || sx >= w as isize {
                    continue;
                }
                let o = (y * w + sx as usize) * 4;
                for c in 0..4 {
                    acc[c] += img[o + c] * kv;
                }
            }
            tmp[(y * w + x) * 4..(y * w + x) * 4 + 4].copy_from_slice(&acc);
        }
    }
    for y in gy0..=gy1 {
        for x in gx0..=gx1 {
            let mut acc = [0f32; 4];
            for (i, kv) in k.iter().enumerate() {
                let sy = y as isize + i as isize - r;
                if sy < 0 || sy >= h as isize {
                    continue;
                }
                let o = (sy as usize * w + x) * 4;
                for c in 0..4 {
                    acc[c] += tmp[o + c] * kv;
                }
            }
            img[(y * w + x) * 4..(y * w + x) * 4 + 4].copy_from_slice(&acc);
        }
    }
}

fn to_f32(p: &ts::Pixmap) -> Vec<f32> {
    p.data().iter().map(|&v| v as f32 / 255.0).collect()
}
fn from_f32(p: &mut ts::Pixmap, img: &[f32]) {
    for (d, s) in p.data_mut().chunks_exact_mut(4).zip(img.chunks_exact(4)) {
        let a = (s[3] * 255.0).round().clamp(0.0, 255.0);
        for c in 0..3 {
            d[c] = (s[c] * 255.0).round().clamp(0.0, a) as u8;
        }
        d[3] = a as u8;
    }
}

pub fn render(dl: &DisplayList, frame: u32, scale: f32) -> ts::Pixmap {
    let w = (dl.width * scale).round() as u32;
    let h = (dl.height * scale).round() as u32;
    let mut root = ts::Pixmap::new(w, h).unwrap();
    let bg = dl.background;
    root.fill(ts::Color::from_rgba8(bg[0], bg[1], bg[2], 255));
    let s = Affine::scale(scale as f64);
    let fi = frame as usize;
    let mut stack: Vec<(ts::Pixmap, pdl::Layer)> = vec![];
    let paths: Vec<Option<ts::Path>> = dl.paths.iter().map(ts_path).collect();
    for n in &dl.nodes {
        match n {
            Node::Draw { path, paint, fill_rule, group, local, opacity, .. } => {
                let (gm, gop) = dl.groups[*group as usize][fi];
                let op = opacity * gop;
                let Some(tp) = &paths[*path as usize] else { continue };
                let Some(sh) = shader(&dl.paints[*paint as usize], op) else { continue };
                let dev = s.mul(&gm).mul(&Affine::from_f32(*local));
                let mut p = ts::Paint::default();
                p.shader = sh;
                p.anti_alias = true;
                let rule = if *fill_rule == 1 { ts::FillRule::EvenOdd } else { ts::FillRule::Winding };
                let target = stack.last_mut().map(|t| &mut t.0).unwrap_or(&mut root);
                target.fill_path(tp, &p, rule, tsx(&dev), None);
            }
            Node::Push(l) => stack.push((ts::Pixmap::new(w, h).unwrap(), l.clone())),
            Node::Pop => {
                let (mut px, l) = stack.pop().unwrap();
                let (gm, gop) = dl.groups[l.group as usize][fi];
                if l.filter == 1 {
                    let mut img = to_f32(&px);
                    gaussian(&mut img, w as usize, h as usize, l.sigma * scale);
                    from_f32(&mut px, &img);
                } else if l.filter == 2 {
                    let img = to_f32(&px);
                    let mut sh = vec![0f32; img.len()];
                    let a = l.shadow_rgba[3] as f32 / 255.0;
                    let col = [l.shadow_rgba[0] as f32 / 255.0 * a, l.shadow_rgba[1] as f32 / 255.0 * a, l.shadow_rgba[2] as f32 / 255.0 * a, a];
                    let (dx, dy) = ((l.dx * scale).round() as isize, (l.dy * scale).round() as isize);
                    for y in 0..h as isize {
                        for x in 0..w as isize {
                            let (sx, sy) = (x - dx, y - dy);
                            if sx < 0 || sy < 0 || sx >= w as isize || sy >= h as isize {
                                continue;
                            }
                            let al = img[((sy * w as isize + sx) * 4 + 3) as usize];
                            let o = ((y * w as isize + x) * 4) as usize;
                            for c in 0..4 {
                                sh[o + c] = al * col[c];
                            }
                        }
                    }
                    gaussian(&mut sh, w as usize, h as usize, l.sigma * scale);
                    let mut out = sh;
                    for (o, s) in out.chunks_exact_mut(4).zip(img.chunks_exact(4)) {
                        for c in 0..4 {
                            o[c] = s[c] + o[c] * (1.0 - s[3]);
                        }
                    }
                    from_f32(&mut px, &out);
                }
                if l.clip_path != pdl::NO_CLIP {
                    if let Some(cp) = &paths[l.clip_path as usize] {
                        let mut m = ts::Mask::new(w, h).unwrap();
                        let rule = if l.clip_rule == 1 { ts::FillRule::EvenOdd } else { ts::FillRule::Winding };
                        m.fill_path(cp, rule, true, tsx(&s.mul(&gm).mul(&Affine::from_f32(l.clip_local))));
                        px.apply_mask(&m);
                    }
                }
                let pp = ts::PixmapPaint { opacity: l.opacity * gop, blend_mode: ts::BlendMode::SourceOver, quality: ts::FilterQuality::Nearest };
                let target = stack.last_mut().map(|t| &mut t.0).unwrap_or(&mut root);
                target.draw_pixmap(0, 0, px.as_ref(), &pp, ts::Transform::identity(), None);
            }
        }
    }
    root
}
