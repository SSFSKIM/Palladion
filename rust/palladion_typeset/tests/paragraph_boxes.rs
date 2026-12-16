//! LaTeX's paragraph boxes (`\parbox`, `minipage`) through the public interface: their size
//! and reference line, forced breaks and skips, what each glyph reports as its source, and
//! what is refused by name. Expected sizes are LaTeX's (`\showbox` under the pinned Manim's
//! template), in em of 10pt; ours differ from them by what a glyph's ink overshoots the
//! height cmr's metrics give it (`paragraph::tests::line_breaks_land_where_latexs_do` sets
//! the owner's own boxes against LaTeX's lines).
use palladion_typeset::{Content, NONE, Output, Request, typeset_batch};

fn typeset(tex: &str) -> Result<Content, String> {
    let b = typeset_batch(&[Request::Math(tex)]);
    match b.results.into_iter().next().unwrap() {
        Ok(Output::Content(c)) => Ok(c),
        Ok(other) => panic!("{tex}: {other:?}"),
        Err(e) => Err(e.message),
    }
}

fn content(tex: &str) -> Content {
    typeset(tex).unwrap_or_else(|e| panic!("{tex}: {e}"))
}

/// The distinct baselines of a content's glyphs that are letters, top first (y down, em).
fn baselines(c: &Content, tex: &str) -> Vec<f32> {
    let mut ys: Vec<f32> = c
        .items
        .iter()
        .filter(|i| i.source.0 != NONE && tex[i.source.0 as usize..i.source.1 as usize].chars().all(|c| c.is_ascii_lowercase()))
        .map(|i| -i.transform[5])
        .collect();
    ys.sort_by(f32::total_cmp);
    ys.dedup_by(|a, b| (*a - *b).abs() < 1e-3);
    ys
}

fn close(a: f32, b: f32, tol: f32) -> bool {
    (a - b).abs() <= tol
}

#[test]
fn the_reference_line_follows_the_position() {
    // two lines of a justified paragraph, 3cm wide: [t] is a \vtop, [b] a \vbox, the
    // default a \vcenter on the math axis (2.5pt)
    let body = "{3cm}{one two three four five six seven}";
    for (pos, h, d) in [("[t]", 0.694, 1.2), ("[b]", 1.894, 0.0), ("", 1.197, 0.697)] {
        let c = content(&format!("\\text{{\\parbox{pos}{body}}}"));
        assert!(close(c.width, 8.5358, 1e-3), "{pos}: width {}", c.width);
        assert!(close(c.height, h, 0.015) && close(c.depth, d, 0.015), "{pos}: {}+{} against LaTeX's {h}+{d}", c.height, c.depth);
    }
}

#[test]
fn forced_breaks_end_lines_and_add_their_skip() {
    // `\\[6pt]`: the next baseline \baselineskip and 6pt below
    let tex = r"\text{\parbox{5cm}{a\\[6pt]b}}";
    let ys = baselines(&content(tex), tex);
    assert_eq!(ys.len(), 2, "{ys:?}");
    assert!(close(ys[1] - ys[0], 1.8, 1e-3), "{ys:?}");
    // a justified paragraph's last `\\` leaves an empty line (LaTeX: 4.31pt + 12pt in all);
    // under \raggedright `\\` ends the paragraph and leaves none
    let c = content(r"\text{\parbox{5cm}{a\\}}");
    assert!(close(c.height + c.depth, 1.6305, 0.02), "{}+{}", c.height, c.depth);
    let c = content(r"\text{\parbox{5cm}{\raggedright a\\}}");
    assert!(close(c.height + c.depth, 0.4305, 0.02) || close(c.height, 0.4652, 0.02), "{}+{}", c.height, c.depth);
}

