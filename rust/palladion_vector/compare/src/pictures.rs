//! `pld-svg-pictures FONTS KNOWN REFUSED PICTURES ORIGINAL [OUT]`: holds pictures of packages (`pld-n5-package`) against those the
//! unpatched resvg makes of the files they were imported from, over white, in the size of the package's.
//!
//! PICTURES holds a .pam file for each .svg file under ORIGINAL, at the same path. A pixel is off where it lies more
//! than 8 codes outside of what the other picture holds in the 3x3 pixels around it, and a file passes with at most 50
//! of them. Prints every other one, the most pixels first, and puts its pictures into OUT, resvg's on the left. REFUSED
//! lists files that aren't looked at, KNOWN, with a reason after a tab, those that don't pass; the run fails on any
//! other that doesn't, and on one of KNOWN that does.
use std::path::{Path, PathBuf};
use std::process::ExitCode;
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

/// No picture is owed for a file that resvg can't read either.
fn unreadable(file: &Path, db: &Arc<usvg::fontdb::Database>) -> bool {
    let db = Arc::clone(db);
    let fonts = usvg::FontdbResolver::new(move || db);
    std::fs::read(file).map_err(|e| e.to_string()).and_then(|d| read(&d, &fonts)).is_err()
}

fn main() -> ExitCode {
    let args: Vec<PathBuf> = std::env::args_os().skip(1).map(PathBuf::from).collect();
    let [font_dir, known, refused, pictures, original, out @ ..] = &args[..] else {
        panic!("usage: pld-svg-pictures FONTS KNOWN REFUSED PICTURES ORIGINAL [OUT]");
    };
    out.iter().for_each(|out| std::fs::create_dir_all(out).unwrap());
    let db = Arc::new(fonts(font_dir));
    let listed = |list: &Path| -> Vec<PathBuf> {
        let text = std::fs::read_to_string(list).unwrap();
        text.lines().filter(|l| !l.starts_with('#')).filter_map(|l| l.split('\t').next()).map(PathBuf::from).collect()
    };
    let (known, refused) = (listed(known), listed(refused));
    let mut all = files(original, &["svg"]);
    all.retain(|f| !refused.contains(f) && !unreadable(&original.join(f), &db));
    let next = AtomicUsize::new(0);
    let found: Mutex<Vec<(usize, &Path, String)>> = Mutex::new(Vec::new());
    let one = |file: &Path, fonts: &usvg::FontdbResolver| -> Result<usize, String> {
        let made = pam(&pictures.join(file).with_extension("pam"))?;
        let wanted = draw(&std::fs::read(original.join(file)).map_err(|e| e.to_string())?, &made, fonts)?;
        let off = differs(&wanted, &made, true);
        if let Some(out) = out.first().filter(|_| off > PIXELS) {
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
                    let (off, said) = match one(file, &fonts) {
                        Ok(off) => (off, format!("{off} pixels")),
                        Err(e) => (usize::MAX, e),
                    };
                    found.lock().unwrap().push((off, file, said));
                }
            });
        }
    });
    let mut found = found.into_inner().unwrap();
    found.sort_by(|a, b| b.cmp(a));
    let (mut failed, mut passed) = (false, 0);
    for (off, file, said) in &found {
        let (over, known) = (*off > PIXELS, known.iter().any(|k| k == file));
        passed += usize::from(!over);
        failed |= over != known;
        match (over, known) {
            (true, true) => println!("known   {}: {said}", file.display()),
            (true, false) => println!("FAILED  {}: {said}", file.display()),
            (false, true) => println!("FAILED  {}: listed as known, and passes", file.display()),
            (false, false) => {}
        }
    }
    println!("{passed} of {} within {PIXELS} pixels", found.len());
    if failed { ExitCode::FAILURE } else { ExitCode::SUCCESS }
}
