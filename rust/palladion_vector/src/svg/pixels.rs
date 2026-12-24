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

type Picture = (u32, u32, Vec<u8>);

/// Whether a picture of that size is one to make room for.
fn sane(width: impl Into<u64>, height: impl Into<u64>, most: u64) -> Option<()> {
    let (w, h): (u64, u64) = (width.into(), height.into());
    w.checked_mul(h).filter(|n| (1..=most).contains(n)).map(drop)
}

/// Pixels of one to four bytes (grey, grey and alpha, colour, colour and alpha) as four.
fn spread(pixels: &[u8], each: usize) -> Vec<u8> {
    let one = |p: &[u8]| match *p {
        [v] => [v, v, v, 255],
        [v, a] => [v, v, v, a],
        [r, g, b] => [r, g, b, 255],
        [r, g, b, a] => [r, g, b, a],
        _ => unreachable!("one to four bytes"),
    };
    pixels.chunks_exact(each).flat_map(one).collect()
}

fn png(data: &[u8], most: u64) -> Option<Picture> {
    let mut decoder = png::Decoder::new(Cursor::new(data));
    decoder.set_transformations(png::Transformations::normalize_to_color8());
    let mut reader = decoder.read_info().ok()?;
    sane(reader.info().width, reader.info().height, most)?;
    let mut pixels = vec![0; reader.output_buffer_size()?];
    let info = reader.next_frame(&mut pixels).ok()?;
    pixels.truncate(info.buffer_size());
    Some((info.width, info.height, spread(&pixels, info.color_type.samples())))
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
    Some((width, height, spread(&pixels, if decoder.has_alpha() { 4 } else { 3 })))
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
}
