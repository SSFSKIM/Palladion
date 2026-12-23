//! What the comparisons of pictures share.
use std::path::{Path, PathBuf};

use resvg::{tiny_skia, usvg};

const CODES: u8 = 2;
const LOWERED_CODES: i32 = 8;

/// A file that reads no other.
pub fn read(data: &[u8], fonts: &usvg::FontdbResolver) -> Result<usvg::Tree, String> {
    let resolvers = usvg::Resolvers {
        image_href: usvg::ImageHrefResolver {
            resolve_data: usvg::ImageHrefResolver::default_data_resolver(),
            resolve_string: Box::new(|_, _, _| None),
        },
        font: fonts,
    };
    usvg::Tree::from_data(data, &usvg::Options::default(), &resolvers).map_err(|e| e.to_string())
}

/// How far a pixel of `a` lies outside of what `b` holds around it, in its furthest channel.
fn outside(a: &tiny_skia::Pixmap, b: &tiny_skia::Pixmap, x: usize, y: usize) -> i32 {
    let (w, h) = (a.width() as usize, a.height() as usize);
    let channel = |c: usize| {
        let around = (y.saturating_sub(1)..(y + 2).min(h))
            .flat_map(|v| (x.saturating_sub(1)..(x + 2).min(w)).map(move |u| 4 * (v * w + u) + c))
            .map(|i| i32::from(b.data()[i]));
        let (least, most) = around.fold((255, 0), |(l, m), v| (l.min(v), m.max(v)));
        let v = i32::from(a.data()[4 * (y * w + x) + c]);
        (least - v).max(v - most)
    };
    (0..4).map(channel).max().unwrap_or(0)
}

/// Pixels that differ, by the rule for lowered files where `lowered`.
pub fn differs(a: &tiny_skia::Pixmap, b: &tiny_skia::Pixmap, lowered: bool) -> usize {
    let far = |i: usize, p: &[u8], q: &[u8]| {
        let (x, y) = (i % a.width() as usize, i / a.width() as usize);
        p.iter().zip(q).any(|(a, b)| a.abs_diff(*b) > CODES)
            && (!lowered || outside(a, b, x, y).min(outside(b, a, x, y)) > LOWERED_CODES)
    };
    let pairs = a.data().chunks(4).zip(b.data().chunks(4)).enumerate();
    pairs.filter(|&(i, (p, q))| far(i, p, q)).count()
}

/// The files of a kind under a directory, as paths from it.
pub fn files(dir: &Path, ends: &[&str]) -> Vec<PathBuf> {
    let mut found = Vec::new();
    let mut open = vec![dir.to_path_buf()];
    while let Some(d) = open.pop() {
        let entries = std::fs::read_dir(&d).unwrap_or_else(|e| panic!("{}: {e}", d.display()));
        for path in entries.map(|e| e.unwrap().path()) {
            if path.is_dir() {
                open.push(path);
            } else if path.extension().is_some_and(|e| ends.iter().any(|w| e == *w)) {
                found.push(path.strip_prefix(dir).unwrap().to_path_buf());
            }
        }
    }
    found.sort();
    found
}

/// The import's rule for text in a family that isn't there: the first face's.
pub fn fonts(dir: &Path) -> usvg::fontdb::Database {
    let mut db = usvg::fontdb::Database::new();
    files(dir, &["ttf", "otf"]).iter().for_each(|f| db.load_font_data(std::fs::read(dir.join(f)).unwrap()));
    let first = db.faces().next().expect("a font").families[0].0.clone();
    db.set_serif_family(&first);
    db.set_sans_serif_family(&first);
    db.set_monospace_family(&first);
    db.set_cursive_family(&first);
    db.set_fantasy_family(&first);
    db
}
