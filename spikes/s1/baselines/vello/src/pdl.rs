//! PDL v1 reader, written from spikes/s1/common/PDL-FORMAT.md.

pub const MOVE: u8 = 0;
pub const LINE: u8 = 1;
pub const QUAD: u8 = 2;
pub const CUBIC: u8 = 3;
pub const CLOSE: u8 = 4;
pub const NO_CLIP: u32 = 0xFFFF_FFFF;

/// SVG order `[a b c d e f]`: x' = a x + c y + e, y' = b x + d y + f.
pub type Affine = [f32; 6];

pub fn mul(p: &Affine, q: &Affine) -> Affine {
    [
        p[0] * q[0] + p[2] * q[1],
        p[1] * q[0] + p[3] * q[1],
        p[0] * q[2] + p[2] * q[3],
        p[1] * q[2] + p[3] * q[3],
        p[0] * q[4] + p[2] * q[5] + p[4],
        p[1] * q[4] + p[3] * q[5] + p[5],
    ]
}

#[derive(Clone, Debug)]
pub struct Path {
    pub verb_start: u32,
    pub verb_count: u32,
    pub point_start: u32,
    pub point_count: u32,
    pub bbox: [f32; 4],
}

#[derive(Clone, Debug)]
pub struct Stop {
    pub offset: f32,
    pub rgba: [u8; 4],
}

#[derive(Clone, Debug)]
pub struct Paint {
    pub kind: u32,
    pub rgba: [u8; 4],
    pub geom: [f32; 6],
    pub xform: Affine,
    pub stop_start: u32,
    pub stop_count: u32,
    pub spread: u32,
}

#[derive(Clone, Debug)]
pub enum Node {
    Draw { path: u32, paint: u32, fill_rule: u32, group: u32, local: Affine, opacity: f32, flags: u32, stroke_width: f32 },
    Push {
        group: u32, opacity: f32, filter: u32, sigma: f32, dx: f32, dy: f32, shadow_rgba: [u8; 4],
        clip_path: u32, clip_rule: u32, clip_local: Affine,
    },
    Pop,
}

#[derive(Clone, Debug, Copy)]
pub struct Group {
    pub m: Affine,
    pub opacity: f32,
}

#[derive(Clone, Debug)]
pub struct DisplayList {
    pub width: f32,
    pub height: f32,
    pub frame_count: u32,
    pub fps: f32,
    pub background: [u8; 4],
    pub verbs: Vec<u8>,
    pub points: Vec<f32>,
    pub paths: Vec<Path>,
    pub stops: Vec<Stop>,
    pub paints: Vec<Paint>,
    pub nodes: Vec<Node>,
    pub n_groups: u32,
    pub groups: Vec<Group>,
}

impl DisplayList {
    pub fn group(&self, frame: u32, g: u32) -> &Group {
        &self.groups[(frame * self.n_groups + g) as usize]
    }
    /// `S(scale) * G[frame][g] * local`
    pub fn device(&self, frame: u32, scale: f32, g: u32, local: &Affine) -> Affine {
        let s = [scale, 0.0, 0.0, scale, 0.0, 0.0];
        mul(&s, &mul(&self.group(frame, g).m, local))
    }
}

struct Cur<'a> {
    d: &'a [u8],
    off: usize,
}

impl Cur<'_> {
    fn need(&self, k: usize) -> Result<(), String> {
        if self.off + k > self.d.len() { Err("pdl: truncated".into()) } else { Ok(()) }
    }
    fn u32(&mut self) -> Result<u32, String> {
        self.need(4)?;
        let v = u32::from_le_bytes(self.d[self.off..self.off + 4].try_into().unwrap());
        self.off += 4;
        Ok(v)
    }
    fn f32(&mut self) -> Result<f32, String> {
        Ok(f32::from_bits(self.u32()?))
    }
    fn b4(&mut self) -> Result<[u8; 4], String> {
        self.need(4)?;
        let v = self.d[self.off..self.off + 4].try_into().unwrap();
        self.off += 4;
        Ok(v)
    }
    fn aff(&mut self) -> Result<Affine, String> {
        let mut m = [0f32; 6];
        for v in &mut m {
            *v = self.f32()?;
        }
        Ok(m)
    }
}

