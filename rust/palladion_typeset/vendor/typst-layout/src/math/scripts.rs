// Can be re-enabled once `Option::map_or_default` is stable in our MSRV.
#![allow(unstable_name_collisions)]

// Is unused in compiler versions where `Option::map_or_default` is stable.
#[allow(unused_imports)]
use typst_utils::OptionExt;

use typst_library::diag::SourceResult;
use typst_library::foundations::StyleChain;
use typst_library::layout::{Abs, Axis, Corner, Em, Frame, FrameItem, Point, Size};
use typst_library::math::{EquationElem, MathSize};
use typst_library::math::ir::{MathProperties, PRIME_CHAR, PrimesItem, ScriptsItem};
use typst_library::text::FontInstance;

use super::MathContext;
use super::fragment::{FrameFragment, GlyphFragment, MathFragment};

macro_rules! measure {
    ($e: ident, $attr: ident) => {
        $e.as_ref().map(|e| e.$attr()).unwrap_or_default()
    };
}

/// Lays out a [`ScriptsItem`].
#[typst_macros::time(name = "math scripts layout", span = props.span)]
pub fn layout_scripts(
    item: &ScriptsItem,
    ctx: &mut MathContext,
    styles: StyleChain,
    props: &MathProperties,
) -> SourceResult<()> {
    macro_rules! layout {
        ($content:ident) => {
            item.$content
                .as_ref()
                .map(|script| ctx.layout_into_fragment(&script, styles))
                .transpose()?
        };
    }

    // Layout the top and bottom attachments early so we can measure their
    // widths, in order to calculate what the stretch size is relative to.
    let t = layout!(top);
    let b = layout!(bottom);
    let relative_to_width = measure!(t, width).max(measure!(b, width));
    item.base.set_stretch_relative_to(relative_to_width, Axis::X);

    let base = ctx.layout_into_fragment(&item.base, styles)?;

    let fragments = [
        layout!(top_left),
        t,
        layout!(top_right),
        layout!(bottom_left),
        b,
        layout!(bottom_right),
    ];

    layout_attachments(ctx, props, item.base.styles().unwrap_or(styles), base, fragments)
}

/// Lays out a [`PrimesItem`].
#[typst_macros::time(name = "math primes layout", span = props.span)]
pub fn layout_primes(
    item: &PrimesItem,
    ctx: &mut MathContext,
    styles: StyleChain,
    props: &MathProperties,
) -> SourceResult<()> {
    let Some(prime) =
        GlyphFragment::synthetic(ctx.engine, styles, PRIME_CHAR, props.span)
    else {
        return Ok(());
    };
    let prime = MathFragment::from(prime).into_frame();
    let width = prime.width() * (item.count + 1) as f64 / 2.0;
    let mut frame = Frame::soft(Size::new(width, prime.height()));
    frame.set_baseline(prime.ascent());

    for i in 0..item.count {
        frame.push_frame(
            Point::new(prime.width() * (i as f64 / 2.0), Abs::zero()),
            prime.clone(),
        )
    }

    ctx.push(FrameFragment::new(props, styles, frame).with_text_like(true));
    Ok(())
}

