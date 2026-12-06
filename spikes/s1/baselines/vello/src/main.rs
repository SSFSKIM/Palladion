//! pdl_vello: renders a PDL v1 display list with vello_cpu (S1 baseline). See ../README.md.
//!
//! Native vello_cpu: flattening + sparse-strip rasterization, nonzero / even-odd, solid / linear /
//! two-point-radial gradients (premultiplied sRGB interpolation, pad / reflect / repeat),
//! isolated layers with clip path and opacity (`push_layer`), image paint, multithreaded
//! rendering (`num_threads`). Optional (`--native-filters`, single-thread only): vello's own
//! blur / drop-shadow filter layers, which approximate the Gaussian (decimation pyramid).
//! Ours: exact PDL filters (s1util, shared with pdl_blend2d) on a filtered layer rendered by a
//! sub-context and composited back as an image; the k x k downsample.

mod pdl;

use std::ffi::CString;
use std::os::raw::c_char;
use std::collections::HashMap;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::{Arc, Mutex};

use pdl::{Affine, DisplayList, Node, NO_CLIP};
use vello_cpu::color::{AlphaColor, Srgb};
use vello_cpu::filter_effects::{EdgeMode, Filter, FilterPrimitive};
use vello_cpu::kurbo::{self, BezPath, Rect};
use vello_cpu::peniko::{ColorStop, Extend, Fill, Gradient, ImageQuality, ImageSampler};
use vello_cpu::{Image, ImageSource, Pixmap, RasterizerSettings, RenderContext, RenderMode, RenderSettings, Resources};

unsafe extern "C" {
    fn s1_pool_init(n: i32);
    fn s1_blur(px: *mut u8, w: i32, h: i32, stride: usize, sigma: f32);
    fn s1_drop_shadow(px: *mut u8, w: i32, h: i32, stride: usize, sigma: f32, dx: f32, dy: f32, color: *const f32);
    fn s1_downsample(src: *const u8, sw: i32, sh: i32, sstride: usize, k: i32, bgra: i32, dst: *mut f32);
    fn s1_sample_alpha4(src: *const u8, sw: i32, sh: i32, sstride: usize, k: i32, dst: *mut f32);
    fn s1_write_png(path: *const c_char, rgba: *const f32, w: i32, h: i32) -> i32;
    fn s1_write_f32(path: *const c_char, rgba: *const f32, w: i32, h: i32) -> i32;
    fn s1_now_ms() -> f64;
    fn s1_peak_rss_mb() -> f64;
}
fn now() -> f64 {
    unsafe { s1_now_ms() }
}

// ---------------------------------------------------------------- layer geometry (mirrors harness.h)
#[derive(Clone, Copy, Default, Debug)]
struct IRect {
    x0: i32,
    y0: i32,
    x1: i32,
    y1: i32,
}
impl IRect {
    fn empty(&self) -> bool {
        self.x1 <= self.x0 || self.y1 <= self.y0
    }
    fn w(&self) -> i32 {
        self.x1 - self.x0
    }
    fn h(&self) -> i32 {
        self.y1 - self.y0
    }
    fn unite(&self, o: &IRect) -> IRect {
        if self.empty() {
            return *o;
        }
        if o.empty() {
            return *self;
        }
        IRect { x0: self.x0.min(o.x0), y0: self.y0.min(o.y0), x1: self.x1.max(o.x1), y1: self.y1.max(o.y1) }
    }
    fn intersect(&self, o: &IRect) -> IRect {
        let r = IRect { x0: self.x0.max(o.x0), y0: self.y0.max(o.y0), x1: self.x1.min(o.x1), y1: self.y1.min(o.y1) };
        if r.empty() { IRect::default() } else { r }
    }
    fn expand(&self, a: i32, b: i32, c: i32, d: i32) -> IRect {
        if self.empty() {
            return *self;
        }
        IRect { x0: self.x0 - a, y0: self.y0 - b, x1: self.x1 + c, y1: self.y1 + d }
    }
    fn translate(&self, dx: i32, dy: i32) -> IRect {
        if self.empty() {
            return *self;
        }
        IRect { x0: self.x0 + dx, y0: self.y0 + dy, x1: self.x1 + dx, y1: self.y1 + dy }
    }
}

