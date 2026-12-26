//! `feTurbulence` as a picture: noise is a function of the plane, and the renderer has no paint for it.
use std::sync::Arc;

use filtra_kernels::{ColorSpace, IntRect, Source, Target, convert, turbulence};
use kurbo::{Affine, Rect};

use super::document::filter::{Turbulence, TurbulenceType};
use super::lower::Pixels;

/// Pixels across a cell of the first octave, and of the finest: more show nothing more.
const FIRST: f64 = 64.0;
const FINEST: f64 = 8.0;
/// Of a picture's longer side: a film's frame.
pub const FRAME: f64 = 3840.0;
const MOST: f64 = 4096.0 * 4096.0;
const LONGEST: f64 = 16384.0;

/// A noise that is still to be drawn: a filter may be refused after it asked for one, and several ask for the same.
#[derive(Clone, Debug)]
pub struct Plan {
    pub width: u32,
    pub height: u32,
    kernel: filtra_kernels::Turbulence,
    linear: bool,
    alpha: bool,
}

/// The noise over `region`, and how many times larger than the file it may be drawn before it turns soft, if
/// ever. `scale` is the size of its space's units in the file's picture, whose longer side is `side`.
/// `alpha`: its colour is not read. The picture's data is the plan's name until it is drawn.
pub fn picture(
    t: &Turbulence,
    linear: bool,
    region: Rect,
    scale: [f64; 2],
    side: f64,
    alpha: bool,
) -> (Pixels, Plan, Option<f64>) {
    let octaves = u32::try_from(t.num_octaves).unwrap_or(1).min(24);
    let base = [t.base_frequency_x, t.base_frequency_y].map(f64::from);
    let base = if base.iter().all(|f| *f >= 0.0) { base } else { [0.0; 2] };
    let cells = 2f64.powi(octaves as i32 - 1);
    let size = [region.width(), region.height()];
    // Pixels in a unit.
    let dense = [0, 1].map(|i| (base[i] * FIRST.max(FINEST * cells)).min(scale[i] * (FRAME / side).max(1.0)));
    let over = (dense[0] * size[0] * dense[1] * size[1] / MOST).sqrt().max(1.0);
    let [w, h] = [0, 1].map(|i| (dense[i] / over * size[i]).ceil().clamp(1.0, LONGEST));
    let dense = [w / size[0], h / size[1]];
    let short = (0..2).filter(|&i| dense[i] < 0.99 * FINEST * cells * base[i]);
    let soft = short.map(|i| dense[i] / scale[i]).reduce(f64::min);

    let (w, h) = (w as u32, h as u32);
    // A program that draws the file gives a pixel the noise of its corner.
    let origin = [(0, region.x0), (1, region.y0)].map(|(i, start)| 0.5 * dense[i] / scale[i] - 0.5 - start * dense[i]);
    let kernel = filtra_kernels::Turbulence {
        base_frequency: [0, 1].map(|i| (base[i] / dense[i]) as f32),
        octaves,
        seed: t.seed as i64,
        stitch_tile: t.stitch_tiles.then(|| IntRect::new(0, 0, w as i32, h as i32)),
        fractal_noise: t.kind == TurbulenceType::FractalNoise,
        origin: origin.map(|v| v as f32),
    };
    let plan = Plan { width: w, height: h, kernel, linear, alpha };
    let size = [w.into(), h.into()];
    let place = Affine::scale_non_uniform(1.0 / dense[0], 1.0 / dense[1]).then_translate(region.origin().to_vec2());
    let data = Arc::new(format!("{plan:?}").into_bytes());
    (Pixels { size, place, media_type: "image/png", data, pixelated: false, tint: None }, plan, soft)
}

impl Plan {
    /// A PNG file.
    pub fn draw(&self) -> Vec<u8> {
        let (w, h) = (self.width, self.height);
        let mut pixels = vec![0; w as usize * h as usize * 4];
        turbulence(Target::new(&mut pixels, w, h, 0, 0), &self.kernel);
        if self.linear && !self.alpha {
            let from = pixels.clone();
            let (from, to) = (Source::new(&from, w, h, 0, 0), Target::new(&mut pixels, w, h, 0, 0));
            convert(from, to, ColorSpace::LinearRgb, ColorSpace::Srgb);
        }
        png(&pixels, w, h, self.alpha)
    }
}

/// A PNG file of premultiplied pixels; of their alpha alone, on black, where nothing reads the colour.
fn png(pixels: &[u8], w: u32, h: u32, alpha: bool) -> Vec<u8> {
    let straight = |p: &[u8]| {
        let a = u32::from(p[3]);
        let of = |v: u8| if a == 0 { 0 } else { ((u32::from(v) * 255 + a / 2) / a).min(255) as u8 };
        [of(p[0]), of(p[1]), of(p[2]), p[3]]
    };
    let samples: Vec<u8> = match alpha {
        true => pixels.chunks_exact(4).flat_map(|p| [0, p[3]]).collect(),
        false => pixels.chunks_exact(4).flat_map(straight).collect(),
    };
    written(&samples, w, h, if alpha { png::ColorType::GrayscaleAlpha } else { png::ColorType::Rgba })
}

/// A PNG file of pixels with straight alpha, which it has only where one isn't opaque.
pub fn file(pixels: &[u8], w: u32, h: u32) -> Vec<u8> {
    let (pixels, _) = pixels.as_chunks::<4>();
    if pixels.iter().any(|p| p[3] != 255) {
        return written(pixels.as_flattened(), w, h, png::ColorType::Rgba);
    }
    let colours: Vec<u8> = pixels.iter().flat_map(|p| [p[0], p[1], p[2]]).collect();
    written(&colours, w, h, png::ColorType::Rgb)
}

fn written(samples: &[u8], w: u32, h: u32, color: png::ColorType) -> Vec<u8> {
    let mut out = Vec::new();
    let mut encoder = png::Encoder::new(&mut out, w, h);
    encoder.set_color(color);
    encoder.set_compression(png::Compression::Fast);
    let mut writer = encoder.write_header().expect("a size");
    writer.write_image_data(samples).expect("as many samples as the size says");
    writer.finish().expect("a buffer to write to");
    out
}
