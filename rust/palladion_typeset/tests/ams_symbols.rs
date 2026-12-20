//! `\angle` and five other AMS symbols (`\rightleftharpoons`, `\therefore`, `\because`,
//! `\nmid`, `\hbar`) place their neighbours where LaTeX does. Manim's template loads
//! amssymb, whose `\angle` is msam10's character '134, an ordinary symbol (not
//! fontmath.ltx's composite of `\not` and a rule): each of these characters' width is its
//! TFM's at each style size, msam10 and msbm10 in text and display, msam7 and msbm7 in
//! scripts, msam5 and msbm5 one level further down (Palladion Math's change 12).
//!
//! Expected values are LaTeX's (TeX Live 2026; article with amsmath and amssymb, the fonts
//! Manim's template loads; each case `$\displaystyle …$` in an hbox): each glyph's origin
//! in em, y up, relative to the first glyph, read from the DVI with `dvitype`.
use palladion_typeset::{Output, Request, typeset_batch};

/// Every item the library draws, in its order: (source, x, y) relative to the first.
fn items(tex: &str) -> Vec<(String, f64, f64)> {
    let b = typeset_batch(&[Request::Math(tex)]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{tex}: {:?}", b.results[0]) };
    let (x0, y0) = (f64::from(c.items[0].transform[4]), f64::from(c.items[0].transform[5]));
    c.items
        .iter()
        .map(|it| {
            let (s, e) = it.source;
            let src = tex.get(s as usize..e as usize).unwrap_or("").to_string();
            (src, f64::from(it.transform[4]) - x0, f64::from(it.transform[5]) - y0)
        })
        .collect()
}

fn assert_at(cases: &[(&str, &[(&str, f64, f64)])], tol: f64) {
    let mut bad = Vec::new();
    for &(tex, want) in cases {
        let got = items(tex);
        let ok = got.len() == want.len()
            && got.iter().zip(want).all(|((s, x, y), (ws, wx, wy))| {
                s == ws && (x - wx).abs() <= tol && (y - wy).abs() <= tol
            });
        if !ok {
            bad.push(format!("{tex}: got {got:?}, latex {want:?}"));
        }
    }
    assert!(bad.is_empty(), "{}", bad.join("\n"));
}

const TOL: f64 = 0.003;
/// In scripts: the script fonts' metrics through the face's script variants.
const TOL_SCRIPT: f64 = 0.004;

#[test]
fn an_angle_is_msam10s_width() {
    // msam10 '134: CHARWD 0.722224 em, where New Computer Modern's U+2220 is 0.778
    assert_at(
        &[
            (r"\angle ABC", &[(r"\angle", 0.0, 0.0), ("A", 0.72222, 0.0), ("B", 1.47222, 0.0), ("C", 2.28091, 0.0)]),
            (
                r"\angle ABC = 90^\circ",
                &[
                    (r"\angle", 0.0, 0.0),
                    ("A", 0.72222, 0.0),
                    ("B", 1.47222, 0.0),
                    ("C", 2.28091, 0.0),
                    ("=", 3.34492, 0.0),
                    ("9", 4.40048, 0.0),
                    ("0", 4.90048, 0.0),
                    (r"\circ", 5.40048, 0.41289),
                ],
            ),
            (r"m\angle A", &[("m", 0.0, 0.0), (r"\angle", 0.87801, 0.0), ("A", 1.60024, 0.0)]),
        ],
        TOL,
    );
}

#[test]
fn an_angle_after_a_relation_and_an_operator_is_an_ordinary_symbol() {
    // a relation keeps its thick spaces around it and a binary operator its medium ones
    assert_at(
        &[
            (r"A = \angle B", &[("A", 0.0, 0.0), ("=", 1.02777, 0.0), (r"\angle", 2.08332, 0.0), ("B", 2.80555, 0.0)]),
            (r"a + \angle B", &[("a", 0.0, 0.0), ("+", 0.75081, 0.0), (r"\angle", 1.7508, 0.0), ("B", 2.47303, 0.0)]),
            (
                r"\angle P + \angle Q = 180^\circ",
                &[
                    (r"\angle", 0.0, 0.0),
                    ("P", 0.72222, 0.0),
                    ("+", 1.72534, 0.0),
                    (r"\angle", 2.72534, 0.0),
                    ("Q", 3.44756, 0.0),
                    ("=", 4.51589, 0.0),
                    ("1", 5.57144, 0.0),
                    ("8", 6.07144, 0.0),
                    ("0", 6.57144, 0.0),
                    (r"\circ", 7.07144, 0.41289),
                ],
            ),
        ],
        TOL,
    );
}

#[test]
fn an_angle_in_a_script_is_msam7s_or_msam5s() {
    // msam7 '134: 0.831353 em of 7 pt (0.58195 em of 10 pt); msam5: 1.013904 em of 5 pt
    assert_at(
        &[
            (r"x^{\angle A}", &[("x", 0.0, 0.0), (r"\angle", 0.57153, 0.41289), ("A", 1.15347, 0.41289)]),
            (r"x_{\angle A}", &[("x", 0.0, 0.0), (r"\angle", 0.57153, -0.15), ("A", 1.15347, -0.15)]),
            (
                r"2^{2^{\angle A}}",
                &[("2", 0.0, 0.0), ("2", 0.5, 0.41289), (r"\angle", 0.89861, 0.71467), ("A", 1.40556, 0.71467)],
            ),
        ],
        TOL_SCRIPT,
    );
}

#[test]
fn the_other_five_take_their_fonts_widths() {
    // msam10: \rightleftharpoons '012 1.000003, \therefore '051 and \because '052 0.666669
    // (relations: thick spaces); msbm10: \nmid '055 0.277779, \hbar '176 0.54028
    assert_at(
        &[
            (r"A \rightleftharpoons B", &[("A", 0.0, 0.0), (r"\rightleftharpoons", 1.02777, 0.0), ("B", 2.30555, 0.0)]),
            (r"\therefore x = 1", &[(r"\therefore", 0.0, 0.0), ("x", 0.94444, 0.0), ("=", 1.79374, 0.0), ("1", 2.84929, 0.0)]),
            (r"\because x", &[(r"\because", 0.0, 0.0), ("x", 0.94444, 0.0)]),
            (r"a \nmid b", &[("a", 0.0, 0.0), (r"\nmid", 0.80636, 0.0), ("b", 1.36191, 0.0)]),
            (r"\hbar = 1", &[(r"\hbar", 0.0, 0.0), ("=", 0.81805, 0.0), ("1", 1.8736, 0.0)]),
        ],
        TOL,
    );
    // in scripts, msam7's and msbm7's widths, then msam5's and msbm5's
    assert_at(
        &[
            (
                r"x^{A \rightleftharpoons B}",
                &[("x", 0.0, 0.0), ("A", 0.57153, 0.41289), (r"\rightleftharpoons", 1.17292, 0.41289), ("B", 1.97014, 0.41289)],
            ),
            (r"x^{\therefore a}", &[("x", 0.0, 0.0), (r"\therefore", 0.57153, 0.41289), ("a", 1.11042, 0.41289)]),
            (r"x^{\because a}", &[("x", 0.0, 0.0), (r"\because", 0.57153, 0.41289), ("a", 1.11042, 0.41289)]),
            (
                r"x^{a \nmid b}",
                &[("x", 0.0, 0.0), ("a", 0.57153, 0.41289), (r"\nmid", 1.00529, 0.41289), ("b", 1.24279, 0.41289)],
            ),
            (r"x^{\hbar a}", &[("x", 0.0, 0.0), (r"\hbar", 0.57153, 0.41289), ("a", 1.01459, 0.41289)]),
            (
                r"x^{2^{a \nmid b}}",
                &[
                    ("x", 0.0, 0.0),
                    ("2", 0.57153, 0.41289),
                    ("a", 0.97014, 0.71467),
                    (r"\nmid", 1.35735, 0.71467),
                    ("b", 1.58652, 0.71467),
                ],
            ),
            (
                r"x^{2^{\hbar a}}",
                &[("x", 0.0, 0.0), ("2", 0.57153, 0.41289), (r"\hbar", 0.97014, 0.71467), ("a", 1.36598, 0.71467)],
            ),
        ],
        TOL_SCRIPT,
    );
}
