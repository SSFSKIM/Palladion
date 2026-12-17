//! A `Tex` set as LaTeX's paragraph (Y6's `PLD_TS_TEX`), through the public interface,
//! against LaTeX. Every expected value is real LaTeX's under the pinned Manim's template
//! (`\documentclass[preview]{standalone}`, amsmath, amssymb), read with `\showbox` and
//! `\tracingoutput` from the box TeX ships, in pt; the library reports em of 10pt. Text is
//! set from cmr's TFM files, so text widths agree to TeX's printed precision (1e-5 pt);
//! mathematics keeps the math layout, so a formula's box agrees to its own tolerance.
use palladion_typeset::{Batch, Content, NONE, Output, Request, TexRequest, typeset_batch};

fn tex_in(source: &str, environment: &str, markers: &[u32]) -> (Content, Batch) {
    let b = typeset_batch(&[Request::Tex(TexRequest { source, environment, markers })]);
    match &b.results[0] {
        Ok(Output::Content(c)) => (c.clone(), b.clone()),
        other => panic!("{source:?} in {environment:?}: {other:?}"),
    }
}

fn tex(source: &str) -> Content {
    tex_in(source, "center", &[]).0
}

/// pt to the library's em.
fn em(pt: f64) -> f32 {
    (pt / 10.0) as f32
}

fn close(a: f32, b: f32, tol: f32) -> bool {
    (a - b).abs() <= tol
}

/// The items' (font, code) pairs, in order.
fn glyphs(c: &Content, b: &Batch) -> Vec<(String, u16)> {
    c.items
        .iter()
        .map(|i| {
            let o = &b.outlines[i.outline as usize];
            (o.font.as_deref().unwrap_or("").to_string(), o.glyph.unwrap_or(u16::MAX))
        })
        .collect()
}

/// `A\hfil B` in `center`: TeX shares the shortfall among \leftskip, the \hfil and
/// \rightskip (`glue set 110.13887fil`), so the box runs from A's left to B's right with
/// the \hfil's share inside it, not \hsize.
#[test]
fn a_spread_line_keeps_its_inner_gap() {
    let c = tex(r"A\hfil B");
    let (a, gap, b) = (7.50002, 110.13887, 7.08336);
    assert!(close(c.width, em(a + gap + b), 2e-5), "width {}", c.width);
    assert!(close(c.height, em(6.83331), 1e-5) && c.depth == 0.0, "{} {}", c.height, c.depth);
    assert_eq!(c.items.len(), 2);
    assert!(close(c.items[0].transform[4], 0.0, 1e-6), "A at {}", c.items[0].transform[4]);
    assert!(close(c.items[1].transform[4], em(a + gap), 2e-5), "B at {}", c.items[1].transform[4]);
    // one translation: every ink box inside the content's, the origin on the baseline
    assert!(c.items.iter().all(|i| i.ink[0] >= c.ink[0] && i.ink[2] <= c.ink[2]));
    assert!(c.ink[0] >= -0.01 && c.ink[2] <= c.width + 0.01, "{:?}", c.ink);
}

/// A one-word centred label is that word's width (`Hi`: `glue set 167.3611fil` on each
/// side of 345pt, 10.27781pt of H and i), not \hsize.
#[test]
fn a_centred_label_is_its_natural_width() {
    let c = tex("Hi");
    assert!(close(c.width, em(10.27781), 1e-5), "width {}", c.width);
    assert!(close(c.height, em(6.83331), 1e-5), "height {}", c.height);
    // the same in flushleft, flushright and none
    for env in ["flushleft", "flushright", ""] {
        let (d, _) = tex_in("Hi", env, &[]);
        assert!(close(d.width, c.width, 1e-6), "{env:?}: {}", d.width);
        assert!(close(d.items[0].transform[4], 0.0, 1e-6), "{env:?}");
    }
}

/// `minipage}{4cm` keeps LaTeX's box: 4cm wide (113.81102pt), centred on the math axis
/// (`\hbox(5.91666+0.91666)x113.81102` for Hi), its text at its left.
#[test]
fn a_minipage_keeps_its_width() {
    let (c, _) = tex_in("Hi", "minipage}{4cm", &[]);
    assert!(close(c.width, em(113.81102), 1e-5), "width {}", c.width);
    assert!(close(c.height, em(5.91666), 1e-5) && close(c.depth, em(0.91666), 1e-5), "{} {}", c.height, c.depth);
    assert!(close(c.items[0].transform[4], 0.0, 1e-6));
    // the baseline sits 6.83331pt below the box's top: the item 5.91666 - 6.83331 from
    // the reference line
    assert!(close(c.items[0].transform[5], em(5.91666 - 6.83331), 1e-5), "{}", c.items[0].transform[5]);
}

