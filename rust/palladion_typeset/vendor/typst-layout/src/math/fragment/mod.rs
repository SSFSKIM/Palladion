mod glyph;

pub(crate) use self::glyph::GlyphFragment;

use std::fmt::Debug;

use ttf_parser::GlyphId;
use typst_library::foundations::StyleChain;
use typst_library::introspection::Tag;
use typst_library::layout::{Abs, Corner, Em, Frame, FrameItem, Point, Size};
use typst_library::math::MathSize;
use typst_library::math::ir::MathProperties;
use typst_library::text::{FontInstance, TextElem, TextItem};
use typst_library::visualize::{FixedStroke, Paint};
use unicode_math_class::MathClass;

use self::glyph::kern_at_height;
use super::MathContext;
use crate::modifiers::{FrameModifiers, FrameModify};

/// Palladion: a glyph's Computer Modern character as TeX sets it (`crate::TexChar`), in
/// absolute lengths: its TFM width, italic correction, height and depth, its reference
/// point in the fragment's frame (`x` from the left, `y` down from the top) and its font's
/// x-height.
#[derive(Debug, Clone, Copy)]
pub struct TexCharAt {
    pub width: Abs,
    pub italic: Abs,
    pub height: Abs,
    pub depth: Abs,
    pub x: Abs,
    pub y: Abs,
    pub x_height: Option<Abs>,
}

#[derive(Debug, Clone)]
pub enum MathFragment {
    Glyph(GlyphFragment),
    Frame(FrameFragment),
    Space(Abs),
    Tag(Tag),
}

impl MathFragment {
    pub fn size(&self) -> Size {
        match self {
            Self::Glyph(glyph) => glyph.size,
            Self::Frame(fragment) => fragment.frame.size(),
            Self::Space(amount) => Size::with_x(*amount),
            _ => Size::zero(),
        }
    }

    pub fn width(&self) -> Abs {
        match self {
            Self::Glyph(glyph) => glyph.size.x,
            Self::Frame(fragment) => fragment.frame.width(),
            Self::Space(amount) => *amount,
            _ => Abs::zero(),
        }
    }

    pub fn height(&self) -> Abs {
        match self {
            Self::Glyph(glyph) => glyph.size.y,
            Self::Frame(fragment) => fragment.frame.height(),
            _ => Abs::zero(),
        }
    }

    pub fn ascent(&self) -> Abs {
        match self {
            Self::Glyph(glyph) => glyph.ascent(),
            Self::Frame(fragment) => fragment.frame.ascent(),
            _ => Abs::zero(),
        }
    }

    pub fn descent(&self) -> Abs {
        match self {
            Self::Glyph(glyph) => glyph.descent(),
            Self::Frame(fragment) => fragment.frame.descent(),
            _ => Abs::zero(),
        }
    }

    pub fn stroke(&self) -> Option<FixedStroke> {
        match self {
            Self::Glyph(glyph) => glyph.item.stroke.clone(),
            _ => None,
        }
    }

    pub fn base_ascent(&self) -> Abs {
        match self {
            Self::Frame(fragment) => fragment.base_ascent,
            _ => self.ascent(),
        }
    }

    pub fn base_descent(&self) -> Abs {
        match self {
            Self::Frame(fragment) => fragment.base_descent,
            _ => self.descent(),
        }
    }

    pub fn class(&self) -> MathClass {
        match self {
            Self::Glyph(glyph) => glyph.class,
            Self::Frame(fragment) => fragment.class,
            Self::Space(_) => MathClass::Space,
            Self::Tag(_) => MathClass::Special,
        }
    }

    pub fn math_size(&self) -> Option<MathSize> {
        match self {
            Self::Glyph(glyph) => Some(glyph.math_size),
            Self::Frame(fragment) => Some(fragment.math_size),
            _ => None,
        }
    }

    #[inline]
    pub fn font(&self, ctx: &MathContext, styles: StyleChain) -> (FontInstance, Abs) {
        (
            match self {
                Self::Glyph(glyph) => glyph.item.font.clone(),
                _ => ctx.font().clone(),
            },
            self.font_size().unwrap_or_else(|| styles.resolve(TextElem::size)),
        )
    }

    fn font_size(&self) -> Option<Abs> {
        match self {
            Self::Glyph(glyph) => Some(glyph.item.size),
            Self::Frame(fragment) => Some(fragment.font_size),
            _ => None,
        }
    }

