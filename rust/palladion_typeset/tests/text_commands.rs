//! Commands in running text (`\text{…}`, a `Tex`'s text runs) set as LaTeX's text mode
//! sets them: spaces at their widths, escapes and symbols as their characters, accents
//! composed, font declarations to the end of their group. mitex's specification names
//! math-mode values for most of these; set in a run of text, those names would be letters
//! (`\ ` was "thick", `\#` "hash", `\quad` "quad"). Every string here was written for the
//! mechanism it checks.
use palladion_typeset::{Batch, Content, ErrorKind, Output, Request, TextRequest, typeset_batch};

fn batch(tex: &str) -> (Batch, Content) {
    let b = typeset_batch(&[Request::Math(tex)]);
    let c = match &b.results[0] {
        Ok(Output::Content(c)) => c.clone(),
        other => panic!("{tex}: {other:?}"),
    };
    (b, c)
}

fn math(tex: &str) -> Content {
    batch(tex).1
}

fn plain(t: &str) -> Content {
    match typeset_batch(&[Request::Text(TextRequest { text: t, ..Default::default() })]).results.remove(0) {
        Ok(Output::Content(c)) => c,
        other => panic!("{t}: {other:?}"),
    }
}

/// The x of each item, and its source text.
fn xs<'a>(tex: &'a str, c: &Content) -> Vec<(&'a str, f32)> {
    c.items.iter().map(|i| (&tex[i.source.0 as usize..i.source.1 as usize], i.transform[4])).collect()
}

fn close(a: f32, b: f32) -> bool {
    (a - b).abs() < 2e-4
}

/// Where `b` starts after `a` ends in `\text{a…b}`: the space the command between them sets.
fn gap(tex: &str) -> f32 {
    let c = math(tex);
    let a = &c.items[0];
    let b = c.items.last().unwrap();
    b.transform[4] - (a.transform[4] + a.advance)
}

#[test]
fn spaces_take_latexs_text_widths() {
    // Palladion Text's space, cmr10's 3.33334pt to the face's unit
    let space = gap(r"\text{a b}");
    assert!(close(space, 0.333), "{space}");
    // control space and tie are the interword space; a control word's own trailing
    // spaces are skipped, as TeX's tokenizer skips them
    for (tex, want) in [
        (r"\text{a\ b}", space),
        (r"\text{a~b}", space),
        (r"\text{a\ \ b}", 2.0 * space),
        (r"\text{a\,b}", 1.0 / 6.0),
        (r"\text{a\thinspace b}", 1.0 / 6.0),
        (r"\text{a\!b}", -1.0 / 6.0),
        (r"\text{a\:b}", 2.0 / 9.0),
        (r"\text{a\;b}", 5.0 / 18.0),
        (r"\text{a\enspace b}", 0.5),
        (r"\text{a\quad b}", 1.0),
        (r"\text{a\qquad b}", 2.0),
        (r"\text{a \quad b}", space + 1.0),
        (r"\text{a\hspace{1cm}b}", 72.27 / 2.54 / 10.0),
    ] {
        let g = gap(tex);
        assert!(close(g, want), "{tex}: {g}, want {want}");
    }
}

#[test]
fn a_space_after_a_sentence_end_or_a_colon_is_wider() {
    // TeX's space factor under \nonfrenchspacing: after `.`, `?`, `!` (3000) and `:`
    // (2000) a space takes the font's extra space too (cmr10's 1.11111pt); not after an
    // uppercase letter's period, which LaTeX reads as an abbreviation, nor a control space
    let space = gap(r"\text{a b}");
    let extra = 1.0 / 9.0;
    for (tex, from, want) in [
        (r"\text{a. b}", ".", space + extra),
        (r"\text{a? b}", "?", space + extra),
        (r"\text{a: b}", ":", space + extra),
        (r"\text{a; b}", ";", space),
        (r"\text{a.) b}", ")", space + extra),
        (r"\text{A. b}", ".", space),
        (r"\text{a.\ b}", ".", space),
    ] {
        let c = math(tex);
        let p = c.items.iter().find(|i| &tex[i.source.0 as usize..i.source.1 as usize] == from).unwrap();
        let b = c.items.last().unwrap();
        let g = b.transform[4] - (p.transform[4] + p.advance);
        assert!(close(g, want), "{tex}: {g}, want {want}");
    }
    // a line's end is a space, the wider one after a sentence's end
    let c = math("\\text{a.\nb}");
    let (p, b) = (&c.items[1], c.items.last().unwrap());
    assert!(close(b.transform[4] - (p.transform[4] + p.advance), space + extra));
    // a space then a line's end are one space
    let c = math("\\text{a. \nb}");
    let (p, b) = (&c.items[1], c.items.last().unwrap());
    assert!(close(b.transform[4] - (p.transform[4] + p.advance), space + extra));
    // a box of text starts at the normal space factor: `\text{a.}` ends one run, and the
    // space opening the next is the interword one
    let c = math(r"\text{a.}x\text{ b}");
    let x = c.items.iter().find(|i| i.source.0 == 9).unwrap();
    let b = c.items.last().unwrap();
    assert!(close(b.transform[4] - (x.transform[4] + x.advance), space), "{:?}", xs(r"\text{a.}x\text{ b}", &c));
}

