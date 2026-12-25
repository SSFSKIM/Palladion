//! Text set in an author's own font files (`add_font`): what the shaper makes of them, against the
//! positions HarfBuzz gives for the same file (`hb-shape --font-size=upem`), and what is refused.
//!
//! The files in `fonts/` are small parts of three open typefaces (`fonts/README.txt`).

mod common;

use palladion_typeset::{Batch, Content, ErrorKind, Output, Request, TextRequest, TsError, add_font, typeset_batch};

const OUTFIT: u8 = 1;
const AMIRI: u8 = 2;
const TIRO: u8 = 3;
const NOTO_BOLD: u8 = 4;
const NOTO_ITALIC: u8 = 5;
const GOWUN: u8 = 6;

/// How a request names the file given as `id`.
fn file(id: u8) -> String {
    format!("\"{id}.ttf\" sha256:{} 0", format!("{id:02x}").repeat(32))
}

fn given() {
    for (id, path) in [
        (OUTFIT, "tests/fonts/Outfit-subset.ttf"),
        (AMIRI, "tests/fonts/Amiri-subset.ttf"),
        (TIRO, "tests/fonts/TiroDevanagari-subset.ttf"),
        (NOTO_BOLD, "fonts/NotoSans-Bold.ttf"),
        (NOTO_ITALIC, "fonts/NotoSans-Italic.ttf"),
        (GOWUN, "tests/fonts/GowunBatang-subset.ttf"),
    ] {
        let bytes = std::fs::read(format!("{}/{path}", common::crate_dir())).unwrap();
        add_font([id; 32], &bytes).unwrap();
        add_font([id; 32], &bytes).unwrap(); // again is no error
    }
}

fn batch(font: &str, text: &str, weight: u16) -> Batch {
    given();
    typeset_batch(&[Request::Text(TextRequest { text, family: Some(font), weight, ..Default::default() })])
}

fn set(font: &str, text: &str, weight: u16) -> Content {
    match batch(font, text, weight).results.remove(0) {
        Ok(Output::Content(c)) => c,
        r => panic!("{font} {text:?}: {r:?}"),
    }
}

fn refused(font: &str, text: &str) -> TsError {
    match batch(font, text, 400).results.remove(0) {
        Err(e) => e,
        r => panic!("{font} {text:?} is set: {r:?}"),
    }
}

fn x_of(c: &Content) -> Vec<f32> {
    c.items.iter().map(|i| i.transform[4]).collect()
}

/// The pens of the glyphs that are drawn, from HarfBuzz's advances in thousandths of an em (0: a space).
fn pens(advances: &[(i32, bool)]) -> Vec<f32> {
    let mut at = 0;
    let mut out = Vec::new();
    for (wide, drawn) in advances {
        if *drawn {
            out.push(at as f32 / 1000.0);
        }
        at += wide;
    }
    out
}

fn close(got: &[f32], want: &[f32]) {
    assert!(got.len() == want.len() && got.iter().zip(want).all(|(a, b)| (a - b).abs() < 1.5e-3), "{got:?}\n{want:?}");
}

fn faces(font: &str, text: &str) -> Vec<String> {
    let b = batch(font, text, 400);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{:?}", b.results[0]) };
    // a variable face's name has a digest of its place on its axes after it
    let name = |i: u32| b.outlines[i as usize].font.as_deref().unwrap_or_default().split('@').next().unwrap().to_string();
    c.items.iter().map(|i| name(i.outline)).collect()
}

#[test]
fn a_variable_face_is_kerned_and_joined_at_its_weight() {
    let font = format!("font-family: {}", file(OUTFIT));
    let words = "AVA fij 10"; // A V A _ fi j _ 1 0
    let at = |w: [i32; 9]| pens(&std::array::from_fn::<_, 9, _>(|k| (w[k], k != 3 && k != 6)));
    close(&x_of(&set(&font, words, 400)), &at([601, 593, 668, 208, 573, 230, 208, 347, 656]));
    close(&x_of(&set(&font, words, 650)), &at([631, 618, 694, 193, 627, 265, 193, 372, 663]));
    // its features by name: fi in two letters, and figures of one width
    let plain = set(&format!("{font}; font-feature-settings: \"liga\" 0, \"tnum\" 1"), words, 400);
    close(&x_of(&plain), &pens(&[(601, true), (593, true), (668, true), (208, false), (399, true), (224, true), (230, true),
                                 (208, false), (590, true), (590, true)]));
}

