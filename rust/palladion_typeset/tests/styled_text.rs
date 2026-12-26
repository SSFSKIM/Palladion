//! A text with parts in a style of their own, lines drawn along some, and lines that stand to one another
//! (`palladion_typeset.h`, Fonts): held against the same words set apart.

mod common;

use palladion_typeset::{Batch, Content, ErrorKind, Item, Output, Request, TextRequest, TsError, typeset_batch};

const NOTO: &str = "font-family: \"Noto Serif\"";

fn batch(font: &str, text: &str, wrap: Option<f32>) -> Batch {
    typeset_batch(&[Request::Text(TextRequest { text, family: Some(font), wrap, ..Default::default() })])
}

fn wrapped(font: &str, text: &str, wrap: Option<f32>) -> Content {
    match batch(font, text, wrap).results.remove(0) {
        Ok(Output::Content(c)) => c,
        r => panic!("{font} {text:?}: {r:?}"),
    }
}

fn set(font: &str, text: &str) -> Content {
    wrapped(font, text, None)
}

fn refused(font: &str, text: &str) -> String {
    match batch(font, text, None).results.remove(0) {
        Err(TsError { kind: ErrorKind::Invalid, message, .. }) => message,
        r => panic!("{font} {text:?}: {r:?}"),
    }
}

fn x(i: &Item) -> f32 {
    i.transform[4]
}

fn y(i: &Item) -> f32 {
    i.transform[5]
}

fn near(a: f32, b: f32) -> bool {
    (a - b).abs() < 2e-3
}

fn letters(c: &Content) -> Vec<&Item> {
    c.items.iter().filter(|i| !i.rule).collect()
}

#[test]
fn a_run_is_set_in_its_own_weight_slant_size_and_family_on_the_same_line() {
    let text = "one bold word";
    let faces = |font: &str| {
        let b = batch(font, text, None);
        let Ok(Output::Content(c)) = &b.results[0] else { panic!("{:?}", b.results[0]) };
        c.items.iter().map(|i| b.outlines[i.outline as usize].font.clone().unwrap()).collect::<Vec<_>>()
    };
    let got = faces(&format!("{NOTO}; text-runs: \"font-weight: 700\" 4 8, \"font-style: italic; font-family: 'Noto Sans'\" 9 13"));
    let plain = faces(NOTO);
    assert!(got[..3] == plain[..3] && plain.iter().all(|f| *f == plain[0]), "{got:?}");
    assert!(got[3..7].iter().all(|f| f.contains("Serif") && f.contains("Bold")), "{got:?}");
    assert!(got[7..].iter().all(|f| f.contains("Sans") && f.contains("Italic")), "{got:?}");

    // each part is as wide as the same words alone, and all stand on one baseline
    let c = set(&format!("{NOTO}; text-runs: \"font-size: 2\" 4 8"), text);
    let alone = set(NOTO, "bold");
    let (four, one) = (letters(&c), letters(&alone));
    for k in 0..4 {
        assert!(near(x(four[3 + k]) - x(four[3]), 2.0 * (x(one[k]) - x(one[0]))), "{k}");
        assert!(near(four[3 + k].transform[0], 2.0 * one[k].transform[0]));
    }
    assert!(c.items.iter().all(|i| y(i).abs() < 1e-5));
    assert_eq!(c.items.iter().map(|i| i.source).collect::<Vec<_>>(), set(NOTO, text).items.iter().map(|i| i.source).collect::<Vec<_>>());
}

#[test]
fn what_is_raised_moves_no_line() {
    let text = "H2O and x2\nnext\nlast";
    let font = format!("{NOTO}; text-runs: \"font-size: 0.7; baseline-shift: -0.15\" 1 2, \"font-size: 0.7; baseline-shift: 0.35\" 9 10");
    let (c, plain) = (set(&font, text), set(NOTO, text));
    let (got, was) = (letters(&c), letters(&plain));
    for (g, w) in got.iter().zip(&was) {
        let rise = match g.source.0 { 1 => -0.15, 9 => 0.35, _ => 0.0 };
        assert!(near(y(g), y(w) + rise), "{:?}: {} {}", g.source, y(g), y(w));
    }
}

