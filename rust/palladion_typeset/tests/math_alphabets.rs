//! The math alphabets (`\mathrm`, `\mathbf`, `\mathsf`, `\mathtt`, `\boldsymbol`) place
//! their characters where LaTeX does: each character's width and italic correction are its
//! TFM's (Palladion Math's change 11), and TeX's rule 14 joins an ordinary character to the
//! next character of its font: the font's kern goes between them and, in a text font (cmr,
//! cmbx, cmss, cmtt), the left one loses its italic correction. A math alphabet's argument
//! is a group, so its last character keeps its correction before what follows; a group of
//! one character is that character, so `\mathrm{V}=` loses it (`=` is cmr10's too) and
//! `\mathbf{W}\mathbf{a}` kerns. Lowercase Greek under `\mathbf` and its kin stays in the
//! math italic (cmmi), as fontmath.ltx's codes put it.
//!
//! Expected values are LaTeX's (TeX Live 2026; article with amsmath and amssymb, the fonts
//! Manim's template loads; each case `$\displaystyle …$` in an hbox): each glyph's origin
//! in em, y up, relative to the first glyph, read from the DVI with `dvitype`.
//!
//! TeX also forms ligatures in math (`\mathrm{ff}` is cmr10's '013); the layout does not.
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
fn a_roman_run_kerns_as_its_font_does() {
    // cmr10: P then a -0.0278, F then e -0.0833, V then a -0.0833 (tftopl)
    assert_at(
        &[
            (r"\mathrm{kPa}", &[("k", 0.0, 0.0), ("P", 0.52778, 0.0), ("a", 1.18056, 0.0)]),
            (
                r"\mathrm{Fe}+\mathrm{AV}",
                &[("F", 0.0, 0.0), ("e", 0.56945, 0.0), ("+", 1.23611, 0.0), ("A", 2.2361, 0.0), ("V", 2.87499, 0.0)],
            ),
            (
                r"\mathrm{Var}(X)",
                &[("V", 0.0, 0.0), ("a", 0.66667, 0.0), ("r", 1.16667, 0.0), ("(", 1.55834, 0.0), ("X", 1.94723, 0.0), (")", 2.85417, 0.0)],
            ),
        ],
        TOL,
    );
}

#[test]
fn a_character_before_one_of_its_text_font_loses_its_italic_correction() {
    // cmr10's g and V carry 0.0139 em; `(`, `)` and `=` are cmr10's, so a lone \mathrm
    // letter before them is a character of their word, while a group's last letter keeps it
    assert_at(
        &[
            (r"(\mathrm{g})", &[("(", 0.0, 0.0), ("g", 0.38889, 0.0), (")", 0.88889, 0.0)]),
            (r"\mathrm{V}=1", &[("V", 0.0, 0.0), ("=", 1.02777, 0.0), ("1", 2.08332, 0.0)]),
            (r"(\mathrm{kg})", &[("(", 0.0, 0.0), ("k", 0.38889, 0.0), ("g", 0.91667, 0.0), (")", 1.43056, 0.0)]),
        ],
        TOL,
    );
}

#[test]
fn the_next_character_joins_whatever_its_scripts() {
    // rule 14 reads the next noad's nucleus, scripts or not, a digit as well as a letter:
    // W loses its correction before f_S, P kerns with a^2, f (0.078) and V lose theirs
    // before cmr10's digits
    assert_at(
        &[
            (r"\mathbf{W}\mathbf{f}_S", &[("W", 0.0, 0.0), ("f", 1.18888, 0.0), ("S", 1.54027, -0.15)]),
            (r"\mathrm{P}\mathrm{a}^2", &[("P", 0.0, 0.0), ("a", 0.65278, 0.0), ("2", 1.15278, 0.41289)]),
            (r"\mathrm{f}2", &[("f", 0.0, 0.0), ("2", 0.30556, 0.0)]),
            (r"\mathrm{V}1^2", &[("V", 0.0, 0.0), ("1", 0.75, 0.0), ("2", 1.25, 0.41289)]),
        ],
        TOL_SCRIPT,
    );
}

#[test]
fn bold_letters_take_cmbxs_widths_kerns_and_corrections() {
    // cmbx10: v, w and y carry 0.016 em, a none; W then a -0.0958. `\mathbf` is a family
    // of its own, so a relation, a delimiter or a comma after a bold letter is not of its word
    assert_at(
        &[
            (r"\mathbf{v},A", &[("v", 0.0, 0.0), (",", 0.62291, 0.0), ("A", 1.06736, 0.0)]),
            (r"|\mathbf a|", &[("|", 0.0, 0.0), ("a", 0.27778, 0.0), ("|", 0.8368, 0.0)]),
            (r"\mathbf{v}=\mathbf{w}", &[("v", 0.0, 0.0), ("=", 0.90069, 0.0), ("w", 1.95624, 0.0)]),
            (r"\mathbf{y} = 0", &[("y", 0.0, 0.0), ("=", 0.90069, 0.0), ("0", 1.95624, 0.0)]),
            (r"\mathbf{W}\mathbf{a}", &[("W", 0.0, 0.0), ("a", 1.09305, 0.0)]),
            (r"\mathbf{Wa}", &[("W", 0.0, 0.0), ("a", 1.09305, 0.0)]),
        ],
        TOL,
    );
}

#[test]
fn sans_typewriter_and_bold_symbols_take_their_fonts_metrics() {
    // cmss10: A then V -0.0278; cmtt10: no kerns, 0.525 em a character; cmmib10, a math
    // font (no interword space), keeps every italic correction (V 0.16)
    assert_at(
        &[
            (r"\mathsf{AV}x", &[("A", 0.0, 0.0), ("V", 0.55556, 0.0), ("x", 1.23611, 0.0)]),
            (r"\mathtt{ab}=", &[("a", 0.0, 0.0), ("b", 0.525, 0.0), ("=", 1.32776, 0.0)]),
            (
                r"\boldsymbol{\alpha x}+\boldsymbol{V}=",
                &[(r"\alpha", 0.0, 0.0), ("x", 0.76064, 0.0), ("+", 1.64189, 0.0), ("V", 2.64189, 0.0), ("=", 3.85298, 0.0)],
            ),
        ],
        TOL,
    );
}

#[test]
fn lowercase_greek_under_bold_stays_math_italic() {
    // fontmath.ltx gives \alpha and \theta the math italic's codes (no variable family),
    // so \mathbf leaves them cmmi10's; \Gamma's code is variable, so it is cmbx10's
    assert_at(
        &[
            (
                r"\mathbf{\alpha}+\mathbf{\Gamma}x",
                &[(r"\alpha", 0.0, 0.0), ("+", 0.86562, 0.0), (r"\Gamma", 1.86562, 0.0), ("x", 2.55728, 0.0)],
            ),
            (r"\mathbf{\theta}_1", &[(r"\theta", 0.0, 0.0), ("1", 0.46944, -0.15)]),
            // in the bold math version the math italic is cmmib10's
            (r"\mathbf{\boldsymbol{\alpha}}x", &[(r"\alpha", 0.0, 0.0), ("x", 0.76064, 0.0)]),
        ],
        TOL,
    );
}

#[test]
fn a_run_in_a_script_kerns_as_the_script_font_does() {
    // cmr7: P then a -0.0278 of 7 pt
    assert_at(
        &[(r"x_{\mathrm{kPa}}", &[("x", 0.0, 0.0), ("k", 0.57153, -0.15), ("P", 0.99167, -0.15), ("a", 1.50764, -0.15)])],
        TOL_SCRIPT,
    );
}
