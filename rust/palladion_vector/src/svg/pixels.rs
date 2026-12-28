//! A picture file as pixels.
use std::io::Cursor;

/// Eight bits each of red, green, blue and straight alpha, rows from the top.
pub struct Decoded {
    pub width: u32,
    pub height: u32,
    pub pixels: Vec<u8>,
}

/// The first picture of a file of one of the four types SVG has; `None` where it can't be read or has more than `most`
/// pixels: what a file claims is not to be believed.
pub fn decode(media_type: &str, data: &[u8], most: u64) -> Option<Decoded> {
    let (width, height, pixels) = match media_type {
        "image/png" => png(data, most)?,
        "image/jpeg" => jpeg(data, most)?,
        "image/gif" => gif(data, most)?,
        "image/webp" => webp(data, most)?,
        _ => return None,
    };
    let whole = u64::from(width) * u64::from(height) * 4 == pixels.len() as u64 && !pixels.is_empty();
    whole.then_some(Decoded { width, height, pixels })
}

/// Of the first picture of a file of one of those types `width` by `height` pixels, from `left` and `top` on, into `to`, which is
/// as large as they are; whether it could be read and has them.
pub fn decode_into(data: &[u8], [left, top, width, height]: [u32; 4], to: &mut [u8]) -> bool {
    if to.is_empty() || (u64::from(width) * u64::from(height)).checked_mul(4) != Some(to.len() as u64) {
        return false;
    }
    let media_type = match data {
        [0x89, b'P', b'N', b'G', ..] => match png_into(data, [left, top, width, height], to) {
            Some(read) => return read,
            None => "image/png",
        },
        [0xff, 0xd8, 0xff, ..] => "image/jpeg",
        [b'G', b'I', b'F', b'8', ..] => "image/gif",
        [b'R', b'I', b'F', b'F', ..] => "image/webp",
        _ => return false,
    };
    let Some(d) = decode(media_type, data, MOST) else { return false };
    if !within([left, top, width, height], (d.width, d.height)) {
        return false;
    }
    let (row, all) = (4 * width as usize, 4 * d.width as usize);
    for (to, from) in to.chunks_exact_mut(row).zip(d.pixels.chunks_exact(all).skip(top as usize)) {
        to.copy_from_slice(&from[4 * left as usize..][..row]);
    }
    true
}

fn within([left, top, width, height]: [u32; 4], all: (u32, u32)) -> bool {
    left.checked_add(width).is_some_and(|end| end <= all.0) && top.checked_add(height).is_some_and(|end| end <= all.1)
}

const MOST: u64 = 1 << 28; // pixels of a picture that a part is read of

/// `decode_into` of a PNG row by row, no more of them than it takes; `None` for one whose rows don't come from the top to the bottom.
fn png_into(data: &[u8], [left, top, width, height]: [u32; 4], to: &mut [u8]) -> Option<bool> {
    let mut decoder = png::Decoder::new(Cursor::new(data));
    decoder.set_transformations(png::Transformations::normalize_to_color8());
    let mut reader = decoder.read_info().ok()?;
    let (all, each) = (reader.info().size(), reader.output_color_type().0.samples());
    if reader.info().interlaced {
        return None;
    }
    if !within([left, top, width, height], all) {
        return Some(false);
    }
    for _ in 0..top {
        if !matches!(reader.next_row(), Ok(Some(_))) {
            return Some(false);
        }
    }
    for to in to.chunks_exact_mut(4 * width as usize) {
        let Ok(Some(row)) = reader.next_row() else { return Some(false) };
        spread(&row.data()[each * left as usize..][..each * width as usize], each, to);
    }
    Some(true)
}

type Picture = (u32, u32, Vec<u8>);

/// Whether a picture of that size is one to make room for.
fn sane(width: impl Into<u64>, height: impl Into<u64>, most: u64) -> Option<()> {
    let (w, h): (u64, u64) = (width.into(), height.into());
    w.checked_mul(h).filter(|n| (1..=most).contains(n)).map(drop)
}

/// Pixels of one to four bytes (grey, grey and alpha, colour, colour and alpha) as four.
fn spread(pixels: &[u8], each: usize, to: &mut [u8]) {
    fn as_four<const N: usize>(pixels: &[u8], to: &mut [u8], one: impl Fn([u8; N]) -> [u8; 4]) {
        for (to, p) in to.as_chunks_mut::<4>().0.iter_mut().zip(pixels.as_chunks::<N>().0) {
            *to = one(*p);
        }
    }
    match each {
        1 => as_four(pixels, to, |[v]| [v, v, v, 255]),
        2 => as_four(pixels, to, |[v, a]| [v, v, v, a]),
        3 => as_four(pixels, to, |[r, g, b]| [r, g, b, 255]),
        4 => to.copy_from_slice(pixels),
        _ => unreachable!("one to four bytes"),
    }
}
fn spread_out(pixels: Vec<u8>, each: usize) -> Vec<u8> {
    if each == 4 {
        return pixels;
    }
    let mut out = vec![0; pixels.len() / each * 4];
    spread(&pixels, each, &mut out);
    out
}