fn device_bbox(bb: &[f32; 4], m: &Affine) -> IRect {
    let xs = [bb[0], bb[2], bb[0], bb[2]];
    let ys = [bb[1], bb[1], bb[3], bb[3]];
    let (mut mnx, mut mny, mut mxx, mut mxy) = (1e30f32, 1e30f32, -1e30f32, -1e30f32);
    for i in 0..4 {
        let x = m[0] * xs[i] + m[2] * ys[i] + m[4];
        let y = m[1] * xs[i] + m[3] * ys[i] + m[5];
        mnx = mnx.min(x);
        mny = mny.min(y);
        mxx = mxx.max(x);
        mxy = mxy.max(y);
    }
    if !(mnx <= mxx) || !(mny <= mxy) {
        return IRect::default();
    }
    let cl = |v: f32| v.clamp(-1e8, 1e8) as i32;
    IRect { x0: cl(mnx.floor()) - 1, y0: cl(mny.floor()) - 1, x1: cl(mxx.ceil()) + 1, y1: cl(mxy.ceil()) + 1 }
}

fn blur_radius(sigma_px: f32) -> i32 {
    if sigma_px > 0.0 { (3.0 * sigma_px as f64).ceil() as i32 } else { 0 }
}

struct LayerBox {
    extent: IRect,
    work: IRect,
}

// ---------------------------------------------------------------- renderer
/// Immutable per-file render data (shared by the prerender worker threads).
struct Scene<'a> {
    d: &'a DisplayList,
    pop: Vec<usize>,
    sc: f32,
    canvas: IRect,
    paths: Vec<BezPath>,
    grads: Vec<Option<Gradient>>,
    native_filters: bool,
    raster: RasterizerSettings,
}

/// Mutable per-thread render state.
struct St {
    filter_ms: f64,
    sub_ms: f64,
    sub_depth: u32,
    resources: Resources,
    /// Filtered layers already rendered and filtered this frame (by the parallel prerender).
    pre: HashMap<usize, (LayerBox, Pixmap)>,
}

impl St {
    fn new() -> Self {
        St { filter_ms: 0.0, sub_ms: 0.0, sub_depth: 0, resources: Resources::new(), pre: HashMap::new() }
    }
}

fn k(m: &Affine) -> kurbo::Affine {
    kurbo::Affine::new(m.map(|v| v as f64))
}

fn apply_filter(pm: &mut Pixmap, w: &IRect, node: &Node, sc: f32) {
    let Node::Push { filter, sigma, dx, dy, shadow_rgba, .. } = node else { unreachable!() };
    let stride = w.w() as usize * 4;
    let px = pm.data_as_u8_slice_mut().as_mut_ptr();
    unsafe {
        if *filter == 1 {
            s1_blur(px, w.w(), w.h(), stride, sigma * sc);
        } else {
            let a = shadow_rgba[3] as f32;
            let col = [shadow_rgba[0] as f32 * a / 255.0, shadow_rgba[1] as f32 * a / 255.0, shadow_rgba[2] as f32 * a / 255.0, a];
            s1_drop_shadow(px, w.w(), w.h(), stride, sigma * sc, dx * sc, dy * sc, col.as_ptr());
        }
    }
    pm.set_may_have_transparency(true);
}

impl<'a> Scene<'a> {
    fn new(d: &'a DisplayList, s: f32, kss: i32, native_filters: bool, raster: RasterizerSettings) -> Self {
        let mut pop = vec![0usize; d.nodes.len()];
        let mut st = vec![];
        for (i, n) in d.nodes.iter().enumerate() {
            match n {
                Node::Push { .. } => st.push(i),
                Node::Pop => pop[st.pop().unwrap()] = i,
                _ => {}
            }
        }
        let sc = s * kss as f32;
        let canvas = IRect { x0: 0, y0: 0, x1: (d.width * sc).round() as i32, y1: (d.height * sc).round() as i32 };
        let paths = d.paths.iter().map(|p| build_path(d, p)).collect();
        let grads = d.paints.iter().map(|p| build_gradient(d, p)).collect();
        Scene { d, pop, sc, canvas, paths, grads, native_filters, raster }
    }

    fn device(&self, f: u32, g: u32, local: &Affine) -> Affine {
        self.d.device(f, self.sc, g, local)
    }

    fn layer_op(&self, f: u32, i: usize) -> f32 {
        let Node::Push { group, opacity, .. } = &self.d.nodes[i] else { unreachable!() };
        opacity * self.d.group(f, *group).opacity
    }