#[test]
fn runs_count_characters_and_begin_and_end_between_clusters() {
    // é in two characters of three bytes, then a ligature
    let text = "e\u{301}\u{20ac}office";
    let of = |at: &str| format!("{NOTO}; text-runs: \"font-weight: 700\" {at}");
    let bold = |font: &str| {
        let b = batch(font, text, None);
        let Ok(Output::Content(c)) = &b.results[0] else { panic!("{:?}", b.results[0]) };
        let bold = |i: &Item| b.outlines[i.outline as usize].font.as_ref().unwrap().contains("Bold");
        c.items.iter().filter(|i| bold(i)).map(|i| text[i.source.0 as usize..i.source.1 as usize].to_string()).collect::<Vec<_>>()
    };
    assert_eq!(bold(&of("2 3")), ["\u{20ac}"]);
    assert_eq!(bold(&of("4 6")), ["ff"], "a run parts the ligature it would cross");
    assert_eq!(bold(&of("0 2")).last().unwrap(), "e\u{301}", "a cluster is whole");
    let why = refused(&of("0 1"), text);
    assert!(why.contains("end at 1, inside") && why.contains("characters 0 to 2"), "{why}");
    let why = refused(&of("1 3"), text);
    assert!(why.contains("begin at 1, inside"), "{why}");
    let why = refused(&of("4 12"), text);
    assert!(why.contains("characters 4 to 12 of a text of 9"), "{why}");
    assert!(refused(&of("4 6, \"\" 5 7"), text).contains("before the end of the one before it"));
    assert!(refused(&of("6 4"), text).contains("6 4"));
    assert!(refused(&format!("{NOTO}; text-runs: \"color: red\" 0 2"), text).contains("no \"color\""));
}

#[test]
fn an_empty_style_parts_a_ligature_and_changes_nothing_else() {
    let sources = |font: &str| set(font, "office").items.iter().map(|i| i.source).collect::<Vec<_>>();
    assert!(sources(NOTO).contains(&(1, 4)) || sources(NOTO).contains(&(1, 3)), "{:?}", sources(NOTO));
    let parted = sources(&format!("{NOTO}; text-runs: \"\" 2 3"));
    assert_eq!(parted, (0..6).map(|i| (i, i + 1)).collect::<Vec<_>>());
}

#[test]
fn lines_stand_to_one_another_and_are_as_wide_as_the_longest() {
    let text = "a longer line\nshort\nmiddling";
    let plain = set(NOTO, text);
    let line = |c: &Content, first: u32, last: u32| {
        let of: Vec<_> = c.items.iter().filter(|i| i.source.0 >= first && i.source.0 < last).collect();
        (x(of[0]), of.iter().map(|i| x(i) + i.advance).fold(0.0, f32::max))
    };
    for (align, share) in [("left", 0.0), ("center", 0.5), ("right", 1.0)] {
        let font = format!("{NOTO}; text-align: {align}");
        for c in [set(&font, text), wrapped(&font, "a longer line short middling", Some(plain.width + 0.5))] {
            assert!(near(c.width, plain.width) && near(c.height, plain.height) && near(c.depth, plain.depth), "{align}: {} {}", c.width, plain.width);
            for (a, b) in [(0, 13), (14, 19), (20, 28)] {
                let ((got, _), (left, right)) = (line(&c, a, b), line(&plain, a, b));
                assert!(near(got, left + share * (plain.width - right)), "{align} {a}: {got} {left} {right}");
            }
        }
    }
}

#[test]
fn the_spaces_a_line_begins_or_ends_with_hang_over_it() {
    for align in ["center", "right"] {
        let font = format!("{NOTO}; text-align: {align}");
        let at = |text: &str| set(&font, text).items.iter().map(|i| i.transform[4]).collect::<Vec<_>>();
        assert!(at("  ab \nabcdef").iter().zip(at("ab\nabcdef")).all(|(a, b)| near(*a, b)), "{align}");
    }
    let left = set(&format!("{NOTO}; text-align: left"), "  ab\nabcdef");
    assert!(x(&left.items[0]) > 0.4, "an indentation is kept at the left");
    for font in [NOTO.into(), format!("{NOTO}; text-align: left"), format!("{NOTO}; text-runs: \"font-weight: 700\" 1 3")] {
        let width = |text: &str| set(&font, text).width;
        assert_eq!(width("abc de  \nab"), width("abc de\nab"), "{font}");
        assert_eq!(width("ab\nabc de   "), width("ab\nabc de"), "{font}");
        assert!(width("   ") > 0.5 && width("a  b") > width("a b"), "{font}");
    }
}

#[test]
fn a_sentence_with_a_bold_word_breaks_in_a_width_and_its_letters_stay_the_same() {
    let text = "a sentence with one bold word that is long";
    let font = format!("{NOTO}; text-runs: \"font-weight: 700\" 20 24; text-decoration: \"underline\" 16 29");
    let (one, many) = (set(&font, text), wrapped(&font, text, Some(8.0)));
    assert!(many.width <= 8.0 + 1e-3 && many.depth > one.depth + 1.0);
    let sources = |c: &Content| c.items.iter().map(|i| (i.source, i.rule)).collect::<Vec<_>>();
    assert_eq!(sources(&one), sources(&many));
}

