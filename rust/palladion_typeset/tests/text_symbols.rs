//! Symbols in running text (K3.f, C3's choices): characters Unicode decomposes as a raised
//! or lowered form of a base set as that form, and the middle dot at a period's width.
//! Every string here was written for the mechanism it checks.
mod common;
use common::crate_dir;
use palladion_typeset::{Batch, Content, NONE, Output, Request, TextRequest, typeset_batch};

fn one(req: Request) -> (Batch, Content) {
    let b = typeset_batch(&[req]);
    let c = match &b.results[0] {
        Ok(Output::Content(c)) => c.clone(),
        other => panic!("{other:?}"),
    };
    (b, c)
}

fn text(t: &str) -> Content {
    one(Request::Text(TextRequest { text: t, ..Default::default() })).1
}

fn math(t: &str) -> Content {
    one(Request::Math(t)).1
}

/// (source text, x, y, scale) per item.
fn placed<'a>(src: &'a str, c: &Content) -> Vec<(&'a str, f32, f32, f32)> {
    c.items
        .iter()
        .map(|i| {
            let (s, e) = i.source;
            let t = if s == NONE { "?" } else { &src[s as usize..e as usize] };
            (t, i.transform[4], i.transform[5], i.transform[0])
        })
        .collect()
}

fn close(a: f32, b: f32) -> bool {
    (a - b).abs() < 1e-4
}

#[test]
fn a_superscript_character_is_its_base_raised_at_script_size() {
    for (src, offset) in [("x²", 0usize), (r"\text{x²}", 6)] {
        let c = if offset == 0 { text(src) } else { math(src) };
        let p = placed(src, &c);
        assert_eq!(p.iter().map(|p| p.0).collect::<Vec<_>>(), ["x", "²"], "{src}");
        let (x, two) = (p[0], p[1]);
        assert!(close(two.3, 0.7 * x.3), "{src}: script size {p:?}");
        assert!(close(two.2 - x.2, 0.413), "{src}: shift up {p:?}");
        // the source is untouched: the 2 carries the two bytes of ²
        assert_eq!(c.items[1].source, ((offset + 1) as u32, (offset + 3) as u32));
    }
}

#[test]
fn a_subscript_character_is_its_base_lowered_at_script_size() {
    let c = text("H₂O");
    let p = placed("H₂O", &c);
    assert_eq!(p.iter().map(|p| p.0).collect::<Vec<_>>(), ["H", "₂", "O"]);
    assert!(close(p[1].3, 0.7) && close(p[1].2, -0.15), "{p:?}");
    assert!(close(p[2].2, 0.0) && close(p[2].3, 1.0));
}

#[test]
fn a_fraction_character_is_numerator_slash_denominator() {
    for (src, n) in [("⅓", 3), (r"\text{⅓}", 3)] {
        let c = if src.starts_with('\\') { math(src) } else { text(src) };
        let at = src.find('⅓').unwrap() as u32;
        assert_eq!(c.items.len(), n, "{src}");
        assert!(c.items.iter().all(|i| i.source == (at, at + 3)), "{src}: {:?}", c.items);
        let p = placed(src, &c);
        assert!(p[0].2 > 0.3 && close(p[0].3, 0.7) && close(p[1].3, 1.0) && p[2].2 < 0.0, "{src}: {p:?}");
    }
    // the face's own vulgar fractions stay single glyphs
    for f in ["¼", "½", "¾"] {
        let c = text(f);
        assert_eq!(c.items.len(), 1, "{f}");
        assert!(close(c.items[0].transform[0], 1.0));
    }
}

#[test]
fn rewritten_characters_leave_the_rest_of_the_line_in_place() {
    // the words around a script character are set as without it, the script between
    let (plain, scripted) = (text("ab cd"), text("ab² cd"));
    assert!(close(plain.items[0].transform[4], scripted.items[0].transform[4]));
    assert!(close(plain.items[1].transform[4], scripted.items[1].transform[4]));
    assert!(scripted.items[3].transform[4] > plain.items[2].transform[4]);
    assert_eq!(scripted.items[3].source, (5, 6), "c after the two bytes of ²");
}