/// Lay out the attachments.
fn layout_attachments(
    ctx: &mut MathContext,
    props: &MathProperties,
    styles: StyleChain,
    base: MathFragment,
    [tl, t, tr, bl, b, br]: [Option<MathFragment>; 6],
) -> SourceResult<()> {
    let (font, size) = base.font(ctx, styles);
    let cramped = styles.get(EquationElem::cramped);
    let math_size = styles.get(EquationElem::size);

    // Calculate the distance from the base's baseline to the superscripts' and
    // subscripts' baseline.
    let (tx_shift, bx_shift) = if [&tl, &tr, &bl, &br].iter().all(|e| e.is_none()) {
        (Abs::zero(), Abs::zero())
    } else {
        compute_script_shifts(&font, size, math_size, cramped, &base, [&tl, &tr, &bl, &br])
    };

    // Calculate the distance from the base's baseline to the top attachment's
    // and bottom attachment's baseline.
    let (t_shift, b_shift) =
        compute_limit_shifts(&font, size, math_size, &base, [t.as_ref(), b.as_ref()]);

    // Calculate the final frame height.
    let ascent = base
        .ascent()
        .max(tx_shift + measure!(tr, ascent))
        .max(tx_shift + measure!(tl, ascent))
        .max(t_shift + measure!(t, ascent));
    let descent = base
        .descent()
        .max(bx_shift + measure!(br, descent))
        .max(bx_shift + measure!(bl, descent))
        .max(b_shift + measure!(b, descent));
    let height = ascent + descent;

    // Calculate the vertical position of each element in the final frame.
    let base_y = ascent - base.ascent();
    let tx_y = |tx: &MathFragment| ascent - tx_shift - tx.ascent();
    let bx_y = |bx: &MathFragment| ascent + bx_shift - bx.ascent();
    let t_y = |t: &MathFragment| ascent - t_shift - t.ascent();
    let b_y = |b: &MathFragment| ascent + b_shift - b.ascent();

    // Calculate the distance each limit extends to the left and right of the
    // base's width.
    let ((t_pre_width, t_post_width), (b_pre_width, b_post_width)) =
        compute_limit_widths(&base, [t.as_ref(), b.as_ref()]);

    // `space_after_script` is extra spacing that is at the start before each
    // pre-script, and at the end after each post-script (see the MathConstants
    // table in the OpenType MATH spec).
    // Palladion: TeX appends \scriptspace to every script box (tex.web §756), plain.tex's
    // 0.5 pt: a fixed length, so a twentieth of the em of the equation's text size in
    // every style, where the MATH table's SpaceAfterScript scales with the nucleus.
    let text_scale = [
        1.0,
        font.math().script_percent_scale_down as f64 / 100.0,
        font.math().script_script_percent_scale_down as f64 / 100.0,
    ][cmsy_level(math_size)];
    let space_after_script = Em::new(0.05).at(size / text_scale);

    // Calculate the distance each pre-script extends to the left of the base's
    // width.
    let (tl_pre_width, bl_pre_width) = compute_pre_script_widths(
        &base,
        [tl.as_ref(), bl.as_ref()],
        (tx_shift, bx_shift),
        space_after_script,
    );

    // Calculate the distance each post-script extends to the right of the
    // base's width. Also calculate each post-script's kerning (we need this for
    // its position later).
    let ((tr_post_width, tr_kern), (br_post_width, br_kern)) = compute_post_script_widths(
        &base,
        [tr.as_ref(), br.as_ref()],
        space_after_script,
    );

    // Calculate the final frame width.
    let pre_width = t_pre_width.max(b_pre_width).max(tl_pre_width).max(bl_pre_width);
    let base_width = base.width();
    // Palladion: the box ends where its last part does (tex.web §755–756): with a subscript
    // the nucleus counts w, not w + δ (δ joins it only without one), so a subscript
    // narrower than δ leaves the box short of the character's full advance.
    let nucleus_end = if br.is_some() { -base.italics_correction() } else { Abs::zero() };
    let post_width = [(&t, t_post_width), (&b, b_post_width), (&tr, tr_post_width), (&br, br_post_width)]
        .into_iter()
        .filter(|(part, _)| part.is_some())
        .fold(nucleus_end, |end, (_, w)| end.max(w));
    let width = pre_width + base_width + post_width;

    // Calculate the horizontal position of each element in the final frame.
    let base_x = pre_width;
    let tl_x = pre_width - tl_pre_width + space_after_script;
    let bl_x = pre_width - bl_pre_width + space_after_script;
    let tr_x = pre_width + base_width + tr_kern;
    let br_x = pre_width + base_width + br_kern;
    let t_x = pre_width - t_pre_width;
    let b_x = pre_width - b_pre_width;

    // Create the final frame.
    let mut frame = Frame::soft(Size::new(width, height));
    frame.set_baseline(ascent);
    frame.push_frame(Point::new(base_x, base_y), base.into_frame());

    macro_rules! layout {
        ($e: ident, $x: ident, $y: ident) => {
            if let Some($e) = $e {
                frame.push_frame(Point::new($x, $y(&$e)), $e.into_frame());
            }
        };
    }

    layout!(tl, tl_x, tx_y); // pre-superscript
    layout!(bl, bl_x, bx_y); // pre-subscript
    layout!(tr, tr_x, tx_y); // post-superscript
    layout!(br, br_x, bx_y); // post-subscript
    layout!(t, t_x, t_y); // upper-limit
    layout!(b, b_x, b_y); // lower-limit

    // Done!
    ctx.push(FrameFragment::new(props, styles, frame));
    Ok(())
}