    /// Palladion: the Computer Modern character a glyph fragment is drawn as, None for any
    /// other fragment (`GlyphFragment::tex_char`).
    pub fn tex_char(&self) -> Option<TexCharAt> {
        match self {
            Self::Glyph(glyph) => glyph.tex_char(),
            _ => None,
        }
    }

    /// Palladion: what rule 12 reads of an accent's base beyond its box (tex.web §738,
    /// §741), when TeX sets the base as one character (a glyph, or a styled letter,
    /// `is_tex_char`): the character's skew, its kern with the skew character of its
    /// font; and the italic correction TeX's box of the character holds and the
    /// fragment's width lacks (a styled letter's face has no MATH table to add it). Zero
    /// for any other fragment, as TeX skews no accent over a box.
    pub fn tex_accent_base(&self) -> (Abs, Abs) {
        /// The text items of a frame, its groups' included.
        fn frame_texts(frame: &Frame) -> Box<dyn Iterator<Item = &TextItem> + '_> {
            Box::new(frame.items().flat_map(|(_, item)| -> Box<dyn Iterator<Item = &TextItem> + '_> {
                match item {
                    FrameItem::Text(text) => Box::new(std::iter::once(text)),
                    FrameItem::Group(group) => frame_texts(&group.frame),
                    _ => Box::new(std::iter::empty()),
                }
            }))
        }
        /// The skew and the lacking italic correction of a text item's first glyph.
        fn of(text: &TextItem) -> Option<(Abs, Abs)> {
            let g = text.glyphs.first()?;
            let c = crate::TEX_GLYPH_CHAR.get()?(&text.font, g.id)?;
            // the advance is the width rounded to the face's units, with the italic
            // correction where the face's MATH table adds it
            let lacking = if c.italic > 0.0 {
                (c.width + c.italic - g.x_advance.get()).clamp(0.0, c.italic)
            } else {
                0.0
            };
            Some((Em::new(c.skew).at(text.size), Em::new(lacking).at(text.size)))
        }
        fn find(frame: &Frame) -> Option<(Abs, Abs)> {
            frame.items().find_map(|(_, item)| match item {
                FrameItem::Text(text) => of(text),
                FrameItem::Group(group) => find(&group.frame),
                _ => None,
            })
        }
        match self {
            Self::Glyph(glyph) if glyph.item.glyphs.len() == 1 => of(&glyph.item),
            // an accented letter is an accent noad's box in TeX, and a number's digits
            // are several characters
            // a glyph with space beside it (`{p\,}`) is a list of two items, a box in TeX
            Self::Frame(fragment) if fragment.is_tex_char() && !fragment.number && !fragment.is_accented() => {
                find(&fragment.frame).filter(|_| {
                    let advance: Abs = frame_texts(&fragment.frame).map(|t| t.width()).sum();
                    (fragment.frame.width() - advance).abs() < Em::new(0.01).at(fragment.font_size)
                })
            }
            _ => None,
        }
        .unwrap_or_default()
    }

    pub fn is_text_like(&self) -> bool {
        match self {
            Self::Glyph(glyph) => !glyph.extended_shape,
            MathFragment::Frame(frame) => frame.text_like,
            _ => false,
        }
    }

    pub fn italics_correction(&self) -> Abs {
        match self {
            Self::Glyph(glyph) => glyph.italics_correction,
            Self::Frame(fragment) => fragment.italics_correction,
            _ => Abs::zero(),
        }
    }

    pub fn accent_attach(&self) -> (Abs, Abs) {
        match self {
            Self::Glyph(glyph) => glyph.accent_attach,
            Self::Frame(fragment) => fragment.accent_attach,
            _ => (self.width() / 2.0, self.width() / 2.0),
        }
    }

    pub fn into_frame(self) -> Frame {
        match self {
            Self::Glyph(glyph) => glyph.into_frame(),
            Self::Frame(fragment) => fragment.frame,
            Self::Tag(tag) => {
                let mut frame = Frame::soft(Size::zero());
                frame.push(Point::zero(), FrameItem::Tag(tag));
                frame
            }
            _ => Frame::soft(self.size()),
        }
    }

    pub fn fill(&self) -> Option<Paint> {
        match self {
            Self::Glyph(glyph) => Some(glyph.item.fill.clone()),
            _ => None,
        }
    }

    /// If no kern table is provided for a corner, a kerning amount of zero is
    /// assumed.
    pub fn kern_at_height(&self, corner: Corner, height: Abs) -> Abs {
        match self {
            Self::Glyph(glyph) => {
                // For glyph assemblies we pick either the start or end glyph
                // depending on the corner.
                let is_vertical =
                    glyph.item.glyphs.iter().all(|glyph| glyph.y_advance != Em::zero());
                let glyph_index = match (is_vertical, corner) {
                    (true, Corner::TopLeft | Corner::TopRight) => {
                        glyph.item.glyphs.len() - 1
                    }
                    (false, Corner::TopRight | Corner::BottomRight) => {
                        glyph.item.glyphs.len() - 1
                    }
                    _ => 0,
                };

                kern_at_height(
                    &glyph.item.font,
                    GlyphId(glyph.item.glyphs[glyph_index].id),
                    corner,
                    Em::from_abs(height, glyph.item.size),
                )
                .unwrap_or_default()
                .at(glyph.item.size)
            }
            _ => Abs::zero(),
        }
    }
}