#[test]
fn ties_and_style_commands_hold_as_latex_holds_them() {
    // `~` does not break: LaTeX sets "aaaa~bbbb" together and "cccc dd" on the next line
    let tex = r"\text{\parbox{2.2cm}{\raggedright aaaa~bbbb cccc dd}}";
    let c = content(tex);
    let line = |pat: &str| {
        let at = tex.find(pat).unwrap() as u32;
        let i = c.items.iter().find(|i| i.source.0 == at).unwrap();
        -i.transform[5]
    };
    assert!(close(line("aaaa"), line("bbbb"), 1e-4));
    assert!(close(line("cccc"), line("dd"), 1e-4) && line("cccc") > line("bbbb"));
    // a style command's text breaks across lines, each line's words still its own
    let tex = r"\text{\parbox{3cm}{\raggedright x\textbf{one two three four five}}}";
    let c = content(tex);
    assert_eq!(baselines(&c, tex).len(), 2);
    let arg = tex.find("one").unwrap() as u32..tex.find("}}}").unwrap() as u32;
    let bold: Vec<_> = c.items.iter().filter(|i| arg.contains(&i.source.0)).collect();
    // (the "fi" of "five" is one glyph whose source is both letters)
    assert_eq!(bold.iter().map(|i| i.source.1 - i.source.0).sum::<u32>() as usize, "onetwothreefourfive".len());
    let x = c.items.iter().find(|i| i.source.0 == tex.find("x\\").unwrap() as u32).unwrap();
    assert!(bold.iter().all(|i| i.outline != x.outline || i.source.0 == x.source.0));
}

#[test]
fn each_glyph_reports_the_character_it_sets() {
    // S14's problem statement, as the SDK sends a Tex whose brace group holds inline math
    let tex = r"\text{\parbox{12cm}{\raggedright\hyphenpenalty=10000 How many ordered pairs $(x,y)$ of real numbers satisfy the following\\ system of equations?}}";
    let c = content(tex);
    assert!(close(c.width, 34.1433, 1e-3), "12cm: {}", c.width);
    let mut letters = 0;
    for i in &c.items {
        assert_ne!(i.source.0, NONE, "{i:?}");
        let s = &tex[i.source.0 as usize..i.source.1 as usize];
        assert_eq!(s.chars().count(), 1, "one glyph, one character: {s:?}");
        letters += s.chars().all(char::is_alphanumeric) as usize;
    }
    let body = &tex[tex.find("How").unwrap()..tex.find("?}").unwrap()];
    assert_eq!(letters, body.chars().filter(|c| c.is_alphanumeric()).count());
    // "system" starts the second line, \baselineskip below the first
    let ys = baselines(&c, tex);
    assert_eq!(ys.len(), 2, "{ys:?}");
    assert!(close(ys[1] - ys[0], 1.2, 1e-3));
}

#[test]
fn what_the_library_does_not_set_is_refused_by_name() {
    for (tex, says) in [
        (r"\text{\parbox[t][2cm]{3cm}{x}}", "height"),
        (r"\text{\parbox[q]{3cm}{x}}", "position"),
        (r"\text{\parbox{\linewidth}{x}}", "width"),
        (r"\text{\parbox{3cm}{x \hyphenpenalty}}", "needs a value"),
        (r"\text{\parbox{3cm}{a\\[\baselineskip]b}}", "length"),
        (r"\text{\begin{minipage}[t][2cm]{3cm}x\end{minipage}}", "height"),
    ] {
        let e = typeset(tex).expect_err(tex);
        assert!(e.contains(says), "{tex}: {e}");
    }
}

#[test]
fn a_box_in_mathematics_sits_on_the_axis() {
    // MathTex(r"x = \parbox{3cm}{...}"): the box is a \vcenter, its text set as text
    let tex = r"x = \parbox{3cm}{one two three four five six seven}";
    let c = content(tex);
    assert!(c.width > 8.5358, "{}", c.width);
    assert!(close(c.height - c.depth, 0.5, 0.02), "{}+{}", c.height, c.depth);
}
