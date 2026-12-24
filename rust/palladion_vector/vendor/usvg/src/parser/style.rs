// Copyright 2018 the Resvg Authors
// SPDX-License-Identifier: Apache-2.0 OR MIT

use super::converter::{self, SvgColorExt};
use super::paint_server;
use super::svgtree::{AId, FromValue, SvgNode};
use crate::tree::ContextElement;
use crate::{
    ApproxEqUlps, Color, Fill, FillRule, LineCap, LineJoin, Opacity, Paint, ServerUse, Stroke,
    StrokeMiterlimit, Transform, Units,
};

impl<'a, 'input: 'a> FromValue<'a, 'input> for LineCap {
    fn parse(_: SvgNode, _: AId, value: &str) -> Option<Self> {
        match value {
            "butt" => Some(LineCap::Butt),
            "round" => Some(LineCap::Round),
            "square" => Some(LineCap::Square),
            _ => None,
        }
    }
}

impl<'a, 'input: 'a> FromValue<'a, 'input> for LineJoin {
    fn parse(_: SvgNode, _: AId, value: &str) -> Option<Self> {
        match value {
            "miter" => Some(LineJoin::Miter),
            "miter-clip" => Some(LineJoin::MiterClip),
            "round" => Some(LineJoin::Round),
            "bevel" => Some(LineJoin::Bevel),
            _ => None,
        }
    }
}

impl<'a, 'input: 'a> FromValue<'a, 'input> for FillRule {
    fn parse(_: SvgNode, _: AId, value: &str) -> Option<Self> {
        match value {
            "nonzero" => Some(FillRule::NonZero),
            "evenodd" => Some(FillRule::EvenOdd),
            _ => None,
        }
    }
}

pub(crate) fn resolve_fill(
    node: SvgNode,
    has_bbox: bool,
    state: &converter::State,
    cache: &mut converter::Cache,
) -> Option<Fill> {
    if state.parent_clip_path.is_some() {
        // A `clipPath` child can be filled only with a black color.
        return Some(Fill {
            paint: Paint::Color(Color::black()),
            opacity: Opacity::ONE,
            rule: node.find_attribute(AId::ClipRule).unwrap_or_default(),
            context_element: None,
            server: None,
        });
    }

    let mut sub_opacity = Opacity::ONE;
    let (paint, context_element, mut server) = if node.ancestors().any(|n| n.has_attribute(AId::Fill)) {
        let value: &str = node.find_attribute(AId::Fill)?;
        convert_paint(
            node,
            value,
            AId::Fill,
            has_bbox,
            state,
            &mut sub_opacity,
            cache,
        )?
    } else {
        (Paint::Color(Color::black()), None, None)
    };

    let fill_opacity = node
        .find_attribute::<Opacity>(AId::FillOpacity)
        .unwrap_or(Opacity::ONE);

    if let Some(server) = &mut server {
        server.opacity = fill_opacity;
    }

    Some(Fill {
        paint,
        opacity: sub_opacity * fill_opacity,
        rule: node.find_attribute(AId::FillRule).unwrap_or_default(),
        context_element,
        server,
    })
}

pub(crate) fn resolve_stroke(
    node: SvgNode,
    has_bbox: bool,
    state: &converter::State,
    cache: &mut converter::Cache,
) -> Option<Stroke> {
    if state.parent_clip_path.is_some() {
        // A `clipPath` child cannot be stroked.
        return None;
    }

    let mut sub_opacity = Opacity::ONE;
    let value: &str = node.find_attribute(AId::Stroke)?;
    let (paint, context_element, mut server) = convert_paint(
        node,
        value,
        AId::Stroke,
        has_bbox,
        state,
        &mut sub_opacity,
        cache,
    )?;

    let width = node.resolve_valid_length(AId::StrokeWidth, state, 1.0)?;

    // Must be bigger than 1.
    let miterlimit = node.find_attribute(AId::StrokeMiterlimit).unwrap_or(4.0);
    let miterlimit = if miterlimit < 1.0 { 1.0 } else { miterlimit };
    let miterlimit = StrokeMiterlimit::new(miterlimit);

    let stroke_opacity = node
        .find_attribute::<Opacity>(AId::StrokeOpacity)
        .unwrap_or(Opacity::ONE);

    if let Some(server) = &mut server {
        server.opacity = stroke_opacity;
    }

    let stroke = Stroke {
        paint,
        dasharray: conv_dasharray(node, state),
        dashoffset: node.resolve_length(AId::StrokeDashoffset, state, 0.0),
        miterlimit,
        opacity: sub_opacity * stroke_opacity,
        width,
        linecap: node.find_attribute(AId::StrokeLinecap).unwrap_or_default(),
        linejoin: node.find_attribute(AId::StrokeLinejoin).unwrap_or_default(),
        context_element,
        server,
    };

    Some(stroke)
}

pub(crate) fn calibrate_path_dashes(
    node: SvgNode,
    path: &tiny_skia_path::Path,
    stroke: &mut Stroke,
) {
    let Some(dashes) = &mut stroke.dasharray else {
        return;
    };
    let Some(author_length) = super::shapes::author_path_length(node) else {
        return;
    };

    let length = super::shapes::path_length(path);

    if author_length == 0.0 {
        // Every non-zero dash and gap becomes infinite, so the first one decides whether
        // the rest of each subpath is painted. A gap longer than the whole path stands in
        // for an infinite one. The offset becomes infinite as well, which leaves the dash
        // pattern undefined, so it is ignored.
        stroke.dashoffset = 0.0;
        if dashes
            .iter()
            .position(|d| *d > 0.0)
            .is_some_and(|i| i % 2 == 1)
        {
            *dashes = vec![0.0, (length + 1.0) as f32];
        } else {
            stroke.dasharray = None;
        }
        return;
    }

    let scale = length / f64::from(author_length);
    for dash in dashes {
        *dash = (f64::from(*dash) * scale) as f32;
    }
    stroke.dashoffset = (f64::from(stroke.dashoffset) * scale) as f32;
}