/// Calculate the distance each post-script extends to the right of the base's
/// width, as well as its kerning value. Returns 2 tuples of two lengths, each first containing the distance the
/// post-script extends left of the base's width and second containing the
/// post-script's kerning value. The first tuple is for the post-superscript,
/// and the second is for the post-subscript.
fn compute_post_script_widths(
    base: &MathFragment,
    [tr, br]: [Option<&MathFragment>; 2],
    space_after_post_script: Abs,
) -> ((Abs, Abs), (Abs, Abs)) {
    // Palladion: TeX's rules 17 and 18 (The TeXbook, Appendix G; tex.web §752, §749,
    // §756). A character nucleus is w wide and carries its italic correction δ; δ joins
    // the nucleus only when there is no subscript, and an operator's box loses it when a
    // subscript is present and its scripts are not limits. The subscript then starts at
    // w and the superscript δ further right, at w + δ. Typst's glyph advance is w + δ
    // whatever follows, so the superscript stays at the base's width and the subscript
    // moves back by δ. TeX has no counterpart to the MATH table's cut-in kerns
    // (MathKernInfo), so they are not applied: `math_kern` is left for pre-scripts.
    let tr_values = tr.map_or_default(|tr| {
        (space_after_post_script + tr.width(), Abs::zero())
    });

    let br_values = br.map_or_default(|br| {
        let kern = -base.italics_correction();
        (space_after_post_script + br.width() + kern, kern)
    });

    (tr_values, br_values)
}

/// Calculate the distance each pre-script extends to the left of the base's
/// width. Requires the distance from the base's baseline to each pre-script's
/// baseline to obtain the correct kerning value.
/// Returns two lengths, the first being the distance the pre-superscript
/// extends left of the base's width and the second being the distance the
/// pre-subscript extends left of the base's width.
fn compute_pre_script_widths(
    base: &MathFragment,
    [tl, bl]: [Option<&MathFragment>; 2],
    (tl_shift, bl_shift): (Abs, Abs),
    space_before_pre_script: Abs,
) -> (Abs, Abs) {
    let tl_pre_width = tl.map_or_default(|tl| {
        let kern = math_kern(base, tl, tl_shift, Corner::TopLeft);
        space_before_pre_script + tl.width() + kern
    });

    let bl_pre_width = bl.map_or_default(|bl| {
        let kern = math_kern(base, bl, bl_shift, Corner::BottomLeft);
        space_before_pre_script + bl.width() + kern
    });

    (tl_pre_width, bl_pre_width)
}

/// Calculate the distance each limit extends beyond the base's width, in each
/// direction. Can be a negative value if the limit does not extend beyond the
/// base's width, indicating how far into the base's width the limit extends.
/// Returns 2 tuples of two lengths, each first containing the distance the
/// limit extends leftward beyond the base's width and second containing the
/// distance the limit extends rightward beyond the base's width. The first
/// tuple is for the upper-limit, and the second is for the lower-limit.
fn compute_limit_widths(
    base: &MathFragment,
    [t, b]: [Option<&MathFragment>; 2],
) -> ((Abs, Abs), (Abs, Abs)) {
    // The upper- (lower-) limit is shifted to the right (left) of the base's
    // center by half the base's italic correction.
    let delta = base.italics_correction() / 2.0;

    let t_widths = t.map_or_default(|t| {
        let half = (t.width() - base.width()) / 2.0;
        (half - delta, half + delta)
    });

    let b_widths = b.map_or_default(|b| {
        let half = (b.width() - base.width()) / 2.0;
        (half + delta, half - delta)
    });

    (t_widths, b_widths)
}