    fn content_bbox(&self, f: u32, i0: usize, i1: usize) -> IRect {
        let mut r = IRect::default();
        let mut i = i0;
        while i < i1 {
            match &self.d.nodes[i] {
                Node::Draw { path, group, local, opacity, .. } => {
                    if opacity * self.d.group(f, *group).opacity > 0.0 {
                        r = r.unite(&device_bbox(&self.d.paths[*path as usize].bbox, &self.device(f, *group, local)));
                    }
                }
                Node::Push { .. } => {
                    if self.layer_op(f, i) > 0.0 {
                        r = r.unite(&self.layer_box(f, i).extent);
                    }
                    i = self.pop[i];
                }
                Node::Pop => {}
            }
            i += 1;
        }
        r
    }

    fn layer_box(&self, f: u32, i: usize) -> LayerBox {
        let Node::Push { group, filter, sigma, dx, dy, clip_path, clip_local, .. } = &self.d.nodes[i] else { unreachable!() };
        let c = self.content_bbox(f, i + 1, self.pop[i]);
        let (mut r, mut ddx, mut ddy) = (0, 0, 0);
        let mut ff = c;
        if *filter == 1 {
            r = blur_radius(sigma * self.sc);
            ff = c.expand(r, r, r, r);
        } else if *filter == 2 {
            r = blur_radius(sigma * self.sc);
            let (dxp, dyp) = (dx * self.sc, dy * self.sc);
            ddx = dxp.abs().ceil() as i32 + 1;
            ddy = dyp.abs().ceil() as i32 + 1;
            let sh = c.expand(r, r, r + 1, r + 1).translate(dxp.floor() as i32, dyp.floor() as i32);
            ff = c.unite(&sh);
        }
        let mut e = ff.intersect(&self.canvas);
        if *clip_path != NO_CLIP {
            e = e.intersect(&device_bbox(&self.d.paths[*clip_path as usize].bbox, &self.device(f, *group, clip_local)));
        }
        let mut w = e;
        if *filter != 0 {
            w = e.expand(r + ddx, r + ddy, r + ddx, r + ddy).intersect(&ff).intersect(&self.canvas);
        }
        LayerBox { extent: e, work: w }
    }

    fn set_paint(&self, ctx: &mut RenderContext, paint: usize, op: f32) {
        let p = &self.d.paints[paint];
        match &self.grads[paint] {
            None => {
                let c = AlphaColor::<Srgb>::from_rgba8(p.rgba[0], p.rgba[1], p.rgba[2], p.rgba[3]);
                ctx.set_paint(if op < 1.0 { c.multiply_alpha(op) } else { c });
                ctx.reset_paint_transform();
            }
            Some(g) => {
                ctx.set_paint(if op < 1.0 { g.clone().multiply_alpha(op) } else { g.clone() });
                ctx.set_paint_transform(k(&p.xform));
            }
        }
    }

    /// Outermost filtered layers in [i0, i1) that are visible at frame f.
    fn filtered_layers(&self, f: u32, i0: usize, i1: usize, out: &mut Vec<usize>) {
        let mut i = i0;
        while i < i1 {
            if let Node::Push { filter, .. } = &self.d.nodes[i] {
                let end = self.pop[i];
                if self.layer_op(f, i) > 0.0 {
                    if *filter != 0 {
                        out.push(i);
                    } else {
                        self.filtered_layers(f, i + 1, end, out);
                    }
                }
                i = end;
            }
            i += 1;
        }
    }

    /// Render a filtered layer's content offscreen (into ctxs[0], sized to its work box) and filter it.
    fn offscreen(&self, st: &mut St, ctxs: &mut [RenderContext], f: u32, i: usize, lb: &LayerBox) -> Pixmap {
        let w = lb.work;
        let ts = now();
        let mut pm = Pixmap::new(w.w() as u16, w.h() as u16);
        ctxs[0].reset_and_resize(w.w() as u16, w.h() as u16);
        st.sub_depth += 1;
        self.render_range(st, ctxs, f, w.x0, w.y0, i + 1, self.pop[i]);
        st.sub_depth -= 1;
        ctxs[0].flush();
        ctxs[0].render_with(&mut pm, &mut st.resources, self.raster);
        if st.sub_depth == 0 {
            st.sub_ms += now() - ts; // offscreen record + render, incl. nested filters
        }
        let t0 = now();
        apply_filter(&mut pm, &w, &self.d.nodes[i], self.sc);
        st.filter_ms += now() - t0;
        pm
    }