/// A marker ends a ligature as TeX's `\special` does: `fi` is one glyph (cmr10's '014,
/// 5.55557pt), `f` marker `i` two (5.83336pt); Manim's `office` with an `ff` key
/// (markers around ff) sets o, ff, i, c, e (22.50005pt), where unmarked it sets the ffi
/// ligature.
#[test]
fn a_marker_stops_a_ligature() {
    let (c, b) = tex_in("fi", "center", &[]);
    assert_eq!(glyphs(&c, &b), [("CMR10".into(), 0o14)]);
    assert!(close(c.width, em(5.55557), 1e-5));
    assert_eq!(c.items[0].source, (0, 2), "the ligature covers both characters");
    let (c, b) = tex_in("fi", "center", &[1]);
    assert_eq!(glyphs(&c, &b), [("CMR10".into(), u16::from(b'f')), ("CMR10".into(), u16::from(b'i'))]);
    assert!(close(c.width, em(5.83336), 1e-5));
    let (c, b) = tex_in("office", "center", &[1, 3]);
    let codes: Vec<u16> = glyphs(&c, &b).into_iter().map(|g| g.1).collect();
    assert_eq!(codes, [u16::from(b'o'), 0o13, u16::from(b'i'), u16::from(b'c'), u16::from(b'e')]);
    assert!(close(c.width, em(22.50005), 1e-5));
    assert_eq!(c.items[1].source, (1, 3));
    let (c, b) = tex_in("office", "center", &[]);
    let codes: Vec<u16> = glyphs(&c, &b).into_iter().map(|g| g.1).collect();
    assert_eq!(codes, [u16::from(b'o'), 0o16, u16::from(b'c'), u16::from(b'e')]);
}

/// A marker ends a control word: Manim's `\quad` part followed by `cofactors` reads as
/// \quad and the word, where the joined source would be one unknown command.
#[test]
fn a_marker_ends_a_control_word() {
    let src = r"A\quadcofactors";
    let (c, _) = tex_in(src, "center", &[6]);
    // A, the quad's 10.00003pt of glue, then the word
    let text: String = c.items.iter().map(|i| &src[i.source.0 as usize..i.source.1 as usize]).collect();
    assert_eq!(text, "Acofactors");
    assert!(close(c.items[1].transform[4], em(7.50002 + 10.00003), 2e-5), "{}", c.items[1].transform[4]);
    assert!(typeset_batch(&[Request::Tex(TexRequest { source: src, environment: "center", markers: &[] })]).results[0].is_err());
}

/// A marker between two formulas parts their dollars, as Manim's `\special` does:
/// `Tex("$\pi$", "$x$")` is two inline formulas with nothing between them, not `$$`
/// (display mathematics, which a Tex paragraph refuses), and no space either.
#[test]
fn a_marker_parts_two_dollars() {
    let src = r"$\pi$$x$";
    assert!(typeset_batch(&[Request::Tex(TexRequest { source: src, environment: "center", markers: &[] })]).results[0].is_err());
    let (c, _) = tex_in(src, "center", &[0, 5, 8]);
    let (pi, _) = tex_in(r"$\pi$", "center", &[]);
    let (x, _) = tex_in(r"$x$", "center", &[]);
    assert_eq!(c.items.len(), 2);
    assert_eq!((c.items[0].source, c.items[1].source), ((1, 4), (6, 7)));
    assert!(close(c.items[1].transform[4], pi.width, 1e-6), "x at {} after pi's {}", c.items[1].transform[4], pi.width);
    assert!(close(c.width, pi.width + x.width, 1e-6), "width {}", c.width);
}

