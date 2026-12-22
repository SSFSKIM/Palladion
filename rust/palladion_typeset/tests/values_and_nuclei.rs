//! Input that LaTeX reads as a value or a grouping, not as text: a kern's length, a row's
//! `[skip]`, a fraction part that starts with a space, a braced nucleus, a command in a
//! script, a script on a relation. Each was drawn wrong or not at all while the library
//! reported success. Expected values are LaTeX's (TeX Live 2026, Manim's template:
//! standalone, amsmath, amssymb, `align*`), glyph origins in em from `latex` + `dvisvgm`,
//! y up, relative to the first glyph LaTeX draws.
use palladion_typeset::{Output, Request, typeset_batch};

/// Each item: its source text, its origin (x, y), whether it is a rule, and its ink box.
struct Drawn {
    src: String,
    x: f64,
    y: f64,
    rule: bool,
    ink: [f64; 4],
}

fn drawn(tex: &str) -> Vec<Drawn> {
    let b = typeset_batch(&[Request::Math(tex)]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{tex}: {:?}", b.results[0]) };
    c.items
        .iter()
        .map(|it| {
            let (s, e) = it.source;
            Drawn {
                src: tex.get(s as usize..e as usize).unwrap_or("").to_string(),
                x: f64::from(it.transform[4]),
                y: f64::from(it.transform[5]),
                rule: it.rule,
                ink: it.ink.map(f64::from),
            }
        })
        .collect()
}

fn near(a: f64, b: f64, tol: f64) -> bool {
    (a - b).abs() <= tol
}

/// The glyphs (not rules) in the library's order, as (source, x, y) relative to the first.
fn glyphs(tex: &str) -> Vec<(String, f64, f64)> {
    let v: Vec<Drawn> = drawn(tex).into_iter().filter(|d| !d.rule).collect();
    let (x0, y0) = (v[0].x, v[0].y);
    v.into_iter().map(|d| (d.src, d.x - x0, d.y - y0)).collect()
}

/// Checks the glyphs against LaTeX's: the same number, each source at its origin.
fn assert_glyphs(tex: &str, want: &[(&str, f64, f64)], tol: f64) {
    let got = glyphs(tex);
    assert_eq!(got.len(), want.len(), "{tex}: {got:?}");
    for (src, x, y) in want {
        let ok = got.iter().any(|(s, gx, gy)| s == src && near(*gx, *x, tol) && near(*gy, *y, tol));
        assert!(ok, "{tex}: {src} at ({x}, {y}) in latex; got {got:?}");
    }
}

#[test]
fn a_fraction_part_that_starts_with_a_space_is_drawn() {
    // The space was keyed at the offset where the infix \over's node starts too, so the
    // whole fraction was written as the space. latex: the numerator's 0 sits half a thin
    // space right of the denominator's, 1.3625 above it; the rule is 0.6667 wide.
    let tex = r"{\, 0 \over 0}";
    assert_glyphs(tex, &[("0", 0.0, 0.0), ("0", -0.0833, -1.3625)], 0.003);
    let rules: Vec<Drawn> = drawn(tex).into_iter().filter(|d| d.rule).collect();
    assert_eq!(rules.len(), 1);
    assert!(near(rules[0].ink[2] - rules[0].ink[0], 0.6667, 0.003), "{:?}", rules[0].ink);
    // a fraction of two spaces is its rule alone, a quad wide (latex: 1.0)
    let v = drawn(r"\quad \over \quad");
    assert_eq!(v.len(), 1, "one rule");
    assert!(v[0].rule && near(v[0].ink[2] - v[0].ink[0], 1.0, 0.003), "{:?}", v[0].ink);
    // a public-corpus form: latex sets the 0s 0.0833 right of the rule's start
    let v = drawn(r"={\, 0 \,\over \,0 \,}");
    let rule = v.iter().find(|d| d.rule).expect("a rule");
    let zeros: Vec<&Drawn> = v.iter().filter(|d| d.src == "0").collect();
    assert_eq!(zeros.len(), 2, "both parts drawn");
    assert!(near(rule.ink[2] - rule.ink[0], 0.8333, 0.003), "{:?}", rule.ink);
    for z in zeros {
        assert!(near(z.x - rule.ink[0], 0.1667, 0.003), "{} against {:?}", z.x, rule.ink);
    }
}

#[test]
fn a_space_still_takes_its_width() {
    // guards: a space that is not the start of a fraction, and a fraction without one
    assert_glyphs(r"a\,b", &[("a", 0.0, 0.0), ("b", 0.6953, 0.0)], 0.003);
    assert_glyphs(r"{0 \over 0}", &[("0", 0.0, 0.0), ("0", 0.0, -1.3625)], 0.003);
}

#[test]
fn a_kern_is_a_space_of_its_length() {
    // \kern reads a length of the text font (em and pt the same in every style), \mkern
    // one in the style's mu. They were drawn as text ("-0.25em").
    assert_glyphs(r"a \kern-0.25em b", &[("a", 0.0, 0.0), ("b", 0.2786, 0.0)], 0.003);
    assert_glyphs(r"a\kern 3pt b", &[("a", 0.0, 0.0), ("b", 0.8286, 0.0)], 0.003);
    assert_glyphs(r"a \mkern-3mu b", &[("a", 0.0, 0.0), ("b", 0.3619, 0.0)], 0.003);
    assert_glyphs(r"a\mkern18mu b", &[("a", 0.0, 0.0), ("b", 1.5286, 0.0)], 0.003);
    // in a superscript a kern's em is still the text font's; a mkern's mu is cmsy7's
    assert_glyphs(r"x^{a\kern1em b}", &[("x", 0.0, 0.0), ("a", 0.5715, 0.4129), ("b", 2.0053, 0.4129)], 0.004);
    assert_glyphs(r"x^{a\mkern18mu b}", &[("x", 0.0, 0.0), ("a", 0.5715, 0.4129), ("b", 1.8247, 0.4129)], 0.004);
    // TeX's automatic spacing still comes between the atoms around a kern: the public
    // corpus's form
    assert_glyphs(
        r"\mathrm{B} \kern-0.25em\lor\kern-0.25em \mathrm{E}",
        &[("B", 0.0, 0.0), (r"\lor", 0.6806, 0.0), ("E", 1.3194, 0.0)],
        0.003,
    );
    // a length that ends inside a run of text that is a script's nucleus
    assert_glyphs(r"a\kern1em b^2", &[("a", 0.0, 0.0), ("b", 1.5286, 0.0), ("2", 1.9578, 0.4129)], 0.003);
    // a kern in text: em is the font's in force, pt absolute; and in a paragraph box
    let gap = |tex: &str| {
        let t = drawn(tex);
        assert_eq!(t.len(), 2, "{tex}: a and b");
        t[1].x - t[0].x
    };
    assert!(near(gap(r"\text{a\kern1em b}"), 1.5, 0.003));
    // (against the same text without the kern; \Large is cmr12 at 14.4pt, whose em, its
    // quad, is 14.09983pt: LaTeX's b is 2.11498 em after the a, 0.70499 em without the kern)
    let large = gap(r"\text{\Large ab}");
    assert!(near(gap(r"\text{\Large a\kern1em b}") - large, 1.40999, 0.003));
    assert!(near(gap(r"\text{\Large a\kern10pt b}") - large, 1.0, 0.003));
    assert!(near(gap(r"\text{\parbox{3cm}{a\kern1em b}}"), 1.5, 0.003));
    // a kern with no length the library reads is refused, not drawn as text
    let b = typeset_batch(&[Request::Math(r"a\kern x b")]);
    assert!(b.results[0].is_err(), "{:?}", b.results[0]);
}

#[test]
fn a_rows_skip_is_space_not_text() {
    // amsmath's \\[len] in aligned adds len below the row (latex: rows 1.5 em apart,
    // 1.8 with [0.3em], 1.2 with [-0.3em]); the brackets were drawn as text.
    let rows = |tex: &str| {
        let g = glyphs(tex);
        assert!(!g.iter().any(|(s, _, _)| ["[", "]", "e", "m", "p", "t"].contains(&s.as_str())), "{tex}: {g:?}");
        let ones: Vec<f64> = g.iter().filter(|(s, _, _)| s == "=").map(|(_, _, y)| *y).collect();
        assert_eq!(ones.len(), 2, "{tex}: {g:?}");
        ones[0] - ones[1]
    };
    let d = rows(r"\begin{aligned} x&=1\\ y&=2\end{aligned}");
    assert!(near(d, 1.5, 0.003), "{d}");
    let d = rows(r"\begin{aligned} x&=1\\[0.3em] y&=2\end{aligned}");
    assert!(near(d, 1.8, 0.003), "{d}");
    let d = rows(r"\begin{aligned} x&=1\\[-0.3em] y&=2\end{aligned}");
    assert!(near(d, 1.2, 0.003), "{d}");
    let d = rows(r"\begin{aligned} x&=1\\*[3pt] y&=2\end{aligned}");
    assert!(near(d, 1.8, 0.003), "{d}");
    // amsmath reads the bracket only right after \\: after a space LaTeX draws it
    let g = glyphs(r"\begin{aligned} x&=1\\ [3pt] y&=2\end{aligned}");
    assert_eq!(g.iter().filter(|(s, _, _)| ["[", "3", "p", "t", "]"].contains(&s.as_str())).count(), 5, "{g:?}");
    // a final \\[len] starts no row; its skip is inside the box, which is centred on the
    // axis: latex raises both rows by half of it (x from 0.76 to 0.91 over the a)
    let heights = |tex: &str| {
        let g = glyphs(tex);
        let y = |s: &str| g.iter().find(|(t, _, _)| t == s).map(|(_, _, y)| *y).unwrap();
        (y("x"), y("y"))
    };
    let (x, y) = heights(r"a+\begin{aligned} x&=1\\ y&=2\\[3pt]\end{aligned}");
    assert!(near(x, 0.91, 0.003) && near(y, -0.59, 0.003), "{x} {y}");
    let (x, y) = heights(r"a+\begin{aligned} x&=1\\ y&=2\\\end{aligned}");
    assert!(near(x, 0.76, 0.003) && near(y, -0.74, 0.003), "{x} {y}");
    // Manim's own rows (align*): the same skip
    let g = glyphs(r"x \\[2pt] y");
    assert!(g.len() == 2 && near(g[1].2, -1.7, 0.003), "{g:?}");
    // in an array (cases, the matrices) a positive skip deepens the row's strut, so a
    // deeper row absorbs it; a negative one is a skip. latex, cases rows 1.44 apart: 1.64
    // with [2pt], 1.24 with [-2pt]; a pmatrix's 1.2 with [2pt] 1.4.
    let gap = |tex: &str, a: &str, b: &str| {
        let g = glyphs(tex);
        assert!(!g.iter().any(|(s, _, _)| ["[", "]", "p", "t"].contains(&s.as_str())), "{tex}: {g:?}");
        let y = |s: &str| g.iter().find(|(t, _, _)| t == s).map(|(_, _, y)| *y).unwrap();
        y(a) - y(b)
    };
    let d = gap(r"\begin{cases} x & 1\\[2pt] y & 2\end{cases}", "1", "2");
    assert!(near(d, 1.64, 0.003), "{d}");
    let d = gap(r"\begin{cases} x & 1\\[-2pt] y & 2\end{cases}", "1", "2");
    assert!(near(d, 1.24, 0.003), "{d}");
    let d = gap(r"\begin{pmatrix} x & 1\\[2pt] y & 2\end{pmatrix}", "1", "2");
    assert!(near(d, 1.4, 0.003), "{d}");
    let deep = gap(r"\begin{cases} \dfrac{1}{x} & 1\\ y & 2\end{cases}", "1", "2");
    let skip = gap(r"\begin{cases} \dfrac{1}{x} & 1\\[2pt] y & 2\end{cases}", "1", "2");
    assert!(near(deep, skip, 1e-4), "the fraction's depth absorbs 2pt: {deep} {skip}");
    // an owner string: LaTeX draws 19 glyphs, the brackets none of them
    let g = glyphs(r"g(x) = \begin{cases} x^2, & x < 1 \\[2pt] x + 2, & x \ge 1 \end{cases}");
    assert_eq!(g.len(), 19, "{g:?}");
    // a skip that is not a length is refused
    let b = typeset_batch(&[Request::Math(r"\begin{aligned} x\\[\jot] y\end{aligned}")]);
    assert!(b.results[0].is_err(), "{:?}", b.results[0]);
}

#[test]
fn a_braced_nucleus_is_one_box() {
    // TeX sets the scripts of a braced group on the group's box (a lone ordinary atom is
    // unpacked, so {p}^2 is p^2). {p'}^2 drew two parentheses of Typst's around the prime.
    // (the box's height is the prime's ink here, the TFM's in TeX: 0.005 em apart)
    assert_glyphs(r"{p'}^2", &[("p", 0.0, 0.0), ("'", 0.5031, 0.4129), ("2", 0.7837, 0.5546)], 0.005);
    // the superscript after the subscript's box, not over it (owner strings: {p_e}^2)
    assert_glyphs(r"{p_e}^2", &[("p", 0.0, 0.0), ("e", 0.5031, -0.15), ("2", 0.9325, 0.4129)], 0.004);
    // through a group that holds only a group
    assert_glyphs(r"{{p'}}^2", &[("p", 0.0, 0.0), ("'", 0.5031, 0.4129), ("2", 0.7837, 0.5546)], 0.005);
    // a lone relation in braces is an ordinary box: no relation spacing, its script beside it
    assert_glyphs(r"a{=}^2b", &[("a", 0.0, 0.0), ("=", 0.5286, 0.0), ("2", 1.3064, 0.4129), ("b", 1.755, 0.0)], 0.003);
    // guards: a lone atom in braces is the atom
    assert_glyphs(r"{p}^2", &[("p", 0.0, 0.0), ("2", 0.5031, 0.4129)], 0.003);
    assert_glyphs(r"p^2", &[("p", 0.0, 0.0), ("2", 0.5031, 0.4129)], 0.003);
}

#[test]
fn a_command_in_a_script_keeps_the_nucleus() {
    // `_\mathbf{AB}` is the subscript of D, and ^{2} a superscript of the same D
    assert_glyphs(
        r"D_\mathbf{AB}^{2}",
        &[("D", 0.0, 0.0), ("2", 0.8557, 0.4129), ("A", 0.8279, -0.2472), ("B", 1.5054, -0.2472)],
        0.004,
    );
    assert_glyphs(r"D_{AB}^{2}", &[("D", 0.0, 0.0), ("2", 0.8557, 0.4129), ("A", 0.8279, -0.2472), ("B", 1.4293, -0.2472)], 0.004);
}

#[test]
fn a_script_on_a_relation_is_set_to_its_right() {
    // TeX gives limits only to \mathop atoms; Typst set a relation's script above it
    assert_glyphs(r"a=^* b", &[("a", 0.0, 0.0), ("=", 0.8064, 0.0), ("*", 1.5841, 0.4129), ("b", 2.3216, 0.0)], 0.004);
    assert_glyphs(r"a\le^* b", &[("a", 0.0, 0.0), (r"\le", 0.8064, 0.0), ("*", 1.5841, 0.4129), ("b", 2.3216, 0.0)], 0.004);
    assert_glyphs(r"x=^*_y", &[("x", 0.0, 0.0), ("=", 0.8493, 0.0), ("*", 1.6271, 0.4129), ("y", 1.6271, -0.2472)], 0.004);
    // a relation made with a command that takes an argument
    assert_glyphs(r"\mathrel{x}^2", &[("x", 0.0, 0.0), ("2", 0.5715, 0.4129)], 0.003);
    // a braced relation command is an ordinary box: its script beside it, no limits
    // (latex: the bar at 0.5286, no relation space; the 2 at 0.8619 beside it, b at 1.3105)
    let g = glyphs(r"a{\bigm|}^2b");
    let at = |src: &str| g.iter().find(|(s, _, _)| s == src).map(|(_, x, y)| (*x, *y)).expect(src);
    let (two, b) = (at("2"), at("b"));
    assert!(near(two.0, 0.8619, 0.01) && near(b.0, 1.3105, 0.01), "{g:?}");
    assert_glyphs(r"a\mathrel{x}^2b", &[("a", 0.0, 0.0), ("x", 0.8064, 0.0), ("2", 1.3779, 0.4129), ("b", 2.1043, 0.0)], 0.003);
    // guard: a large operator keeps its limits in display style
    let g = glyphs(r"\sum^n");
    assert_eq!(g.len(), 2);
    assert!(g[1].1 < 1.0, "n over the sum, not after it: {g:?}");
}
