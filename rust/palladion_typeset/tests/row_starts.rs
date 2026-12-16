//! A sign first in a row or cell takes TeX's class there (Appendix G rule 5): ordinary at
//! the start of a matrix, array or `cases` cell and of an aligned body's first column, and
//! binary at the start of its second column, which amsmath begins with `{}`. Glyph origins
//! in em, measured with `latex` and `dvisvgm --no-fonts` in Manim's template (standalone,
//! amsmath, amssymb, align*). Every string here was written for Palladion, but for the
//! first, which is the owner's (the elimination scene's vector).

use palladion_typeset::{Output, Request, typeset_batch};

/// The x origin of the `nth` item, in source order, drawn for source text starting with `at`.
fn x_of(tex: &str, at: &str, nth: usize) -> f64 {
    let b = typeset_batch(&[Request::Math(tex)]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{tex}: {:?}", b.results[0]) };
    let mut drawn: Vec<(u32, f32)> = c
        .items
        .iter()
        .filter(|it| !it.rule && tex.get(it.source.0 as usize..).is_some_and(|s| s.starts_with(at)))
        .map(|it| (it.source.0, it.transform[4]))
        .collect();
    drawn.sort_by_key(|d| d.0);
    drawn.dedup_by_key(|d| d.0);
    f64::from(drawn.get(nth).unwrap_or_else(|| panic!("{tex}: nothing drawn for {at} #{nth}")).1)
}

/// For each body, pairs of (source text, occurrence) and the distance LaTeX puts between
/// their origins.
type Case = (&'static str, &'static [((&'static str, usize), (&'static str, usize), f64)]);

// A sign's advance (cmsy10's minus, cmr10's plus) is 0.7778 em; a binary one is a medium
// space (0.2222 em) further from each neighbour.
const CASES: &[Case] = &[
    // a matrix's rows: the minus is ordinary, so the 1 follows at its advance and the row,
    // centred in its column, starts 0.3889 em left of the 2
    (r"\begin{bmatrix} 2 \\ -1 \\ 0 \end{bmatrix}", &[(("-", 0), ("1", 0), 0.7778), (("2", 0), ("-", 0), -0.3889)]),
    (r"\begin{bmatrix} +1 \end{bmatrix}", &[(("+", 0), ("1", 0), 0.7778)]),
    (r"\begin{bmatrix} -1 \end{bmatrix}", &[(("-", 0), ("1", 0), 0.7778)]),
    (r"\begin{pmatrix} 2 \\ +1 \end{pmatrix}", &[(("+", 0), ("1", 0), 0.7778), (("2", 0), ("+", 0), -0.3889)]),
    (r"\begin{pmatrix} 2 \\ -1 \end{pmatrix}", &[(("-", 0), ("1", 0), 0.7778), (("2", 0), ("-", 0), -0.3889)]),
    (
        r"\begin{array}{c} 2 \\ -1 \\ +1 \end{array}",
        &[(("-", 0), ("1", 0), 0.7778), (("+", 0), ("1", 1), 0.7778), (("2", 0), ("-", 0), -0.3889)],
    ),
    // a cell after `&`
    (r"\begin{bmatrix} a & -b \\ -c & d \end{bmatrix}", &[(("-", 0), ("b", 0), 0.7778), (("-", 1), ("c", 0), 0.7778)]),
    // an align* body's rows (Manim's MathTex)
    (r"a \\ -x", &[(("-", 0), ("x", 0), 0.7778)]),
    (r"a \\ +x", &[(("+", 0), ("x", 0), 0.7778)]),
    (r"x &= 1 \\ -x &= 2", &[(("-", 0), ("x", 1), 0.7778), (("x", 0), ("-", 0), -0.7778)]),
    (r"a &= b \\ +c &= d", &[(("+", 0), ("c", 0), 0.7778), (("a", 0), ("+", 0), -0.6819)]),
    (r"\begin{aligned} a &= b \\ -c &= d \end{aligned}", &[(("-", 0), ("c", 0), 0.7778), (("a", 0), ("-", 0), -0.6819)]),
    // cases: both columns' cells
    (r"\begin{cases} -1 & x<0 \\ +1 & x>0 \end{cases}", &[(("-", 0), ("1", 0), 0.7778), (("+", 0), ("1", 1), 0.7778)]),
    (r"\begin{cases} 1 & -x \end{cases}", &[(("-", 0), ("x", 0), 0.7778), (("1", 0), ("-", 0), 1.5)]),
    // the second column of an aligned body starts with `{}`: a sign first in it is binary
    (r"a & -b", &[(("a", 0), ("-", 0), 0.7508), (("-", 0), ("b", 0), 1.0)]),
    (r"\begin{aligned} a & -b \end{aligned}", &[(("a", 0), ("-", 0), 0.7508), (("-", 0), ("b", 0), 1.0)]),
    (r"x &= a \\ &+ b", &[(("x", 0), ("+", 0), 0.7937), (("+", 0), ("b", 0), 1.0)]),
    (r"x &= a \\ &- b", &[(("x", 0), ("-", 0), 0.7937), (("-", 0), ("b", 0), 1.0)]),
    (r"\begin{aligned} x &= a \\ &+ b \end{aligned}", &[(("x", 0), ("+", 0), 0.7937), (("+", 0), ("b", 0), 1.0)]),
    (r"a &+b \\ c &-d", &[(("a", 0), ("+", 0), 0.7508), (("+", 0), ("b", 0), 1.0), (("-", 0), ("d", 0), 1.0)]),
    // as is any binary operator, and a relation is spaced from the `{}`
    (r"a &\times b", &[(("a", 0), (r"\times", 0), 0.7508), ((r"\times", 0), ("b", 0), 1.0)]),
    (r"\begin{aligned} a &\times b \end{aligned}", &[(("a", 0), (r"\times", 0), 0.7508), ((r"\times", 0), ("b", 0), 1.0)]),
    (r"a &\, = b", &[(("a", 0), ("=", 0), 0.9730)]),
    // the space after the `{}` is the second column's own: rows whose second columns start
    // differently keep their first columns aligned, and a space before the point is the
    // first column's
    (r"a & b \\ a &\times b", &[(("a", 0), ("a", 1), 0.0), (("a", 1), (r"\times", 0), 0.7508)]),
    (r"a\, & -b", &[(("a", 0), ("-", 0), 0.9175), (("-", 0), ("b", 0), 1.0)]),
    (r"a &\,\pm b", &[(("a", 0), (r"\pm", 0), 0.9175), ((r"\pm", 0), ("b", 0), 1.0)]),
    // a relation last in the first column takes no space after it (its column is a list)
    (r"a = & b", &[(("=", 0), ("b", 0), 0.7778)]),
    // a class command's atom, or one that takes its base's class, is spaced from the `{}`
    // by its class
    (r"a &\mathrel{=} b", &[(("a", 0), ("=", 0), 0.8064), (("=", 0), ("b", 0), 1.0556)]),
    (r"a &\overset{!}{=} b", &[(("a", 0), ("=", 0), 0.8064), (("=", 0), ("b", 0), 1.0556)]),
    (r"a &\underset{x}{+} b", &[(("a", 0), ("+", 0), 0.7508)]),
    (r"a &\operatorname*{argmax} b", &[(("a", 0), ("r", 0), 1.1953)]),
    // the third column starts a pair: ordinary again
    (r"a &= b & -c &= d", &[(("-", 0), ("c", 0), 0.7778)]),
    // a sign first in a list that is not a row
    (r"-1", &[(("-", 0), ("1", 0), 0.7778)]),
    (r"\left( -x \right)", &[(("(", 0), ("-", 0), 0.3889), (("-", 0), ("x", 0), 0.7778)]),
    (r"x^{-1}", &[(("x", 0), ("-", 0), 0.5715), (("-", 0), ("1", 0), 0.625)]),
    (r"(2,-1,0)", &[((",", 0), ("-", 0), 0.4444), (("-", 0), ("1", 0), 0.7778)]),
    (r"a - b", &[(("a", 0), ("-", 0), 0.7508), (("-", 0), ("b", 0), 1.0)]),
    // and before an Inner atom (the space TeX puts between Bin and Inner is medium)
    (r"x &= a \\ &+\cdots", &[(("+", 0), (r"\cdots", 0), 1.0)]),
    // a sign alone in a group, or first in braket's \ket and \Ket, is ordinary, whatever
    // precedes the group in the emitted Typst
    (r"V_1{-}V_2", &[(("-", 0), ("V", 1), 0.7778)]),
    (r"P({+} | D)", &[(("(", 0), ("+", 0), 0.3889), (("+", 0), ("|", 0), 0.7778)]),
    (r"\ket{-\frac{1}{2}}", &[(("-", 0), ("1", 0), 0.8978)]),
    (r"\Ket{-\frac{1}{2}}", &[(("-", 0), ("1", 0), 0.8978)]),
    // a sign after a character the parser gives a token of its own stays binary
    (r"/-x", &[(("/", 0), ("-", 0), 0.7222), (("-", 0), ("x", 0), 1.0)]),
    (r"1/-2", &[(("/", 0), ("-", 0), 0.7222), (("-", 0), ("2", 0), 1.0)]),
    // (the library's `"` is narrower than cmr10's, so only the space after is compared)
    (r#""-x""#, &[(("-", 0), ("x", 0), 1.0)]),
    // a length's sign is not an atom (the emitted Typst reads the length as text)
    (r"a\hspace{-.18em}B", &[(("a", 0), ("B", 0), 0.3486)]),
    // a sign last in the first column is ordinary (rule 6)
    (r"a + & b", &[(("a", 0), ("+", 0), 0.5286), (("+", 0), ("b", 0), 0.7778)]),
];

#[test]
fn a_sign_first_in_a_row_or_cell_takes_texs_class() {
    let mut bad = Vec::new();
    for (tex, pairs) in CASES {
        for ((a, i), (b, j), want) in pairs.iter() {
            let got = x_of(tex, b, *j) - x_of(tex, a, *i);
            if (got - want).abs() > 0.002 {
                bad.push(format!("{tex}: {a}#{i} to {b}#{j} {got:.4}, latex {want}"));
            }
        }
    }
    assert!(bad.is_empty(), "{}", bad.join("\n"));
}

#[test]
fn an_argument_read_as_text_takes_no_class() {
    // the emitted Typst reads these arguments back as source text
    for tex in [r"a\hspace{-.18em}B", r"\mathscr{-A}", r"\raisebox{-0.2em}{x}"] {
        let b = typeset_batch(&[Request::Math(tex)]);
        assert!(matches!(&b.results[0], Ok(Output::Content(_))), "{tex}: {:?}", b.results[0]);
    }
}
