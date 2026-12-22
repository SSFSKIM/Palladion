//! The document as plain SVG, written from the document alone.
//!
//! A program that knows nothing of [`Use`] can draw it: each use is written as a definition in its user's
//! own coordinates, by the same evaluators a renderer calls ([`Document::gradient_map`] and the others), and
//! text as its outlines. So a picture of it shows what the document says.
use std::collections::HashMap;
use std::fmt::{Display, Write as _};

use base64::Engine as _;
use kurbo::{Affine, Rect};

use super::document::*;

/// A definition as one or more users need it.
#[derive(Clone, Debug)]
enum Def {
    Gradient(NodeId, Affine),
    Pattern { node: NodeId, tile: Rect, place: Affine, content: Affine },
    /// Clips that all apply, each with the map from its space to the user's.
    Clip(Vec<(NodeId, Affine)>),
    /// Masks that all apply, each with its region in the user's space and the map of its content.
    Mask(Vec<(NodeId, Rect, Affine)>),
    Filter(Filter),
    /// What an `Image` primitive draws.
    Group(NodeId, Affine),
}

struct Writer<'a> {
    doc: &'a Document,
    out: String,
    /// Definitions asked for, in order; `made` finds one that an earlier use asked for.
    defs: Vec<Def>,
    made: HashMap<String, usize>,
}

enum Step {
    Open(NodeId),
    Close,
}

impl Document {
    pub fn to_svg(&self) -> String {
        let mut w = Writer { doc: self, out: String::new(), defs: Vec::new(), made: HashMap::new() };
        let [width, height] = self.size;
        let _ = writeln!(
            w.out,
            r#"<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="{width}" height="{height}">"#
        );
        w.draw(self.root);
        let mut next = 0;
        while next < w.defs.len() {
            if next == 0 {
                w.out.push_str("<defs>\n");
            }
            let def = w.defs[next].clone();
            w.define(next, &def);
            next += 1;
        }
        if next > 0 {
            w.out.push_str("</defs>\n");
        }
        w.out.push_str("</svg>\n");
        w.out
    }
}