fn png(data: &[u8], most: u64) -> Option<Picture> {
    let mut decoder = png::Decoder::new(Cursor::new(data));
    decoder.set_transformations(png::Transformations::normalize_to_color8());
    let mut reader = decoder.read_info().ok()?;
    sane(reader.info().width, reader.info().height, most)?;
    let mut pixels = vec![0; reader.output_buffer_size()?];
    let info = reader.next_frame(&mut pixels).ok()?;
    pixels.truncate(info.buffer_size());
    Some((info.width, info.height, spread_out(pixels, info.color_type.samples())))
}

fn jpeg(data: &[u8], most: u64) -> Option<Picture> {
    use zune_jpeg::zune_core::{colorspace::ColorSpace, options::DecoderOptions};
    let options = DecoderOptions::default().jpeg_set_out_colorspace(ColorSpace::RGBA);
    let mut decoder = zune_jpeg::JpegDecoder::new_with_options(Cursor::new(data), options);
    decoder.decode_headers().ok()?;
    let info = decoder.info()?;
    sane(info.width, info.height, most)?;
    let pixels = decoder.decode().ok()?;
    Some((info.width.into(), info.height.into(), pixels))
}

fn gif(data: &[u8], most: u64) -> Option<Picture> {
    let mut options = gif::DecodeOptions::new();
    options.set_color_output(gif::ColorOutput::RGBA);
    let mut decoder = options.read_info(data).ok()?;
    sane(decoder.width(), decoder.height(), most)?;
    let [width, height] = [decoder.width(), decoder.height()].map(usize::from);
    let frame = decoder.read_next_frame().ok()??;
    // It may cover a part of the picture.
    let mut pixels = vec![0; width * height * 4];
    let [left, top, w] = [frame.left, frame.top, frame.width].map(usize::from);
    let n = 4 * w.min(width.saturating_sub(left));
    let rows = if n > 0 { height.saturating_sub(top) } else { 0 };
    for (y, row) in frame.buffer.chunks_exact(4 * w.max(1)).enumerate().take(rows) {
        let at = 4 * ((top + y) * width + left);
        pixels[at..at + n].copy_from_slice(&row[..n]);
    }
    Some((width as u32, height as u32, pixels))
}

fn webp(data: &[u8], most: u64) -> Option<Picture> {
    let mut decoder = image_webp::WebPDecoder::new(Cursor::new(data)).ok()?;
    let (width, height) = decoder.dimensions();
    sane(width, height, most)?;
    let mut pixels = vec![0; decoder.output_buffer_size()?];
    decoder.read_image(&mut pixels).ok()?;
    Some((width, height, spread_out(pixels, if decoder.has_alpha() { 4 } else { 3 })))
}

#[cfg(test)]
mod tests {
    fn decode(media_type: &str, data: &[u8]) -> Option<super::Decoded> {
        super::decode(media_type, data, 1 << 28)
    }

    /// A GIF of one white pixel at `left` on a screen of that size.
    fn gif(width: u16, height: u16, left: u16) -> Vec<u8> {
        let mut file = b"GIF89a".to_vec();
        file.extend([width.to_le_bytes(), height.to_le_bytes()].concat());
        file.extend([0x80, 0, 0, 255, 255, 255, 0, 0, 0, b',']);
        file.extend([left.to_le_bytes(), [0; 2], [1, 0], [1, 0]].concat());
        file.extend([0, 2, 2, 0x44, 1, 0, b';']);
        file
    }

    #[test]
    fn a_frame_may_lie_anywhere_and_a_size_be_a_lie() {
        assert_eq!(decode("image/gif", &gif(2, 1, 1)).unwrap().pixels, [0, 0, 0, 0, 255, 255, 255, 255]);
        assert_eq!(decode("image/gif", &gif(1, 1, 2)).unwrap().pixels, [0; 4]);
        assert!(decode("image/gif", &gif(65535, 65535, 0)).is_none());
        // The head of a PNG of 100,000 by 2,147,483,647 pixels.
        let mut png = b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR".to_vec();
        png.extend([&100_000u32.to_be_bytes()[..], &0x7fff_ffffu32.to_be_bytes(), &[8, 6, 0, 0, 0]].concat());
        assert!(decode("image/png", &png).is_none());
        assert!(decode("image/jpeg", b"\xff\xd8").is_none());
    }

