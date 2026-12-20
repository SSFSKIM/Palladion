//! Runs of text in mathematics (`\text{…}`, `\mbox{…}`, `\textbf{…}`) set as LaTeX sets
//! them: amstext's `\hbox` in the OT1 Computer Modern text font at the math style's size,
//! each character at its TFM position, its spaces from the font's parameters and the space
//! factor, its kerns and ligatures from the font's program. Glyph origins (x, y) in em from
//! the first glyph's, y up, measured with `latex` and `dvisvgm --no-fonts` in Manim's
//! template (standalone, babel english, amsmath, amssymb), each body set as
//! `$\displaystyle …$`. Every string here was written for Palladion. A math glyph's
//! advance is its face's, within 5e-4 em of the TFM width (the italic x is 0.572 em to
//! cmmi10's 0.57153), hence the tolerance; a text run's own error is an extra space
//! (0.111 em), a kern (0.0278 em) or a size (cmr7 against cmr10 scaled, 0.02 em a letter).

use palladion_typeset::{NONE, Output, Request, TexRequest, typeset_batch};

/// Each drawn glyph's origin, in source order, from the first's.
fn origins(tex: &str) -> Vec<(f64, f64)> {
    let b = typeset_batch(&[Request::Math(tex)]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{tex}: {:?}", b.results[0]) };
    let mut drawn: Vec<(u32, f64, f64)> =
        c.items.iter().filter(|it| !it.rule).map(|it| (it.source.0, f64::from(it.transform[4]), f64::from(it.transform[5]))).collect();
    drawn.sort_by(|a, b| a.0.cmp(&b.0).then(a.1.total_cmp(&b.1)));
    let (x0, y0) = (drawn[0].1, drawn[0].2);
    drawn.iter().map(|&(_, x, y)| (x - x0, y - y0)).collect()
}

type Case = (&'static str, &'static [(f64, f64)]);

const CASES: &[Case] = &[
    // leading and trailing spaces: TeX keeps them, as the font's interword glue, wider by its extra space after a colon or a sentence's end
    (r"\text{down: } W", &[(0.00000, 0.00000), (0.55556, 0.00000), (1.02778, 0.00000), (1.75000, 0.00000), (2.30556, 0.00000), (3.02778, 0.00000)]),
    (r"x\text{ yes }y", &[(0.00000, 0.00000), (0.90486, 0.00000), (1.40486, 0.00000), (1.84931, 0.00000), (2.57708, 0.00000)]),
    (r"a\text{ b}", &[(0.00000, 0.00000), (0.86192, 0.00000)]),
    (r"a\text{b }c", &[(0.00000, 0.00000), (0.52859, 0.00000), (1.41748, 0.00000)]),
    // a full stop inside the run, its space factor deciding the next space's width; at the run's end nothing follows it
    (r"E[\text{Info.}]", &[(0.00000, 0.00000), (0.79583, 0.00000), (1.07361, 0.00000), (1.43472, 0.00000), (1.99028, 0.00000), (2.29584, 0.00000), (2.79584, 0.00000), (3.07362, 0.00000)]),
    (r"\text{vs. } t", &[(0.00000, 0.00000), (0.52778, 0.00000), (0.92223, 0.00000), (1.64445, 0.00000)]),
    (r"\text{e.g. it}=x", &[(0.00000, 0.00000), (0.44445, 0.00000), (0.72222, 0.00000), (1.22223, 0.00000), (1.94445, 0.00000), (2.22223, 0.00000), (2.88889, 0.00000), (3.94444, 0.00000)]),
    (r"\text{I.}\quad x", &[(0.00000, 0.00000), (0.36111, 0.00000), (1.63889, 0.00000)]),
    (r"\text{Yes? No! } x", &[(0.00000, 0.00000), (0.66667, 0.00000), (1.11111, 0.00000), (1.50556, 0.00000), (2.42223, 0.00000), (3.17223, 0.00000), (3.67223, 0.00000), (4.39445, 0.00000)]),
    (r"\text{const.}=\text{Mr. } y", &[(0.00000, 0.00000), (0.44445, 0.00000), (0.94445, 0.00000), (1.50000, 0.00000), (1.89445, 0.00000), (2.28334, 0.00000), (2.83889, 0.00000), (3.89444, 0.00000), (4.81111, 0.00000), (5.20278, 0.00000), (5.92500, 0.00000)]),
    // kerns and ligatures from the font's program
    (r"\text{AVATAR}", &[(0.00000, 0.00000), (0.63889, 0.00000), (1.27778, 0.00000), (1.94445, 0.00000), (2.58334, 0.00000), (3.33334, 0.00000)]),
    (r"\text{office}", &[(0.00000, 0.00000), (0.50000, 0.00000), (1.33334, 0.00000), (1.77778, 0.00000)]),
    (r"\text{Toy, Wave}", &[(0.00000, 0.00000), (0.63889, 0.00000), (1.11111, 0.00000), (1.55556, 0.00000), (2.16667, 0.00000), (3.11112, 0.00000), (3.58334, 0.00000), (4.08334, 0.00000)]),
    (r"\text{fixed } V", &[(0.00000, 0.00000), (0.55556, 0.00000), (1.08334, 0.00000), (1.52778, 0.00000), (2.41667, 0.00000)]),
    (r"\text{``quote''}", &[(0.00000, 0.00000), (0.50000, 0.00000), (1.02778, 0.00000), (1.58334, 0.00000), (2.08334, 0.00000), (2.47223, 0.00000), (2.91668, 0.00000)]),
    // in scripts: amstext's \text takes the script sizes' fonts (cmr7, cmr5); \mbox stays at the text size
    (r"x_{\text{max}}", &[(0.00000, 0.00000), (0.57153, -0.15000), (1.22848, -0.15000), (1.62709, -0.15000)]),
    (r"e^{\text{in}}_{\text{out}}", &[(0.00000, 0.00000), (0.46563, 0.41289), (0.69202, 0.41289), (0.46563, -0.24722), (0.86424, -0.24722), (1.30591, -0.24722)]),
    (r"a_{b_{\text{eff}}}", &[(0.00000, 0.00000), (0.52859, -0.15000), (0.88026, -0.25611), (1.18582, -0.25611), (1.40457, -0.25611)]),
    (r"\text{max}_i", &[(0.00000, 0.00000), (0.83334, 0.00000), (1.33334, 0.00000), (1.86112, -0.15000)]),
    (r"x_{\mbox{ab}}", &[(0.00000, 0.00000), (0.57153, -0.35000), (1.07153, -0.35000)]),
    (r"x^{\text{a: } b}", &[(0.00000, 0.00000), (0.57153, 0.41289), (0.97014, 0.41289), (1.55209, 0.41289)]),
    // followed by a delimiter, a relation or math spacing: the box is an ordinary atom
    // a kern or a space in text: its ex the font's x-height (cmbx10's here), its em the
    // font's quad
    (r"\textbf{a\hspace{1ex}b}", &[(0.00000, 0.00000), (1.00347, 0.00000)]),
    (r"\textbf{a\kern1ex b}", &[(0.00000, 0.00000), (1.00347, 0.00000)]),
    // a control word's following spaces are skipped, not those after a group that ends it
    (r"\text{\ss{} ist}", &[(0.00000, 0.00000), (0.83334, 0.00000), (1.11111, 0.00000), (1.50556, 0.00000)]),
    (r"\text{\ss ist}", &[(0.00000, 0.00000), (0.50000, 0.00000), (0.77778, 0.00000), (1.17223, 0.00000)]),
    (r"\text{a {} b}", &[(0.00000, 0.00000), (1.16667, 0.00000)]),
    // a slanted run's italic correction, but not before a comma or full stop
    (
        r"\text{\textit{if}, otherwise}",
        &[(0.00000, 0.00000), (0.30667, 0.00000), (0.61333, 0.00000), (1.22444, 0.00000), (1.72444, 0.00000), (2.11333, 0.00000),
          (2.66889, 0.00000), (3.11334, 0.00000), (3.50501, 0.00000), (4.22723, 0.00000), (4.50501, 0.00000), (4.89945, 0.00000)],
    ),
    (r"\text{\textit{if} x}", &[(0.00000, 0.00000), (0.30667, 0.00000), (1.15861, 0.00000)]),
    // a kern in text: its ex the font's x-height
    (r"\text{A\kern1ex B}", &[(0.00000, 0.00000), (1.18056, 0.00000)]),
    // the source's whitespace after the box is none in math: a group's leading space, a
    // line's end
    (r"\text{a: }  { {b} }", &[(0.00000, 0.00000), (0.50000, 0.00000), (1.22222, 0.00000)]),
    ("\\text{a: }\n   F", &[(0.00000, 0.00000), (0.50000, 0.00000), (1.22222, 0.00000)]),
    (r"(\text{run})", &[(0.00000, 0.00000), (0.38889, 0.00000), (0.78056, 0.00000), (1.33612, 0.00000), (1.89167, 0.00000)]),
    (r"\text{rate}=1", &[(0.00000, 0.00000), (0.39167, 0.00000), (0.89167, 0.00000), (1.28056, 0.00000), (2.00277, 0.00000), (3.05833, 0.00000)]),
    (r"\text{a}\le b", &[(0.00000, 0.00000), (0.77777, 0.00000), (1.83332, 0.00000)]),
    (r"\left(\text{x}\right)", &[(0.00000, 0.00000), (0.38889, 0.00000), (0.91667, 0.00000)]),
    (r"\textbf{2.}\ x", &[(0.00000, 0.00000), (0.57500, 0.00000), (1.22777, 0.00000)]),
    (r"\textit{if} x", &[(0.00000, 0.00000), (0.30667, 0.00000), (0.61333, 0.00000)]),
    (r"\text{Earth:}\;\; e", &[(0.00000, 0.00000), (0.68056, 0.00000), (1.18056, 0.00000), (1.57223, 0.00000), (1.96112, 0.00000), (2.51667, 0.00000), (3.34999, 0.00000)]),
    (r"\text{Attention}(Q)", &[(0.00000, 0.00000), (0.72222, 0.00000), (1.11111, 0.00000), (1.50000, 0.00000), (1.94445, 0.00000), (2.47223, 0.00000), (2.86112, 0.00000), (3.13890, 0.00000), (3.63890, 0.00000), (4.19445, 0.00000), (4.58334, 0.00000), (5.37390, 0.00000)]),
];

#[test]
fn text_runs_land_where_latex_puts_them() {
    let mut failures = Vec::new();
    for (tex, want) in CASES {
        let got = origins(tex);
        let off = got.len() != want.len()
            || got.iter().zip(want.iter()).any(|(g, w)| (g.0 - w.0).abs() > 6e-4 || (g.1 - w.1).abs() > 6e-4);
        if off {
            failures.push(format!("{tex}:\n  ours  {got:.5?}\n  LaTeX {want:.5?}"));
        }
    }
    assert!(failures.is_empty(), "{} of {} cases off:\n{}", failures.len(), CASES.len(), failures.join("\n"));
}

/// A run's glyphs are a math request's items: no line (a Tex paragraph's alone have one),
/// each attributed to its own node, a punctuation character to its token and a command's
/// character to the command.
#[test]
fn text_run_glyphs_carry_a_math_items_provenance() {
    for (tex, kinds) in [
        (r"x\text{ yes, }", &["Char", "Char", "Char", "Char", "TokenComma"][..]),
        (r"\text{\AA}", &["ItemCmd", "ItemCmd"]),
        (r"\phantom{\text{abc}}x", &["Char"]),
    ] {
        let b = typeset_batch(&[Request::Math(tex)]);
        let Ok(Output::Content(c)) = &b.results[0] else { panic!("{tex}: {:?}", b.results[0]) };
        assert!(c.items.iter().all(|i| i.line == NONE), "{tex}: {:?}", c.items);
        let got: Vec<&str> = c.items.iter().map(|i| c.syntax[i.node as usize].kind).collect();
        assert_eq!(got, kinds, "{tex}");
    }
}

/// In a Tex paragraph a formula is in text style: a fraction's parts are in script style, a
/// run of text there in cmr7 (LaTeX, `$\textstyle\frac{\text{max}}{x}$`: m, a and x at 0,
/// 0.65695 and 1.05556 em).
#[test]
fn a_text_run_in_an_inline_fraction_is_script_sized() {
    let source = r"$\frac{\text{max}}{x}$";
    let b = typeset_batch(&[Request::Tex(TexRequest { source, environment: "center", markers: &[] })]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{:?}", b.results[0]) };
    let text: Vec<f32> = c
        .items
        .iter()
        .filter(|i| b.outlines[i.outline as usize].font.as_deref() == Some("CMR7"))
        .map(|i| i.transform[4])
        .collect();
    assert_eq!(text.len(), 3, "{:?}", c.items);
    let want = [0.0, 0.65695, 1.05556];
    assert!(text.iter().zip(want).all(|(g, w)| (g - text[0] - w).abs() < 2e-4), "{text:?}");
}

/// The content's ink is the union of its items' however a run's glyphs and the math's
/// interleave (`\overset{\text{def}}{=}` draws the = first).
#[test]
fn the_ink_box_holds_every_item() {
    for tex in [r"\overset{\text{def}}{=}", r"x\text{ab}", r"\text{ab}x"] {
        let b = typeset_batch(&[Request::Math(tex)]);
        let Ok(Output::Content(c)) = &b.results[0] else { panic!("{tex}: {:?}", b.results[0]) };
        let mut u = [f32::INFINITY, f32::INFINITY, f32::NEG_INFINITY, f32::NEG_INFINITY];
        for i in c.items.iter().filter(|i| !i.ink[0].is_nan()) {
            u = [u[0].min(i.ink[0]), u[1].min(i.ink[1]), u[2].max(i.ink[2]), u[3].max(i.ink[3])];
        }
        assert_eq!(c.ink, u, "{tex}");
    }
}
