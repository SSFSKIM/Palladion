//! Typst's layout engine.

mod document;
mod flow;
mod grid;
mod image;
mod inline;
mod introspect;
mod lists;
mod math;
mod modifiers;
mod pad;
mod pages;
mod repeat;
mod rules;
mod shapes;
mod stack;
mod transforms;

pub use self::document::{Page, PagedDocument};
pub use self::flow::{layout_fragment, layout_frame};
pub use self::introspect::PagedIntrospector;
pub use self::pages::{layout_document, layout_document_for_bundle};
pub use self::rules::register;

/// Palladion: the label of the group that holds a math glyph assembly's parts. The space
/// keeps it out of a label literal (`<…>`), so markup cannot give another group this label.
pub const ASSEMBLY_LABEL: &str = "palladion assembly";

/// Palladion: a glyph's box as TeX sets it, its TFM height and depth in the glyph's em,
/// for a glyph drawn as a Computer Modern character; None for any other glyph.
pub type TexGlyphBox = fn(&typst_library::text::Font, u16) -> Option<(f64, f64)>;

/// Palladion: the source of TeX's glyph boxes, which the library that draws Computer
/// Modern sets before it lays out. Unset, every glyph's box is its ink.
pub static TEX_GLYPH_BOX: std::sync::OnceLock<TexGlyphBox> = std::sync::OnceLock::new();

/// Palladion: a glyph drawn as one Computer Modern character, as TeX sets that character:
/// its TFM width, italic correction, height and depth, where its reference point sits in
/// the glyph, its skew (its kern with its font's skew character, by which TeX moves an
/// accent over it, tex.web §741), and its font's x-height (σ5, where the library holds the
/// font's parameters), all in the glyph's em, y up.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct TexChar {
    pub width: f64,
    pub italic: f64,
    pub height: f64,
    pub depth: f64,
    pub dx: f64,
    pub dy: f64,
    pub skew: f64,
    pub x_height: Option<f64>,
}

/// Palladion: the character a glyph is drawn as, None for a glyph drawn otherwise (the
/// face's own outline, or several characters).
pub type TexGlyphChar = fn(&typst_library::text::Font, u16) -> Option<TexChar>;

/// Palladion: the source of `TexChar`s, set with `TEX_GLYPH_BOX` by the library that draws
/// Computer Modern. Unset, rules 9 to 12 read the faces' metrics and ink.
pub static TEX_GLYPH_CHAR: std::sync::OnceLock<TexGlyphChar> = std::sync::OnceLock::new();
