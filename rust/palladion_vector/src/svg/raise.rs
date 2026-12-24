//! What was lowered as a document again, so that a program that draws SVG shows what the lowered form says.
use std::sync::Arc;

use kurbo::{Affine, Rect, Shape as _};

use super::document::*;
use super::lower::*;
use crate::shape::FillRule;

struct Raise {
    nodes: Vec<Node>,
}

impl Lowered {
    /// The same picture, of paths, groups, gradients, images and four filter primitives.
    pub fn to_document(&self) -> Document {
        let mut r = Raise { nodes: vec![Node::new(Kind::Group)] };
        r = super::deep(|| {
            r.nodes[0].children = r.items(&self.items);
            r
        });
        Document { size: self.size, nodes: r.nodes, root: 0, definitions: Vec::new() }
    }
}

fn own(node: NodeId, place: Affine) -> Use {
    Use { node, place, unit: Unit::Own, content: Unit::Own, frame: None }
}

impl Raise {
    fn add(&mut self, node: Node) -> NodeId {
        self.nodes.push(node);
        self.nodes.len() - 1
    }

    fn items(&mut self, items: &[Item]) -> Vec<NodeId> {
        shows(items).map(|i| self.item(i)).collect()
    }

    fn item(&mut self, item: &Item) -> NodeId {
        match item {
            Item::Draw(d) => self.draw(d),
            Item::Group(g) => {
                let mut node = Node { place: g.place, opacity: g.opacity, blend: g.blend, ..Node::new(Kind::Group) };
                node.isolate = g.isolate;
                node.children = self.items(&g.items);
                node.clip = g.clip.as_ref().map(|r| self.clip(r.path.clone(), r.rule));
                if let Some(m) = &g.mask {
                    let region = extent(&m.items).unwrap_or_default().inflate(1.0, 1.0);
                    let kind = Kind::Mask(Mask { region, alpha: m.alpha, linear_light: m.linear_light });
                    let children = self.items(&m.items);
                    node.mask = Some(own(self.add(Node { children, ..Node::new(kind) }), Affine::IDENTITY));
                }
                self.add(node)
            }
        }
    }

    fn path(&mut self, outline: kurbo::BezPath, rule: FillRule, paint: Paint) -> Node {
        let fill = Some(Fill { paint, opacity: 1.0, even_odd: rule == FillRule::EvenOdd });
        let path = Path { outline, fill, stroke: None, stroke_first: false, antialias: true, visible: true };
        Node::new(Kind::Path(path))
    }

    fn clip(&mut self, outline: kurbo::BezPath, rule: FillRule) -> Use {
        let black = Paint::Color(Color { r: 0, g: 0, b: 0 });
        let shape = self.path(outline, rule, black);
        let children = vec![self.add(shape)];
        own(self.add(Node { children, ..Node::new(Kind::Clip) }), Affine::IDENTITY)
    }

    fn draw(&mut self, d: &Draw) -> NodeId {
        let paint = match &d.paint {
            Ground::Color(c) => Paint::Color(*c),
            Ground::Gradient(g) => Paint::Server(self.gradient(g)),
            Ground::Pixels(p) => return self.pixels(d, p),
            Ground::Soft(s) => return self.soft(d, s),
        };
        let mut node = match &d.ink {
            &Ink::Fill(rule) => self.path(d.outline.clone(), rule, paint),
            Ink::Stroke { width, cap, join, widths } => {
                let (width, cap, join, widths) = (*width, *cap, *join, widths.clone());
                let stroke = Stroke { paint, opacity: 1.0, width, dash: Vec::new(), dash_offset: 0.0, cap, join, widths };
                let mut node = self.path(d.outline.clone(), FillRule::NonZero, paint);
                let Kind::Path(p) = &mut node.kind else { unreachable!() };
                (p.fill, p.stroke) = (None, Some(stroke));
                node
            }
        };
        (node.place, node.opacity, node.blend) = (d.place, d.opacity, d.blend);
        self.add(node)
    }

