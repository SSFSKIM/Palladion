//! The AMS symbols (`\angle`, `\therefore`, `\nmid`, ...) place their neighbours where LaTeX
//! does. Manim's template loads amssymb, whose `\angle` is msam10's character '134, an
//! ordinary symbol (not plain TeX's composite of `\not` and a rule): each such character's
//! width is its TFM's at each style size, msam10 and msbm10 in text and display, msam7 and
//! msbm7 in scripts, msam5 and msbm5 one level further down (Palladion Math's change 12).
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
    // msam10 '134: CHARWD 0.722224 em, where the face's U+2220 was 0.778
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
            (
                r"\angle1+\angle2+\angle3=\pi",
                &[
                    (r"\angle", 0.0, 0.0),
                    ("1", 0.72222, 0.0),
                    ("+", 1.44444, 0.0),
                    (r"\angle", 2.44444, 0.0),
                    ("2", 3.16666, 0.0),
                    ("+", 3.88888, 0.0),
                    (r"\angle", 4.88888, 0.0),
                    ("3", 5.6111, 0.0),
                    ("=", 6.38887, 0.0),
                    (r"\pi", 7.44442, 0.0),
                ],
            ),
            (
                r"\measuredangle ABC",
                &[(r"\measuredangle", 0.0, 0.0), ("A", 0.72222, 0.0), ("B", 1.47222, 0.0), ("C", 2.28091, 0.0)],
            ),
        ],
        TOL,
    );
}

#[test]
fn an_angle_is_an_ordinary_symbol_after_a_relation_an_operator_and_a_function() {
    // a relation and a binary operator keep their thick and medium spaces before it, an
    // operator name its thin space
    assert_at(
        &[
            (r"A = \angle B", &[("A", 0.0, 0.0), ("=", 1.02777, 0.0), (r"\angle", 2.08332, 0.0), ("B", 2.80555, 0.0)]),
            (r"a + \angle B", &[("a", 0.0, 0.0), ("+", 0.75081, 0.0), (r"\angle", 1.7508, 0.0), ("B", 2.47303, 0.0)]),
            (
                r"\sin\angle A",
                &[(r"\sin", 0.0, 0.0), (r"\sin", 0.39444, 0.0), (r"\sin", 0.67222, 0.0), (r"\angle", 1.39444, 0.0), ("A", 2.11667, 0.0)],
            ),
        ],
        TOL,
    );
}

#[test]
fn an_angle_in_a_script_is_msam7s_or_msam5s() {
    // msam7 '134: 0.831353 em of 7 pt (0.58195 em of 10 pt); msam5: 1.013889 em of 5 pt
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
fn the_other_ams_symbols_take_their_fonts_widths() {
    // \therefore msam10 '051 0.666669 (a relation: a thick space follows), \nmid msbm10
    // '055 0.277779, \leqslant msam10 '066; in a script msbm7's and msam7's
    assert_at(
        &[
            (r"\therefore x", &[(r"\therefore", 0.0, 0.0), ("x", 0.94444, 0.0)]),
            (r"a \nmid b", &[("a", 0.0, 0.0), (r"\nmid", 0.80636, 0.0), ("b", 1.36191, 0.0)]),
            (r"x \leqslant y", &[("x", 0.0, 0.0), (r"\leqslant", 0.8493, 0.0), ("y", 1.90485, 0.0)]),
        ],
        TOL,
    );
    assert_at(
        &[
            (
                r"x^{a\nmid b}",
                &[("x", 0.0, 0.0), ("a", 0.57153, 0.41289), (r"\nmid", 1.00529, 0.41289), ("b", 1.24279, 0.41289)],
            ),
            (
                r"\because x^{\therefore}",
                &[(r"\because", 0.0, 0.0), ("x", 0.94444, 0.0), (r"\therefore", 1.51597, 0.41289)],
            ),
        ],
        TOL_SCRIPT,
    );
}