    /// Render nodes [i0, i1) into ctxs[0], whose pixel (0,0) is device pixel (ox, oy);
    /// ctxs[1..] are free contexts for filtered sub-layers.
    fn render_range(&self, st: &mut St, ctxs: &mut [RenderContext], f: u32, ox: i32, oy: i32, i0: usize, i1: usize) {
        let off = [1.0, 0.0, 0.0, 1.0, -ox as f32, -oy as f32];
        let mut i = i0;
        while i < i1 {
            match &self.d.nodes[i] {
                Node::Draw { path, paint, fill_rule, group, local, opacity, .. } => {
                    let op = opacity * self.d.group(f, *group).opacity;
                    if op > 0.0 {
                        let ctx = &mut ctxs[0];
                        ctx.set_transform(k(&pdl::mul(&off, &self.device(f, *group, local))));
                        ctx.set_fill_rule(if *fill_rule == 1 { Fill::EvenOdd } else { Fill::NonZero });
                        self.set_paint(ctx, *paint as usize, op);
                        ctx.fill_path(&self.paths[*path as usize]);
                    }
                }
                Node::Push { group, filter, sigma, dx, dy, shadow_rgba, clip_path, clip_rule, clip_local, .. } => {
                    let op = self.layer_op(f, i);
                    let end = self.pop[i];
                    let has_clip = *clip_path != NO_CLIP;
                    let clip_xf = |ctx: &mut RenderContext| {
                        ctx.set_transform(k(&pdl::mul(&off, &self.device(f, *group, clip_local))));
                        ctx.set_fill_rule(if *clip_rule == 1 { Fill::EvenOdd } else { Fill::NonZero });
                    };
                    if op <= 0.0 {
                    } else if *filter == 0 && !has_clip && op >= 1.0 {
                        // pass-through group: source-over is associative, no isolation needed
                        self.render_range(st, ctxs, f, ox, oy, i + 1, end);
                    } else if *filter == 0 || self.native_filters {
                        let clip = if has_clip {
                            clip_xf(&mut ctxs[0]);
                            Some(&self.paths[*clip_path as usize])
                        } else {
                            None
                        };
                        ctxs[0].push_layer(clip, None, if op < 1.0 { Some(op) } else { None }, None, None);
                        let mut pushes = 1;
                        if *filter != 0 {
                            // vello's own filter (approximate Gaussian; single-threaded only)
                            ctxs[0].set_transform(k(&[self.sc, 0.0, 0.0, self.sc, -ox as f32, -oy as f32]));
                            let prim = if *filter == 1 {
                                FilterPrimitive::GaussianBlur { std_deviation_x: *sigma, std_deviation_y: *sigma, edge_mode: EdgeMode::None }
                            } else {
                                let s = shadow_rgba;
                                FilterPrimitive::DropShadow {
                                    dx: *dx, dy: *dy, std_deviation: *sigma,
                                    color: AlphaColor::<Srgb>::from_rgba8(s[0], s[1], s[2], s[3]),
                                    edge_mode: EdgeMode::None,
                                }
                            };
                            ctxs[0].push_filter_layer(Filter::from_primitive(prim));
                            pushes = 2;
                        }
                        self.render_range(st, ctxs, f, ox, oy, i + 1, end);
                        for _ in 0..pushes {
                            ctxs[0].pop_layer();
                        }
                    } else {
                        let (lb, pm) = match st.pre.remove(&i) {
                            Some(p) => p,
                            None => {
                                let lb = self.layer_box(f, i);
                                if lb.extent.empty() {
                                    i = end + 1;
                                    continue;
                                }
                                let pm = self.offscreen(st, &mut ctxs[1..], f, i, &lb);
                                (lb, pm)
                            }
                        };
                        let w = lb.work;
                        if has_clip {
                            clip_xf(&mut ctxs[0]);
                            ctxs[0].push_layer(Some(&self.paths[*clip_path as usize]), None, if op < 1.0 { Some(op) } else { None }, None, None);
                        }
                        let img = Image {
                            image: ImageSource::Pixmap(Arc::new(pm)),
                            sampler: ImageSampler {
                                x_extend: Extend::Pad, y_extend: Extend::Pad, quality: ImageQuality::Low,
                                alpha: if has_clip { 1.0 } else { op },
                            },
                        };
                        let ctx = &mut ctxs[0];
                        ctx.set_transform(kurbo::Affine::translate(((w.x0 - ox) as f64, (w.y0 - oy) as f64)));
                        ctx.reset_paint_transform();
                        ctx.set_paint(img);
                        let e = lb.extent;
                        ctx.fill_rect(&Rect::new((e.x0 - w.x0) as f64, (e.y0 - w.y0) as f64, (e.x1 - w.x0) as f64, (e.y1 - w.y0) as f64));
                        if has_clip {
                            ctx.pop_layer();
                        }
                    }
                    i = end;
                }
                Node::Pop => {}
            }
            i += 1;
        }
    }

