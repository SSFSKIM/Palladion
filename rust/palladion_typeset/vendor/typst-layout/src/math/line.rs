use typst_library::diag::SourceResult;
use typst_library::foundations::{Resolve, StyleChain};
use typst_library::layout::{Abs, Em, Frame, FrameItem, GroupItem, Point, Size};
use typst_library::math::EquationElem;
use typst_library::math::ir::{LineItem, MathProperties, Position};
use typst_library::text::TextElem;
use typst_library::visualize::{FixedStroke, Geometry};

use super::MathContext;
use super::fragment::FrameFragment;
use super::scripts::{CMSY, cmsy_level, tex_box};

/// Lays out a [`LineItem`].
///
/// Palladion: TeX's rules 9 and 10 (tex.web §734-735) on TeX's boxes: an overline's rule
/// θ thick sits 3θ above the base's TeX height (`tex_box`) with θ of clearance above it,
/// an underline's 3θ below its TeX depth with θ below it, the rule spanning the base's
/// width; θ is the style's extension font's (`CMSY`). Typst measured the base by its
/// ink, took the gaps from the MATH table (cmsy10's, scaled with the style) and cut an
/// underline short by the base's italic correction.
#[typst_macros::time(name = "math line layout", span = props.span)]
pub fn layout_line(
    item: &LineItem,
    ctx: &mut MathContext,
    styles: StyleChain,
    props: &MathProperties,
) -> SourceResult<()> {
    let content = ctx.layout_into_fragment(&item.base, styles)?;
    let (tex_height, tex_depth) = tex_box(&content);
    let size = styles.resolve(TextElem::size);
    let thickness = Em::new(CMSY[cmsy_level(styles.get(EquationElem::size))].theta).at(size);
    // the rule's bottom, the clearance box's bottom and the frame's ascent and descent,
    // up from the base's baseline
    let (rule_bottom, clearance_bottom, ascent, descent) = match item.position {
        Position::Above => {
            let rule_bottom = tex_height + 3.0 * thickness;
            (rule_bottom, rule_bottom + thickness, content.ascent().max(rule_bottom + 2.0 * thickness), content.descent())
        }
        Position::Below => {
            let rule_bottom = -(tex_depth + 4.0 * thickness);
            (rule_bottom, rule_bottom - thickness, content.ascent(), content.descent().max(thickness - rule_bottom))
        }
    };
    let width = content.width();
    let line_width = width;
    let line_pos = Point::with_y(ascent - rule_bottom - thickness / 2.0);
    let content_pos = Point::with_y(ascent - content.ascent());
    let clearance_pos = Point::with_y(ascent - clearance_bottom - thickness);
    let baseline = ascent;
    let size = Size::new(width, ascent + descent);

    let content_text_like = content.is_text_like();
    let content_italics_correction = content.italics_correction();
    let mut frame = Frame::soft(size);
    frame.set_baseline(baseline);
    frame.push_frame(content_pos, content.into_frame());

    let text_fill = styles.get_ref(TextElem::fill).as_decoration();
    let line = match styles.get_ref(TextElem::stroke) {
        Some(stroke) => Geometry::Rect(Size::new(line_width, thickness))
            .filled_and_stroked(
                text_fill.clone(),
                stroke.clone().resolve(styles).unwrap_or_default(),
            ),
        None => Geometry::Line(Point::with_x(line_width))
            .stroked(FixedStroke::from_pair(text_fill, thickness)),
    };
    frame.push(line_pos, FrameItem::Shape(line, props.span));
    // Palladion: the clearance beyond the rule (TeX's kern t, rules 9 and 10) as a box
    // that draws nothing, so that rule 18 reads it (scripts.rs, `tex_box`)
    frame.push(
        clearance_pos,
        FrameItem::Group(GroupItem::new(Frame::soft(Size::new(Abs::zero(), thickness)))),
    );

    ctx.push(
        FrameFragment::new(props, styles, frame)
            .with_italics_correction(content_italics_correction)
            .with_text_like(content_text_like),
    );
    Ok(())
}