#[test]
fn the_middle_dot_is_a_period_wide_and_centred() {
    for (weight, italic) in [(400, false), (700, false), (400, true), (700, true)] {
        let req = Request::Text(TextRequest { text: "a·b", weight, italic, ..Default::default() });
        let (b, c) = one(req);
        let dot = &c.items[1];
        let ink = b.outlines[dot.outline as usize].path.bounds_through(dot.transform.map(f64::from)).unwrap();
        let x = f64::from(dot.transform[4]);
        let next = f64::from(c.items[2].transform[4]);
        assert!((next - x - 0.278).abs() < 2e-3, "{weight} {italic}: advance {}", next - x);
        assert!(((ink[0] + ink[2]) / 2.0 - x - 0.139).abs() < 2e-3, "{weight} {italic}: ink {ink:?} at {x}");
    }
    // \text{} sets it the same way; the bullet keeps its width
    let c = math(r"\text{a·b}");
    assert!((c.items[2].transform[4] - c.items[1].transform[4] - 0.278).abs() < 2e-3);
    let c = text("a•b");
    assert!((c.items[2].transform[4] - c.items[1].transform[4] - 0.778).abs() < 2e-3);
}

#[test]
fn a_line_opening_with_a_script_character_keeps_its_baseline() {
    // the origin is the first line's baseline, wherever the first glyph sits
    for wrap in [None, Some(3.0)] {
        let c = one(Request::Text(TextRequest { text: "²a bc de", wrap, ..Default::default() })).1;
        let p = placed("²a bc de", &c);
        assert!(close(p[0].2, 0.413) && close(p[1].2, 0.0), "{wrap:?}: {p:?}");
    }
}

/// The source text of each item, its face and its scale.
fn faces(req: Request, src: &str) -> Vec<(String, String, f32)> {
    let (b, c) = one(req);
    c.items
        .iter()
        .map(|i| {
            let (s, e) = i.source;
            let t = if s == NONE { "?".to_string() } else { src[s as usize..e as usize].to_string() };
            (t, b.outlines[i.outline as usize].font.as_deref().unwrap_or("").to_string(), i.transform[0])
        })
        .collect()
}

#[test]
fn a_line_opening_with_a_marker_is_set_as_written() {
    // Typst's markup reads `- `, `+ `, `= ` (and `==`...), `1. ` at a line's start as a
    // list, an enumeration or a heading; text sets the author's characters, one item each,
    // at a run's start and after a line break, in \text{} and its kin as in Text
    let cases = [
        r"\text{1. One}", r"\text{12. Twelve}", r"\text{- a}", r"\text{+ a}", r"\text{= a}", r"\text{== a}",
        r"\text{=== a}", "\\text{x\n- y}", "\\text{x\n1. y}", "\\text{x\n= y}", "\\text{x\n+ y}",
        r"x \text{- y}", r"\text{A}\text{- B}", r"\text{1. a} + \text{2. b}", r"\textbf{- a}",
        // controls: mid-line, and markers that need no escape
        r"\text{a - b}", r"\text{a 1. b}", r"\text{-a}", r"\text{1.a}", r"\text{/ a: b}",
    ];
    for tex in cases {
        let got = faces(Request::Math(tex), tex);
        let want: String = tex.chars().filter(|c| !c.is_whitespace()).collect::<String>();
        let set: String = got.iter().map(|g| g.0.as_str()).collect();
        let shown: String = want.replace(r"\textbf", "").replace(r"\text", "").replace(['{', '}'], "");
        assert_eq!(set, shown, "{tex:?}: {got:?}");
        for (t, font, scale) in &got {
            let math = matches!(t.as_str(), "x" | "+" if !tex.contains("{+") && !tex.contains("\n+"));
            // a text font: the text face, or one of Computer Modern's (a run set from its TFM)
            assert!(math || font.starts_with("PalladionText-") || font.starts_with("CM"), "{tex:?}: {t} in {font}");
            assert!((scale - 1.0).abs() < 1e-6, "{tex:?}: {t} at {scale}");
        }
    }
    // a Text request's text is never markup
    for t in ["1. One", "- a", "+ a", "= a", "x\n- y", "x\n= y"] {
        let got = faces(Request::Text(TextRequest { text: t, ..Default::default() }), t);
        let set: String = got.iter().map(|g| g.0.as_str()).collect();
        assert_eq!(set, t.replace([' ', '\n'], ""), "{t:?}");
        assert!(got.iter().all(|g| g.1 == "PalladionText-Regular" && (g.2 - 1.0).abs() < 1e-6), "{t:?}: {got:?}");
    }
}