    /// Render every outermost filtered layer of [i0, i1) in parallel, one single-threaded
    /// vello context stack per worker, into st.pre. vello_cpu's multithreaded mode parallelises
    /// within one scene; a scene of many small offscreen layers is better parallelised across them.
    fn prerender(&self, st: &mut St, workers: &mut [Worker], f: u32, i0: usize, i1: usize) {
        let mut jobs = vec![];
        self.filtered_layers(f, i0, i1, &mut jobs);
        let jobs: Vec<(usize, LayerBox)> = jobs.into_iter().map(|i| (i, self.layer_box(f, i))).filter(|(_, lb)| !lb.extent.empty()).collect();
        if jobs.is_empty() {
            return;
        }
        let ts = now();
        let next = AtomicUsize::new(0);
        let results: Vec<Mutex<Option<Pixmap>>> = jobs.iter().map(|_| Mutex::new(None)).collect();
        let nw = workers.len().min(jobs.len());
        // contents first (parallel across layers), filters after (each one parallel inside)
        std::thread::scope(|s| {
            for w in workers.iter_mut().take(nw) {
                let (jobs, results, next) = (&jobs, &results, &next);
                s.spawn(move || {
                    loop {
                        let j = next.fetch_add(1, Ordering::Relaxed);
                        if j >= jobs.len() {
                            break;
                        }
                        let (i, lb) = &jobs[j];
                        let wb = lb.work;
                        let mut pm = Pixmap::new(wb.w() as u16, wb.h() as u16);
                        w.ctxs[0].reset_and_resize(wb.w() as u16, wb.h() as u16);
                        self.render_range(&mut w.st, &mut w.ctxs, f, wb.x0, wb.y0, i + 1, self.pop[*i]);
                        w.ctxs[0].flush();
                        w.ctxs[0].render_with(&mut pm, &mut w.st.resources, self.raster);
                        *results[j].lock().unwrap() = Some(pm);
                    }
                });
            }
        });
        let nested_filter_ms: f64 = workers.iter_mut().map(|w| std::mem::take(&mut w.st.filter_ms)).sum();
        st.sub_ms += now() - ts;
        let t0 = now();
        for ((i, lb), r) in jobs.into_iter().zip(results) {
            let mut pm = r.into_inner().unwrap().unwrap();
            apply_filter(&mut pm, &lb.work, &self.d.nodes[i], self.sc);
            st.pre.insert(i, (lb, pm));
        }
        // nested filters ran inside the parallel phase (serially per worker): count their thread time too
        st.filter_ms += now() - t0 + nested_filter_ms;
    }
}

/// A prerender worker: its own single-threaded context stack and state.
struct Worker {
    ctxs: Vec<RenderContext>,
    st: St,
}

fn build_path(d: &DisplayList, p: &pdl::Path) -> BezPath {
    let mut b = BezPath::new();
    let mut q = p.point_start as usize * 2;
    let pt = |i: usize| (d.points[i] as f64, d.points[i + 1] as f64);
    for v in &d.verbs[p.verb_start as usize..(p.verb_start + p.verb_count) as usize] {
        match *v {
            pdl::MOVE => { b.move_to(pt(q)); q += 2; }
            pdl::LINE => { b.line_to(pt(q)); q += 2; }
            pdl::QUAD => { b.quad_to(pt(q), pt(q + 2)); q += 4; }
            pdl::CUBIC => { b.curve_to(pt(q), pt(q + 2), pt(q + 4)); q += 6; }
            pdl::CLOSE => b.close_path(),
            _ => panic!("bad verb"),
        }
    }
    b
}

fn build_gradient(d: &DisplayList, p: &pdl::Paint) -> Option<Gradient> {
    if p.kind == 0 {
        return None;
    }
    let g = &p.geom;
    let grad = if p.kind == 1 {
        Gradient::new_linear((g[0] as f64, g[1] as f64), (g[2] as f64, g[3] as f64))
    } else {
        // SVG two-point conical: start (focal) circle (fx fy fr) at t=0, end circle (cx cy r) at t=1
        Gradient::new_two_point_radial((g[3] as f64, g[4] as f64), g[5], (g[0] as f64, g[1] as f64), g[2])
    };
    let ext = match p.spread { 1 => Extend::Reflect, 2 => Extend::Repeat, _ => Extend::Pad };
    let stops: Vec<ColorStop> = d.stops[p.stop_start as usize..(p.stop_start + p.stop_count) as usize]
        .iter()
        .map(|s| ColorStop::from((s.offset, AlphaColor::<Srgb>::from_rgba8(s.rgba[0], s.rgba[1], s.rgba[2], s.rgba[3]))))
        .collect();
    Some(grad.with_extend(ext).with_stops(stops.as_slice()))
}

