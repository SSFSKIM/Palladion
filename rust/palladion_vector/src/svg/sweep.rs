//! Puts a new document's nodes in the order they are drawn, definitions after what uses them, and drops
//! those nothing reaches.
use super::document::*;

/// Calls `f` with every reference a node holds.
fn references(node: &mut Node, f: &mut impl FnMut(&mut NodeId)) {
    node.children.iter_mut().for_each(&mut *f);
    for u in node.filters.iter_mut().chain(&mut node.clip).chain(&mut node.mask) {
        f(&mut u.node);
    }
    match &mut node.kind {
        Kind::Path(p) => {
            let paints = p.fill.iter_mut().map(|x| &mut x.paint).chain(p.stroke.iter_mut().map(|x| &mut x.paint));
            for paint in paints {
                if let Paint::Server(u) = paint {
                    f(&mut u.node);
                }
            }
        }
        Kind::Gradient(g) => f(&mut g.stops),
        Kind::Filter(filter) => {
            for p in &mut filter.primitives {
                if let filter::Primitive::Image(i) = &mut p.primitive {
                    f(&mut i.group);
                }
            }
        }
        _ => {}
    }
}

pub(super) fn sweep(mut doc: Document) -> Document {
    // New places in order of first sight: drawn nodes before the definitions they use.
    let mut place = vec![usize::MAX; doc.nodes.len()];
    let mut order = Vec::new();
    let mut waiting = std::collections::VecDeque::from([doc.root]);
    while let Some(start) = waiting.pop_front() {
        let mut stack = vec![start];
        while let Some(id) = stack.pop() {
            if place[id] != usize::MAX {
                continue;
            }
            place[id] = order.len();
            order.push(id);
            let children = doc.nodes[id].children.len();
            let mut seen = 0;
            let from = stack.len();
            references(&mut doc.nodes[id], &mut |r| {
                if seen < children { stack.push(*r) } else { waiting.push_back(*r) }
                seen += 1;
            });
            stack[from..].reverse();
        }
    }
    let mut old: Vec<Option<Node>> = doc.nodes.into_iter().map(Some).collect();
    let mut nodes: Vec<Node> = order.iter().map(|&id| old[id].take().expect("each once")).collect();
    for node in &mut nodes {
        references(node, &mut |r| *r = place[*r]);
    }
    // Children come after what holds them.
    let mut blends = vec![false; nodes.len()];
    for id in (0..nodes.len()).rev() {
        let shown = |c: &&NodeId| nodes[**c].hidden.is_none();
        blends[id] = nodes[id].children.iter().filter(shown).any(|&c| blends[c] || nodes[c].blend != Blend::Normal);
        nodes[id].isolate |= blends[id] && nodes[id].clip.is_some() && !matches!(nodes[id].kind, Kind::Clip);
    }
    let mut definitions: Vec<NodeId> = doc.definitions.iter().map(|&d| place[d]).filter(|&d| d != usize::MAX).collect();
    definitions.sort_unstable();
    Document { size: doc.size, nodes, root: place[doc.root], definitions }
}

