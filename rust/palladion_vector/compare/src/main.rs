//! `pld-svg-compare FONTS KNOWN WRITTEN ORIGINAL [REFUSED]`: draws every SVG file under the directory ORIGINAL and the file
//! of the same path under WRITTEN with the unpatched resvg, and compares the pictures.
//!
//! A file passes when at most 20 pixels differ by more than 2 codes in any premultiplied channel. With REFUSED, the
//! list of files that have no place under WRITTEN because the lowering refuses them, it passes when at most 50 pixels
//! are more than 8 codes outside of what the other picture holds in the 3x3 pixels around them: the filters of drawing
//! programs harden an edge, and resvg blurs in 8 bits, which nobody sees and the lowered form doesn't repeat. KNOWN lists
//! files whose pixels differ more, a path and a reason on each line; the run fails on any other, on a listed file
//! that passes, and on every picture that is missing or of another size. Prints the failures, then the share that passed in each directory.
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};
use std::process::ExitCode;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::{Arc, Mutex};

use pld_svg_compare::{differs, files, fonts, read};
use resvg::{tiny_skia, usvg};

const PIXELS: usize = 20;
const LOWERED_PIXELS: usize = 50;
/// The longer side of a picture.
const SIDE: f32 = 600.0;

enum Verdict {
    Differs(usize),
    /// Neither file could be read.
    Unreadable,
    Wrong(String),
}

/// The picture, drawn `SIDE` long, and the size the file gives it.
fn draw(data: &[u8], fonts: &usvg::FontdbResolver) -> Result<(tiny_skia::Pixmap, [f32; 2]), String> {
    let tree = read(data, fonts)?;
    let (w, h) = (tree.size().width(), tree.size().height());
    let scale = SIDE / w.max(h);
    let side = |v: f32| ((v * scale).ceil() as u32).max(1);
    let mut picture = tiny_skia::Pixmap::new(side(w), side(h)).ok_or("no picture of that size")?;
    resvg::render(&tree, tiny_skia::Transform::from_scale(scale, scale), &mut picture.as_mut());
    Ok((picture, [w, h]))
}

fn compare(original: &Path, written: &Path, lowered: bool, fonts: &usvg::FontdbResolver) -> Verdict {
    let read = |p: &Path| std::fs::read(p).map_err(|e| e.to_string()).and_then(|d| draw(&d, fonts));
    match (read(original), read(written)) {
        (Ok((a, m)), Ok((b, n))) if a.data().len() == b.data().len() && (0..2).all(|i| (m[i] - n[i]).abs() <= 1e-4 * m[i]) => {
            Verdict::Differs(differs(&a, &b, lowered))
        }
        (Ok((_, m)), Ok((_, n))) => Verdict::Wrong(format!("another size: {n:?}, not {m:?}")),
        (Err(_), Err(_)) => Verdict::Unreadable,
        (Err(e), Ok(_)) => Verdict::Wrong(format!("only the original can't be drawn: {e}")),
        (Ok(_), Err(e)) => Verdict::Wrong(format!("nothing to draw: {e}")),
    }
}

fn main() -> ExitCode {
    let args: Vec<PathBuf> = std::env::args_os().skip(1).map(PathBuf::from).collect();
    let ([font_dir, known, written, original], refused) = (match &args[..] {
        [all @ .., refused] if args.len() == 5 => (all, Some(refused)),
        all => (all, None),
    }) else {
        eprintln!("usage: pld-svg-compare FONTS KNOWN WRITTEN ORIGINAL [REFUSED]");
        return ExitCode::FAILURE;
    };
    let db = Arc::new(fonts(font_dir));
    let known = std::fs::read_to_string(known).unwrap();
    let known: Vec<&str> = known.lines().filter_map(|l| l.split('\t').next()).filter(|l| !l.starts_with('#')).collect();
    let refused = refused.map(|r| std::fs::read_to_string(r).unwrap());
    let (lowered, refused) = (refused.is_some(), refused.unwrap_or_default());
    let refused: Vec<&Path> = refused.lines().map(Path::new).collect();
    let mut all = files(original, &["svg"]);
    all.retain(|f| !refused.contains(&f.as_path()));
    assert!(!all.is_empty(), "no files in {}", original.display());

    let next = AtomicUsize::new(0);
    let verdicts = Mutex::new(BTreeMap::new());
    let threads = std::thread::available_parallelism().map_or(4, |n| n.get().min(12));
    std::thread::scope(|scope| {
        for _ in 0..threads {
            scope.spawn(|| {
                let db = Arc::clone(&db);
                let fonts = usvg::FontdbResolver::new(move || db);
                while let Some(file) = all.get(next.fetch_add(1, Ordering::Relaxed)) {
                    let v = compare(&original.join(file), &written.join(file), lowered, &fonts);
                    verdicts.lock().unwrap().insert(file.to_string_lossy().into_owned(), v);
                }
            });
        }
    });

    let mut groups: BTreeMap<&str, (usize, usize)> = BTreeMap::new();
    let mut failed = false;
    let verdicts = verdicts.into_inner().unwrap();
    for (file, verdict) in &verdicts {
        let missing = matches!(verdict, Verdict::Wrong(_));
        let says = match verdict {
            Verdict::Unreadable => continue,
            Verdict::Differs(n) if *n <= if lowered { LOWERED_PIXELS } else { PIXELS } => None,
            Verdict::Differs(n) => Some(format!("{n} pixels differ")),
            Verdict::Wrong(why) => Some(why.clone()),
        };
        let group = groups.entry(file.rsplit_once('/').map_or("", |(dir, _)| dir)).or_default();
        group.1 += 1;
        group.0 += usize::from(says.is_none());
        let listed = known.contains(&file.as_str()) && !missing;
        match (says, listed) {
            (Some(says), true) => println!("known   {file}: {says}"),
            (Some(says), false) => {
                failed = true;
                println!("FAILED  {file}: {says}");
            }
            (None, true) => {
                failed = true;
                println!("FAILED  {file}: listed as known, and passes");
            }
            (None, false) => {}
        }
    }
    for (group, (passed, of)) in &groups {
        println!("{passed:5} of {of:5}  {group}");
    }
    let (passed, of) = groups.values().fold((0, 0), |a, g| (a.0 + g.0, a.1 + g.1));
    println!("{passed:5} of {of:5}  in all");
    if failed { ExitCode::FAILURE } else { ExitCode::SUCCESS }
}
