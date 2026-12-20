use typst_library::diag::SourceResult;
use typst_library::foundations::StyleChain;
use typst_library::layout::{Abs, Axis, Em, Frame, Point, Size};
use typst_library::math::EquationElem;
use typst_library::math::ir::{AccentItem, MathProperties, Position};

use super::MathContext;
use super::fragment::FrameFragment;
use super::scripts::{CMSY, cmsy_level, tex_box};

/// Lays out an [`AccentItem`].
#[typst_macros::time(name = "math accent layout", span = props.span)]
pub fn layout_accent(
    item: &AccentItem,
    ctx: &mut MathContext,
    styles: StyleChain,
    props: &MathProperties,
) -> SourceResult<()> {
    let top_accent = item.position == Position::Above;

    let base = ctx.layout_into_fragment(&item.base, styles)?;
    let (font, size) = base.font(ctx, item.base.styles().unwrap_or(styles));
    let base_attach = base.accent_attach();

    // Try to replace the accent glyph with its flattened variant.
    let flattened_base_height = font.math().flattened_accent_base_height.at(size);
    let accent = &item.accent;
    if top_accent && base.ascent() > flattened_base_height {
        accent.set_flac();
    }

    // Palladion: the base's TeX box is as wide as its italic correction makes it
    // (`tex_accent_base`), which a wide accent's size is chosen against
    let (skew, lacking) = base.tex_accent_base();
    accent.set_stretch_relative_to(base.width() + lacking, Axis::X);
    accent.set_stretch_font_size(size, Axis::X);

    let accent = ctx.layout_into_fragment(accent, styles)?;
    let accent_attach = accent.accent_attach().0;
    // Palladion: TeX's rule 12 (tex.web §738), for an accent over its base drawn as a
    // Computer Modern character, where Typst centred the accent's attachment point on
    // the base's and set it by the faces' ink and the MATH table's AccentBaseHeight:
    // - across, the accent's box (its character's width plus italic correction, TeX's
    //   char_box) is centred on the base's box (its width, which for a character holds
    //   its italic correction), then moved right by the base's skew, its character's
    //   kern with the skew character of its font when TeX sets the base as one character
    //   (`tex_accent_base`, tex.web §741);
    // - up, the accent's box sits on the base's TeX height h (`tex_box`) less
    //   δ = min(h, x-height), the x-height being the accent font's (msbm's wide accents
    //   0.462964 em, where cmr, cmmi and cmex have cmsy's 0.430555), else σ5 of the
    //   style's symbol font.
    let tex = (top_accent && !item.exact_frame_width)
        .then(|| accent.tex_char())
        .flatten()
        .map(|c| {
            let math_size = styles.get(EquationElem::size);
            let x_height = c.x_height.unwrap_or_else(|| Em::new(CMSY[cmsy_level(math_size)].x_height).at(size));
            let (height, _) = tex_box(&base);
            let shift = skew + (base.width() + lacking - c.width - c.italic) / 2.0;
            // the accent's reference point, across from the base's origin and up from
            // its baseline, and where it is in its own frame
            (shift, height - height.min(x_height) + c.depth, c.x, c.y, lacking)
        });
    let accent = accent.into_frame();

    // Calculate the width of the final frame.
    let (width, base_x, accent_x) = {
        let base_attach = if top_accent { base_attach.0 } else { base_attach.1 };
        if let Some((shift, _, x, _, lacking)) = tex {
            // the box is TeX's, its width holding the base's italic correction
            (base.width() + lacking, Abs::zero(), shift - x)
        } else if !item.exact_frame_width {
            (base.width(), Abs::zero(), base_attach - accent_attach)
        } else {
            let pre_width = accent_attach - base_attach;
            let post_width =
                (accent.width() - accent_attach) - (base.width() - base_attach);
            let width =
                pre_width.max(Abs::zero()) + base.width() + post_width.max(Abs::zero());
            if pre_width < Abs::zero() {
                (width, Abs::zero(), -pre_width)
            } else {
                (width, pre_width, Abs::zero())
            }
        }
    };

    let (gap, accent_pos, base_pos) = if let Some((_, rise, _, y, _)) = tex {
        // the accent's frame top above the base's baseline, and the base's top below
        // the frame's top
        let top = (rise + y).max(base.ascent());
        let accent_pos = Point::new(accent_x, top - rise - y);
        let base_pos = Point::new(base_x, top - base.ascent());
        (top - base.ascent() - accent.height(), accent_pos, base_pos)
    } else if top_accent {
        // Descent is negative because the accent's ink bottom is above the
        // baseline. Therefore, the default gap is the accent's negated descent
        // minus the accent base height. Only if the base is very small, we
        // need a larger gap so that the accent doesn't move too low.
        let accent_base_height = font.math().accent_base_height.at(size);
        let gap = -accent.descent() - base.ascent().min(accent_base_height);
        let accent_pos = Point::with_x(accent_x);
        let base_pos = Point::new(base_x, accent.height() + gap);
        (gap, accent_pos, base_pos)
    } else {
        let gap = -accent.ascent();
        let accent_pos = Point::new(accent_x, base.height() + gap);
        let base_pos = Point::with_x(base_x);
        (gap, accent_pos, base_pos)
    };

    // The frame holds both: with TeX's placement the accent can reach below the base's
    // top (a low base) or the base above the accent's bottom.
    let height = if tex.is_some() {
        (base_pos.y + base.height()).max(accent_pos.y + accent.height())
    } else {
        accent.height() + gap + base.height()
    };
    let size = Size::new(width, height);
    let baseline = base_pos.y + base.ascent();

    let base_text_like = !item.exact_frame_width && base.is_text_like();
    // the italic correction the TeX box's width holds over the base's own (a script after
    // the accented letter goes on the character, tex.web §738)
    let base_italics_correction =
        base.italics_correction() + tex.map_or(Abs::zero(), |(.., lacking)| lacking);
    let base_ascent = base.base_ascent();
    let base_descent = base.base_descent();

    let mut frame = Frame::soft(size);
    frame.set_baseline(baseline);
    frame.push_frame(base_pos, base.into_frame());
    frame.push_frame(accent_pos, accent);

    ctx.push(
        FrameFragment::new(props, styles, frame)
            .with_base_ascent(base_ascent)
            .with_base_descent(base_descent)
            .with_italics_correction(base_italics_correction)
            .with_text_like(base_text_like)
            .with_accent_attach(base_attach),
    );
    Ok(())
}