#[test]
fn joined_and_stacked_scripts_are_set_as_the_face_has_them() {
    // written from right to left: the shaper's glyphs, first the leftmost
    let c = set(&format!("font-family: {}", file(AMIRI)), "سلام عليكم", 400);
    let mut at = x_of(&c);
    assert!(at.windows(2).all(|w| w[1] <= w[0] + 1e-6), "its letters are in the order they are read: {at:?}");
    let sources: Vec<u32> = c.items.iter().map(|i| i.source.0).collect();
    assert!(sources.windows(2).all(|w| w[0] <= w[1]) && sources[0] == 0, "{sources:?}");
    at.reverse();
    close(&at, &pens(&[(226, true), (467, true), (244, true), (197, true), (390, true), (292, false), (452, true), (446, true),
                       (245, true), (568, true)]));
    // a line that begins in Latin runs from left to right, and a number after the Arabic word stands on
    // that word's left (Unicode's bidirectional algorithm, UAX 9, W2)
    let at = x_of(&set(&format!("font-family: {}, {}", file(OUTFIT), file(AMIRI)), "ab سلام 12", 400));
    let (word, number) = (&at[2..at.len() - 2], &at[at.len() - 2..]);
    assert!(at[0] < at[1] && at[1] < number[0] && number[0] < number[1], "{at:?}");
    assert!(word.iter().all(|x| *x > number[1]) && word[0] > word[word.len() - 1], "{at:?}");

    let c = set(&format!("font-family: {}", file(TIRO)), "हिन्दी क्षत्रिय", 400);
    let want = [267, 532, 842, 267, 260, 719, 267, 575, 582];
    close(&x_of(&c), &pens(&std::array::from_fn::<_, 9, _>(|k| (want[k], k != 4))));
}

#[test]
fn a_mark_over_a_letter_does_not_move_the_line() {
    // The accent over Q is a glyph of its own, which the face raises over the letter; so are Devanagari's.
    let y = |c: &Content, i: usize| c.items[i].transform[5];
    for (font, text) in [("Noto Serif", "Q\u{302}a"), ("Noto Sans", "\u{1ec6}\u{302}a"), ("Palladion Text", "Q\u{302}a")] {
        for (text, wrap) in [(text.to_string(), None), (format!("{text}\n{text}"), None), (format!("{text} {text}"), Some(0.9))] {
            let b = typeset_batch(&[Request::Text(TextRequest { text: &text, family: Some(font), wrap, ..Default::default() })]);
            let Ok(Output::Content(c)) = &b.results[0] else { panic!("{:?}", b.results[0]) };
            let a = c.items.iter().position(|i| &text[i.source.0 as usize..i.source.1 as usize] == "a").unwrap();
            assert!(y(c, a).abs() < 1e-5, "{font} {text:?}: {}", y(c, a));
            assert!(font == "Palladion Text" || c.items.iter().any(|i| i.transform[5] > 0.05), "{font} raises no mark");
            // and the mark is its letter's, in each line
            let marks: Vec<_> = c.items.iter().filter(|i| i.source.1 - i.source.0 > 1).map(|i| i.source).collect();
            let first = text.find('a').unwrap() as u32;
            assert!(marks.iter().all(|s| *s == (0, first) || s.0 == first + 2), "{font} {text:?}: {marks:?}");
        }
    }
}

#[test]
fn what_a_face_lacks_is_borrowed_after_the_fonts_its_author_names() {
    let alone = format!("font-family: {}", file(OUTFIT));
    assert_eq!(faces(&alone, "aΩ⚠"), ["Outfit-Thin", "NotoSans-Regular", "NotoSansSymbols2-Regular"]);
    let two = format!("{alone}, {}", file(AMIRI));
    assert_eq!(faces(&two, "ع"), ["Amiri-Regular"]);
    assert_eq!(faces(&format!("{alone}, \"Noto Serif\""), "Ω"), ["NotoSerif-Regular"]);
    // its own figure raised, and not another face's
    let raised = set(&alone, "0²", 400);
    assert!(faces(&alone, "0²").iter().all(|f| f == "Outfit-Thin") && raised.items[1].transform[0] < 0.9);
}

#[test]
fn a_file_of_a_linked_face_is_that_face() {
    let text = "Noto, 10−4\nof it";
    let (a, b) = (batch(&format!("font-family: {}", file(NOTO_BOLD)), text, 700), batch("Noto Sans", text, 700));
    assert!(a.results[0].is_ok() && a.results == b.results);
    assert_eq!(a.outlines.iter().map(|o| &o.path).collect::<Vec<_>>(), b.outlines.iter().map(|o| &o.path).collect::<Vec<_>>());
    // Noto Sans's italic has the hyphen's outline for a minus sign, which its author's text doesn't take either
    assert_eq!(faces(&format!("font-family: {}", file(NOTO_ITALIC)), "a−"), ["NotoSans-Italic", "NotoSans-Regular"]);
}