#[test]
fn a_line_follows_its_letters_on_every_line_they_stand_on() {
    let text = "ab cd ef";
    let font = |how: &str, at: &str| format!("{NOTO}; text-decoration: \"{how}\" {at}");
    let c = set(&font("underline", "3 8"), text);
    let rule = c.items.last().unwrap();
    assert!(rule.rule && rule.source == (3, 8) && c.items.iter().filter(|i| i.rule).count() == 1);
    let (d, f) = (&c.items[2], &c.items[5]);
    assert!(near(rule.ink[0], x(d)) && near(rule.ink[2], x(f) + f.advance), "{:?}", rule.ink);
    assert!(rule.ink[3] < 0.0 && rule.ink[1] > -0.3, "{:?}", rule.ink);

    // two of them side by side meet, a space between their words or not
    let two = set(&format!("{NOTO}; text-decoration: \"underline\" 0 3, \"underline\" 3 5"), text);
    let ink = |k: usize| two.items[k].ink;
    assert!(near(ink(6)[2], ink(7)[0]) && near(ink(7)[2], x(&two.items[3]) + two.items[3].advance), "{:?} {:?}", ink(6), ink(7));

    // broken, it is one outline of two pieces
    let two = set(&font("underline", "3 8"), "ab cd\nef");
    let rule = two.items.last().unwrap();
    assert!(near(rule.ink[0], 0.0) && rule.ink[3] - rule.ink[1] > 0.9, "{:?}", rule.ink);
    assert_eq!(two.items.len(), c.items.len());

    // through the letters and over them; two lines, and a wave, are further along
    let through = set(&font("line-through", "0 2"), text).items.pop().unwrap().ink;
    assert!(through[1] > 0.1 && through[3] < 0.5, "{through:?}");
    let over = set(&font("overline", "0 2"), text).items.pop().unwrap().ink;
    assert!(over[1] > 0.7, "{over:?}");
    let under = set(&font("underline", "0 2"), text).items.pop().unwrap().ink;
    let double = set(&font("underline double", "0 2"), text).items.pop().unwrap().ink;
    let wavy = set(&font("underline wavy", "0 2"), text).items.pop().unwrap().ink;
    assert!(near(double[3], under[3]) && double[1] < under[1] - 0.05, "{double:?} {under:?}");
    assert!(wavy[3] - wavy[1] > 2.0 * (under[3] - under[1]), "{wavy:?} {under:?}");
    assert_eq!(set(&font("underline", "2 3"), text).items.len(), 6, "no letter, no line");

    // under H₂O it stays the line's own; along what is raised alone it goes with it
    let style = "text-runs: \"font-size: 0.7; baseline-shift: 0.4\" 1 2";
    let whole = set(&format!("{NOTO}; {style}; text-decoration: \"underline\" 0 3"), "H2O").items.pop().unwrap();
    let alone = set(&format!("{NOTO}; {style}; text-decoration: \"underline\" 1 2"), "H2O").items.pop().unwrap();
    assert!(near(y(&whole), 0.0) && near(y(&alone), 0.4), "{} {}", y(&whole), y(&alone));
    assert!(refused(&font("squiggle", "0 2"), text).contains("an underline, an overline or a line-through"));
}

#[test]
fn a_raised_character_stands_on_the_line_it_is_in() {
    // the LaTeX faces draw these as their figures, raised or lowered
    let right = |i: &Item| x(i) + i.advance;
    for word in ["mc² for all", "H₂O for all", "to ⅐ of all"] {
        let text = format!("{word}\nis the most famous formula");
        let left = set("font-family: \"Palladion Text\"; text-align: left", &text);
        let of = |c: &Content| c.items.iter().filter(|i| (i.source.0 as usize) < word.len()).map(x).collect::<Vec<_>>();
        for (align, share) in [("right", 1.0), ("center", 0.5)] {
            let c = set(&format!("font-family: \"Palladion Text\"; text-align: {align}"), &text);
            let end = left.items.iter().filter(|i| (i.source.0 as usize) < word.len()).map(right).fold(0.0, f32::max);
            for (a, b) in of(&c).iter().zip(of(&left)) {
                assert!((a - b - (c.width - end) * share).abs() < 1e-3, "{word} {align}: {a} {b}");
            }
        }
        // one line under the words, at the baseline's place, and up to the letter that follows a space
        let line = |at: &str| set(&format!("font-family: \"Palladion Text\"; text-decoration: \"underline\" {at}"), word).items.pop().unwrap();
        let (whole, first) = (line(&format!("0 {}", word.chars().count())), line("0 1"));
        assert!(near(whole.ink[1], first.ink[1]) && near(whole.ink[3], first.ink[3]), "{word}: {:?} {:?}", whole.ink, first.ink);
    }
    // within a run it stands on the run's baseline, and by as many of its em
    let style = "text-runs: \"font-size: 0.5; baseline-shift: 0.4\" 1 4";
    let line = |text: &str| set(&format!("font-family: \"Palladion Text\"; {style}; text-decoration: \"underline\" 1 4"), text).items.pop().unwrap();
    let (raised, plain) = (line("ac²d"), line("acbd"));
    assert!(near(raised.ink[1], plain.ink[1]) && near(raised.ink[3], plain.ink[3]), "{:?} {:?}", raised.ink, plain.ink);
}

