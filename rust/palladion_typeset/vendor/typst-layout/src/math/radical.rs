use typst_library::diag::SourceResult;
use typst_library::foundations::StyleChain;
use typst_library::layout::{
    Abs, Axis, Corners, Em, Frame, FrameItem, GroupItem, Point, Rel, Sides, Size,
};
use typst_library::math::ir::{MathProperties, RadicalItem};
use typst_library::math::{EquationElem, MathSize};
use typst_library::text::TextElem;
use typst_library::visualize::{FixedStroke, Geometry};

use super::fragment::{FrameFragment, MathFragment};
use super::scripts::{CMSY, cmsy_level, tex_box};
use super::{MathContext, mu_scale};
use crate::shapes::styled_rect;

/// Lays out a [`RadicalItem`].
///
/// Palladion: TeX's rule 11 (The TeXbook, Appendix G; tex.web §737) on TeX's boxes, and
/// plain.tex's `\root` as amsmath defines it, where Typst measured the radicand and the
/// sign by their ink and took the clearances from the MATH table:
/// - the radicand's box x (`tex_box`) and the clearance φ: θ + σ5/4 in display style,
///   θ + θ/4 otherwise, θ and σ5 from the style's fonts (`CMSY`);
/// - the sign is the first of TeX's chain whose TFM height plus depth covers
///   h(x) + d(x) + φ + θ (`GlyphFragment::tex_radical_size`): cmsy's surd, then cmex10's
///   four sizes, then its extensible recipe in whole repeats;
/// - where the sign's depth d exceeds h(x) + d(x) + φ, the clearance grows by half the
///   excess; the sign's reference point goes h(x) + φ above the baseline, the rule (the
///   sign's TFM height t thick) on it, and the box's top t above the rule;
/// - an index is `\hbox{$\scriptscriptstyle …$}` after 5 mu, raised by 0.6 of the
///   radical box's height less its depth, and the radical follows it 10 mu back.
#[typst_macros::time(name = "math radical layout", span = props.span)]
pub fn layout_radical(
    item: &RadicalItem,
    ctx: &mut MathContext,
    styles: StyleChain,
    props: &MathProperties,
) -> SourceResult<()> {
    let radicand = ctx.layout_into_fragment(&item.radicand, styles)?;
    let (radicand_height, radicand_depth) = tex_box(&radicand);
    let radicand = radicand.into_frame();

    let sqrt_styles = item.sqrt.styles().unwrap_or(styles);
    let math_size = sqrt_styles.get(EquationElem::size);
    let size = sqrt_styles.resolve(TextElem::size);
    let tex = &CMSY[cmsy_level(math_size)];
    let theta = Em::new(tex.theta).at(size);
    let clearance = if math_size == MathSize::Display {
        theta + Em::new(tex.x_height / 4.0).at(size)
    } else {
        theta + theta / 4.0
    };

    // Layout root symbol.
    item.sqrt.set_stretch_relative_to(
        radicand_height + radicand_depth + clearance + theta,
        Axis::Y,
    );
    let sqrt = ctx.layout_into_fragment(&item.sqrt, sqrt_styles)?;
    let (font, font_size) = sqrt.font(ctx, sqrt_styles);
    let sign = Sign::of(&sqrt, font_size, font.math().radical_rule_thickness.at(font_size));

    let text_fill = sqrt
        .fill()
        .unwrap_or_else(|| sqrt_styles.get_ref(TextElem::fill).as_decoration());
    let line_width = radicand.width();
    let sqrt_stroke = sqrt.stroke();
    let sqrt = sqrt.into_frame();

    // Layout the index.
    let index = item
        .index
        .as_ref()
        .map(|index| ctx.layout_into_fragment(index, styles))
        .transpose()?
        .map(|frag| frag.into_frame());

    // The rule's thickness is the sign's height, and the clearance grows by half of
    // what the sign's depth exceeds the radicand by.
    let thickness = sign.height;
    let excess = sign.depth - (radicand_height + radicand_depth + clearance);
    let clearance = clearance + excess.max(Abs::zero()) / 2.0;
    // Heights above the radicand's baseline: the rule's bottom (the sign's reference
    // point) and the box's top; and the box's depth.
    let rule_bottom = radicand_height + clearance;
    let box_top = rule_bottom + 2.0 * thickness;
    let box_depth = radicand_depth.max(sign.depth - rule_bottom);

    // \root: 5 mu, the index, back 10 mu, the radical; the index raised by 0.6 of the
    // radical box's height less its depth (amsmath's \r@@t, \uproot 0)
    let mu = Em::new(mu_scale(math_size) / 18.0).at(size);
    let (index_x, sqrt_x, raise) = match &index {
        Some(index) => (5.0 * mu, 5.0 * mu + index.width() - 10.0 * mu, 0.6 * (box_top - box_depth)),
        None => (Abs::zero(), Abs::zero(), Abs::zero()),
    };
    let radicand_x = sqrt_x + sign.width;

    let ascent = box_top
        .max(rule_bottom + sign.y)
        .max(radicand.ascent())
        .max(index.as_ref().map_or(Abs::zero(), |i| raise + i.ascent()));
    let descent = box_depth
        .max(sqrt.height() - sign.y - rule_bottom)
        .max(radicand.descent())
        .max(index.as_ref().map_or(Abs::zero(), |i| i.descent() - raise));
    // The box ends where the radicand does. With an index narrower than 5 mu the sign
    // starts left of the box, overlapping what precedes it, as in TeX.
    let size = Size::new(radicand_x + line_width, ascent + descent);

    // In the frame (y down from its top): the baseline at `ascent`.
    let mut frame = Frame::soft(size);
    frame.set_baseline(ascent);
    let at = |x: Abs, up: Abs| Point::new(x, ascent - up);

    if let Some(index) = index {
        let up = raise + index.ascent();
        frame.push_frame(at(index_x, up), index);
    }

    frame.push_frame(at(sqrt_x - sign.x, rule_bottom + sign.y), sqrt);

    // Add the horizontal line of the root symbol.
    let line_pos = at(radicand_x, rule_bottom + thickness / 2.0);
    if let Some(fixed_stroke) = sqrt_stroke {
        let sides = styled_rect(
            Size::new(line_width, thickness),
            &Corners::splat(Rel::<Abs>::zero()),
            Some(text_fill),
            &Sides::new(
                None, // Omit the left-side edge.
                Some(fixed_stroke.clone()),
                Some(fixed_stroke.clone()),
                Some(fixed_stroke),
            ),
        );
        frame.push_multiple(sides.into_iter().map(|shape| {
            (line_pos - Point::with_y(thickness / 2.0), FrameItem::Shape(shape, props.span))
        }));
    } else {
        let line = FrameItem::Shape(
            Geometry::Line(Point::with_x(line_width))
                .stroked(FixedStroke::from_pair(text_fill, thickness)),
            props.span,
        );
        frame.push(line_pos, line);
    }

    frame.push_frame(at(radicand_x, radicand.ascent()), radicand);

    // Palladion: the clearance above the rule (TeX's kern t on top of the radical's box)
    // as a box that draws nothing, so that rule 18 reads the radical's height with it
    // (scripts.rs, `tex_box`)
    frame.push(
        at(radicand_x, box_top),
        FrameItem::Group(GroupItem::new(Frame::soft(Size::new(Abs::zero(), thickness)))),
    );

    ctx.push(FrameFragment::new(props, styles, frame));
    Ok(())
}

/// The radical sign as TeX sets it: its TFM height (the rule's thickness), depth and
/// width, and its reference point in its frame (`x` from the left, `y` down from the top).
struct Sign {
    height: Abs,
    depth: Abs,
    width: Abs,
    x: Abs,
    y: Abs,
}

impl Sign {
    /// The sign's character (`tex_char`). An assembly is cmex10's recipe: the top piece
    /// at its top, whose height (θ) is the box's, the rest its depth, and the repeated
    /// piece's width (1.055559 em, tex.web §713). A sign drawn otherwise keeps its frame's
    /// extent, `rule` (the MATH table's) thick. `size` is the sign's font size.
    fn of(sqrt: &MathFragment, size: Abs, rule: Abs) -> Sign {
        if let Some(c) = sqrt.tex_char() {
            return Sign { height: c.height, depth: c.depth, width: c.width + c.italic, x: c.x, y: c.y };
        }
        let (height, width) = match sqrt {
            MathFragment::Glyph(glyph) if glyph.is_assembled() => {
                (Em::new(CMSY[0].theta).at(size), Em::new(1.055559).at(size))
            }
            _ => (rule, sqrt.width()),
        };
        Sign { height, depth: sqrt.height() - height, width, x: Abs::zero(), y: height }
    }
}