#[test]
fn escapes_and_text_symbols_are_their_characters() {
    // the same glyphs as the characters typed into a text request, at the same places
    for (tex, chars) in [
        (r"\text{\#16 \% \& \$3 \_ \{x\}}", "#16 % & $3 _ {x}"),
        (r"\text{a\textemdash b\textendash c}", "a—b–c"),
        (r"\text{\S 2 \P \textdagger\textbullet\textperiodcentered}", "§2 ¶†•·"),
        (r"\text{\AA\o\ss\ae}", "Åøßæ"),
    ] {
        let (c, p) = (math(tex), plain(chars));
        assert_eq!(c.items.len(), p.items.len(), "{tex}");
        for (a, b) in c.items.iter().zip(&p.items) {
            assert!(close(a.transform[4], b.transform[4]) && a.advance == b.advance, "{tex}: {:?} {:?}", a, b);
        }
    }
    // LaTeX's text ellipsis: three periods, each followed by a kern of 1/6 em
    let tex = r"\text{a\ldots b}";
    let c = math(tex);
    let p = xs(tex, &c);
    assert_eq!(p.iter().map(|p| p.0).collect::<Vec<_>>(), ["a", r"\ldots", r"\ldots", r"\ldots", "b"]);
    let period = c.items[1].advance;
    for k in 1..4 {
        let want = c.items[k].transform[4] + period + 1.0 / 6.0;
        assert!(close(c.items[k + 1].transform[4], want), "{p:?}");
    }
}