/// Calculate the distance from the base's baseline to each limit's baseline.
/// Returns two lengths, the first being the distance to the upper-limit's
/// baseline and the second being the distance to the lower-limit's baseline.
fn compute_limit_shifts(
    _font: &FontInstance,
    font_size: Abs,
    math_size: MathSize,
    base: &MathFragment,
    [t, b]: [Option<&MathFragment>; 2],
) -> (Abs, Abs) {
    // Palladion: TeX's rule 13a (tex.web §750) on TeX's boxes (`tex_box`): an upper limit
    // rises to max(ξ1 + d(limit), ξ3) above the operator's height, a lower limit drops to
    // max(ξ2 + h(limit), ξ4) below its depth, ξ1..ξ4 being big_op_spacing1..4 of the
    // style's extension font. The MATH table's UpperLimitGapMin and LowerLimitGapMin are
    // cmex10's ξ1 and ξ2 rounded to its units, and the boxes were the ink: \sum_{n=1}
    // set its lower limit 0.086 em above LaTeX's.
    if t.is_none() && b.is_none() {
        return (Abs::zero(), Abs::zero());
    }
    let tex = &CMSY[cmsy_level(math_size)];
    let (base_height, base_depth) = tex_box(base);
    let t_shift = t.map_or_default(|t| {
        let upper_gap_min = Em::new(tex.big_op_spacing[0]).at(font_size);
        let upper_rise_min = Em::new(tex.big_op_spacing[2]).at(font_size);
        base_height + upper_rise_min.max(upper_gap_min + tex_box(t).1)
    });

    let b_shift = b.map_or_default(|b| {
        let lower_gap_min = Em::new(tex.big_op_spacing[1]).at(font_size);
        let lower_drop_min = Em::new(tex.big_op_spacing[3]).at(font_size);
        base_depth + lower_drop_min.max(lower_gap_min + tex_box(b).0)
    });

    (t_shift, b_shift)
}

/// Palladion: the font dimensions TeX's rule 18 reads from a symbol font, in that
/// font's em (`tftopl`: SUP1 SUP2 SUP3 SUB1 SUB2 SUPDROP SUBDROP XHEIGHT), and the
/// default rule thickness θ and big_op_spacing1..4 (ξ9..ξ12) of the extension font of
/// the same size (DEFAULTRULETHICKNESS, BIGOPSPACING1..4). Rules 9 to 12 read the
/// x-height and θ too (`line.rs`, `radical.rs`, `accent.rs`).
pub(super) struct TexScriptParams {
    sup1: f64,
    sup2: f64,
    sup3: f64,
    sub1: f64,
    sub2: f64,
    sup_drop: f64,
    sub_drop: f64,
    pub(super) x_height: f64,
    pub(super) theta: f64,
    big_op_spacing: [f64; 4],
}

/// Palladion: classic LaTeX's symbol fonts at 10 pt, by style: cmsy10 (display and
/// text), cmsy7 (script), cmsy5 (scriptscript). OpenType's MATH table has one value per
/// constant, scaled with the font; TeX's differ per size, and sub2 has no slot at all.
/// θ is cmex10's in display and text and cmex7's in both script styles: amsmath sets
/// cmex7 at every size under 8 pt (cmex7 at 5 pt in scriptscript), so 4θ is 0.136 em of
/// a script's 7 pt where the MATH table's SubSuperscriptGapMin scaled to 0.112.
pub(super) const CMSY: [TexScriptParams; 3] = [
    TexScriptParams {
        sup1: 0.412892,
        sup2: 0.362892,
        sup3: 0.288889,
        sub1: 0.15,
        sub2: 0.247217,
        sup_drop: 0.386108,
        sub_drop: 0.05,
        x_height: 0.430555,
        theta: 0.039999,
        big_op_spacing: [0.111112, 0.166667, 0.2, 0.6],
    },
    TexScriptParams {
        sup1: 0.502543,
        sup2: 0.431115,
        sup3: 0.285714,
        sub1: 0.142858,
        sub2: 0.285714,
        sup_drop: 0.353171,
        sub_drop: 0.071428,
        x_height: 0.430555,
        theta: 0.048571,
        big_op_spacing: [0.11111, 0.166667, 0.199999, 0.61111],
    },
    TexScriptParams {
        sup1: 0.503555,
        sup2: 0.403555,
        sup3: 0.294446,
        sub1: 0.2,
        sub2: 0.4,
        sup_drop: 0.494446,
        sub_drop: 0.1,
        x_height: 0.430554,
        theta: 0.048571,
        big_op_spacing: [0.11111, 0.166667, 0.199999, 0.61111],
    },
];