#[test]
fn letters_are_set_apart_by_the_same_space_whatever_stands_between_them() {
    let text = "AV office To";
    let count = |at: u32| text[..at as usize].chars().count() as f32;
    let plain = set(&format!("{NOTO}; font-feature-settings: \"liga\" 0, \"clig\" 0, \"calt\" 0"), text);
    let of = |more: &str| set(&format!("{NOTO}; letter-spacing: 0.05{more}"), text);
    let wide = of("");
    assert_eq!(wide.items.len(), 10, "no two letters are one glyph");
    for (w, p) in wide.items.iter().zip(&plain.items) {
        assert!(near(x(w), x(p) + 0.05 * count(w.source.0)), "{:?}: {} {}", w.source, x(w), x(p)); // and A and V are kerned
        assert!(near(w.advance, p.advance), "a letter is as wide as it is: {} {}", w.advance, p.advance);
    }
    assert!(near(wide.width, plain.width + 0.05 * 11.0), "{} {}", wide.width, plain.width);
    // Runs in a style of their own part nothing more (but T and o, which are kerned within one), and letters of a larger
    // one stand further apart.
    let parted = of("; text-runs: \"\" 4 6, \"\" 8 9");
    assert!(wide.items.iter().zip(&parted.items).all(|(a, b)| near(x(a), x(b))) && near(wide.width, parted.width));
    let (large, one) = (of("; text-runs: \"font-size: 2\" 3 9"), set(&format!("{NOTO}; letter-spacing: 0.05"), "office"));
    for k in 1..6 {
        assert!(near(x(&large.items[2 + k]) - x(&large.items[2]), 2.0 * x(&one.items[k])), "{k}");
    }
    // A run may say its own, and a feature that is asked for stays.
    let own = of("; text-runs: \"letter-spacing: 0\" 3 9");
    assert_eq!(own.items.len(), set(NOTO, "office").items.len() + 4);
    assert_eq!(set(&format!("{NOTO}; letter-spacing: 0.05; font-feature-settings: \"liga\""), "office").items.len(), set(NOTO, "office").items.len());
    assert_eq!(set(&format!("{NOTO}; letter-spacing: 0"), text).items.iter().map(x).collect::<Vec<_>>(), set(NOTO, text).items.iter().map(x).collect::<Vec<_>>());
    assert!(refused(&format!("{NOTO}; letter-spacing: -1"), text).contains("above -1"));
    assert!(refused(&format!("{NOTO}; letter-spacing: 5pt"), text).contains("a number of em"));
}

#[test]
fn spaced_letters_break_and_line_up_by_their_own_ends() {
    let font = format!("{NOTO}; letter-spacing: 0.2");
    let text = "one two three\nfour";
    let c = set(&font, text);
    // It fits the width it has, and not a hair less; and each line is as wide as it is alone.
    let whole = wrapped(&font, text, Some(c.width));
    assert_eq!(letters(&whole).iter().map(|i| (x(i), y(i))).collect::<Vec<_>>(), letters(&c).iter().map(|i| (x(i), y(i))).collect::<Vec<_>>());
    let broken = wrapped(&font, text, Some(c.width - 0.01));
    assert!(near(broken.width, set(&font, "one two").width), "{} {}", broken.width, set(&font, "one two").width);
    let alone = wrapped(&font, text, Some(set(&font, "one two").width));
    assert!(near(alone.width, broken.width));
    // Centred and at the right, a line ends where its last letter does.
    for (side, share) in [("center", 0.5), ("right", 1.0)] {
        let c = set(&format!("{font}; text-align: {side}"), "wide line\nno");
        let line = set(&font, "no").width;
        assert!(near(x(&c.items[8]), share * (c.width - line)), "{side}: {} {} {line}", x(&c.items[8]), c.width);
    }
    // A line under words ends with the last of them.
    let under = |font: &str, text: &str| set(&format!("{font}; text-decoration: \"underline\" 0 3"), text).items.last().unwrap().ink;
    let (inner, alone) = (under(&font, "one two"), under(&font, "one"));
    assert!(near(inner[2], alone[2]) && near(inner[0], alone[0]), "{inner:?} {alone:?}");
}