impl From<GlyphFragment> for MathFragment {
    fn from(glyph: GlyphFragment) -> Self {
        Self::Glyph(glyph)
    }
}

impl From<FrameFragment> for MathFragment {
    fn from(fragment: FrameFragment) -> Self {
        Self::Frame(fragment)
    }
}

#[derive(Debug, Clone)]
pub struct FrameFragment {
    frame: Frame,
    font_size: Abs,
    class: MathClass,
    math_size: MathSize,
    base_ascent: Abs,
    base_descent: Abs,
    italics_correction: Abs,
    accent_attach: (Abs, Abs),
    text_like: bool,
    /// Palladion: a number's digits, of which TeX's scripts attach to the last alone.
    number: bool,
}

impl FrameFragment {
    pub fn new(props: &MathProperties, styles: StyleChain, frame: Frame) -> Self {
        let base_ascent = frame.ascent();
        let base_descent = frame.descent();
        let accent_attach = frame.width() / 2.0;
        let modifiers = FrameModifiers::get_in(styles);
        Self {
            frame: frame.modified(&modifiers),
            font_size: styles.resolve(TextElem::size),
            class: props.class(),
            math_size: props.size,
            base_ascent,
            base_descent,
            italics_correction: Abs::zero(),
            accent_attach: (accent_attach, accent_attach),
            text_like: false,
            number: false,
        }
    }

    pub fn with_base_ascent(self, base_ascent: Abs) -> Self {
        Self { base_ascent, ..self }
    }

    pub fn with_base_descent(self, base_descent: Abs) -> Self {
        Self { base_descent, ..self }
    }

    /// Palladion: the fragment's frame (`make_ord` reads a nucleus's glyph from it).
    pub(crate) fn frame(&self) -> &Frame {
        &self.frame
    }

    pub fn with_italics_correction(self, italics_correction: Abs) -> Self {
        Self { italics_correction, ..self }
    }

    pub fn with_accent_attach(self, accent_attach: (Abs, Abs)) -> Self {
        Self { accent_attach, ..self }
    }

    pub fn with_text_like(self, text_like: bool) -> Self {
        Self { text_like, ..self }
    }

    /// Palladion: mark the fragment as a number's digits.
    pub fn with_number(self, number: bool) -> Self {
        Self { number, ..self }
    }

    /// Palladion: whether TeX would set the fragment as one character, as rule 18a asks:
    /// a text-like frame of one glyph (a styled letter), an accented letter (TeX moves
    /// the scripts of an accented character to the character, tex.web §738), or a number,
    /// whose last digit carries the scripts in TeX. A text-like frame of several glyphs
    /// (an operator name, a text, a group) is a box, and so is one that draws a rule or
    /// other shape (an overline, an underline).
    pub fn is_tex_char(&self) -> bool {
        /// The frame's glyphs, and whether it draws a shape.
        fn content(frame: &Frame) -> (usize, bool) {
            frame.items().fold((0, false), |(n, shape), (_, item)| match item {
                FrameItem::Text(text) => (n + text.glyphs.len(), shape),
                FrameItem::Group(group) => {
                    let (m, s) = content(&group.frame);
                    (n + m, shape || s)
                }
                FrameItem::Shape(..) => (n, true),
                _ => (n, shape),
            })
        }
        if !self.text_like {
            return false;
        }
        let (glyphs, shape) = content(&self.frame);
        self.number || (!shape && (glyphs <= 1 || (self.is_accented() && glyphs <= 2)))
    }

    /// Palladion: whether the fragment is an accent over its base, which keeps the base's
    /// height and depth for its scripts (`layout_accent`).
    pub fn is_accented(&self) -> bool {
        (self.base_ascent, self.base_descent) != (self.frame.ascent(), self.frame.descent())
    }
}