/// Palladion: the index into `CMSY` of a style's symbol font.
pub(super) fn cmsy_level(size: MathSize) -> usize {
    match size {
        MathSize::Display | MathSize::Text => 0,
        MathSize::Script => 1,
        MathSize::ScriptScript => 2,
    }
}

/// Calculate the distance from the base's baseline to each script's baseline.
/// Returns two lengths, the first being the distance to the superscripts'
/// baseline and the second being the distance to the subscripts' baseline.
fn compute_script_shifts(
    font: &FontInstance,
    font_size: Abs,
    math_size: MathSize,
    cramped: bool,
    base: &MathFragment,
    [tl, tr, bl, br]: [&Option<MathFragment>; 4],
) -> (Abs, Abs) {
    // Palladion: TeX's rule 18 takes sup1/sup2/sup3, sub1 and sub2 from the symbol font
    // of the nucleus's style, at that style's size (`font_size`), and sup_drop/sub_drop
    // (18a) from the font of the scripts' style, at the scripts' size: one level smaller,
    // scaled by the font's ScriptPercentScaleDown and ScriptScriptPercentScaleDown.
    let level = cmsy_level(math_size);
    let tex = &CMSY[level];
    let scale = [
        1.0,
        font.math().script_percent_scale_down as f64 / 100.0,
        font.math().script_script_percent_scale_down as f64 / 100.0,
    ];
    let script_level = (level + 1).min(2);
    let script = &CMSY[script_level];
    let to_script = scale[script_level] / scale[level];
    let sup_shift_up = Em::new(if cramped {
        tex.sup3
    } else if math_size == MathSize::Display {
        tex.sup1
    } else {
        tex.sup2
    })
    .at(font_size);

    // Palladion: the bounds of rules 18b, 18c and 18e are TeX's, from the style's fonts
    // (σ5 its symbol font's x-height, θ its extension font's rule thickness), where the
    // MATH table holds cmsy10's rounded to its units and scaled with the style.
    let sup_bottom_min = Em::new(tex.x_height / 4.0).at(font_size);
    let sup_bottom_max_with_sub = Em::new(tex.x_height * 4.0 / 5.0).at(font_size);
    let sup_drop_max = Em::new(script.sup_drop * to_script).at(font_size);
    let gap_min = Em::new(4.0 * tex.theta).at(font_size);
    let sub_shift_down = Em::new(tex.sub1).at(font_size);
    let sub_top_max = Em::new(tex.x_height * 4.0 / 5.0).at(font_size);
    let sub_drop_min = Em::new(script.sub_drop * to_script).at(font_size);

    let mut shift_up = Abs::zero();
    let mut shift_down = Abs::zero();
    // Palladion: rule 18a's test is TeX's: whether the nucleus is one character. An
    // operator name or a text is a box in TeX, so its scripts sit by its height less
    // sup_drop and its depth plus sub_drop (\log_2 drops its 2 below the g), where Typst
    // counted every text-like frame as a character.
    let is_text_like = match base {
        MathFragment::Frame(frame) => frame.is_tex_char(),
        _ => base.is_text_like(),
    };
    // a character nucleus's box is not read (18a sets u = v = 0); an accented character
    // is one, its scripts going to the character as TeX's do (tex.web §738)
    let (base_height, base_depth) =
        if is_text_like { (Abs::zero(), Abs::zero()) } else { tex_box(base) };
    // Palladion: TeX's rule for a subscript beside a superscript (below).
    let with_sup = (tl.is_some() && bl.is_some()) || (tr.is_some() && br.is_some());

    // Palladion: rule 18 reads the boxes of the nucleus and the scripts, which TeX sizes by
    // their characters' TFM heights and depths, not by their ink (`tex_box`).
    // Each script is measured once: (height, depth), None when absent.
    let [tl, tr, bl, br] = [tl, tr, bl, br].map(|f| f.as_ref().map(tex_box));
    let depth = |f: Option<(Abs, Abs)>| f.map_or(Abs::zero(), |b| b.1);
    let height = |f: Option<(Abs, Abs)>| f.map_or(Abs::zero(), |b| b.0);

    if tl.is_some() || tr.is_some() {
        let ascent = base_height;
        shift_up = shift_up
            .max(sup_shift_up)
            .max(if is_text_like { Abs::zero() } else { ascent - sup_drop_max })
            .max(sup_bottom_min + depth(tl))
            .max(sup_bottom_min + depth(tr));
    }

    if with_sup {
        // Palladion: TeX, The TeXbook Appendix G rule 18d. With a superscript, the
        // subscript sits at max(v, sub2), where v is the drop below a non-character
        // nucleus (rule 18a); the bounds sub1 and h(subscript) - 4/5 x-height are rule
        // 18b's, for a subscript alone. sub2 is \fontdimen17 of the style's symbol font.
        let descent = base_depth;
        shift_down = (if is_text_like { Abs::zero() } else { descent + sub_drop_min })
            .max(Em::new(tex.sub2).at(font_size));
    } else if bl.is_some() || br.is_some() {
        let descent = base_depth;
        shift_down = shift_down
            .max(sub_shift_down)
            .max(if is_text_like { Abs::zero() } else { descent + sub_drop_min })
            .max(height(bl) - sub_top_max)
            .max(height(br) - sub_top_max);
    }

    for (sup, sub) in [(tl, bl), (tr, br)] {
        if let (Some(_), Some(_)) = (sup, sub) {
            // Palladion: TeX's rule 18e, on the scripts' TeX boxes. If the gap
            // (u - d(sup)) - (h(sub) - v) is under 4θ, the subscript alone moves down to
            // close it; then, if the superscript's bottom is below 4/5 of the style's
            // x-height, both move up by the difference.
            let sup_bottom = shift_up - depth(sup);
            if sup_bottom - (height(sub) - shift_down) < gap_min {
                shift_down = gap_min - sup_bottom + height(sub);
                let psi = sup_bottom_max_with_sub - sup_bottom;
                if psi > Abs::zero() {
                    shift_up += psi;
                    shift_down -= psi;
                }
            }
        }
    }

    (shift_up, shift_down)
}