impl Writer<'_> {
    fn attr(&mut self, name: &str, value: impl Display) {
        let _ = write!(self.out, r#" {name}="{value}""#);
    }

    fn numbers<T: Display>(&mut self, name: &str, values: impl IntoIterator<Item = T>) {
        let text: Vec<String> = values.into_iter().map(|v| v.to_string()).collect();
        self.attr(name, text.join(" "));
    }

    fn matrix(&mut self, name: &str, m: Affine) {
        if m != Affine::IDENTITY {
            let c = m.as_coeffs().map(|v| v.to_string());
            self.attr(name, format_args!("matrix({})", c.join(" ")));
        }
    }

    fn rect(&mut self, r: Rect) {
        for (name, value) in [("x", r.x0), ("y", r.y0), ("width", r.width()), ("height", r.height())] {
            self.attr(name, value);
        }
    }

    fn id(&mut self, def: usize) {
        self.attr("id", format_args!("pld-{def}"));
    }

    /// The number a definition will have; it is written once the drawing is.
    fn ask(&mut self, def: Def) -> usize {
        let next = self.defs.len();
        let at = *self.made.entry(format!("{def:?}")).or_insert(next);
        if at == next {
            self.defs.push(def);
        }
        at
    }

    fn refer(&mut self, name: &str, def: Def) {
        let at = self.ask(def);
        self.attr(name, format_args!("url(#pld-{at})"));
    }

    fn draw(&mut self, from: NodeId) {
        let mut stack = vec![Step::Open(from)];
        while let Some(step) = stack.pop() {
            match step {
                Step::Close => self.out.push_str("</g>\n"),
                Step::Open(id) => self.open(id, &mut stack),
            }
        }
    }

    fn open(&mut self, id: NodeId, stack: &mut Vec<Step>) {
        let doc = self.doc;
        let node = &doc.nodes[id];
        // Nothing passes a mask of no size.
        let mask = match &node.mask {
            Some(u) => match doc.mask_chain(u, id) {
                Some(chain) => Some(chain),
                None => return,
            },
            None => None,
        };
        let tag = match &node.kind {
            Kind::Path(_) => "path",
            Kind::Image(_) => "image",
            _ => "g",
        };
        let _ = write!(self.out, "<{tag}");
        if let Some(name) = node.source.as_ref().and_then(|s| s.id.as_ref()).filter(|n| !n.starts_with("pld-")) {
            self.attr("id", escape(name));
        }
        self.matrix("transform", node.place);
        let filters: Vec<Filter> = node.filters.iter().filter_map(|u| doc.filter_in(u, id)).collect();
        if !filters.is_empty() {
            let asked: Vec<String> =
                filters.into_iter().map(|f| format!("url(#pld-{})", self.ask(Def::Filter(f)))).collect();
            self.attr("filter", asked.join(" "));
        }
        if let Some(u) = &node.clip {
            let chain = doc.clip_chain(u, id);
            self.refer("clip-path", Def::Clip(chain));
        }
        if let Some(chain) = mask {
            self.refer("mask", Def::Mask(chain));
        }
        if node.opacity != 1.0 {
            self.attr("opacity", node.opacity);
        }
        if node.blend != Blend::Normal || node.isolate {
            let isolation = if node.isolate { "isolate" } else { "auto" };
            self.attr("style", format_args!("mix-blend-mode:{};isolation:{isolation}", node.blend));
        }
        match &node.kind {
            Kind::Path(p) => {
                self.path(p, id);
                self.out.push_str("/>\n");
            }
            Kind::Image(i) => {
                self.image(i);
                self.out.push_str("/>\n");
            }
            _ => {
                self.out.push_str(">\n");
                stack.push(Step::Close);
                stack.extend(node.children.iter().rev().map(|&c| Step::Open(c)));
            }
        }
    }

    fn paint(&mut self, name: &str, paint: Option<&Paint>, user: NodeId) {
        let doc = self.doc;
        let def = match paint {
            None => return self.attr(name, "none"),
            Some(Paint::Color(c)) => return self.attr(name, hex(*c)),
            Some(Paint::Server(u)) => match &doc.nodes[u.node].kind {
                Kind::Pattern(_) => doc
                    .pattern_in(u, user)
                    .map(|(tile, place, content)| Def::Pattern { node: u.node, tile, place, content }),
                _ => doc.gradient_map(u, user).map(|map| Def::Gradient(u.node, map)),
            },
        };
        match def {
            Some(def) => self.refer(name, def),
            None => self.attr(name, "none"),
        }
    }

    fn path(&mut self, p: &Path, id: NodeId) {
        self.attr("d", p.outline.to_svg());
        self.paint("fill", p.fill.as_ref().map(|f| &f.paint), id);
        if let Some(f) = &p.fill {
            self.attr("fill-opacity", f.opacity);
            if f.even_odd {
                self.attr("fill-rule", "evenodd");
            }
        }
        if let Some(s) = &p.stroke {
            self.paint("stroke", Some(&s.paint), id);
            self.attr("stroke-opacity", s.opacity);
            self.attr("stroke-width", s.width);
            if !s.dash.is_empty() {
                self.numbers("stroke-dasharray", &s.dash);
                self.attr("stroke-dashoffset", s.dash_offset);
            }
            let cap = match s.cap {
                Cap::Butt => "butt",
                Cap::Round => "round",
                Cap::Square => "square",
            };
            self.attr("stroke-linecap", cap);
            let (join, limit) = match s.join {
                Join::Miter(limit) => ("miter", Some(limit)),
                Join::MiterClip(limit) => ("miter-clip", Some(limit)),
                Join::Round => ("round", None),
                Join::Bevel => ("bevel", None),
            };
            self.attr("stroke-linejoin", join);
            limit.iter().for_each(|l| self.attr("stroke-miterlimit", l));
        }
        if p.stroke_first {
            self.attr("paint-order", "stroke");
        }
        if !p.antialias {
            self.attr("shape-rendering", "crispEdges");
        }
        if !p.visible {
            self.attr("visibility", "hidden");
        }
    }

    fn image(&mut self, i: &Image) {
        self.attr("width", i.size[0]);
        self.attr("height", i.size[1]);
        self.attr("preserveAspectRatio", "none");
        if i.pixelated {
            self.attr("image-rendering", "optimizeSpeed");
        }
        if !i.visible {
            self.attr("visibility", "hidden");
        }
        let data = base64::engine::general_purpose::STANDARD.encode(&*i.data);
        self.attr("xlink:href", format_args!("data:{};base64,{data}", i.media_type));
    }

    fn define(&mut self, id: usize, def: &Def) {
        let doc = self.doc;
        match def {
            Def::Gradient(node, map) => self.gradient(id, *node, *map),
            Def::Pattern { node, tile, place, content } => {
                self.out.push_str("<pattern");
                self.id(id);
                self.attr("patternUnits", "userSpaceOnUse");
                self.rect(*tile);
                self.matrix("patternTransform", *place);
                self.out.push_str(">\n");
                self.within(*node, *content);
                self.out.push_str("</pattern>\n");
            }
            Def::Clip(chain) => {
                let (node, map) = chain[0];
                self.out.push_str("<clipPath");
                self.id(id);
                self.matrix("transform", map);
                if chain.len() > 1 {
                    self.refer("clip-path", Def::Clip(chain[1..].to_vec()));
                }
                self.out.push_str(">\n");
                self.clip_parts(node);
                self.out.push_str("</clipPath>\n");
            }
            Def::Mask(chain) => {
                let (node, region, content) = chain[0];
                let Kind::Mask(m) = &doc.nodes[node].kind else { return };
                self.out.push_str("<mask");
                self.id(id);
                self.attr("maskUnits", "userSpaceOnUse");
                self.rect(region);
                if m.alpha {
                    self.attr("mask-type", "alpha");
                }
                if m.linear_light {
                    self.attr("color-interpolation", "linearRGB");
                }
                if chain.len() > 1 {
                    self.refer("mask", Def::Mask(chain[1..].to_vec()));
                }
                self.out.push_str(">\n");
                self.within(node, content);
                self.out.push_str("</mask>\n");
            }
            Def::Filter(f) => self.filter(id, f),
            Def::Group(node, map) => {
                self.out.push_str("<g");
                self.id(id);
                self.out.push_str(">\n");
                self.within(*node, *map);
                self.out.push_str("</g>\n");
            }
        }
    }

    /// The children of a definition, mapped.
    fn within(&mut self, node: NodeId, map: Affine) {
        let doc = self.doc;
        let mapped = map != Affine::IDENTITY;
        if mapped {
            self.out.push_str("<g");
            self.matrix("transform", map);
            self.out.push_str(">\n");
        }
        doc.nodes[node].children.iter().for_each(|&c| self.draw(c));
        if mapped {
            self.out.push_str("</g>\n");
        }
    }

    fn gradient(&mut self, id: usize, node: NodeId, map: Affine) {
        let doc = self.doc;
        let Kind::Gradient(g) = &doc.nodes[node].kind else { return };
        let tag = match g.ends {
            Ends::Linear(..) => "linearGradient",
            Ends::Radial { .. } => "radialGradient",
        };
        let _ = write!(self.out, "<{tag}");
        self.id(id);
        self.attr("gradientUnits", "userSpaceOnUse");
        match g.ends {
            Ends::Linear(a, b) => {
                for (name, value) in [("x1", a.x), ("y1", a.y), ("x2", b.x), ("y2", b.y)] {
                    self.attr(name, value);
                }
            }
            Ends::Radial { center, radius, focus, focus_radius } => {
                let all = [center.x, center.y, radius, focus.x, focus.y, focus_radius];
                for (name, value) in ["cx", "cy", "r", "fx", "fy", "fr"].into_iter().zip(all) {
                    self.attr(name, value);
                }
            }
        }
        self.matrix("gradientTransform", map);
        let spread = match g.spread {
            Spread::Pad => "pad",
            Spread::Reflect => "reflect",
            Spread::Repeat => "repeat",
        };
        self.attr("spreadMethod", spread);
        if g.linear_light {
            self.attr("color-interpolation", "linearRGB");
        }
        self.out.push_str(">\n");
        for s in doc.ramp(node) {
            self.out.push_str("<stop");
            self.attr("offset", s.offset);
            self.attr("stop-color", hex(s.color));
            self.attr("stop-opacity", s.opacity);
            self.out.push_str("/>\n");
        }
        let _ = writeln!(self.out, "</{tag}>");
    }

    /// SVG takes no group inside a clip, so each outline stands by itself, with the clips of the groups
    /// around it.
    fn clip_parts(&mut self, clip: NodeId) {
        let doc = self.doc;
        type Chain = Vec<(NodeId, Affine)>;
        let children = |id: NodeId, map: Affine, chain: &Chain| {
            doc.nodes[id].children.iter().rev().map(|&c| (c, map, chain.clone())).collect::<Vec<_>>()
        };
        let mut stack: Vec<(NodeId, Affine, Chain)> = children(clip, Affine::IDENTITY, &Vec::new());
        while let Some((id, map, mut chain)) = stack.pop() {
            let node = &doc.nodes[id];
            let map = map * node.place;
            if let Some(u) = &node.clip {
                chain.extend(doc.clip_chain(u, id).into_iter().map(|(n, m)| (n, map * m)));
            }
            let Kind::Path(p) = &node.kind else {
                stack.extend(children(id, map, &chain));
                continue;
            };
            if !p.visible || map.determinant() == 0.0 {
                continue;
            }
            self.out.push_str("<path");
            self.attr("d", p.outline.to_svg());
            self.matrix("transform", map);
            if p.fill.as_ref().is_some_and(|f| f.even_odd) {
                self.attr("clip-rule", "evenodd");
            }
            if !p.antialias {
                self.attr("shape-rendering", "crispEdges");
            }
            if !chain.is_empty() {
                let back = map.inverse();
                self.refer("clip-path", Def::Clip(chain.iter().map(|&(n, m)| (n, back * m)).collect()));
            }
            self.out.push_str("/>\n");
        }
    }

    fn filter(&mut self, id: usize, f: &Filter) {
        self.out.push_str("<filter");
        self.id(id);
        self.attr("filterUnits", "userSpaceOnUse");
        self.rect(f.region);
        self.out.push_str(">\n");
        for (at, p) in f.primitives.iter().enumerate() {
            self.primitive(at, p, f);
        }
        self.out.push_str("</filter>\n");
    }

    fn primitive(&mut self, at: usize, p: &filter::Node<Picture>, f: &Filter) {
        use filter::{ColorMatrix, CompositeOperator, Primitive as P};
        let tag = match &p.primitive {
            P::Blend(_) => "feBlend",
            P::ColorMatrix(_) => "feColorMatrix",
            P::ComponentTransfer(_) => "feComponentTransfer",
            P::Composite(_) => "feComposite",
            P::ConvolveMatrix(_) => "feConvolveMatrix",
            P::DiffuseLighting(_) => "feDiffuseLighting",
            P::DisplacementMap(_) => "feDisplacementMap",
            P::DropShadow(_) => "feDropShadow",
            P::Flood(_) => "feFlood",
            P::GaussianBlur(_) => "feGaussianBlur",
            P::Image(_) => "feImage",
            P::Merge(_) => "feMerge",
            P::Morphology(_) => "feMorphology",
            P::Offset(_) => "feOffset",
            P::SpecularLighting(_) => "feSpecularLighting",
            P::Tile(_) => "feTile",
            P::Turbulence(_) => "feTurbulence",
        };
        let _ = write!(self.out, "<{tag}");
        let s = p.subregion;
        for (name, value) in [("x", s.x), ("y", s.y), ("width", s.width), ("height", s.height)] {
            value.iter().for_each(|v| self.attr(name, v));
        }
        self.attr("color-interpolation-filters", p.color_interpolation.keyword());
        if !matches!(p.primitive, P::Merge(_)) {
            for (name, i) in ["in", "in2"].into_iter().zip(&p.inputs) {
                self.attr(name, input(*i));
            }
        }
        self.attr("result", format_args!("r{at}"));
        let mut inside = String::new();
        match &p.primitive {
            P::Blend(v) => self.attr("mode", v.mode.keyword()),
            P::ColorMatrix(v) => {
                self.attr("type", v.keyword());
                match v {
                    ColorMatrix::Matrix(m) => self.numbers("values", m),
                    ColorMatrix::Saturate(a) | ColorMatrix::HueRotate(a) => self.attr("values", a),
                    ColorMatrix::LuminanceToAlpha => {}
                }
            }
            P::ComponentTransfer(v) => {
                for (name, f) in [("R", &v.red), ("G", &v.green), ("B", &v.blue), ("A", &v.alpha)] {
                    let _ = writeln!(inside, r#"<feFunc{name} type="{}"{}/>"#, f.keyword(), transfer(f));
                }
            }
            P::Composite(v) => {
                self.attr("operator", v.operator.keyword());
                if let CompositeOperator::Arithmetic { k1, k2, k3, k4 } = v.operator {
                    for (name, k) in [("k1", k1), ("k2", k2), ("k3", k3), ("k4", k4)] {
                        self.attr(name, k);
                    }
                }
            }
            P::ConvolveMatrix(v) => {
                self.numbers("order", [v.order_x, v.order_y]);
                self.numbers("kernelMatrix", &v.kernel);
                v.divisor.iter().for_each(|d| self.attr("divisor", d));
                self.attr("bias", v.bias);
                v.target_x.iter().for_each(|t| self.attr("targetX", t));
                v.target_y.iter().for_each(|t| self.attr("targetY", t));
                self.attr("edgeMode", v.edge_mode.keyword());
                self.attr("preserveAlpha", v.preserve_alpha);
            }
            P::DiffuseLighting(v) => {
                self.attr("surfaceScale", v.surface_scale);
                self.attr("diffuseConstant", v.diffuse_constant);
                self.attr("lighting-color", rgba(v.lighting_color).0);
                inside = light(&v.light_source);
            }
            P::SpecularLighting(v) => {
                self.attr("surfaceScale", v.surface_scale);
                self.attr("specularConstant", v.specular_constant);
                self.attr("specularExponent", v.specular_exponent);
                self.attr("lighting-color", rgba(v.lighting_color).0);
                inside = light(&v.light_source);
            }
            P::DisplacementMap(v) => {
                self.attr("scale", v.scale);
                self.attr("xChannelSelector", v.x_channel.keyword());
                self.attr("yChannelSelector", v.y_channel.keyword());
            }
            P::DropShadow(v) => {
                self.attr("dx", v.dx);
                self.attr("dy", v.dy);
                self.numbers("stdDeviation", [v.std_dev_x, v.std_dev_y]);
                let (color, alpha) = rgba(v.color);
                self.attr("flood-color", color);
                self.attr("flood-opacity", alpha * v.opacity);
            }
            P::Flood(v) => {
                let (color, alpha) = rgba(v.color);
                self.attr("flood-color", color);
                self.attr("flood-opacity", alpha * v.opacity);
            }
            P::GaussianBlur(v) => self.numbers("stdDeviation", [v.std_dev_x, v.std_dev_y]),
            P::Image(i) => {
                let at = self.ask(Def::Group(i.group, f.picture_map(at)));
                self.attr("xlink:href", format_args!("#pld-{at}"));
            }
            P::Merge(_) => {
                for i in &p.inputs {
                    let _ = writeln!(inside, r#"<feMergeNode in="{}"/>"#, input(*i));
                }
            }
            P::Morphology(v) => {
                self.attr("operator", v.operator.keyword());
                self.numbers("radius", [v.radius_x, v.radius_y]);
            }
            P::Offset(v) => {
                self.attr("dx", v.dx);
                self.attr("dy", v.dy);
            }
            P::Tile(_) => {}
            P::Turbulence(v) => {
                self.numbers("baseFrequency", [v.base_frequency_x, v.base_frequency_y]);
                self.attr("numOctaves", v.num_octaves);
                self.attr("seed", v.seed);
                self.attr("stitchTiles", if v.stitch_tiles { "stitch" } else { "noStitch" });
                self.attr("type", v.kind.keyword());
            }
        }
        if inside.is_empty() {
            self.out.push_str("/>\n");
        } else {
            let _ = writeln!(self.out, ">\n{inside}</{tag}>");
        }
    }
}

fn input(i: filter::Input) -> String {
    match i {
        filter::Input::SourceGraphic => "SourceGraphic".into(),
        filter::Input::SourceAlpha => "SourceAlpha".into(),
        filter::Input::Result(at) => format!("r{at}"),
    }
}

fn transfer(f: &filter::TransferFunction) -> String {
    use filter::TransferFunction as T;
    match f {
        T::Identity => String::new(),
        T::Table(v) | T::Discrete(v) => {
            let v: Vec<String> = v.iter().map(f32::to_string).collect();
            format!(r#" tableValues="{}""#, v.join(" "))
        }
        T::Linear { slope, intercept } => format!(r#" slope="{slope}" intercept="{intercept}""#),
        T::Gamma { amplitude, exponent, offset } => {
            format!(r#" amplitude="{amplitude}" exponent="{exponent}" offset="{offset}""#)
        }
    }
}

fn light(l: &filter::LightSource) -> String {
    use filter::LightSource as L;
    match l {
        L::Distant(l) => {
            format!(r#"<feDistantLight azimuth="{}" elevation="{}"/>"#, l.azimuth, l.elevation) + "\n"
        }
        L::Point(l) => format!(r#"<fePointLight x="{}" y="{}" z="{}"/>"#, l.x, l.y, l.z) + "\n",
        L::Spot(l) => {
            let cone =
                l.limiting_cone_angle.map_or(String::new(), |a| format!(r#" limitingConeAngle="{a}""#));
            format!(
                r#"<feSpotLight x="{}" y="{}" z="{}" pointsAtX="{}" pointsAtY="{}" pointsAtZ="{}" specularExponent="{}"{cone}/>"#,
                l.x, l.y, l.z, l.points_at_x, l.points_at_y, l.points_at_z, l.specular_exponent
            ) + "\n"
        }
    }
}

fn hex(c: Color) -> String {
    format!("#{:02x}{:02x}{:02x}", c.r, c.g, c.b)
}

fn rgba(c: filter::Color) -> (String, f32) {
    let [r, g, b] = [c.r, c.g, c.b].map(|v| (v * 255.0).round() as u8);
    (hex(Color { r, g, b }), c.a)
}

fn escape(text: &str) -> String {
    text.replace('&', "&amp;").replace('<', "&lt;").replace('"', "&quot;")
}
