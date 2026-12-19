//! Negation, and the order rule it follows: a construct LaTeX draws as several glyphs keeps
//! the order TeX ships them out in (the DVI's order, which dvisvgm keeps and Manim's glyph
//! indices follow), whatever their places. `\not` is cmsy's negation slash, a relation of no
//! width set before whatever follows it; `\neq` and `\ne` are `\not=`; `\notin` is
//! fontmath.ltx's `\c@ncel`, cmmi's slash centred over `\in` on one baseline, the slash first.
//! The library drew `\not` as a stroke after its relation, and `\neq`, `\ne` and `\notin` as
//! one precomposed glyph (#467, fix row 2).
//!
//! Expected values are LaTeX's (TeX Live 2026, Manim's template: standalone, amsmath,
//! amssymb, `align*`): each glyph in the DVI's order, its origin in em, y up, relative to the
//! first glyph LaTeX draws, read from the `latex` run's DVI (the order and places `dvisvgm`
//! converts).
use palladion_typeset::{Output, Request, typeset_batch};

/// Every item the library draws (glyphs and rules) in its order: (source, x, y) relative
/// to the first, and whether it is a rule.
fn items(tex: &str) -> Vec<(String, f64, f64, bool)> {
    let b = typeset_batch(&[Request::Math(tex)]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{tex}: {:?}", b.results[0]) };
    let (x0, y0) = (f64::from(c.items[0].transform[4]), f64::from(c.items[0].transform[5]));
    c.items
        .iter()
        .map(|it| {
            let (s, e) = it.source;
            let src = tex.get(s as usize..e as usize).unwrap_or("").to_string();
            (src, f64::from(it.transform[4]) - x0, f64::from(it.transform[5]) - y0, it.rule)
        })
        .collect()
}

/// The library's items are LaTeX's glyphs: the same number, in the same order, each the
/// source LaTeX's comes from, at its origin.
fn assert_in_order(tex: &str, want: &[(&str, f64, f64)], tol: f64) {
    let got = items(tex);
    let show = || format!("{tex}: got {got:?}, latex {want:?}");
    assert_eq!(got.len(), want.len(), "{}", show());
    for ((src, x, y, rule), (wsrc, wx, wy)) in got.iter().zip(want) {
        assert!(!rule, "{}", show());
        assert!(src == wsrc && (x - wx).abs() <= tol && (y - wy).abs() <= tol, "{}", show());
    }
}

const TOL: f64 = 0.003;
/// In scripts: the script fonts' metrics through the face's script variants.
const TOL_SCRIPT: f64 = 0.004;

#[test]
fn neq_is_the_slash_then_the_equals_sign() {
    // fontmath.ltx: \neq and \ne are \not=. latex: cmsy10 '066 (no width), then cmr10 '075
    // at the same origin, the relation's thick spaces on either side
    for tex in [r"x \not= y", r"x \neq y", r"x \ne y"] {
        let cmd = tex.split(' ').nth(1).unwrap();
        let (slash, eq) = if cmd == r"\not=" { (r"\not", "=") } else { (cmd, cmd) };
        assert_in_order(tex, &[("x", 0.0, 0.0), (slash, 0.8493, 0.0), (eq, 0.8493, 0.0), ("y", 1.9048, 0.0)], TOL);
    }
}

#[test]
fn notin_is_cmmis_slash_centred_over_in() {
    // fontmath.ltx: \notin is \mathrel{\mathpalette\c@ncel\in}, `\hfil\mkern1mu/\hfil` over
    // \in. latex: cmmi10 '075 at 0.9604, then cmsy10 '062 at 0.8493
    assert_in_order(
        r"x \notin y",
        &[("x", 0.0, 0.0), (r"\notin", 0.9604, 0.0), (r"\notin", 0.8493, 0.0), ("y", 1.7937, 0.0)],
        TOL,
    );
    // \not\in is the negation slash before \in, not \notin's construction
    assert_in_order(
        r"x \not\in y",
        &[("x", 0.0, 0.0), (r"\not", 0.8493, 0.0), (r"\in", 0.8493, 0.0), ("y", 1.7937, 0.0)],
        TOL,
    );
}

#[test]
fn not_sets_its_slash_before_any_relation() {
    // latex: cmsy10 '066 first, at the relation's origin, for every relation; the public
    // corpus's forms among them
    let cases: &[(&str, &str, &str, f64, &str, f64)] = &[
        (r"x \not\equiv y", "x", r"\equiv", 0.8493, "y", 1.9048),
        (r"x \not< y", "x", "<", 0.8493, "y", 1.9048),
        (r"x \not\le y", "x", r"\le", 0.8493, "y", 1.9048),
        (r"x \not\ni y", "x", r"\ni", 0.8493, "y", 1.7937),
        (r"A \not\subset B", "A", r"\subset", 1.0278, "B", 2.0833),
        (r"u \not\parallel v", "u", r"\parallel", 0.8502, "v", 1.6280),
        (r"x \not \mid y", "x", r"\mid", 0.8493, "y", 1.4048),
        (r"a \;\not\Rightarrow\; b", "a", r"\Rightarrow", 1.0841, "b", 2.6397),
    ];
    for &(tex, first, rel, at, last, end) in cases {
        assert_in_order(tex, &[(first, 0.0, 0.0), (r"\not", at, 0.0), (rel, at, 0.0), (last, end, 0.0)], TOL);
    }
}

#[test]
fn not_before_a_non_relation_is_a_relation_of_its_own() {
    // \not takes no argument: what follows is an atom of its own class, so an ordinary
    // atom after the slash is a thick space away (latex: \exists at 0.2778)
    assert_in_order(r"\not\exists x", &[(r"\not", 0.0, 0.0), (r"\exists", 0.2778, 0.0), ("x", 0.8333, 0.0)], TOL);
    assert_in_order(r"\not a", &[(r"\not", 0.0, 0.0), ("a", 0.2778, 0.0)], TOL);
    assert_in_order(r"a \not b", &[("a", 0.0, 0.0), (r"\not", 0.8064, 0.0), ("b", 1.0841, 0.0)], TOL);
    assert_in_order(r"\not", &[(r"\not", 0.0, 0.0)], TOL);
}

#[test]
fn negations_in_scripts_take_the_script_fonts() {
    // latex: cmsy7 '066 and cmr7 '075; cmsy5 '066 and cmr5 '075; \notin's slash cmmi7 '075
    // (cmmi5 '075) placed by the script fonts' widths and mu, its subscript lower for the
    // slash row's height
    assert_in_order(
        r"a_{x \neq y}",
        &[("a", 0.0, 0.0), ("x", 0.5286, -0.15), (r"\neq", 0.9821, -0.15), (r"\neq", 0.9821, -0.15), ("y", 1.5960, -0.15)],
        TOL_SCRIPT,
    );
    assert_in_order(
        r"a_{x\notin y}",
        &[("a", 0.0, 0.0), ("x", 0.5286, -0.1806), (r"\notin", 1.0694, -0.1806), (r"\notin", 0.9821, -0.1806), ("y", 1.5210, -0.1806)],
        TOL_SCRIPT,
    );
    assert_in_order(
        r"x_{a_{b \neq c}}",
        &[("x", 0.0, 0.0), ("a", 0.5715, -0.15), ("b", 1.0053, -0.2561), (r"\neq", 1.3220, -0.2561), (r"\neq", 1.3220, -0.2561), ("c", 1.8359, -0.2561)],
        TOL_SCRIPT,
    );
    assert_in_order(
        r"x_{a_{b \notin c}}",
        &[("x", 0.0, 0.0), ("a", 0.5715, -0.15), ("b", 1.0053, -0.2839), (r"\notin", 1.3945, -0.2839), (r"\notin", 1.3220, -0.2839), ("c", 1.7942, -0.2839)],
        TOL_SCRIPT,
    );
}

#[test]
fn neighbours_keep_their_one_glyph() {
    // guards: the AMS negations keep their own slash (latex: \nleq is msbm10 '002 alone),
    // and plain relations are one glyph
    assert_in_order(r"x \nleq y", &[("x", 0.0, 0.0), (r"\nleq", 0.8493, 0.0), ("y", 1.9048, 0.0)], TOL);
    assert_in_order(r"x \le y", &[("x", 0.0, 0.0), (r"\le", 0.8493, 0.0), ("y", 1.9048, 0.0)], TOL);
    assert_in_order(r"x = y", &[("x", 0.0, 0.0), ("=", 0.8493, 0.0), ("y", 1.9048, 0.0)], TOL);
    assert_in_order(r"x \in y", &[("x", 0.0, 0.0), (r"\in", 0.8493, 0.0), ("y", 1.7937, 0.0)], TOL);
}

#[test]
fn notin_in_a_label_takes_the_labels_style() {
    // an extensible arrow's labels and \overset's upper argument are limits, one script
    // level down, and \sqrt's index is \scriptscriptstyle, so \notin's kerns are the script
    // fonts'. latex: the label's glyphs, in the DVI's order, relative to its a
    let cases: &[(&str, f64, f64, f64)] = &[
        (r"\xrightarrow{a\notin B}", 0.5211, 0.4338, 0.9727),
        (r"x_{\xrightarrow{a\notin B}}", 0.4597, 0.3872, 0.8594),
        (r"\overset{a\notin B}{=}", 0.5211, 0.4338, 0.9727),
        (r"\sqrt[a\notin B]{x}", 0.4597, 0.3872, 0.8594),
    ];
    for &(tex, slash, inn, b) in cases {
        let label: Vec<_> = items(tex).into_iter().filter(|(s, ..)| ["a", r"\notin", "B"].contains(&s.as_str())).collect();
        let want = [("a", 0.0), (r"\notin", slash), (r"\notin", inn), ("B", b)];
        assert_eq!(label.len(), want.len(), "{tex}: {label:?}");
        let (x0, y0) = (label[0].1, label[0].2);
        for ((src, x, y, _), (wsrc, wx)) in label.iter().zip(want) {
            assert!(src == wsrc && (x - x0 - wx).abs() <= TOL_SCRIPT && (y - y0).abs() <= TOL_SCRIPT, "{tex}: {label:?}");
        }
    }
}