#[test]
fn a_script_character_inside_a_script_scales_with_the_text_around_it() {
    // `\text{a²}` in a superscript: the raised 2 is 0.7 of the script-size a and rises
    // 0.413 of the a's size (absolute lengths would set it at the full text's)
    let c = math(r"x^{\text{a²}}");
    let p = placed(r"x^{\text{a²}}", &c);
    let (a, two) = (p[1], p[2]);
    assert_eq!((a.0, two.0), ("a", "²"), "{p:?}");
    assert!(a.3 < 0.8, "the a is at script size: {p:?}");
    assert!(close(two.3, 0.7 * a.3), "{p:?}");
    assert!(close(two.2 - a.2, 0.413 * a.3), "{p:?}");
}

/// The ranges a text argument starting at byte `at` of a request should set: one per
/// non-space character, TeX's dash ligatures (`--`, `---`) one over their characters.
fn written(body: &str, at: usize) -> Vec<(u32, u32)> {
    let mut out = Vec::new();
    let mut i = 0;
    while i < body.len() {
        let rest = &body[i..];
        let n = if rest.starts_with("---") { 3 } else if rest.starts_with("--") { 2 } else { rest.chars().next().unwrap().len_utf8() };
        if !rest.starts_with(char::is_whitespace) {
            out.push(((at + i) as u32, (at + i + n) as u32));
        }
        i += n;
    }
    out
}

#[test]
fn a_text_run_sets_the_authors_characters_as_written() {
    // Every printable ASCII character that is literal in LaTeX's text mode (not one of
    // \ { } $ & # ^ _ ~ % and not a quote, which TeX ligatures), alone, before a space,
    // before a letter, after a line break and mid-run; then the multi-character openings
    // Typst's markup knows. One item per non-space character, each with its own range and
    // the text face's own glyph for that character (TeX's `--` and `---` their dashes): a
    // substitution that keeps the range (a minus for a hyphen) fails too.
    let bytes = std::fs::read(format!("{}/fonts/PalladionText-Regular.otf", crate_dir())).unwrap();
    let face = ttf_parser::Face::parse(&bytes, 0).unwrap();
    let own = |src: &str| {
        let c = match src {
            "--" => '\u{2013}',
            "---" => '\u{2014}',
            _ => src.chars().next().unwrap(),
        };
        face.glyph_index(c).map(|g| g.0)
    };
    let literal: Vec<char> = (0x21u8..0x7f).map(char::from).filter(|c| !"\\{}$&#^_~%`'".contains(*c)).collect();
    let mut cases: Vec<String> = Vec::new();
    for ch in &literal {
        for body in [format!("{ch}"), format!("{ch} a"), format!("{ch}a"), format!("x\n{ch} a"), format!("a {ch} b"), format!("a{ch}b")] {
            cases.push(body);
        }
    }
    for open in ["- a", "+ a", "/ a: b", "= a", "== a", "1. a", "12. a", "-- a", "--- a", "... a", "-? a", "a-?b", "// a", "a // b",
                 "/* a */ b", "<a> b", "@a b", "*a* b", "a *b* c", "http://a.b c", "a] b", "[a b", "\"a\" b", "a\nb", "-1", "a -1"] {
        cases.push(open.to_string());
    }
    let mut bad = Vec::new();
    for body in &cases {
        let tex = format!(r"\text{{{body}}}");
        let b = typeset_batch(&[Request::Math(&tex)]);
        let c = match &b.results[0] {
            Ok(Output::Content(c)) => c,
            other => {
                bad.push(format!("{tex:?}: {other:?}"));
                continue;
            }
        };
        let got: Vec<_> = c.items.iter().map(|i| i.source).collect();
        let want = written(body, 6);
        if got != want {
            bad.push(format!("{tex:?}: items {got:?}, want {want:?}"));
            continue;
        }
        for (it, &(s, e)) in c.items.iter().zip(&want) {
            let src = &tex[s as usize..e as usize];
            let o = &b.outlines[it.outline as usize];
            // a run set from cmr10's TFM: the character's OT1 code, which is its ASCII code
            // but for the dashes' ligatures
            let ot1 = |src: &str| match src {
                "--" => Some(0o173),
                "---" => Some(0o174),
                _ => Some(u16::from(src.as_bytes()[0])),
            };
            let right = match o.font.as_deref() {
                Some("PalladionText-Regular") => o.glyph == own(src),
                Some("CMR10") => o.glyph == ot1(src),
                _ => false,
            };
            if !right {
                bad.push(format!("{tex:?}: {src:?} set as glyph {:?} of {:?}, want {:?}", o.glyph, o.font, own(src)));
            }
        }
    }
    assert!(bad.is_empty(), "{} of {} cases:\n{}", bad.len(), cases.len(), bad.join("\n"));
}

