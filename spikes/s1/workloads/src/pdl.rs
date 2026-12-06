//! PDL v1 in-memory model, writer and reader. Byte layout: ../../common/PDL-FORMAT.md.
use std::collections::HashMap;

pub const MOVE: u8 = 0;
pub const LINE: u8 = 1;
pub const QUAD: u8 = 2;
pub const CUBIC: u8 = 3;
pub const CLOSE: u8 = 4;
pub const NO_CLIP: u32 = 0xFFFF_FFFF;

pub fn npts(v: u8) -> usize {
    match v {
        MOVE | LINE => 1,
        QUAD => 2,
        CUBIC => 3,
        _ => 0,
    }
}

/// SVG-order affine `[a b c d e f]`: x' = a x + c y + e, y' = b x + d y + f. Computed in f64.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Affine(pub [f64; 6]);

impl Affine {
    pub const IDENTITY: Affine = Affine([1.0, 0.0, 0.0, 1.0, 0.0, 0.0]);
    pub fn translate(x: f64, y: f64) -> Self {
        Affine([1.0, 0.0, 0.0, 1.0, x, y])
    }
    pub fn scale(s: f64) -> Self {
        Affine([s, 0.0, 0.0, s, 0.0, 0.0])
    }
    pub fn scale_xy(sx: f64, sy: f64) -> Self {
        Affine([sx, 0.0, 0.0, sy, 0.0, 0.0])
    }
    pub fn rotate_deg(deg: f64) -> Self {
        let (s, c) = deg.to_radians().sin_cos();
        Affine([c, s, -s, c, 0.0, 0.0])
    }
    /// `self ∘ o` (apply `o` first).
    pub fn mul(&self, o: &Affine) -> Affine {
        let [a, b, c, d, e, f] = self.0;
        let [oa, ob, oc, od, oe, of] = o.0;
        Affine([a * oa + c * ob, b * oa + d * ob, a * oc + c * od, b * oc + d * od, a * oe + c * of + e, b * oe + d * of + f])
    }
    /// Apply `m` about the point (cx, cy).
    pub fn about(m: Affine, cx: f64, cy: f64) -> Affine {
        Affine::translate(cx, cy).mul(&m).mul(&Affine::translate(-cx, -cy))
    }
    pub fn apply(&self, x: f64, y: f64) -> (f64, f64) {
        let [a, b, c, d, e, f] = self.0;
        (a * x + c * y + e, b * x + d * y + f)
    }
    pub fn f32s(&self) -> [f32; 6] {
        self.0.map(|v| v as f32)
    }
    pub fn from_f32(m: [f32; 6]) -> Self {
        Affine(m.map(|v| v as f64))
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct PathData {
    pub verbs: Vec<u8>,
    pub points: Vec<[f32; 2]>,
}

impl PathData {
    pub fn move_to(&mut self, p: [f32; 2]) {
        self.verbs.push(MOVE);
        self.points.push(p);
    }
    pub fn line_to(&mut self, p: [f32; 2]) {
        self.verbs.push(LINE);
        self.points.push(p);
    }
    pub fn quad_to(&mut self, p1: [f32; 2], p2: [f32; 2]) {
        self.verbs.push(QUAD);
        self.points.extend([p1, p2]);
    }
    pub fn cubic_to(&mut self, p1: [f32; 2], p2: [f32; 2], p3: [f32; 2]) {
        self.verbs.push(CUBIC);
        self.points.extend([p1, p2, p3]);
    }
    pub fn close(&mut self) {
        self.verbs.push(CLOSE);
    }
    pub fn append(&mut self, o: &PathData) {
        self.verbs.extend_from_slice(&o.verbs);
        self.points.extend_from_slice(&o.points);
    }
    pub fn bbox(&self) -> [f32; 4] {
        if self.points.is_empty() {
            return [0.0; 4];
        }
        let mut b = [f32::INFINITY, f32::INFINITY, f32::NEG_INFINITY, f32::NEG_INFINITY];
        for p in &self.points {
            b[0] = b[0].min(p[0]);
            b[1] = b[1].min(p[1]);
            b[2] = b[2].max(p[0]);
            b[3] = b[3].max(p[1]);
        }
        b
    }
    pub fn is_valid(&self) -> bool {
        self.verbs.iter().map(|&v| npts(v)).sum::<usize>() == self.points.len()
            && self.verbs.iter().all(|&v| v <= CLOSE)
            && self.points.iter().all(|p| p[0].is_finite() && p[1].is_finite())
    }
    /// Map every point through `m` (used to bake transforms where a fixture wants it).
    pub fn transformed(&self, m: &Affine) -> PathData {
        PathData {
            verbs: self.verbs.clone(),
            points: self
                .points
                .iter()
                .map(|p| {
                    let (x, y) = m.apply(p[0] as f64, p[1] as f64);
                    [x as f32, y as f32]
                })
                .collect(),
        }
    }
}

#[derive(Clone, Debug, PartialEq)]
pub struct Paint {
    pub kind: u32, // 0 solid, 1 linear, 2 radial
    pub rgba: [u8; 4],
    pub geom: [f32; 6],
    pub xform: [f32; 6], // gradient space -> path-local
    pub stops: Vec<(f32, [u8; 4])>,
    pub spread: u32,
}

impl Paint {
    pub fn solid(rgba: [u8; 4]) -> Self {
        Paint { kind: 0, rgba, geom: [0.0; 6], xform: Affine::IDENTITY.f32s(), stops: vec![], spread: 0 }
    }
    pub fn linear(p0: [f32; 2], p1: [f32; 2], stops: Vec<(f32, [u8; 4])>, xform: Affine, spread: u32) -> Self {
        Paint { kind: 1, rgba: [0; 4], geom: [p0[0], p0[1], p1[0], p1[1], 0.0, 0.0], xform: xform.f32s(), stops, spread }
    }
    /// SVG two-point conical: centre (cx, cy) radius r, focal (fx, fy) radius fr.
    pub fn radial(c: [f32; 2], r: f32, f: [f32; 2], fr: f32, stops: Vec<(f32, [u8; 4])>, xform: Affine, spread: u32) -> Self {
        Paint { kind: 2, rgba: [0; 4], geom: [c[0], c[1], r, f[0], f[1], fr], xform: xform.f32s(), stops, spread }
    }
    fn key(&self) -> Vec<u8> {
        let mut k = Vec::with_capacity(80);
        k.extend(self.kind.to_le_bytes());
        k.extend(self.rgba);
        for v in self.geom.iter().chain(self.xform.iter()) {
            k.extend(v.to_le_bytes());
        }
        for (o, c) in &self.stops {
            k.extend(o.to_le_bytes());
            k.extend(c);
        }
        k.extend(self.spread.to_le_bytes());
        k
    }
}

#[derive(Clone, Debug)]
pub enum Node {
    Draw { path: u32, paint: u32, fill_rule: u32, group: u32, local: [f32; 6], opacity: f32, flags: u32, stroke_width: f32 },
    Push(Layer),
    Pop,
}

#[derive(Clone, Debug)]
pub struct Layer {
    pub group: u32,
    pub opacity: f32,
    pub filter: u32, // 0 none, 1 blur, 2 drop shadow
    pub sigma: f32,
    pub dx: f32,
    pub dy: f32,
    pub shadow_rgba: [u8; 4],
    pub clip_path: u32,
    pub clip_rule: u32,
    pub clip_local: [f32; 6],
}

impl Layer {
    pub fn plain(group: u32) -> Self {
        Layer { group, opacity: 1.0, filter: 0, sigma: 0.0, dx: 0.0, dy: 0.0, shadow_rgba: [0; 4], clip_path: NO_CLIP, clip_rule: 0, clip_local: Affine::IDENTITY.f32s() }
    }
    pub fn blur(group: u32, sigma: f32) -> Self {
        Layer { filter: 1, sigma, ..Layer::plain(group) }
    }
    pub fn shadow(group: u32, sigma: f32, dx: f32, dy: f32, rgba: [u8; 4]) -> Self {
        Layer { filter: 2, sigma, dx, dy, shadow_rgba: rgba, ..Layer::plain(group) }
    }
}

/// A draw request before indices are assigned.
#[derive(Clone, Debug)]
pub struct Draw {
    pub path: PathData,
    pub paint: Paint,
    pub fill_rule: u32,
    pub local: Affine,
    pub opacity: f32,
    pub stroke_width: Option<f32>, // Some(w) => stroke-derived (flags bit 0)
}

impl Draw {
    pub fn fill(path: PathData, paint: Paint) -> Self {
        Draw { path, paint, fill_rule: 0, local: Affine::IDENTITY, opacity: 1.0, stroke_width: None }
    }
}

#[derive(Clone, Debug)]
pub struct DisplayList {
    pub width: f32,
    pub height: f32,
    pub fps: f32,
    pub frame_count: u32,
    pub background: [u8; 4],
    pub paths: Vec<PathData>,
    pub paints: Vec<Paint>,
    pub nodes: Vec<Node>,
    /// groups[g][f] = (matrix, opacity)
    pub groups: Vec<Vec<(Affine, f32)>>,
    paint_ix: HashMap<Vec<u8>, u32>,
}

impl DisplayList {
    pub fn new(width: f32, height: f32, fps: f32, frame_count: u32, background: [u8; 4]) -> Self {
        assert_eq!(background[3], 255);
        let g0 = vec![(Affine::IDENTITY, 1.0); frame_count as usize];
        DisplayList { width, height, fps, frame_count, background, paths: vec![], paints: vec![], nodes: vec![], groups: vec![g0], paint_ix: HashMap::new() }
    }
    pub fn add_group(&mut self, frames: Vec<(Affine, f32)>) -> u32 {
        assert_eq!(frames.len(), self.frame_count as usize);
        self.groups.push(frames);
        (self.groups.len() - 1) as u32
    }
    pub fn add_group_fn(&mut self, f: impl Fn(u32) -> (Affine, f32)) -> u32 {
        let frames = (0..self.frame_count).map(f).collect();
        self.add_group(frames)
    }
    pub fn add_path(&mut self, p: PathData) -> u32 {
        assert!(p.is_valid(), "invalid path");
        self.paths.push(p);
        (self.paths.len() - 1) as u32
    }
    pub fn add_paint(&mut self, p: Paint) -> u32 {
        let k = p.key();
        if let Some(&i) = self.paint_ix.get(&k) {
            return i;
        }
        let i = self.paints.len() as u32;
        self.paints.push(p);
        self.paint_ix.insert(k, i);
        i
    }
    /// Adds a draw in `group`. Every draw gets its own path record (no path sharing).
    pub fn draw(&mut self, d: Draw, group: u32) {
        if d.path.verbs.is_empty() || d.opacity <= 0.0 {
            return;
        }
        let path = self.add_path(d.path);
        let paint = self.add_paint(d.paint);
        self.nodes.push(Node::Draw {
            path,
            paint,
            fill_rule: d.fill_rule,
            group,
            local: d.local.f32s(),
            opacity: d.opacity,
            flags: d.stroke_width.is_some() as u32,
            stroke_width: d.stroke_width.unwrap_or(0.0),
        });
    }
    pub fn push(&mut self, l: Layer) {
        self.nodes.push(Node::Push(l));
    }
    pub fn pop(&mut self) {
        self.nodes.push(Node::Pop);
    }

    pub fn n_verbs(&self) -> usize {
        self.paths.iter().map(|p| p.verbs.len()).sum()
    }
    pub fn n_points(&self) -> usize {
        self.paths.iter().map(|p| p.points.len()).sum()
    }
    pub fn n_stops(&self) -> usize {
        self.paints.iter().map(|p| p.stops.len()).sum()
    }

    pub fn validate(&self) {
        let mut depth = 0i32;
        let mut max_depth = 0;
        for n in &self.nodes {
            match n {
                Node::Draw { path, paint, group, .. } => {
                    assert!((*path as usize) < self.paths.len() && (*paint as usize) < self.paints.len() && (*group as usize) < self.groups.len());
                }
                Node::Push(l) => {
                    depth += 1;
                    max_depth = max_depth.max(depth);
                    assert!((l.group as usize) < self.groups.len());
                    assert!(l.clip_path == NO_CLIP || (l.clip_path as usize) < self.paths.len());
                }
                Node::Pop => {
                    depth -= 1;
                    assert!(depth >= 0);
                }
            }
        }
        assert_eq!(depth, 0, "unbalanced layers");
        assert!(max_depth <= 2, "layers nest deeper than 2");
        for f in 0..self.frame_count as usize {
            assert_eq!(self.groups[0][f], (Affine::IDENTITY, 1.0));
        }
        for p in &self.paints {
            if p.kind != 0 {
                assert!(p.stops.len() >= 1);
                assert!(p.stops.windows(2).all(|w| w[0].0 <= w[1].0));
            }
        }
    }

    pub fn to_bytes(&self) -> Vec<u8> {
        self.validate();
        let mut out: Vec<u8> = Vec::new();
        let u32le = |o: &mut Vec<u8>, v: u32| o.extend(v.to_le_bytes());
        let f32le = |o: &mut Vec<u8>, v: f32| o.extend(v.to_le_bytes());
        out.extend(b"PDL1");
        u32le(&mut out, 1);
        f32le(&mut out, self.width);
        f32le(&mut out, self.height);
        u32le(&mut out, self.frame_count);
        f32le(&mut out, self.fps);
        for v in [self.n_verbs(), self.n_points(), self.paths.len(), self.n_stops(), self.paints.len(), self.nodes.len(), self.groups.len()] {
            u32le(&mut out, v as u32);
        }
        u32le(&mut out, 0);
        out.extend(self.background);
        u32le(&mut out, 0);
        assert_eq!(out.len(), 64);
        for p in &self.paths {
            out.extend(&p.verbs);
        }
        while out.len() % 4 != 0 {
            out.push(0);
        }
        for p in &self.paths {
            for q in &p.points {
                f32le(&mut out, q[0]);
                f32le(&mut out, q[1]);
            }
        }
        let (mut vs, mut ps) = (0u32, 0u32);
        for p in &self.paths {
            for v in [vs, p.verbs.len() as u32, ps, p.points.len() as u32] {
                u32le(&mut out, v);
            }
            for b in p.bbox() {
                f32le(&mut out, b);
            }
            vs += p.verbs.len() as u32;
            ps += p.points.len() as u32;
        }
        for p in &self.paints {
            for (o, c) in &p.stops {
                f32le(&mut out, *o);
                out.extend(c);
            }
        }
        let mut ss = 0u32;
        for p in &self.paints {
            u32le(&mut out, p.kind);
            out.extend(p.rgba);
            for v in p.geom.iter().chain(p.xform.iter()) {
                f32le(&mut out, *v);
            }
            for v in [ss, p.stops.len() as u32, p.spread, 0] {
                u32le(&mut out, v);
            }
            ss += p.stops.len() as u32;
        }
        for n in &self.nodes {
            let start = out.len();
            match n {
                Node::Draw { path, paint, fill_rule, group, local, opacity, flags, stroke_width } => {
                    for v in [0, *path, *paint, *fill_rule, *group] {
                        u32le(&mut out, v);
                    }
                    for v in local {
                        f32le(&mut out, *v);
                    }
                    f32le(&mut out, *opacity);
                    u32le(&mut out, *flags);
                    f32le(&mut out, *stroke_width);
                }
                Node::Push(l) => {
                    u32le(&mut out, 1);
                    u32le(&mut out, l.group);
                    f32le(&mut out, l.opacity);
                    u32le(&mut out, l.filter);
                    for v in [l.sigma, l.dx, l.dy] {
                        f32le(&mut out, v);
                    }
                    out.extend(l.shadow_rgba);
                    u32le(&mut out, l.clip_path);
                    u32le(&mut out, l.clip_rule);
                    for v in l.clip_local {
                        f32le(&mut out, v);
                    }
                }
                Node::Pop => u32le(&mut out, 2),
            }
            out.resize(start + 64, 0);
        }
        for f in 0..self.frame_count as usize {
            for g in &self.groups {
                let (m, op) = g[f];
                for v in m.f32s() {
                    f32le(&mut out, v);
                }
                f32le(&mut out, op);
            }
        }
        out
    }

    pub fn write(&self, path: &std::path::Path) -> std::io::Result<()> {
        std::fs::write(path, self.to_bytes())
    }
}

/// Minimal reader (used by the preview renderer). Paths/paints are reconstructed; groups keep f32 values.
pub fn read(data: &[u8]) -> Result<DisplayList, String> {
    struct C<'a> {
        d: &'a [u8],
        o: usize,
    }
    impl C<'_> {
        fn u32(&mut self) -> Result<u32, String> {
            let b = self.d.get(self.o..self.o + 4).ok_or("truncated")?;
            self.o += 4;
            Ok(u32::from_le_bytes(b.try_into().unwrap()))
        }
        fn f32(&mut self) -> Result<f32, String> {
            Ok(f32::from_bits(self.u32()?))
        }
        fn b4(&mut self) -> Result<[u8; 4], String> {
            Ok(self.u32()?.to_le_bytes())
        }
        fn m6(&mut self) -> Result<[f32; 6], String> {
            let mut m = [0f32; 6];
            for v in &mut m {
                *v = self.f32()?;
            }
            Ok(m)
        }
    }
    let mut c = C { d: data, o: 0 };
    if data.get(0..4) != Some(b"PDL1") {
        return Err("bad magic".into());
    }
    c.o = 4;
    if c.u32()? != 1 {
        return Err("bad version".into());
    }
    let (w, h, fc, fps) = (c.f32()?, c.f32()?, c.u32()?, c.f32()?);
    let mut n = [0u32; 7];
    for v in &mut n {
        *v = c.u32()?;
    }
    let [nv, np, npath, ns, npaint, nn, ng] = n.map(|v| v as usize);
    c.u32()?;
    let bg = c.b4()?;
    c.u32()?;
    let verbs = data.get(64..64 + nv).ok_or("truncated")?.to_vec();
    c.o = 64 + ((nv + 3) & !3);
    let mut points = Vec::with_capacity(np);
    for _ in 0..np {
        points.push([c.f32()?, c.f32()?]);
    }
    let mut dl = DisplayList::new(w, h, fps, fc, bg);
    dl.groups.clear();
    for _ in 0..npath {
        let (vs, vc, ps, pc) = (c.u32()? as usize, c.u32()? as usize, c.u32()? as usize, c.u32()? as usize);
        c.o += 16; // bbox
        dl.paths.push(PathData { verbs: verbs.get(vs..vs + vc).ok_or("bad path")?.to_vec(), points: points.get(ps..ps + pc).ok_or("bad path")?.to_vec() });
    }
    let mut stops = Vec::with_capacity(ns);
    for _ in 0..ns {
        stops.push((c.f32()?, c.b4()?));
    }
    for _ in 0..npaint {
        let kind = c.u32()?;
        let rgba = c.b4()?;
        let geom = c.m6()?;
        let xform = c.m6()?;
        let (s0, sc, spread, _) = (c.u32()? as usize, c.u32()? as usize, c.u32()?, c.u32()?);
        dl.paints.push(Paint { kind, rgba, geom, xform, stops: stops.get(s0..s0 + sc).ok_or("bad stops")?.to_vec(), spread });
    }
    for _ in 0..nn {
        let start = c.o;
        let t = c.u32()?;
        let node = match t {
            0 => Node::Draw { path: c.u32()?, paint: c.u32()?, fill_rule: c.u32()?, group: c.u32()?, local: c.m6()?, opacity: c.f32()?, flags: c.u32()?, stroke_width: c.f32()? },
            1 => Node::Push(Layer { group: c.u32()?, opacity: c.f32()?, filter: c.u32()?, sigma: c.f32()?, dx: c.f32()?, dy: c.f32()?, shadow_rgba: c.b4()?, clip_path: c.u32()?, clip_rule: c.u32()?, clip_local: c.m6()? }),
            2 => Node::Pop,
            _ => return Err("bad node".into()),
        };
        dl.nodes.push(node);
        c.o = start + 64;
    }
    dl.groups = vec![Vec::with_capacity(fc as usize); ng];
    for _ in 0..fc {
        for g in 0..ng {
            let m = c.m6()?;
            let op = c.f32()?;
            dl.groups[g].push((Affine::from_f32(m), op));
        }
    }
    if c.o != data.len() {
        return Err("size mismatch".into());
    }
    Ok(dl)
}
