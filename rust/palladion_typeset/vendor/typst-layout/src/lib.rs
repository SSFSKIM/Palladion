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
