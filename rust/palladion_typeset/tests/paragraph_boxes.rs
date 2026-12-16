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

/// Each glyph's x (em) by the characters it sets, in source order.
fn xs(tex: &str) -> Vec<(String, f32)> {
    let c = content(tex);
    let mut v: Vec<_> = c.items.iter().map(|i| (i.source.0, tex[i.source.0 as usize..i.source.1 as usize].to_string(), i.transform[4])).collect();
    v.sort_by_key(|k| k.0);
    v.into_iter().map(|(_, s, x)| (s, x)).collect()
}

#[test]
fn glyphs_sit_where_their_pieces_are_placed() {
    // a piece's trailing punctuation does not hang: `a` starts the line, and `b` follows
    // `a.` by the space after a sentence's end (3.33pt + 1.11pt)
    let v = xs(r"\text{\parbox{4cm}{a. b}}");
    assert!(close(v[0].1, 0.0, 1e-4) && close(v[2].1, 0.5 + 0.2778 + 0.4444, 1e-3), "{v:?}");
    let v = xs(r"\text{\parbox{4cm}{a-a}}");
    assert!(close(v[0].1, 0.0, 1e-4), "{v:?}");
}

#[test]
fn spaces_and_skips_are_texs() {
    // a space after explicit glue is a space of its own
    let gap = |tex: &str| {
        let v = xs(tex);
        v.last().unwrap().1 - v[0].1
    };
    assert!(close(gap(r"\text{\parbox{4cm}{a\hspace{1em} b}}") - gap(r"\text{\parbox{4cm}{a\hspace{1em}b}}"), 0.3333, 1e-3));
    // `\\*[3pt]`: the star, then the skip
    let tex = r"\text{\parbox{4cm}{a\\*[3pt]b}}";
    let ys = baselines(&content(tex), tex);
    assert!(close(ys[1] - ys[0], 1.5, 1e-3), "{ys:?}");
    // `{}` ends a ligature and a kern, in a paragraph box as in running text
    for tex in [r"\text{\parbox{3cm}{f{}i}}", r"\text{f{}i}"] {
        let v = xs(tex);
        assert_eq!(v.iter().map(|g| g.0.as_str()).collect::<Vec<_>>(), ["f", "i"], "{tex}");
    }
}

#[test]
fn parameters_hold_for_the_paragraph_they_end() {
    // \baselineskip read at each \par: 12pt in the first paragraph, 20pt in the second
    let tex = r"\text{\parbox{4cm}{a\\b\par\baselineskip=20pt c\\d}}";
    let ys = baselines(&content(tex), tex);
    let gaps: Vec<f32> = ys.windows(2).map(|w| w[1] - w[0]).collect();
    assert!(close(gaps[0], 1.2, 1e-3) && close(gaps[1], 2.0, 1e-3) && close(gaps[2], 2.0, 1e-3), "{gaps:?}");
    // a size command scales the spaces and sets LaTeX's \baselineskip for it (\Large: 18pt)
    let tex = r"\text{\parbox{4cm}{\Large a b\\c d}}";
    let ys = baselines(&content(tex), tex);
    assert!(close(ys[1] - ys[0], 1.8, 1e-3), "{ys:?}");
    let v = xs(tex);
    assert!(close(v[1].1 - v[0].1, 1.44 * (0.5 + 0.3333), 2e-3), "{v:?}");
    // \exhyphenpenalty=10000 forbids the break after a hyphen
    let tex = r"\text{\parbox{3em}{\raggedright\exhyphenpenalty=10000 aaaa-bbbb}}";
    assert_eq!(baselines(&content(tex), tex).len(), 1);
    // \looseness is not modelled, and says so
    assert!(typeset(r"\text{\parbox{4cm}{\looseness=1 a}}").unwrap_err().contains("looseness"));
}

#[test]
fn groups_comments_and_relative_skips_are_texs() {
    // a group holding a space is a space; only `{}` is the bare boundary
    let v = xs(r"\text{\parbox{4cm}{a{ }b}}");
    assert!(close(v[1].1, 0.8333, 1e-3), "{v:?}");
    // `%` takes its line's end and the next line's indent with it: the words join
    let v = xs("\\text{\\parbox{3cm}{a%\n  $x$b}}");
    assert!(close(v[1].1, 0.5, 1e-3), "{v:?}");
    // a blank line after a comment's line is still a paragraph's end
    let tex = "\\text{\\parbox{4cm}{a%\n \nb}}";
    assert_eq!(baselines(&content(tex), tex).len(), 2);
    // a skip in em is the em of the font in force: \Large's 14.4pt over its 18pt baselines
    let tex = r"\text{\parbox{4cm}{\Large a\\[1em]b}}";
    let ys = baselines(&content(tex), tex);
    assert!(close(ys[1] - ys[0], 3.24, 1e-3), "{ys:?}");
    // \parskip goes in as a paragraph begins: 12pt above b, 22pt above c
    let tex = r"\text{\parbox{4cm}{a\par b\parskip=10pt\par c}}";
    let ys = baselines(&content(tex), tex);
    assert!(close(ys[1] - ys[0], 1.2, 1e-3) && close(ys[2] - ys[1], 2.2, 1e-3), "{ys:?}");
    // \noindent begins the paragraph: a \parskip set after it waits for the next one
    let tex = r"\text{\parbox{4cm}{a\par\noindent\parskip=10pt b\parskip=0pt\par c}}";
    let ys = baselines(&content(tex), tex);
    assert!(close(ys[1] - ys[0], 1.2, 1e-3) && close(ys[2] - ys[1], 1.2, 1e-3), "{ys:?}");
    // a penalty below -10000 forces its break as -10000 does
    let tex = r"\text{\parbox{8cm}{\exhyphenpenalty=-10001 a-b}}";
    assert_eq!(baselines(&content(tex), tex).len(), 2);
}