#[test]
fn text_accents_compose_with_their_letter() {
    for (tex, chars) in [
        (r"\text{Ch\^ateau}", "Château"),
        (r"\text{fa\c{c}ade}", "façade"),
        (r#"\text{na\"\i ve}"#, "naïve"),
        (r"\text{\'el\`eve}", "élève"),
        (r"\text{\~n\=o}", "ñō"),
    ] {
        let (c, p) = (math(tex), plain(chars));
        assert!(close(c.width, p.width), "{tex}: {} against {}", c.width, p.width);
    }
    // in mathematics LaTeX refuses a text accent
    let b = typeset_batch(&[Request::Math(r"\c{x}")]);
    assert!(matches!(&b.results[0], Err(e) if e.kind == ErrorKind::Convert), "{:?}", b.results[0]);
}

#[test]
fn font_declarations_end_with_their_group() {
    let tex = r"\text{{\small a}a{\bf a}a{\itshape a}a}";
    let (b, c) = batch(tex);
    let font = |i: usize| b.outlines[c.items[i].outline as usize].font.as_deref().unwrap().to_string();
    let scale = |i: usize| c.items[i].transform[0];
    assert!(close(scale(0), 0.9) && close(scale(1), 1.0), "{:?}", c.items);
    assert_eq!(
        (0..6).map(font).collect::<Vec<_>>(),
        [
            "PalladionText-Regular",
            "PalladionText-Regular",
            "PalladionText-Bold",
            "PalladionText-Regular",
            "PalladionText-Italic",
            "PalladionText-Regular"
        ]
    );
    // a size is absolute, as LaTeX's are
    assert!(close(math(r"\text{{\small\small a}}").items[0].transform[0], 0.9));
}

/// The text a Typst markup string sets: its markup with every embedded call's head
/// (`#h(1em);`, `#set text(…);`, `#textmath[`) and escape backslash removed.
fn markup_text(typst: &str) -> String {
    let b = typst.as_bytes();
    let ident = |mut i: usize| {
        while i < b.len() && (b[i].is_ascii_alphanumeric() || b[i] == b'.' || b[i] == b'_' || b[i] == b'-') {
            i += 1;
        }
        i
    };
    let (mut out, mut i) = (String::new(), 0);
    while i < b.len() {
        match b[i] {
            b'#' => {
                let start = i + 1;
                i = ident(start);
                if matches!(&typst[start..i], "set" | "show") && b.get(i) == Some(&b' ') {
                    i = ident(i + 1);
                }
                if b.get(i) == Some(&b'(') {
                    let mut depth = 0;
                    while i < b.len() {
                        depth += match b[i] {
                            b'(' => 1,
                            b')' => -1,
                            _ => 0,
                        };
                        i += 1;
                        if depth == 0 {
                            break;
                        }
                    }
                }
            }
            b'\\' | b'[' | b']' | b';' => i += 1,
            _ => {
                let c = typst[i..].chars().next().unwrap();
                out.push(c);
                i += c.len_utf8();
            }
        }
    }
    out
}

/// Every command of the parser's specification that takes no argument, set in a run of
/// text, either sets what LaTeX's text mode sets or is refused: its math-mode name never
/// reaches the text as letters.
#[test]
fn no_command_sets_its_math_name_as_text() {
    assert_eq!(markup_text(r"#textmath[a#set text(size: 9pt);#h(1.0em);\. b];"), "a. b");
    let spec: serde_json::Value = serde_json::from_str(include_str!("../mitex-specs/default-spec.json")).unwrap();
    let mut checked = 0;
    for (name, shape) in spec["commands"].as_object().unwrap() {
        let kind = shape["kind"].as_str().unwrap();
        let no_args = matches!(kind, "sym" | "alias-sym") || shape["args"]["pattern"]["kind"] == "none";
        if !no_args || !name.chars().all(|c| c.is_ascii_alphabetic()) {
            continue;
        }
        let tex = format!(r"\text{{a\{name} b}}");
        let Ok(typst) = palladion_typeset::debug_typst(&tex) else { continue };
        // what the run sets is the two letters around the command and at most the three
        // characters of an ellipsis between them
        // (a symbol's text-presentation selector is no character of its own)
        let set: String = markup_text(&typst)
            .chars()
            .filter(|c| !c.is_whitespace() && *c != '~' && !('\u{fe00}'..='\u{fe0f}').contains(c))
            .collect();
        // (`\iffalse` skips to its `\fi`, the rest of the run)
        let between = set.strip_prefix('a').map(|s| s.strip_suffix('b').unwrap_or(s));
        let between = between.unwrap_or_else(|| panic!("{tex} is set as {typst}"));
        // a named operator (`\sin`, `\bmod`) is its name, as LaTeX's recovery sets it in math;
        // anything else is a symbol's character or two (`::≈` of `\Colonapprox`)
        let op = between.replace("\u{2009}", "");
        let operator = op == *name || shape["alias"].as_str() == Some(op.as_str());
        assert!(operator || between.chars().count() <= 3 && !between.chars().any(|c| c.is_ascii_alphabetic()) || between == "...",
            "{tex} is set as {typst}");
        checked += 1;
    }
    assert!(checked > 500, "{checked} commands");
}

#[test]
fn an_accented_letter_is_its_commands_glyph() {
    let tex = r"\text{fa\c{c}ade \^a}";
    let c = math(tex);
    let src: Vec<&str> = xs(tex, &c).iter().map(|p| p.0).collect();
    assert_eq!(src, ["f", "a", r"\c{c}", "a", "d", "e", r"\^a"]);
    // an accent alone is its spacing form, and leaves the letter before it alone
    let tex = r"\text{a\~{}b\^{}}";
    let (c, p) = (math(tex), plain("a\u{02DC}b\u{02C6}"));
    assert_eq!(xs(tex, &c).iter().map(|p| p.0).collect::<Vec<_>>(), ["a", r"\~{}", "b", r"\^{}"]);
    assert!(close(c.width, p.width), "{} against {}", c.width, p.width);
}

#[test]
fn spacing_is_kept_through_a_line_end_and_absolute_lengths_stay_absolute() {
    // a control word's line end and the next line's indentation are skipped, as TeX skips them
    assert!(close(gap("\\text{a\\quad\n   b}"), 1.0));
    // 10pt is 10pt in small type; 1em is the small font's
    assert!(close(gap(r"\text{\small a\hspace{10pt}b}"), 1.0));
    assert!(close(gap(r"\text{\small a\hspace{1em}b}"), 0.9));
}

#[test]
fn series_and_shape_commands_select_rather_than_toggle() {
    for (tex, want) in [
        (r"\text{\itshape a\textit{b}}", ["PalladionText-Italic", "PalladionText-Italic"]),
        (r"\text{\textbf{a\mdseries b}}", ["PalladionText-Bold", "PalladionText-Regular"]),
        (r"\text{\bfseries a\rmfamily b}", ["PalladionText-Bold", "PalladionText-Bold"]),
        (r"\text{\textit{a\textup{b}}}", ["PalladionText-Italic", "PalladionText-Regular"]),
    ] {
        let (b, c) = batch(tex);
        let fonts: Vec<&str> = c.items.iter().map(|i| b.outlines[i.outline as usize].font.as_deref().unwrap()).collect();
        assert_eq!(fonts, want, "{tex}");
    }
    // \emph toggles, as LaTeX's does
    let (b, c) = batch(r"\text{\itshape a\emph{b}}");
    assert_eq!(b.outlines[c.items[1].outline as usize].font.as_deref(), Some("PalladionText-Regular"));
}

#[test]
fn math_only_syntax_in_text_is_refused_or_set_as_text() {
    let b = typeset_batch(&[Request::Math(r"\text{\left(x\right)}")]);
    assert!(matches!(&b.results[0], Err(e) if e.kind == ErrorKind::Convert), "{:?}", b.results[0]);
    // a line break in a run of text inside a matrix cell is the run's, not the matrix's
    let tex = r"\begin{matrix}\text{a\\b}\end{matrix}";
    assert_eq!(xs(tex, &math(tex)).iter().map(|p| p.0).collect::<Vec<_>>(), ["a", "b"]);
}