pub fn parse(d: &[u8]) -> Result<DisplayList, String> {
    let mut c = Cur { d, off: 0 };
    if c.b4()? != *b"PDL1" {
        return Err("pdl: bad magic".into());
    }
    if c.u32()? != 1 {
        return Err("pdl: bad version".into());
    }
    let width = c.f32()?;
    let height = c.f32()?;
    let frame_count = c.u32()?;
    let fps = c.f32()?;
    let (nv, np, npath, ns, npaint, nn, ng) = (c.u32()?, c.u32()?, c.u32()?, c.u32()?, c.u32()?, c.u32()?, c.u32()?);
    let _flags = c.u32()?;
    let background = c.b4()?;
    let _reserved = c.u32()?;
    c.need(nv as usize)?;
    let verbs = d[c.off..c.off + nv as usize].to_vec();
    c.off += (nv as usize + 3) & !3;
    let mut points = Vec::with_capacity(np as usize * 2);
    for _ in 0..np * 2 {
        points.push(c.f32()?);
    }
    let mut paths = Vec::with_capacity(npath as usize);
    for _ in 0..npath {
        paths.push(Path {
            verb_start: c.u32()?, verb_count: c.u32()?, point_start: c.u32()?, point_count: c.u32()?,
            bbox: [c.f32()?, c.f32()?, c.f32()?, c.f32()?],
        });
    }
    let mut stops = Vec::with_capacity(ns as usize);
    for _ in 0..ns {
        stops.push(Stop { offset: c.f32()?, rgba: c.b4()? });
    }
    let mut paints = Vec::with_capacity(npaint as usize);
    for _ in 0..npaint {
        let kind = c.u32()?;
        let rgba = c.b4()?;
        let geom = c.aff()?;
        let xform = c.aff()?;
        let (stop_start, stop_count, spread, _pad) = (c.u32()?, c.u32()?, c.u32()?, c.u32()?);
        paints.push(Paint { kind, rgba, geom, xform, stop_start, stop_count, spread });
    }
    let mut nodes = Vec::with_capacity(nn as usize);
    for _ in 0..nn {
        let start = c.off;
        c.need(64)?;
        let t = c.u32()?;
        nodes.push(match t {
            0 => Node::Draw {
                path: c.u32()?, paint: c.u32()?, fill_rule: c.u32()?, group: c.u32()?, local: c.aff()?,
                opacity: c.f32()?, flags: c.u32()?, stroke_width: c.f32()?,
            },
            1 => Node::Push {
                group: c.u32()?, opacity: c.f32()?, filter: c.u32()?, sigma: c.f32()?, dx: c.f32()?, dy: c.f32()?,
                shadow_rgba: c.b4()?, clip_path: c.u32()?, clip_rule: c.u32()?, clip_local: c.aff()?,
            },
            2 => Node::Pop,
            _ => return Err(format!("pdl: bad node type {t}")),
        });
        c.off = start + 64;
    }
    let mut groups = Vec::with_capacity((frame_count * ng) as usize);
    for _ in 0..frame_count * ng {
        groups.push(Group { m: c.aff()?, opacity: c.f32()? });
    }
    if c.off != d.len() {
        return Err("pdl: size mismatch".into());
    }
    Ok(DisplayList { width, height, frame_count, fps, background, verbs, points, paths, stops, paints, nodes, n_groups: ng, groups })
}

/// Canonical text dump (same format as tools/pdl_dump.py) for cross-checking against pdl.py.
pub fn dump(d: &DisplayList) -> String {
    use std::fmt::Write;
    let mut s = String::new();
    let f = |v: f32| format!("{:08x}", v.to_bits());
    let fa = |m: &[f32]| m.iter().map(|v| f(*v)).collect::<Vec<_>>().join(",");
    writeln!(s, "header {} {} {} {} {:?}", f(d.width), f(d.height), d.frame_count, f(d.fps), d.background).unwrap();
    for (i, p) in d.paths.iter().enumerate() {
        let v = &d.verbs[p.verb_start as usize..(p.verb_start + p.verb_count) as usize];
        let pts = &d.points[p.point_start as usize * 2..(p.point_start + p.point_count) as usize * 2];
        writeln!(s, "path {i} {:?} {}", v, fa(pts)).unwrap();
    }
    for (i, p) in d.paints.iter().enumerate() {
        let st = &d.stops[p.stop_start as usize..(p.stop_start + p.stop_count) as usize];
        let sts: Vec<String> = st.iter().map(|x| format!("{}:{:?}", f(x.offset), x.rgba)).collect();
        writeln!(s, "paint {i} {} {:?} {} {} {} [{}]", p.kind, p.rgba, fa(&p.geom), fa(&p.xform), p.spread, sts.join(";")).unwrap();
    }
    for (i, n) in d.nodes.iter().enumerate() {
        match n {
            Node::Draw { path, paint, fill_rule, group, local, opacity, flags, stroke_width } => writeln!(
                s, "node {i} draw {path} {paint} {fill_rule} {group} {} {} {flags} {}", fa(local), f(*opacity), f(*stroke_width)
            ).unwrap(),
            Node::Push { group, opacity, filter, sigma, dx, dy, shadow_rgba, clip_path, clip_rule, clip_local } => writeln!(
                s, "node {i} push {group} {} {filter} {} {} {} {:?} {clip_path} {clip_rule} {}",
                f(*opacity), f(*sigma), f(*dx), f(*dy), shadow_rgba, fa(clip_local)
            ).unwrap(),
            Node::Pop => writeln!(s, "node {i} pop").unwrap(),
        }
    }
    for (i, g) in d.groups.iter().enumerate() {
        writeln!(s, "group {i} {} {}", fa(&g.m), f(g.opacity)).unwrap();
    }
    s
}