/// A lone relation between runs of text is its own math list: no math space around it.
/// LaTeX's `\hbox{2. exchange rows $\Rightarrow$ sign flips}` is 129.91685pt; the space
/// after the full stop is the sentence's (4.44444pt), around the arrow the interword
/// 3.33333pt.
#[test]
fn a_lone_relation_takes_no_math_space() {
    let src = r"2. exchange rows $\Rightarrow$ sign flips";
    let c = tex(src);
    // the arrow's own width is the math face's (cmsy10's is 10.00002pt)
    assert!(close(c.width, em(129.91685), em(0.02)), "width {}", c.width);
    let at = |s: &str| {
        let k = src.find(s).unwrap() as u32;
        c.items.iter().position(|i| i.source.0 == k).unwrap()
    };
    let (arrow, sign) = (at(r"\Rightarrow"), at("sign"));
    // the gaps between "rows" and the arrow's box and between its box and "sign" are the
    // interword space: the arrow's box is its advance (cmr10's s is 3.94444pt)
    let rows_end = c.items[at("ws ") + 1].transform[4] + em(3.94444);
    let arrow_x = c.items[arrow].transform[4];
    assert!(close(arrow_x - rows_end, em(3.33333), 2e-4), "{} {}", arrow_x, rows_end);
    let sign_x = c.items[sign].transform[4];
    assert!(close(sign_x - arrow_x, em(10.00002 + 3.33333), em(0.02)), "{sign_x} {arrow_x}");
    // the sentence's space after "2."
    let e_x = c.items[at("exchange")].transform[4];
    assert!(close(e_x, em(5.00002 + 2.77779 + 4.44444), 2e-5), "{e_x}");
}

/// `$…$` is in text style: LaTeX's `\frac{1}{2}` in text is 8.44843pt high and 3.44841pt
/// deep (13.20952 and 6.85951 in display), and `\sum_{i=1}^n i` puts its limits beside
/// the sum, 29.12167pt wide.
#[test]
fn inline_mathematics_is_in_text_style() {
    let c = tex(r"$\frac{1}{2}$");
    assert!(close(c.height, em(8.44843), em(0.3)) && close(c.depth, em(3.44841), em(0.3)), "{} {}", c.height, c.depth);
    assert!(close(c.width, em(6.38612), em(0.2)), "width {}", c.width);
    let c = tex(r"$\sum_{i=1}^n i$");
    assert!(close(c.width, em(29.12167), em(0.5)), "width {}", c.width);
    assert!(close(c.height, em(8.04175), em(0.5)), "height {}", c.height);
}

/// A long Tex wraps at 345pt where LaTeX wraps it: three lines, the second shrunk
/// (`glue set - 0.11528`), baselines 12pt apart.
#[test]
fn a_long_tex_wraps_where_latex_wraps() {
    let src = "Each of the hikers walks at a steady pace along the trail, and the faster one reaches the tower first; how long does the slower one wait at the bottom before the other comes back down to meet her again?";
    let c = tex(src);
    let mut lines: Vec<String> = Vec::new();
    for i in &c.items {
        let l = i.line as usize;
        if lines.len() <= l {
            lines.resize(l + 1, String::new());
        }
        lines[l].push_str(&src[i.source.0 as usize..i.source.1 as usize]);
    }
    assert_eq!(
        lines,
        [
            "Eachofthehikerswalksatasteadypacealongthetrail,andthefasterone",
            "reachesthetowerfirst;howlongdoesthesloweronewaitatthebottombefore",
            "theothercomesbackdowntomeetheragain?",
        ]
    );
    // baselines 12pt apart
    let y = |l: u32| c.items.iter().find(|i| i.line == l).unwrap().transform[5];
    assert!(close(y(0) - y(1), 1.2, 1e-5) && close(y(1) - y(2), 1.2, 1e-5));
    // the shrunk line fills the 345pt; the box is the widest line
    assert!(close(c.width, em(345.0), 1e-4), "width {}", c.width);
    assert!(close(c.depth, em(24.0 + 1.94444), 1e-5), "depth {}", c.depth);
    // display order is line-major
    assert!(c.items.windows(2).all(|w| w[0].line <= w[1].line));
}