fn convert_paint(
    node: SvgNode,
    value: &str,
    aid: AId,
    has_bbox: bool,
    state: &converter::State,
    opacity: &mut Opacity,
    cache: &mut converter::Cache,
) -> Option<(Paint, Option<ContextElement>, Option<ServerUse>)> {
    let paint = match svgtypes::Paint::from_str(value) {
        Ok(v) => v,
        Err(_) => {
            if aid == AId::Fill {
                node.note_value("fill", value);
                svgtypes::Paint::Color(svgtypes::Color::black())
            } else if aid == AId::Stroke {
                node.note_value("stroke", value);
                return None;
            } else {
                return None;
            }
        }
    };

    match paint {
        svgtypes::Paint::None => None,
        svgtypes::Paint::Inherit => None, // already resolved by svgtree
        svgtypes::Paint::ContextFill => state
            .context_element
            .clone()
            .and_then(|(f, _)| f)
            .map(|f| (f.paint, f.context_element, f.server)),
        svgtypes::Paint::ContextStroke => state
            .context_element
            .clone()
            .and_then(|(_, s)| s)
            .map(|s| (s.paint, s.context_element, s.server)),
        svgtypes::Paint::CurrentColor => {
            let svg_color: svgtypes::Color = node
                .find_attribute(AId::Color)
                .unwrap_or_else(svgtypes::Color::black);
            let (color, alpha) = svg_color.split_alpha();
            *opacity = alpha;
            Some((Paint::Color(color), None, None))
        }
        svgtypes::Paint::Color(svg_color) => {
            let (color, alpha) = svg_color.split_alpha();
            *opacity = alpha;
            Some((Paint::Color(color), None, None))
        }
        svgtypes::Paint::FuncIRI(func_iri, fallback) => {
            if let Some(link) = node.document().element_by_id(func_iri) {
                let tag_name = link.tag_name().unwrap();
                if tag_name.is_paint_server() {
                    let paint = paint_server::convert(link, state, cache);
                    let server = cache.definitions.find(link).map(|definition| ServerUse {
                        definition,
                        opacity: Opacity::ONE,
                        place: Transform::default(),
                        bbox: None,
                    });
                    match paint {
                        Some(paint_server::ServerOrColor::Server(paint)) => {
                            // We can use a paint server node with ObjectBoundingBox units
                            // for painting only when the shape itself has a bbox.
                            //
                            // See SVG spec 7.11 for details.

                            if !has_bbox && paint.units() == Units::ObjectBoundingBox {
                                node.note_skipped(format_args!(
                                    "{aid} by #{func_iri}, which needs a size in both directions"
                                ));
                                from_fallback(node, fallback, opacity).map(|p| (p, None, None))
                            } else {
                                Some((paint, None, server))
                            }
                        }
                        Some(paint_server::ServerOrColor::Color { color, opacity: so }) => {
                            *opacity = so;
                            Some((Paint::Color(color), None, server))
                        }
                        None => {
                            node.note_skipped(format_args!("{aid} by #{func_iri}, which paints nothing"));
                            from_fallback(node, fallback, opacity).map(|p| (p, None, None))
                        }
                    }
                } else {
                    node.note_skipped(format_args!("{aid} by #{func_iri}, a {tag_name}"));
                    None
                }
            } else {
                from_fallback(node, fallback, opacity).map(|p| (p, None, None))
            }
        }
    }
}

fn from_fallback(
    node: SvgNode,
    fallback: Option<svgtypes::PaintFallback>,
    opacity: &mut Opacity,
) -> Option<Paint> {
    match fallback? {
        svgtypes::PaintFallback::None => None,
        svgtypes::PaintFallback::CurrentColor => {
            let svg_color: svgtypes::Color = node
                .find_attribute(AId::Color)
                .unwrap_or_else(svgtypes::Color::black);
            let (color, alpha) = svg_color.split_alpha();
            *opacity = alpha;
            Some(Paint::Color(color))
        }
        svgtypes::PaintFallback::Color(svg_color) => {
            let (color, alpha) = svg_color.split_alpha();
            *opacity = alpha;
            Some(Paint::Color(color))
        }
    }
}

// Prepare the 'stroke-dasharray' according to:
// https://www.w3.org/TR/SVG11/painting.html#StrokeDasharrayProperty
fn conv_dasharray(node: SvgNode, state: &converter::State) -> Option<Vec<f32>> {
    let node = node
        .ancestors()
        .find(|n| n.has_attribute(AId::StrokeDasharray))?;
    let list = super::units::convert_list(node, AId::StrokeDasharray, state)?;

    // `A negative value is an error`
    if list.iter().any(|n| n.is_sign_negative()) {
        return None;
    }

    // `If the sum of the values is zero, then the stroke is rendered
    // as if a value of none were specified.`
    {
        // no Iter::sum(), because of f64

        let mut sum: f32 = 0.0;
        for n in list.iter() {
            sum += *n;
        }

        if sum.approx_eq_ulps(&0.0, 4) {
            return None;
        }
    }

    // `If an odd number of values is provided, then the list of values
    // is repeated to yield an even number of values.`
    if list.len() % 2 != 0 {
        let mut tmp_list = list.clone();
        tmp_list.extend_from_slice(&list);
        return Some(tmp_list);
    }

    Some(list)
}
