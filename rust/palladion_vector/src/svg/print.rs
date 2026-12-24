//! An import as text, for a person or a test to read.
use std::fmt::Write as _;

use super::*;

impl Import {
    /// The drawn tree, the definitions, then the reports.
    pub fn listing(&self) -> String {
        let doc = &self.document;
        let mut out = format!("{} x {}\n", doc.size[0], doc.size[1]);
        doc.list(doc.root, 0, &mut out);
        if !doc.definitions.is_empty() {
            out.push_str("definitions\n");
        }
        for &d in &doc.definitions {
            doc.list(d, 1, &mut out);
        }
        if !self.reports.is_empty() {
            out.push_str("not carried\n");
        }
        for r in &self.reports {
            let lines: Vec<String> = r.lines.iter().take(5).map(u32::to_string).collect();
            let more = if r.lines.len() > 5 { format!(" and {} more", r.lines.len() - 5) } else { String::new() };
            let _ = writeln!(out, "  {} {}: {} (line {}{more})", r.code, r.name, r.text, lines.join(", "));
        }
        out
    }
}

impl lower::Lowered {
    /// What is refused and what is drawn otherwise, each kind at the first element it stands on.
    pub fn listing(&self, doc: &Document) -> String {
        let mut out = String::new();
        for (head, remarks) in [("refused", &self.refused), ("altered", &self.altered)] {
            for (i, r) in remarks.iter().enumerate() {
                if remarks[..i].iter().any(|b| b.what == r.what) {
                    continue;
                }
                let _ = write!(out, "\n  {head} {}", r.what);
                if let Some(s) = &doc.nodes[r.node].source {
                    let id = s.id.as_ref().map_or(String::new(), |id| format!(" #{id}"));
                    let _ = write!(out, ": <{}>{id} line {}", s.element, s.line);
                }
                match remarks[i + 1..].iter().filter(|b| b.what == r.what).count() {
                    0 => {}
                    more => { let _ = write!(out, " and {more} more"); }
                }
            }
        }
        out
    }
}

impl Document {
    fn list(&self, from: NodeId, depth: usize, out: &mut String) {
        let mut stack = vec![(from, depth)];
        while let Some((id, depth)) = stack.pop() {
            let node = &self.nodes[id];
            let _ = write!(out, "{:1$}{id} {2}", "", 2 * depth, node.kind.name());
            if let Some(s) = &node.source {
                let _ = write!(out, " <{}>", s.element);
                s.id.iter().for_each(|id| { let _ = write!(out, " #{id}"); });
                s.classes.iter().for_each(|c| { let _ = write!(out, " .{c}"); });
                s.label.iter().for_each(|l| { let _ = write!(out, " {l:?}"); });
                if s.layer {
                    out.push_str(" layer");
                }
                let _ = write!(out, " line {}", s.line);
            }
            if let Kind::Text(t) = &node.kind {
                let _ = write!(out, " {:?}", t.string);
            }
            let mut uses = |name: &str, u: &Use| {
                let boxed = if u.unit == Unit::Box { " boxed" } else { "" };
                let _ = write!(out, "; {name} {}{boxed}", u.node);
            };
            node.filters.iter().for_each(|u| uses("filter", u));
            node.clip.iter().for_each(|u| uses("clip", u));
            node.mask.iter().for_each(|u| uses("mask", u));
            if let Kind::Path(p) = &node.kind {
                if let Some(Fill { paint: Paint::Server(u), .. }) = &p.fill {
                    uses("fill", u);
                }
                if let Some(Stroke { paint: Paint::Server(u), .. }) = &p.stroke {
                    uses("stroke", u);
                }
            }
            if let Kind::Gradient(g) = &node.kind {
                let _ = write!(out, "; stops {}", g.stops);
            }
            if node.opacity != 1.0 {
                let _ = write!(out, "; opacity {}", node.opacity);
            }
            if node.blend != Blend::Normal {
                let _ = write!(out, "; blend {}", node.blend);
            }
            if node.hidden.is_some() {
                out.push_str("; hidden");
            }
            out.push('\n');
            stack.extend(node.children.iter().rev().map(|&c| (c, depth + 1)));
        }
    }
}

impl Kind {
    pub fn name(&self) -> &'static str {
        match self {
            Kind::Group => "group",
            Kind::Path(_) => "path",
            Kind::Text(_) => "text",
            Kind::Image(_) => "image",
            Kind::Gradient(Gradient { ends: Ends::Linear(..), .. }) => "linear gradient",
            Kind::Gradient(_) => "radial gradient",
            Kind::Stops => "stops",
            Kind::Stop(_) => "stop",
            Kind::Pattern(_) => "pattern",
            Kind::Clip => "clip",
            Kind::Mask(_) => "mask",
            Kind::Filter(_) => "filter",
        }
    }
}