    /// 12 by 8 pixels: a PNG of 16 bits a channel and one of a palette with transparency, a JPEG that says that it is turned and has a
    /// colour profile, a WebP of either kind, with alpha, and a GIF with a clear colour. `sum` tells their pixels from any others. Where
    /// one fails after a change of a library or of how it is used, raise `kPictureReader` (cpp/ir/include/palladion/ir/picture_file.h)
    /// and put the new sums here: the name of a kept frame holds that number, and else frames with the old pixels go on being shown.
    #[test]
    fn a_file_read_as_it_is_drawn_has_what_an_import_has() {
        for (media_type, file, sum) in [
            ("image/png", &include_bytes!("../../tests/fixtures/pictures/deep.png")[..], 0x5df8_aae7_7ce1_d934),
            ("image/png", include_bytes!("../../tests/fixtures/pictures/palette.png"), 0x1a0f_b323_aaa5_ae73),
            ("image/jpeg", include_bytes!("../../tests/fixtures/pictures/turned.jpg"), 0x0464_5e14_c72e_d180),
            ("image/webp", include_bytes!("../../tests/fixtures/pictures/lossy.webp"), 0x9455_6ef4_62b9_2e0e),
            ("image/webp", include_bytes!("../../tests/fixtures/pictures/lossless.webp"), 0xedca_1296_92c4_7bed),
            ("image/gif", include_bytes!("../../tests/fixtures/pictures/plain.gif"), 0x06b5_90a1_52ac_e0e3),
        ] {
            let read = decode(media_type, file).unwrap();
            assert_eq!((read.width, read.height), (12, 8), "{media_type}");
            let is = read.pixels.iter().fold(0xcbf2_9ce4_8422_2325_u64, |h, b| (h ^ u64::from(*b)).wrapping_mul(0x100_0000_01b3));
            assert_eq!(is, sum, "{media_type}: is {is:#x}: the pixels of a file changed: see above");
            assert!(read.pixels.chunks_exact(4).any(|p| p != &read.pixels[..4]), "{media_type}");
            assert_eq!(read.pixels.chunks_exact(4).all(|p| p[3] == 255), media_type == "image/jpeg", "{media_type}");
            let mut whole = vec![9; 4 * 12 * 8];
            assert!(super::decode_into(file, [0, 0, 12, 8], &mut whole) && whole == read.pixels, "{media_type}");
            let mut part = vec![9; 4 * 5 * 3];
            assert!(super::decode_into(file, [6, 4, 5, 3], &mut part), "{media_type}");
            let want: Vec<u8> = (4..7).flat_map(|y| read.pixels[4 * (12 * y + 6)..][..4 * 5].to_vec()).collect();
            assert_eq!(part, want, "{media_type}");
        }
    }

    #[test]
    fn into_a_place_of_its_size_or_not_at_all() {
        let encoded = |color: png::ColorType, pixels: &[u8]| {
            let mut file = Vec::new();
            let mut encoder = png::Encoder::new(&mut file, 2, 2);
            encoder.set_color(color);
            encoder.write_header().unwrap().write_image_data(pixels).unwrap();
            file
        };
        let clear: Vec<u8> = (0..16).collect();
        for (file, want) in [
            (encoded(png::ColorType::Rgba, &clear), clear.clone()),
            (encoded(png::ColorType::Grayscale, &[1, 2, 3, 4]), [1, 2, 3, 4].iter().flat_map(|v| [*v, *v, *v, 255]).collect()),
            (gif(2, 2, 3), vec![0; 16]),
        ] {
            let mut to = [9; 16];
            assert!(super::decode_into(&file, [0, 0, 2, 2], &mut to) && to[..] == want[..]);
            let mut part = [9; 8];
            assert!(super::decode_into(&file, [1, 0, 1, 2], &mut part) && part[..4] == want[4..8] && part[4..] == want[12..]);
            for wrong in [[0, 0, 4, 1], [1, 0, 2, 2], [0, u32::MAX, 2, 2]] {
                assert!(!super::decode_into(&file, wrong, &mut to));
            }
            assert!(!super::decode_into(&file, [0, 0, 2, 2], &mut to[..8]));
            assert!(!super::decode_into(&file[..file.len() / 2], [0, 0, 2, 2], &mut to));
        }
    }
}