impl Document {
    /// A file can write a number no float holds; nothing downstream should meet one.
    pub(super) fn is_finite(&self) -> bool {
        let rect = |r: &kurbo::Rect| r.is_finite();
        let one = |u: &Use| u.place.is_finite() && u.frame.as_ref().is_none_or(rect);
        self.nodes.iter().enumerate().all(|(id, n)| {
            n.place.is_finite()
                && self.uses(id).into_iter().all(one)
                && match &n.kind {
                    Kind::Path(p) => {
                        p.outline.is_finite()
                            && p.stroke.as_ref().is_none_or(|s| {
                                let limit = match s.join {
                                    Join::Miter(limit) | Join::MiterClip(limit) => limit,
                                    Join::Round | Join::Bevel => 0.0,
                                };
                                limit.is_finite() && s.width.is_finite() && s.dash_offset.is_finite() && s.dash.iter().all(|d| d.is_finite())
                            })
                    }
                    Kind::Text(t) => rect(&t.bounds),
                    Kind::Stop(s) => s.offset.is_finite(),
                    Kind::Gradient(g) => {
                        g.transform.is_finite()
                            && match g.ends {
                                Ends::Linear(a, b) => a.is_finite() && b.is_finite(),
                                Ends::Radial { center, radius, focus, focus_radius } => {
                                    center.is_finite()
                                        && focus.is_finite()
                                        && radius.is_finite()
                                        && focus_radius.is_finite()
                                }
                            }
                    }
                    Kind::Pattern(p) => {
                        rect(&p.tile) && p.transform.is_finite() && p.fit.is_none_or(|f| rect(&f.rect))
                    }
                    Kind::Mask(m) => rect(&m.region),
                    Kind::Filter(f) => rect(&f.region) && f.primitives.iter().all(|p| numbers(p).iter().all(|v| v.is_finite())),
                    Kind::Group | Kind::Image(_) | Kind::Stops | Kind::Clip => true,
                }
        })
    }
}

/// Every number of a primitive that a file can write.
fn numbers(p: &filter::Node<Picture>) -> Vec<f32> {
    use filter::{ColorMatrix, CompositeOperator, LightSource, Primitive as P, TransferFunction};
    let light = |l: &LightSource| match l {
        LightSource::Distant(l) => vec![l.azimuth, l.elevation],
        LightSource::Point(l) => vec![l.x, l.y, l.z],
        LightSource::Spot(l) => {
            let cone = l.limiting_cone_angle.unwrap_or(0.0);
            vec![l.x, l.y, l.z, l.points_at_x, l.points_at_y, l.points_at_z, l.specular_exponent, cone]
        }
    };
    let transfer = |f: &TransferFunction| match f {
        TransferFunction::Identity => vec![],
        TransferFunction::Table(v) | TransferFunction::Discrete(v) => v.clone(),
        TransferFunction::Linear { slope, intercept } => vec![*slope, *intercept],
        TransferFunction::Gamma { amplitude, exponent, offset } => vec![*amplitude, *exponent, *offset],
    };
    let mut all = match &p.primitive {
        P::ColorMatrix(ColorMatrix::Matrix(m)) => m.to_vec(),
        P::ColorMatrix(ColorMatrix::Saturate(v) | ColorMatrix::HueRotate(v)) => vec![*v],
        P::ComponentTransfer(t) => [&t.red, &t.green, &t.blue, &t.alpha].into_iter().flat_map(transfer).collect(),
        P::Composite(c) => match c.operator {
            CompositeOperator::Arithmetic { k1, k2, k3, k4 } => vec![k1, k2, k3, k4],
            _ => vec![],
        },
        P::ConvolveMatrix(m) => m.kernel.iter().copied().chain(m.divisor).chain([m.bias]).collect(),
        P::DiffuseLighting(l) => {
            [vec![l.surface_scale, l.diffuse_constant], light(&l.light_source)].concat()
        }
        P::SpecularLighting(l) => {
            [vec![l.surface_scale, l.specular_constant, l.specular_exponent], light(&l.light_source)].concat()
        }
        P::DisplacementMap(d) => vec![d.scale],
        P::DropShadow(d) => vec![d.dx, d.dy, d.std_dev_x, d.std_dev_y],
        P::GaussianBlur(b) => vec![b.std_dev_x, b.std_dev_y],
        P::Morphology(m) => vec![m.radius_x, m.radius_y],
        P::Offset(o) => vec![o.dx, o.dy],
        P::Turbulence(t) => vec![t.base_frequency_x, t.base_frequency_y, t.seed],
        P::ColorMatrix(ColorMatrix::LuminanceToAlpha) | P::Blend(_) | P::Flood(_) | P::Image(_) | P::Merge(_) | P::Tile(_) => {
            vec![]
        }
    };
    let s = p.subregion;
    all.extend([s.x, s.y, s.width, s.height].into_iter().flatten());
    all
}
