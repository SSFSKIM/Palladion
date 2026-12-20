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
    // cmr10's interword space, 3.33334pt
    let space = gap(r"\text{a b}");
    assert!(close(space, 0.333334), "{space}");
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
        (r"\text{\S 2 \P \textdagger\textbullet\textperiodcentered}", "§2 ¶†•·"),
    ] {
        let (c, p) = (math(tex), plain(chars));
        assert_eq!(c.items.len(), p.items.len(), "{tex}");
        for (a, b) in c.items.iter().zip(&p.items) {
            assert!(close(a.transform[4], b.transform[4]) && a.advance == b.advance, "{tex}: {:?} {:?}", a, b);
        }
    }
    // characters of the OT1 text fonts at LaTeX's origins (latex + dvisvgm), y up: the
    // dashes, \AA as TeX's ring accent raised over A, and \o, \ss, \ae their own characters
    for (tex, want) in [
        (r"\text{a\textemdash b\textendash c}", &[(0.0, 0.0), (0.5, 0.0), (1.5, 0.0), (2.05556, 0.0), (2.55556, 0.0)][..]),
        (r"\text{\AA\o\ss\ae}", &[(0.0, 0.17681), (0.0, 0.0), (0.75, 0.0), (1.25, 0.0), (1.75001, 0.0)]),
    ] {
        let c = math(tex);
        let mut got: Vec<(u32, f32, f32)> = c.items.iter().map(|i| (i.source.0, i.transform[4], i.transform[5])).collect();
        got.sort_by(|a, b| a.0.cmp(&b.0).then(b.2.total_cmp(&a.2)));
        // from the glyph LaTeX puts at (0, 0): the first on the baseline
        let at = want.iter().position(|w| *w == (0.0, 0.0)).unwrap().min(got.len() - 1);
        let (x0, y0) = (got[at].1, got[at].2);
        let got: Vec<(f32, f32)> = got.iter().map(|g| (g.1 - x0, g.2 - y0)).collect();
        assert!(
            got.len() == want.len() && got.iter().zip(want).all(|(g, w)| close(g.0, w.0 as f32) && close(g.1, w.1 as f32)),
            "{tex}: {got:?} against {want:?}"
        );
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
fn text_accents_sit_over_their_letter_as_latexs() {
    // each glyph's origin from the first's (latex + dvisvgm, Manim's template): TeX's
    // \accent centres the accent over the letter by their widths and the font's slant
    for (tex, want) in [
        (r"\text{Ch\^ateau}", &[0.0, 0.72222, 1.27778, 1.27778, 1.77778, 2.16667, 2.61112, 3.11112][..]),
        (r"\text{fa\c{c}ade}", &[0.0, 0.30556, 0.80556, 0.80556, 1.25001, 1.75001, 2.30557]),
        (r#"\text{na\"\i ve}"#, &[0.0, 0.55556, 0.94445, 1.05556, 1.33334, 1.83334]),
        (r"\text{\'el\`eve}", &[0.0, 0.02778, 0.47222, 0.72222, 0.75, 1.19445, 1.69445]),
        (r"\text{\~n\=o}", &[0.0, -0.02778, 0.52778, 0.52778]),
    ] {
        let c = math(tex);
        let mut got: Vec<(u32, f32)> = c.items.iter().map(|i| (i.source.0, i.transform[4])).collect();
        got.sort_by(|a, b| a.0.cmp(&b.0).then(a.1.total_cmp(&b.1)));
        let got: Vec<f32> = got.iter().map(|g| g.1 - got[0].1).collect();
        assert!(got.len() == want.len() && got.iter().zip(want).all(|(g, w)| close(*g, *w as f32)), "{tex}: {got:?} against {want:?}");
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
        ["CMR9", "CMR10", "CMBX10", "CMR10", "CMTI10", "CMR10"]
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
        if typst.contains("pldn-tbox") {
            // set from the text font's TFM metrics: the two letters, and between them at
            // most three characters (an ellipsis), each from the command
            let (_, c) = batch(&tex);
            let set: Vec<&str> = c.items.iter().map(|i| &tex[i.source.0 as usize..i.source.1 as usize]).collect();
            let between = &set[1.min(set.len())..set.len().saturating_sub(1)];
            assert!(
                set.first() == Some(&"a") && set.last() == Some(&"b") && between.len() <= 3 && between.iter().all(|s| s.starts_with('\\')),
                "{tex} is set as {set:?}"
            );
            checked += 1;
            continue;
        }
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
fn an_accented_letter_is_its_accent_and_its_letter() {
    // TeX's \accent: the accent's character, the command's, then the letter's own
    let tex = r"\text{fa\c{c}ade \^a}";
    let c = math(tex);
    let src: Vec<&str> = xs(tex, &c).iter().map(|p| p.0).collect();
    assert_eq!(src, ["f", "a", r"\c{c}", "c", "a", "d", "e", r"\^a", "a"]);
    // an accent alone is its character, and leaves the letter before it alone (LaTeX's
    // box: the ^ at 1.55556 em, cmr10's 0.5 em wide)
    let tex = r"\text{a\~{}b\^{}}";
    let c = math(tex);
    assert_eq!(xs(tex, &c).iter().map(|p| p.0).collect::<Vec<_>>(), ["a", r"\~{}", "b", r"\^{}"]);
    assert!(close(c.width, 2.05556), "{}", c.width);
}

#[test]
fn spacing_is_kept_through_a_line_end_and_absolute_lengths_stay_absolute() {
    // a control word's line end and the next line's indentation are skipped, as TeX skips them
    assert!(close(gap("\\text{a\\quad\n   b}"), 1.0));
    // 10pt is 10pt in small type; 1em is the small font's quad (cmr9's, 9.25pt)
    assert!(close(gap(r"\text{\small a\hspace{10pt}b}"), 1.0));
    assert!(close(gap(r"\text{\small a\hspace{1em}b}"), 0.925));
}

#[test]
fn series_and_shape_commands_select_rather_than_toggle() {
    for (tex, want) in [
        (r"\text{\itshape a\textit{b}}", ["CMTI10", "CMTI10"]),
        (r"\text{\textbf{a\mdseries b}}", ["CMBX10", "CMR10"]),
        (r"\text{\bfseries a\rmfamily b}", ["CMBX10", "CMBX10"]),
        (r"\text{\textit{a\textup{b}}}", ["CMTI10", "CMR10"]),
    ] {
        let (b, c) = batch(tex);
        let fonts: Vec<&str> = c.items.iter().map(|i| b.outlines[i.outline as usize].font.as_deref().unwrap()).collect();
        assert_eq!(fonts, want, "{tex}");
    }
    // \emph toggles, as LaTeX's does
    let (b, c) = batch(r"\text{\itshape a\emph{b}}");
    assert_eq!(b.outlines[c.items[1].outline as usize].font.as_deref(), Some("CMR10"));
}

#[test]
fn math_only_syntax_in_text_is_refused_or_set_as_text() {
    let b = typeset_batch(&[Request::Math(r"\text{\left(x\right)}")]);
    assert!(matches!(&b.results[0], Err(e) if e.kind == ErrorKind::Convert), "{:?}", b.results[0]);
    // a line break in a run of text inside a matrix cell is the run's, not the matrix's
    let tex = r"\begin{matrix}\text{a\\b}\end{matrix}";
    assert_eq!(xs(tex, &math(tex)).iter().map(|p| p.0).collect::<Vec<_>>(), ["a", "b"]);
}