/// Palladion: a fragment's box as TeX sizes it, (height, depth): each glyph drawn as a
/// Computer Modern character counts its TFM height and depth (`crate::TEX_GLYPH_BOX`),
/// where Typst sizes a fragment by its glyphs' ink, and rules and other shapes count
/// their extent, as TeX's rules do. A frame that draws nothing (a strut, a phantom's
/// hidden content) counts its own size, as TeX's empty boxes do; the line metrics of a
/// text run do not, TeX's box of a text being its characters'. Without TeX's boxes, or
/// for a fragment that draws nothing, its own size.
pub(super) fn tex_box(frag: &MathFragment) -> (Abs, Abs) {
    let (ascent, descent) = (frag.ascent(), frag.descent());
    let Some(glyph_box) = crate::TEX_GLYPH_BOX.get() else { return (ascent, descent) };
    let frame = frag.clone().into_frame();
    let mut ext = Extents::default();
    extents(&frame, Abs::zero(), 1.0, *glyph_box, &mut ext);
    let Some(tex) = ext.tex else { return (ascent, descent) };
    let baseline = frame.baseline();
    // TeX packs a list from a height and depth of zero (hpack, tex.web §649), so a box
    // reaches the baseline whatever its characters do (cmsy10's \rightarrow is 0.133 em
    // deep below zero)
    ((baseline - tex.0).max(Abs::zero()), (tex.1 - baseline).max(Abs::zero()))
}

/// Palladion: the vertical extent of TeX's boxes in a frame's coordinates (y down), as
/// (top, bottom), None while nothing counts.
#[derive(Default)]
struct Extents {
    tex: Option<(Abs, Abs)>,
}