    fn gradient(&mut self, g: &Ramped) -> Use {
        let children = g.stops.iter().map(|s| self.add(Node::new(Kind::Stop(*s)))).collect();
        let stops = self.add(Node { children, ..Node::new(Kind::Stops) });
        let Ramped { ends, spread, linear_light, .. } = *g;
        let gradient = Gradient { ends, transform: Affine::IDENTITY, spread, linear_light, stops };
        own(self.add(Node::new(Kind::Gradient(gradient))), g.place)
    }

    fn pixels(&mut self, d: &Draw, p: &Pixels) -> NodeId {
        if p.tint.is_some() {
            let own = Ground::Pixels(Pixels { tint: None, ..p.clone() });
            let place = Affine::IDENTITY;
            let content = vec![Item::Draw(Draw { place, paint: own, opacity: 1.0, blend: Blend::Normal, ..d.clone() })];
            let soft = Soft { content, sigma: [0.0; 2], linear_light: false, tint: p.tint, inverse: false };
            return self.soft(d, &soft);
        }
        let Ink::Fill(rule) = d.ink else { unreachable!("a picture shows in a fill") };
        let Pixels { size, media_type, pixelated, .. } = *p;
        let image = Image { size, media_type, data: Arc::clone(&p.data), pixelated, visible: true };
        let mut node = Node { place: p.place, ..Node::new(Kind::Image(image)) };
        if d.outline != p.frame().to_path(0.1) || p.place != Affine::IDENTITY {
            node = Node { children: vec![self.add(node)], ..Node::new(Kind::Group) };
            node.clip = Some(self.clip(d.outline.clone(), rule));
        }
        (node.place, node.opacity, node.blend) = (d.place, d.opacity, d.blend);
        self.add(node)
    }

    /// The picture through a filter, cut to the shape of the draw that shows it.
    fn soft(&mut self, d: &Draw, s: &Soft) -> NodeId {
        use filter::{ColorInterpolation as Light, ColorMatrix, CompositeOperator, Input, Primitive as P};
        let Ink::Fill(rule) = d.ink else { unreachable!("a blurred picture shows in a fill") };
        let seen = d.outline.bounding_box();
        let wide = seen.inflate(4.0 * s.sigma[0] + 1.0, 4.0 * s.sigma[1] + 1.0);
        let region = Rect::new(wide.x0.floor(), wide.y0.floor(), wide.x1.ceil(), wide.y1.ceil());
        let light = if s.linear_light && s.tint.is_none() { Light::LinearRgb } else { Light::Srgb };
        let mut primitives: Vec<filter::Node<Picture>> = Vec::new();
        let mut last = Input::SourceGraphic;
        let mut then = |primitive, inputs: &[Input]| {
            let mut p = filter::Node::new(primitive, inputs.iter().copied());
            p.color_interpolation = light;
            primitives.push(p);
            Input::Result(primitives.len() - 1)
        };
        let [std_dev_x, std_dev_y] = s.sigma.map(|v| v as f32);
        if s.sigma != [0.0; 2] {
            let blur = filter::GaussianBlur { std_dev_x, std_dev_y, edge_mode: filter::EdgeMode::None };
            last = then(P::GaussianBlur(blur), &[last]);
        }
        if s.inverse {
            let mut m = [0.0; 20];
            (m[18], m[19]) = (-1.0, 1.0);
            last = then(P::ColorMatrix(ColorMatrix::Matrix(m)), &[last]);
        }
        if let Some(c) = s.tint {
            let [r, g, b] = [c.r, c.g, c.b].map(|v| f32::from(v) / 255.0);
            let flood = then(P::Flood(filter::Flood { color: filter::Color::new(r, g, b, 1.0), opacity: 1.0 }), &[]);
            then(P::Composite(filter::Composite { operator: CompositeOperator::In }), &[flood, last]);
        }
        let filter = self.add(Node::new(Kind::Filter(Filter { region, primitives })));
        let mut picture = Node::new(Kind::Group);
        picture.children = self.items(&s.content);
        picture.filters = vec![own(filter, Affine::IDENTITY)];
        let picture = self.add(picture);
        let mut node = Node { place: d.place, opacity: d.opacity, blend: d.blend, ..Node::new(Kind::Group) };
        node.children = vec![picture];
        node.clip = Some(self.clip(d.outline.clone(), rule));
        self.add(node)
    }
}
