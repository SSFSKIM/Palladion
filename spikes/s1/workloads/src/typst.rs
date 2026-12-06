//! Typst typesetting through the `typst` CLI's SVG export (glyphs come out as paths), imported
//! with usvg. Typeset at the final size with 1 pt = 1 canvas unit so Typst's 0.01-pt path
//! precision is 0.01 units on canvas.
use crate::svgimp::{self, Svg};
use std::path::{Path, PathBuf};
use std::process::Command;

pub fn version() -> String {
    let o = Command::new("typst").arg("--version").output().expect("typst CLI not found (brew install typst)");
    String::from_utf8_lossy(&o.stdout).trim().to_string()
}

fn build_dir() -> PathBuf {
    let d = Path::new(env!("CARGO_MANIFEST_DIR")).join("target/typst");
    std::fs::create_dir_all(&d).unwrap();
    d
}

/// Typeset `body` (Typst markup) at `size_pt` with text colour `fill` (Typst colour expression).
/// Returns draws in units with the origin at the top-left of the tight page box.
pub fn typeset(body: &str, size_pt: f64, fill: &str) -> Svg {
    let src = format!(
        "#set page(width: auto, height: auto, margin: 0pt, fill: none)\n#set text(size: {size_pt}pt, fill: {fill}, font: \"New Computer Modern\")\n#show math.equation: set text(font: \"New Computer Modern Math\")\n{body}\n"
    );
    let mut h: u64 = 0xcbf29ce484222325;
    for b in src.bytes() {
        h = (h ^ b as u64).wrapping_mul(0x100000001b3);
    }
    let dir = build_dir();
    let typ = dir.join(format!("{h:016x}.typ"));
    let svg = dir.join(format!("{h:016x}.svg"));
    if !svg.exists() {
        std::fs::write(&typ, &src).unwrap();
        let st = Command::new("typst")
            .args(["compile", "--ignore-system-fonts", "--format", "svg"])
            .arg(&typ)
            .arg(&svg)
            .status()
            .expect("typst");
        assert!(st.success(), "typst failed on {}", typ.display());
    }
    let text = std::fs::read_to_string(&svg).unwrap();
    // Treat 1 pt as 1 user unit: drop the pt suffix so usvg does not rescale to px.
    let text = text.replacen("pt\" height=", "\" height=", 1).replacen("pt\" xmlns", "\" xmlns", 1);
    svgimp::parse(text.as_bytes(), &svg.display().to_string())
}