/// The tree: the paragraph, its text runs and words, each formula with its math tree;
/// every glyph's node holds its source.
#[test]
fn the_tree_holds_runs_words_and_formulas() {
    let src = r"the $x$ and \textbf{bold words}";
    let c = tex(src);
    let kinds: Vec<&str> = c.syntax.iter().map(|n| n.kind).collect();
    assert_eq!(kinds[0], "TexParagraph");
    assert_eq!((c.syntax[0].start, c.syntax[0].end), (0, src.len() as u32));
    assert!(kinds.contains(&"Formula") && kinds.contains(&"TextRun") && kinds.contains(&"Word"), "{kinds:?}");
    for (i, n) in c.syntax.iter().enumerate().skip(1) {
        assert!((n.parent as usize) < i, "pre-order");
    }
    let words: Vec<&str> =
        c.syntax.iter().filter(|n| n.kind == "Word").map(|n| &src[n.start as usize..n.end as usize]).collect();
    assert_eq!(words, ["the", "and", "bold", "words"]);
    let formula = c.syntax.iter().position(|n| n.kind == "Formula").unwrap();
    assert_eq!(&src[c.syntax[formula].start as usize..c.syntax[formula].end as usize], "$x$");
    // the formula's math root sits under it, over the body
    let root = c.syntax.iter().position(|n| n.parent == formula as u32).unwrap();
    assert_eq!(&src[c.syntax[root].start as usize..c.syntax[root].end as usize], "x");
    for it in &c.items {
        assert_ne!(it.node, NONE);
        let n = &c.syntax[it.node as usize];
        if n.start != NONE {
            assert!(n.start <= it.source.0 && it.source.1 <= n.end, "{it:?} under {n:?}");
        }
    }
}

/// Environments LaTeX would set differently are refused by name, and so is a marker that
/// is not a character boundary.
#[test]
fn an_unknown_environment_is_refused_by_name() {
    let r = typeset_batch(&[Request::Tex(TexRequest { source: "x", environment: "tabular}{l", markers: &[] })]);
    let e = r.results[0].as_ref().unwrap_err();
    assert!(e.message.contains("tabular"), "{}", e.message);
    let r = typeset_batch(&[Request::Tex(TexRequest { source: "é", environment: "center", markers: &[1] })]);
    assert!(r.results[0].is_err());
}

/// A marker after the paragraph's last space keeps the space, as the `\special` after it
/// keeps TeX from removing it: Manim's part `"b "` leaves its space on the line (LaTeX's
/// centred line is `glue set 168.05556fil` for `b ` then the marker, against 169.72221
/// without it), so the line's ink sits half a space left of where it would.
#[test]
fn a_marker_keeps_the_last_space() {
    let (plain, _) = tex_in("a\\\\b ", "center", &[]);
    let (marked, _) = tex_in("a\\\\b ", "center", &[5]);
    // the first line is the union's widest: the second, b and its kept space, is centred
    // half a space further left
    let x = |c: &Content| c.items[1].transform[4] - c.items[0].transform[4];
    assert!(close(x(&plain) - x(&marked), em(3.33333 / 2.0), 2e-5), "{} {}", x(&plain), x(&marked));
}

/// With no environment the document ends inside the paragraph, and standalone's preview
/// sets its last line again at its natural width: `A\hfil B` is 14.58337pt, the \hfil
/// empty; an earlier line keeps its glue (`Hi\\ there`: Hi's line 345pt, there's 22.25003).
#[test]
fn no_environment_sets_the_last_line_at_its_natural_width() {
    let (c, _) = tex_in(r"A\hfil B", "", &[]);
    assert!(close(c.width, em(14.58337), 1e-5), "width {}", c.width);
    assert!(close(c.items[1].transform[4], em(7.50002), 1e-5));
    let (c, _) = tex_in(r"Hi\\ there", "", &[]);
    assert_eq!(c.items.iter().map(|i| i.line).max(), Some(1));
    assert!(close(c.width, em(22.25003), 1e-5), "width {}", c.width);
}

