//! `pld-svg-judge SIDE OUT FILE...`: each SVG file as resvg draws it, its longer side SIDE pixels (0: the size the file
//! gives), as OUT/<name>.pam with premultiplied RGBA.
use std::path::Path;

use resvg::{tiny_skia, usvg};

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let [side, out, files @ ..] = &args[..] else { panic!("usage: pld-svg-judge SIDE OUT FILE...") };
    let side: f32 = side.parse().unwrap();
    for file in files {
        let data = std::fs::read(file).unwrap();
        let resolvers = usvg::Resolvers {
            image_href: usvg::ImageHrefResolver {
                resolve_data: usvg::ImageHrefResolver::default_data_resolver(),
                resolve_string: Box::new(|_, _, _| None),
            },
            font: &usvg::FontdbResolver::new(usvg::fontdb::Database::new),
        };
        let tree = match usvg::Tree::from_data(&data, &usvg::Options::default(), &resolvers) {
            Ok(tree) => tree,
            Err(e) => {
                eprintln!("{file}: {e}");
                continue;
            }
        };
        let (w, h) = (tree.size().width(), tree.size().height());
        let scale = if side > 0.0 { side / w.max(h) } else { 1.0 };
        let pixels = |v: f32| ((v * scale).ceil() as u32).max(1);
        let mut picture = tiny_skia::Pixmap::new(pixels(w), pixels(h)).unwrap();
        resvg::render(&tree, tiny_skia::Transform::from_scale(scale, scale), &mut picture.as_mut());
        let head = format!(
            "P7\nWIDTH {}\nHEIGHT {}\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n",
            picture.width(),
            picture.height()
        );
        let name = Path::new(file).file_stem().unwrap().to_string_lossy();
        std::fs::write(Path::new(out).join(format!("{name}.pam")), [head.as_bytes(), picture.data()].concat()).unwrap();
    }
}