#[test]
fn lines_stand_as_far_apart_as_line_height_says() {
    for font in ["\"Noto Serif\"", "\"Palladion Text\"", &file(OUTFIT), &file(AMIRI)] {
        let y = |c: &Content| c.items.last().unwrap().transform[5] - c.items[0].transform[5];
        let latin = if font.contains("02") { "1\n2" } else { "a\nb" };
        for height in [0.4f32, 1.0, 2.5] {
            let c = set(&format!("font-family: {font}; line-height: {height}"), latin, 400);
            assert!((y(&c) + height).abs() < 1e-3, "{font} {height}: {}", y(&c));
        }
        // and where a width breaks them
        let lines = Request::Text(TextRequest { text: "1 2", family: Some(&format!("font-family: {font}; line-height: 1.7")), wrap: Some(0.7), ..Default::default() });
        let Ok(Output::Content(c)) = &typeset_batch(&[lines]).results[0] else { panic!() };
        assert!((y(c) + 1.7).abs() < 1e-3, "{font}: {}", y(c));
    }
}

#[test]
fn what_cannot_be_set_is_refused_by_the_files_name() {
    let font = format!("font-family: {}", file(OUTFIT));
    let e = refused(&font, "ab 中");
    assert!(e.kind == ErrorKind::Glyph && e.message.contains("neither 1.ttf nor a linked font"), "{}", e.message);
    for (font, says) in [
        (format!("font-family: \"Gone.otf\" sha256:{} 0", "ab".repeat(32)), "Gone.otf"),
        (format!("font-family: \"1.ttf\" sha256:{} 3", "01".repeat(32)), "1.ttf has 1 faces"),
        (format!("font-family: \"1.ttf\" sha256:{} 0", "xy".repeat(32)), "64 hex digits"),
        ("font-family: \"Arial\"".into(), "Arial"),
        (format!("{font}; font-feature-settings: \"tnum2\" 1"), "tnum2"),
        (format!("{font}; font-variation-settings: \"wght\" heavy"), "an axis has a number"),
        (format!("{font}; line-height: -1"), "0 or more"),
        (format!("{font}; color: red"), "color"),
        ("line-height: 2".into(), "names no font-family"),
    ] {
        let e = refused(&font, "ab");
        assert!(e.kind == ErrorKind::Invalid && e.message.contains(says), "{font}: {}", e.message);
    }
    // a file cut short anywhere is refused, and never set as a text with letters missing
    let whole = std::fs::read(format!("{}/tests/fonts/Outfit-subset.ttf", common::crate_dir())).unwrap();
    for end in (0..whole.len()).step_by(97) {
        assert!(add_font([9; 32], &whole[..end]).is_err(), "cut at {end}");
    }
}

#[test]
fn letters_of_another_script_are_set_apart_as_latin_ones_are_and_joined_ones_are_not() {
    let near = |a: &[f32], b: &[f32]| a.len() == b.len() && a.iter().zip(b).all(|(a, b)| (a - b).abs() < 1e-3);
    // Hangul, Latin and a comma, whose runs the layout shapes apart: every letter and space takes the same.
    let text = "별이 지는 밤, AVo";
    let (font, spaced) = (format!("font-family: {}", file(GOWUN)), format!("font-family: {}; letter-spacing: 0.1", file(GOWUN)));
    let (plain, wide) = (set(&font, text, 400), set(&spaced, text, 400));
    let place = |c: &palladion_typeset::Item| text[..c.source.0 as usize].chars().count() as f32;
    let want: Vec<f32> = plain.items.iter().map(|i| i.transform[4] + 0.1 * place(i)).collect();
    assert!(near(&x_of(&wide), &want), "{:?}\n{want:?}", x_of(&wide));
    assert!((wide.width - plain.width - 0.1 * (text.chars().count() - 1) as f32).abs() < 1e-3, "{} {}", wide.width, plain.width);
    // A syllable written as its three letters is one.
    let (whole, parts) = ("밤이", "\u{1107}\u{1161}\u{11b7}이");
    assert!(near(&x_of(&set(&spaced, whole, 400)), &x_of(&set(&spaced, parts, 400))), "{:?}", x_of(&set(&spaced, parts, 400)));
    // Arabic is joined as it is written: what stands as it stood is the words.
    let (font, spaced) = (format!("font-family: {}", file(AMIRI)), format!("font-family: {}; letter-spacing: 0.1", file(AMIRI)));
    assert_eq!(x_of(&set(&font, "سلام", 400)), x_of(&set(&spaced, "سلام", 400)));
    let drawn_out = "سـلـام"; // the join itself, longer
    assert_eq!(set(&font, drawn_out, 400).items.len(), set(&font, "سلام", 400).items.len() + 2, "it is a letter of this face");
    assert_eq!(x_of(&set(&font, drawn_out, 400)), x_of(&set(&spaced, drawn_out, 400)));
    let (font, wide) = (set(&font, "سلام عليكم", 400).width, set(&spaced, "سلام عليكم", 400).width);
    assert!((wide - font - 0.1).abs() < 1e-3, "{wide} {font}");  // the space alone
}