fn max_depth(d: &DisplayList) -> usize {
    let (mut cur, mut mx) = (0usize, 0usize);
    for n in &d.nodes {
        match n {
            Node::Push { .. } => { cur += 1; mx = mx.max(cur); }
            Node::Pop => cur -= 1,
            _ => {}
        }
    }
    mx
}

// ---------------------------------------------------------------- CLI
struct Opts {
    input: String,
    scale: f32,
    k: i32,
    f0: u32,
    f1: i64,
    threads: i32,
    repeat: u32,
    step: u32,
    out_dir: String,
    prefix: String,
    json: String,
    quiet: bool,
    native_filters: bool,
    f32_pipeline: bool,
    dump: bool,
    layer: i64,
}

fn usage() -> ! {
    eprintln!(
        "usage: pdl_vello FILE.pdl [--scale S] [--k K] [--frames A:B] [--step N] [--threads N] [--repeat R]\n\
         \x20         [--out DIR] [--prefix NAME] [--json PATH] [--quiet] [--native-filters] [--f32] [--dump]\n\
         \x20 S: 1 = 1080p, 2 = 4K. K: supersampling (render at K*S, box-downsample K x K).\n\
         \x20 N: -1 all cores (default; vello num_threads = cores - 1 workers), 0 single-threaded.\n\
         \x20 --native-filters: vello's own (approximate) filters; requires --threads 0.\n\
         \x20 --f32: vello's f32 pipeline (RenderMode::OptimizeQuality) instead of u8.\n\
         \x20 --layer NODE: render only that layer (isolated, on transparent); also write NAME_####.b4.f32,\n\
         \x20   the alpha at the 4 MSAA positions (the k x k supersample containing each).\n\
         \x20 --dump: print the canonical text dump of the file (compare with tools/pdl_dump.py)."
    );
    std::process::exit(2)
}

fn parse_args() -> Opts {
    let mut o = Opts {
        input: String::new(), scale: 1.0, k: 1, f0: 0, f1: -1, threads: -1, repeat: 1, step: 1, out_dir: String::new(),
        prefix: "frame".into(), json: String::new(), quiet: false, native_filters: false, f32_pipeline: false, dump: false, layer: -1,
    };
    let a: Vec<String> = std::env::args().collect();
    let mut i = 1;
    while i < a.len() {
        let cur = a[i].clone();
        let mut next = || { i += 1; a.get(i).cloned().unwrap_or_else(|| usage()) };
        match cur.as_str() {
            "--scale" => o.scale = next().parse().unwrap(),
            "--k" => o.k = next().parse().unwrap(),
            "--frames" => {
                let v = next();
                let (x, y) = v.split_once(':').unwrap_or_else(|| usage());
                o.f0 = x.parse().unwrap();
                o.f1 = y.parse().unwrap();
            }
            "--threads" => o.threads = next().parse().unwrap(),
            "--repeat" => o.repeat = next().parse().unwrap(),
            "--step" => o.step = next().parse::<u32>().unwrap().max(1),
            "--out" => o.out_dir = next(),
            "--prefix" => o.prefix = next(),
            "--json" => o.json = next(),
            "--quiet" => o.quiet = true,
            "--native-filters" => o.native_filters = true,
            "--f32" => o.f32_pipeline = true,
            "--dump" => o.dump = true,
            "--layer" => o.layer = next().parse().unwrap(),
            s if s.starts_with('-') => usage(),
            s => o.input = s.to_string(),
        }
        i += 1;
    }
    if o.input.is_empty() {
        usage();
    }
    o
}

fn pct(v: &[f64], p: f64) -> f64 {
    if v.is_empty() {
        return 0.0;
    }
    let mut s = v.to_vec();
    s.sort_by(|a, b| a.partial_cmp(b).unwrap());
    let idx = p * (s.len() - 1) as f64;
    let (lo, hi) = (idx.floor() as usize, idx.ceil() as usize);
    s[lo] + (s[hi] - s[lo]) * (idx - lo as f64)
}