impl Extents {
    fn add(&mut self, (t, b): (Abs, Abs)) {
        let (t, b) = (t.min(b), t.max(b));
        self.tex = Some(self.tex.map_or((t, b), |(t0, b0)| (t0.min(t), b0.max(b))));
    }
}

/// Palladion: the extents of `frame`'s content, its y mapped to `dy + sy * y`.
fn extents(frame: &Frame, dy: Abs, sy: f64, glyph_box: crate::TexGlyphBox, out: &mut Extents) {
    for (pos, item) in frame.items() {
        match item {
            FrameItem::Group(group) => {
                let t = group.transform;
                let (gy, gs) = (dy + (pos.y + t.ty) * sy, sy * t.sy.get());
                let draws = group.frame.items().any(|(_, i)| {
                    matches!(i, FrameItem::Group(_) | FrameItem::Text(_) | FrameItem::Shape(..) | FrameItem::Image(..))
                });
                if draws {
                    extents(&group.frame, gy, gs, glyph_box, out);
                } else if group.frame.height() > Abs::zero() {
                    // an empty box: TeX's box of a strut or a phantom
                    out.add((gy, gy + group.frame.height() * gs));
                }
            }
            FrameItem::Text(text) => {
                let ttf = text.font.ttf();
                // the pen rises by each glyph's vertical advance (an assembly's stacked parts)
                let mut pen = Abs::zero();
                for g in &text.glyphs {
                    let base = pos.y - g.y_offset.at(text.size) - pen;
                    pen += g.y_advance.at(text.size);
                    let at = |up: Abs| dy + (base - up) * sy;
                    // TeX's box where the glyph is a Computer Modern character, else its ink
                    let span = match glyph_box(&text.font, g.id) {
                        Some((h, d)) => (at(Em::new(h).at(text.size)), at(-Em::new(d).at(text.size))),
                        None => {
                            let Some(bbox) = ttf.glyph_bounding_box(ttf_parser::GlyphId(g.id)) else { continue };
                            (at(text.font.to_em(bbox.y_max).at(text.size)), at(text.font.to_em(bbox.y_min).at(text.size)))
                        }
                    };
                    out.add(span);
                }
            }
            FrameItem::Shape(shape, _) => {
                let r = shape.bbox(true);
                let span = (dy + (pos.y + r.min.y) * sy, dy + (pos.y + r.max.y) * sy);
                out.add(span);
            }
            _ => {}
        }
    }
}

/// Calculate the kerning value for a script with respect to the base. A
/// positive value means shifting the script further away from the base, whereas
/// a negative value means shifting the script closer to the base. Requires the
/// distance from the base's baseline to the script's baseline, as well as the
/// script's corner (tl, tr, bl, br).
fn math_kern(base: &MathFragment, script: &MathFragment, shift: Abs, pos: Corner) -> Abs {
    // This process is described under the MathKernInfo table in the OpenType
    // MATH spec.

    let (corr_height_top, corr_height_bot) = match pos {
        // Calculate two correction heights for superscripts:
        // - The distance from the superscript's baseline to the top of the
        //   base's bounding box.
        // - The distance from the base's baseline to the bottom of the
        //   superscript's bounding box.
        Corner::TopLeft | Corner::TopRight => {
            (base.ascent() - shift, shift - script.descent())
        }
        // Calculate two correction heights for subscripts:
        // - The distance from the base's baseline to the top of the
        //   subscript's bounding box.
        // - The distance from the subscript's baseline to the bottom of the
        //   base's bounding box.
        Corner::BottomLeft | Corner::BottomRight => {
            (script.ascent() - shift, shift - base.descent())
        }
    };

    // Calculate the sum of kerning values for each correction height.
    let summed_kern = |height| {
        let base_kern = base.kern_at_height(pos, height);
        let attach_kern = script.kern_at_height(pos.inv(), height);
        base_kern + attach_kern
    };

    // Take the smaller kerning amount (and so the larger value). Note that
    // there is a bug in the spec (as of 2024-08-15): it says to take the
    // minimum of the two sums, but as the kerning value is usually negative it
    // really means the smaller kern. The current wording of the spec could
    // result in glyphs colliding.
    summed_kern(corr_height_top).max(summed_kern(corr_height_bot))
}
