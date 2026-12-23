//! `pld-svg-pictures FONTS PICTURES ORIGINAL OUT`: holds pictures of packages (`pld-n5-package`) against those the
//! unpatched resvg makes of the files they were imported from, over white, in the size of the package's.
//!
//! PICTURES holds a .pam file for each .svg file under ORIGINAL, at the same path. A pixel is off where it lies more
//! than 8 codes outside of what the other picture holds in the 3x3 pixels around it. Prints the pixels off of every
//! file, the most first, and puts the pictures of those with more than 50 into OUT, resvg's on the left.
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::{Arc, Mutex};

use pld_svg_compare::{differs, files, fonts, read};
use resvg::{tiny_skia, usvg};

const PIXELS: usize = 50;

fn pam(path: &Path) -> Result<tiny_skia::Pixmap, String> {
    let data = std::fs::read(path).map_err(|e| e.to_string())?;
    let head = data.windows(7).position(|w| w == b"ENDHDR\n").ok_or("no header")? + 7;
    let text = String::from_utf8_lossy(&data[..head]).into_owned();
    let words: Vec<&str> = text.split_whitespace().collect();
    let of = |name: &str| words.iter().position(|w| *w == name).and_then(|i| words.get(i + 1)?.parse().ok());
    let size = of("WIDTH").zip(of("HEIGHT")).and_then(|(w, h)| tiny_skia::IntSize::from_wh(w, h)).ok_or("no size")?;
    tiny_skia::Pixmap::from_vec(data[head..].to_vec(), size).ok_or_else(|| "cut short".into())
}

/// The file as its package shows it: centred, as high as the frame.
fn draw(data: &[u8], like: &tiny_skia::Pixmap, fonts: &usvg::FontdbResolver) -> Result<tiny_skia::Pixmap, String> {
    let tree = read(data, fonts)?;
    let (w, h) = (tree.size().width(), tree.size().height());
    let mut picture = tiny_skia::Pixmap::new(like.width(), like.height()).ok_or("no size")?;
    let scale = like.height() as f32 / h;
    let left = (like.width() as f32 - w * scale) / 2.0;
    resvg::render(&tree, tiny_skia::Transform::from_row(scale, 0.0, 0.0, scale, left, 0.0), &mut picture.as_mut());
    // Afterwards: nothing in a file blends with what it lies on.
    let mut ground = tiny_skia::Pixmap::new(like.width(), like.height()).ok_or("no size")?;
    ground.fill(tiny_skia::Color::WHITE);
    ground.draw_pixmap(0, 0, picture.as_ref(), &Default::default(), Default::default(), None);
    Ok(ground)
}

fn main() {
    let args: Vec<PathBuf> = std::env::args_os().skip(1).map(PathBuf::from).collect();
    let [font_dir, pictures, original, out] = &args[..] else {
        panic!("usage: pld-svg-pictures FONTS PICTURES ORIGINAL OUT");
    };
    std::fs::create_dir_all(out).unwrap();
    let db = Arc::new(fonts(font_dir));
    let all = files(original, &["svg"]);
    let next = AtomicUsize::new(0);
    let found: Mutex<Vec<(usize, String)>> = Mutex::new(Vec::new());
    let one = |file: &Path, fonts: &usvg::FontdbResolver| -> Result<usize, String> {
        let made = pam(&pictures.join(file).with_extension("pam"))?;
        let wanted = draw(&std::fs::read(original.join(file)).map_err(|e| e.to_string())?, &made, fonts)?;
        let off = differs(&wanted, &made, true);
        if off > PIXELS {
            let (w, h) = (made.width(), made.height());
            let mut both = tiny_skia::Pixmap::new(2 * w + 8, h).ok_or("no size")?;
            for (p, x) in [(&wanted, 0), (&made, w as i32 + 8)] {
                both.draw_pixmap(x, 0, p.as_ref(), &Default::default(), Default::default(), None);
            }
            let name = file.with_extension("png").to_string_lossy().replace('/', "__");
            both.save_png(out.join(name)).map_err(|e| e.to_string())?;
        }
        Ok(off)
    };
    std::thread::scope(|scope| {
        for _ in 0..std::thread::available_parallelism().map_or(4, |n| n.get().min(12)) {
            scope.spawn(|| {
                let db = Arc::clone(&db);
                let fonts = usvg::FontdbResolver::new(move || db);
                while let Some(file) = all.get(next.fetch_add(1, Ordering::Relaxed)) {
                    let said = match one(file, &fonts) {
                        Ok(off) => (off, format!("{off}\t{}", file.display())),
                        Err(e) => (usize::MAX, format!("none\t{}: {e}", file.display())),
                    };
                    found.lock().unwrap().push(said);
                }
            });
        }
    });
    let mut found = found.into_inner().unwrap();
    found.sort_by(|a, b| b.cmp(a));
    found.iter().for_each(|(_, line)| println!("{line}"));
    let none = found.iter().filter(|f| f.0 == usize::MAX).count();
    let passed = found.iter().filter(|f| f.0 <= PIXELS).count();
    println!("{passed} of {} within {PIXELS} pixels; {none} without a picture", found.len());
}