fn stats(v: &[f64]) -> String {
    let mean = if v.is_empty() { 0.0 } else { v.iter().sum::<f64>() / v.len() as f64 };
    format!(
        "{{\"median\": {:.4}, \"p10\": {:.4}, \"p90\": {:.4}, \"min\": {:.4}, \"max\": {:.4}, \"mean\": {:.4}}}",
        pct(v, 0.5), pct(v, 0.1), pct(v, 0.9), pct(v, 0.0), pct(v, 1.0), mean
    )
}

fn main() {
    let mut o = parse_args();
    let ts = now();
    let data = std::fs::read(&o.input).expect("read input");
    let d = pdl::parse(&data).unwrap_or_else(|e| panic!("{e}"));
    if o.dump {
        print!("{}", pdl::dump(&d));
        return;
    }
    if o.f1 < 0 || o.f1 > d.frame_count as i64 {
        o.f1 = d.frame_count as i64;
    }
    let cores = std::thread::available_parallelism().map(|n| n.get()).unwrap_or(1) as i32;
    let workers = if o.threads < 0 { cores - 1 } else { o.threads };
    if o.native_filters && workers != 0 {
        eprintln!("--native-filters requires --threads 0 (vello_cpu panics on filters in multithreaded mode)");
        std::process::exit(2);
    }
    unsafe { s1_pool_init(if o.threads < 0 { cores } else { o.threads.max(1) }) };
    let raster = RasterizerSettings {
        render_mode: if o.f32_pipeline { RenderMode::OptimizeQuality } else { RenderMode::OptimizeSpeed },
        ..Default::default()
    };
    let sc = Scene::new(&d, o.scale, o.k, o.native_filters, raster);
    let mut st = St::new();
    let (rw, rh) = (sc.canvas.x1, sc.canvas.y1);
    let (w, h) = (rw / o.k, rh / o.k);
    let settings = RenderSettings { num_threads: workers as u16, ..Default::default() };
    let depth = max_depth(&d);
    // Sub-contexts (filtered layers rendered offscreen) may use another worker count:
    // S1_VELLO_SUB_THREADS (default: same as the main context).
    let sub_threads: u16 = std::env::var("S1_VELLO_SUB_THREADS").ok().and_then(|v| v.parse().ok()).unwrap_or(workers as u16);
    let sub_settings = RenderSettings { num_threads: sub_threads, ..Default::default() };
    let mut ctxs: Vec<RenderContext> = (0..=depth)
        .map(|i| if i == 0 { RenderContext::new_with(rw as u16, rh as u16, settings) } else { RenderContext::new_with(1, 1, sub_settings) })
        .collect();
    // Parallel prerender of filtered layers (multithreaded runs only; S1_VELLO_PRERENDER=0 disables):
    // one worker per core, each with a single-threaded context stack.
    let prerender = workers > 0 && !o.native_filters && std::env::var("S1_VELLO_PRERENDER").map(|v| v != "0").unwrap_or(true);
    let mut pool: Vec<Worker> = if prerender {
        (0..cores)
            .map(|_| Worker {
                ctxs: (0..depth.max(1)).map(|_| RenderContext::new_with(1, 1, RenderSettings { num_threads: 0, ..Default::default() })).collect(),
                st: St::new(),
            })
            .collect()
    } else {
        vec![]
    };
    let mut frame = Pixmap::new(rw as u16, rh as u16);
    let mut out = vec![0f32; (w * h * 4) as usize];
    let setup_ms = now() - ts;
    let bg = d.background;
    let (r0, r1) = if o.layer >= 0 {
        let l = o.layer as usize;
        assert!(matches!(d.nodes.get(l), Some(Node::Push { .. })), "--layer: not a PUSH_LAYER");
        (l, sc.pop[l] + 1)
    } else {
        (0, d.nodes.len())
    };
    let mut b4 = vec![0f32; if o.layer >= 0 { out.len() } else { 0 }];

    let render = |f: u32, st: &mut St, pool: &mut Vec<Worker>, ctxs: &mut Vec<RenderContext>, frame: &mut Pixmap, out: &mut Vec<f32>| -> [f64; 6] {
        st.filter_ms = 0.0;
        st.sub_ms = 0.0;
        let t0 = now();
        if !pool.is_empty() {
            sc.prerender(st, pool, f, r0, r1);
        }
        ctxs[0].reset();
        if o.layer < 0 {
            ctxs[0].set_paint(AlphaColor::<Srgb>::from_rgba8(bg[0], bg[1], bg[2], 255));
            ctxs[0].fill_rect(&Rect::new(0.0, 0.0, rw as f64, rh as f64));
        }
        sc.render_range(st, ctxs, f, 0, 0, r0, r1);
        ctxs[0].flush();
        ctxs[0].render_with(&mut *frame, &mut st.resources, sc.raster);
        let t1 = now();
        unsafe { s1_downsample(frame.data_as_u8_slice().as_ptr(), rw, rh, rw as usize * 4, o.k, 0, out.as_mut_ptr()) };
        let t2 = now();
        [f as f64, t2 - t0, (t1 - t0) - st.filter_ms, st.filter_ms, t2 - t1, st.sub_ms]
    };

    render(o.f0, &mut st, &mut pool, &mut ctxs, &mut frame, &mut out); // warm-up
    let mut times: Vec<[f64; 6]> = vec![];
    for rep in 0..o.repeat {
        for f in (o.f0..o.f1 as u32).step_by(o.step as usize) {
            let t = render(f, &mut st, &mut pool, &mut ctxs, &mut frame, &mut out);
            times.push(t);
            if !o.out_dir.is_empty() && rep == 0 {
                let p = CString::new(format!("{}/{}_{:04}.f32", o.out_dir, o.prefix, f)).unwrap();
                unsafe { s1_write_f32(p.as_ptr(), out.as_ptr(), w, h) };
                let p = CString::new(format!("{}/{}_{:04}.png", o.out_dir, o.prefix, f)).unwrap();
                unsafe { s1_write_png(p.as_ptr(), out.as_ptr(), w, h) };
                if o.layer >= 0 {
                    unsafe { s1_sample_alpha4(frame.data_as_u8_slice().as_ptr(), rw, rh, rw as usize * 4, o.k, b4.as_mut_ptr()) };
                    let p = CString::new(format!("{}/{}_{:04}.b4.f32", o.out_dir, o.prefix, f)).unwrap();
                    unsafe { s1_write_f32(p.as_ptr(), b4.as_ptr(), w, h) };
                }
            }
        }
    }
    let col = |j: usize| times.iter().map(|t| t[j]).collect::<Vec<_>>();
    let rss = unsafe { s1_peak_rss_mb() };
    if !o.quiet {
        let tot = col(1);
        eprintln!(
            "vello_cpu {} s={} k={} threads={} frames={}: total median {:.2} ms [p10 {:.2}, p90 {:.2}], filter median {:.2} ms, rss {:.0} MB",
            o.input, o.scale, o.k, workers, times.len(), pct(&tot, 0.5), pct(&tot, 0.1), pct(&tot, 0.9), pct(&col(3), 0.5), rss
        );
    }
    let per_frame: Vec<String> = times.iter().map(|t| format!("[{}, {:.4}, {:.4}, {:.4}, {:.4}]", t[0], t[1], t[2], t[3], t[4])).collect();
    let json = format!(
        "{{\n  \"lib\": \"vello_cpu\", \"version\": \"0.4.0\", \"input\": \"{}\", \"scale\": {}, \"k\": {},\n  \
         \"width\": {}, \"height\": {}, \"render_width\": {}, \"render_height\": {}, \"threads\": {}, \"vello_num_threads\": {}, \"vello_sub_num_threads\": {}, \"layer_prerender\": {},\n  \
         \"pipeline\": \"{}\", \"native_filters\": {}, \"frames\": [{}, {}], \"step\": {}, \"repeat\": {}, \"setup_ms\": {:.3}, \"peak_rss_mb\": {:.1},\n  \
         \"total_ms\": {},\n  \"raster_ms\": {},\n  \"filter_ms\": {},\n  \"downsample_ms\": {},\n  \"offscreen_layer_ms\": {},\n  \
         \"per_frame\": [{}],\n  \"per_frame_fields\": [\"frame\", \"total\", \"raster\", \"filter\", \"downsample\"]\n}}\n",
        o.input, o.scale, o.k, w, h, rw, rh, if o.threads < 0 { cores } else { o.threads }, workers, sub_threads, prerender,
        if o.f32_pipeline { "f32" } else { "u8" }, o.native_filters, o.f0, o.f1, o.step, o.repeat, setup_ms, rss,
        stats(&col(1)), stats(&col(2)), stats(&col(3)), stats(&col(4)), stats(&col(5)), per_frame.join(", ")
    );
    if o.json.is_empty() {
        if !o.quiet {
            print!("{json}");
        }
    } else {
        std::fs::write(&o.json, json).expect("write json");
    }
}