/// Accents, fonts and sizes as LaTeX sets them: `caf\'e` is c a f, TeX's \accent (a kern of
/// -0.27779pt, the acute, a kern of -4.72223pt) and e, 16.94447pt, and `café` the same;
/// `\textit{Recipe}` takes its italic correction (28.49004pt); `\textbf{Hi} \large Hi
/// \textsc{Hi} \texttt{Hi}` is 61.17628pt in cmbx10, cmr12, cmcsc10 at 12pt and cmtt12.
#[test]
fn accents_fonts_and_sizes_are_latexs() {
    for src in [r"caf\'e", "café"] {
        let (c, b) = tex_in(src, "center", &[]);
        assert!(close(c.width, em(16.94447), 2e-5), "{src}: width {}", c.width);
        assert_eq!(glyphs(&c, &b)[3], ("CMR10".into(), 0o23), "{src}: the acute");
        assert!(close(c.items[3].transform[4], em(4.44446 + 5.00002 + 3.05557 - 0.27779), 2e-5), "{src}");
    }
    let c = tex(r"\textit{Recipe}");
    assert!(close(c.width, em(28.49004), 2e-5), "width {}", c.width);
    let (c, b) = tex_in(r"\textbf{Hi} \large Hi \textsc{Hi} \texttt{Hi}", "center", &[]);
    assert!(close(c.width, em(61.17628), 5e-5), "width {}", c.width);
    let fonts: Vec<String> = glyphs(&c, &b).into_iter().map(|g| g.0).collect();
    assert_eq!(fonts, ["CMBX10", "CMBX10", "CMR12", "CMR12", "CMCSC10", "CMCSC10", "CMTT12", "CMTT12"]);
    // a glyph's outline is in its font's design size: cmr12 at 12pt is drawn at 1.2 em,
    // cmcsc10 at 12pt magnified as LaTeX magnifies it
    assert!(close(c.items[2].transform[0], 1.2, 1e-6) && close(c.items[4].transform[0], 1.2, 1e-6));
}

/// LaTeX's escapes of characters OT1 has no slot for set as LaTeX sets them: `\$` is a
/// dollar (`cost \$5`, 30.60992pt; LaTeX takes it from TS1's tcrm1000, 4.99878pt wide, and
/// we from cmr10, 5.00002pt, so 0.00124pt wider); `\_`, `\{`, `\}` and `\textbackslash` come from
/// mathematics (`a\_b \{x\} \textbackslash`, 41.1001pt); `\textasciicircum` and
/// `\textasciitilde` are accents over nothing (`x\textasciicircum y\textasciitilde`,
/// 20.55563pt).
#[test]
fn escaped_characters_are_set() {
    for (src, w, tol) in [
        (r"cost \$5", 30.60992, 1.3e-3),
        (r"a\_b \{x\} \textbackslash", 41.1001, 2e-2), // the math pieces to their own tolerance
        (r"x\textasciicircum y\textasciitilde", 20.55563, 2e-4),
    ] {
        // tolerances in pt
        let c = tex(src);
        assert!(close(c.width, em(w), em(tol)), "{src}: {} against {}", c.width * 10.0, w);
    }
}

/// A formula takes the size in force: `{\Huge Area $x^2$}` is 78.94783pt, `Area` 47.58144pt
/// of it. Its formula is the 10pt one scaled whole, 1.5pt wider than LaTeX's, whose math
/// sizes at `\Huge` (`\DeclareMathSizes`) are not modelled; set at 10pt it was 18pt short.
#[test]
fn a_formula_takes_the_size_in_force() {
    let c = tex(r"{\Huge Area $x^2$}");
    assert!(close(c.width, em(78.94783), em(2.0)), "{}", c.width * 10.0);
}

/// A marker inside a run of spaces: TeX reads the spaces on each side of the `\special` as
/// tokens of their own (`one \special{x} two`, 37.22226pt: two interword spaces), and a
/// control word ended by a marker does not take the space after it (`A\quad\special{x} B`,
/// 27.91672pt).
#[test]
fn a_marker_in_spaces_keeps_each_side() {
    let (c, _) = tex_in("one  two", "center", &[0, 4, 8]);
    assert!(close(c.width, em(37.22226), 2e-5), "{}", c.width * 10.0);
    let (c, _) = tex_in(r"A\quad B", "center", &[0, 6, 8]);
    assert!(close(c.width, em(27.91672), 2e-5), "{}", c.width * 10.0);
}

/// A control word takes the line's end after it, not the blank line that follows: TeX
/// ends the paragraph there (`A\quad` then a blank line then `B` sets two lines).
#[test]
fn a_blank_line_after_a_control_word_ends_the_paragraph() {
    for src in ["A\\quad\n\nB", "A\\quad\n  \nB"] {
        let c = tex(src);
        let lines: std::collections::BTreeSet<u32> = c.items.iter().map(|i| i.line).collect();
        assert_eq!(lines.len(), 2, "{src:?}: {:?}", c.items.iter().map(|i| i.line).collect::<Vec<_>>());
    }
}