#[test]
fn whitespace_trimmed_before_a_text_command_is_safe() {
    // the emitter trims the whitespace before a text box; a long run of it once broke the
    // bookkeeping after the element (review of K3.f). (é is TeX's acute over an e: two
    // glyphs.)
    for n in [1, 10, 14, 19, 150] {
        let tex = format!("a{}\\text{{é}}", " ".repeat(n));
        let c = math(&tex);
        assert_eq!(c.items.len(), 3, "{n}");
    }
}

#[test]
fn a_hyphen_before_a_digit_stays_a_hyphen() {
    // Typst's markup reads `-` before a digit at a word's start as a minus sign; TeX's
    // text sets the hyphen the author typed, the glyph `a-b` uses
    let glyph = |tex: &str| {
        let (b, c) = one(Request::Math(tex));
        let it = c.items.iter().find(|i| i.source.0 != NONE && &tex[i.source.0 as usize..i.source.1 as usize] == "-").expect(tex);
        (b.outlines[it.outline as usize].glyph, it.advance)
    };
    for (tex, control) in [
        (r"\text{-1}", r"\text{a-b}"),
        (r"\text{x = -3}", r"\text{a-b}"),
        (r"\text{(-3)}", r"\text{a-b}"),
        (r"\text{a:-1}", r"\text{a-b}"),
        (r"\textbf{-2}", r"\textbf{a-b}"),
    ] {
        assert_eq!(glyph(tex), glyph(control), "{tex}");
    }
}

#[test]
fn a_boxed_argument_sets_the_same_however_it_is_spaced() {
    // `#$ x $` is a block equation in Typst: the frame must not depend on the spaces
    for (spaced, tight) in [(r"\boxed{ x }", r"\boxed{x}"), (r"\boxed{ x + y }", r"\boxed{x + y}"), (r"a = \boxed{ \frac{1}{2} }", r"a = \boxed{\frac{1}{2}}"),
        (r"\boxed{ \textbackslash }", r"\boxed{\textbackslash}"),
    ] {
        let (a, b) = (math(spaced), math(tight));
        assert_eq!((a.width, a.height, a.depth), (b.width, b.height, b.depth), "{spaced}");
        let t = |c: &Content| c.items.iter().map(|i| i.transform).collect::<Vec<_>>();
        assert_eq!(t(&a), t(&b), "{spaced}");
    }
}
